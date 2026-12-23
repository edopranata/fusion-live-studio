#include "capture/windows_capture.h"

#include "application/input_definition.h"
#include "core/logging.h"
#include "core/serial_executor.h"
#include "gstreamer/gst_runtime.h"
#include "gstreamer/gst_utils.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QHash>
#include <QPair>
#include <QPointer>
#include <QTimer>

#include <gst/app/gstappsink.h>
#include <gst/gst.h>
#include <gst/video/video.h>

#include <windows.h>

#include <dwmapi.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

using fusion::media::CapturableWindow;
using fusion::media::WindowCapturer;
using fusion::media::WindowCaptureRequest;

namespace fusion::capture {

namespace {

constexpr int kMinWidth = 100;
constexpr int kMinHeight = 60;
constexpr int kWatchIntervalMs = 1000;

QString translated(const char* text)
{
    return QCoreApplication::translate("WindowsCapture", text);
}

int even(double value)
{
    return std::max(2, static_cast<int>(std::lround(value / 2.0)) * 2);
}

// Size in pixels for a window, scaled down to fit.
QSize fitted(QSize window, QSize limit)
{
    if (window.width() <= 0 || window.height() <= 0) {
        return {even(limit.width()), even(limit.height())};
    }
    const double scale = std::min({1.0, static_cast<double>(limit.width()) / window.width(),
                                   static_cast<double>(limit.height()) / window.height()});
    return {even(window.width() * scale), even(window.height() * scale)};
}

QString programPath(DWORD processId)
{
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
    if (!process) {
        return {};
    }
    wchar_t buffer[MAX_PATH * 2];
    DWORD size = static_cast<DWORD>(std::size(buffer));
    QString path;
    if (QueryFullProcessImageNameW(process, 0, buffer, &size)) {
        path = QString::fromWCharArray(buffer, static_cast<qsizetype>(size));
    }
    CloseHandle(process);
    return path;
}

// "Microsoft Teams" for ms-teams.exe: the FileDescription of the program's version resource.
QString programDescription(const QString& path)
{
    const std::wstring file = path.toStdWString();
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(file.c_str(), &ignored);
    if (size == 0) {
        return {};
    }
    std::vector<std::byte> data(size);
    if (!GetFileVersionInfoW(file.c_str(), 0, size, data.data())) {
        return {};
    }
    struct Translation {
        WORD language;
        WORD codePage;
    };
    Translation* translations = nullptr;
    UINT length = 0;
    if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&translations), &length) ||
        length < sizeof(Translation)) {
        return {};
    }
    wchar_t key[64];
    swprintf(key, std::size(key), L"\\StringFileInfo\\%04x%04x\\FileDescription", translations[0].language,
             translations[0].codePage);
    wchar_t* value = nullptr;
    UINT valueLength = 0;
    if (!VerQueryValueW(data.data(), key, reinterpret_cast<void**>(&value), &valueLength) || valueLength == 0 || !value) {
        return {};
    }
    return QString::fromWCharArray(value).trimmed();
}

// Windows of another virtual desktop, and hidden windows of store applications.
bool isCloaked(HWND window)
{
    DWORD cloaked = 0;
    return SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0;
}

// Size of the window's content (the client area): what is captured. A minimized window
// has none; its size before it was minimized stands in.
QSize contentSize(HWND window)
{
    if (IsIconic(window)) {
        WINDOWPLACEMENT placement{};
        placement.length = sizeof(placement);
        if (!GetWindowPlacement(window, &placement)) {
            return {};
        }
        const RECT& normal = placement.rcNormalPosition;
        return {static_cast<int>(normal.right - normal.left), static_cast<int>(normal.bottom - normal.top)};
    }
    RECT client{};
    if (!GetClientRect(window, &client)) {
        return {};
    }
    return {static_cast<int>(client.right - client.left), static_cast<int>(client.bottom - client.top)};
}

struct Enumeration {
    QList<TopLevelWindow> windows;
    bool ownProcess = false;
    DWORD self = 0;
    QHash<DWORD, QPair<QString, QString>> programs; // process id: file name, description
};

BOOL CALLBACK collectWindow(HWND window, LPARAM data)
{
    auto& enumeration = *reinterpret_cast<Enumeration*>(data);
    if (!IsWindowVisible(window) || GetWindow(window, GW_OWNER) != nullptr ||
        (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) || isCloaked(window)) {
        return TRUE;
    }
    const int length = GetWindowTextLengthW(window);
    if (length <= 0) {
        return TRUE;
    }
    std::wstring title(static_cast<std::size_t>(length) + 1, L'\0');
    const int copied = GetWindowTextW(window, title.data(), length + 1);
    if (copied <= 0) {
        return TRUE;
    }
    DWORD processId = 0;
    GetWindowThreadProcessId(window, &processId);
    if (processId == enumeration.self && !enumeration.ownProcess) {
        return TRUE;
    }
    const QSize size = contentSize(window);
    if (size.width() < kMinWidth || size.height() < kMinHeight) {
        return TRUE;
    }
    auto program = enumeration.programs.find(processId);
    if (program == enumeration.programs.end()) {
        const QString path = programPath(processId);
        QString description = path.isEmpty() ? QString() : programDescription(path);
        if (description.isEmpty()) {
            description = QFileInfo(path).completeBaseName();
        }
        program = enumeration.programs.insert(processId, {QFileInfo(path).fileName().toLower(), description});
    }
    if (program->first.isEmpty()) {
        return TRUE; // a process this user may not look into
    }
    enumeration.windows.append({reinterpret_cast<std::uintptr_t>(window), processId, program->first, program->second,
                                QString::fromWCharArray(title.c_str(), copied), size});
    return TRUE;
}

// State shared with the streaming threads of the capture pipelines.
struct Handlers {
    std::mutex mutex;
    WindowCapturer::PictureHandler pictures;
    WindowCapturer::SoundHandler sound;
};
using HandlersPtr = std::shared_ptr<Handlers>;

void deleteHandlers(gpointer data)
{
    delete static_cast<HandlersPtr*>(data);
}

GstFlowReturn onPicture(GstAppSink* sink, gpointer data)
{
    GstSample* sample = gst_app_sink_pull_sample(sink);
    if (!sample) {
        return GST_FLOW_FLUSHING;
    }
    const HandlersPtr& handlers = *static_cast<HandlersPtr*>(data);
    GstBuffer* buffer = gst_sample_get_buffer(sample);
    GstVideoInfo info;
    GstVideoFrame frame;
    if (buffer && gst_video_info_from_caps(&info, gst_sample_get_caps(sample)) &&
        GST_VIDEO_INFO_FORMAT(&info) == GST_VIDEO_FORMAT_NV12 && gst_video_frame_map(&frame, &info, buffer, GST_MAP_READ)) {
        WindowCapturer::Picture picture;
        picture.luma = static_cast<const std::uint8_t*>(GST_VIDEO_FRAME_PLANE_DATA(&frame, 0));
        picture.chroma = static_cast<const std::uint8_t*>(GST_VIDEO_FRAME_PLANE_DATA(&frame, 1));
        picture.lumaStride = static_cast<std::size_t>(GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0));
        picture.chromaStride = static_cast<std::size_t>(GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 1));
        picture.width = GST_VIDEO_FRAME_WIDTH(&frame) & ~1;
        picture.height = GST_VIDEO_FRAME_HEIGHT(&frame) & ~1;
        {
            std::lock_guard lock(handlers->mutex);
            if (handlers->pictures && picture.width > 0 && picture.height > 0) {
                handlers->pictures(picture);
            }
        }
        gst_video_frame_unmap(&frame);
    }
    gst_sample_unref(sample);
    return GST_FLOW_OK;
}

GstFlowReturn onSound(GstAppSink* sink, gpointer data)
{
    GstSample* sample = gst_app_sink_pull_sample(sink);
    if (!sample) {
        return GST_FLOW_FLUSHING;
    }
    const HandlersPtr& handlers = *static_cast<HandlersPtr*>(data);
    GstBuffer* buffer = gst_sample_get_buffer(sample);
    GstMapInfo map;
    if (buffer && gst_buffer_map(buffer, &map, GST_MAP_READ)) {
        const int frames = static_cast<int>(map.size / (2 * sizeof(float)));
        {
            std::lock_guard lock(handlers->mutex);
            if (handlers->sound && frames > 0) {
                handlers->sound(reinterpret_cast<const float*>(map.data), frames);
            }
        }
        gst_buffer_unmap(buffer, &map);
    }
    gst_sample_unref(sample);
    return GST_FLOW_OK;
}

// Caps of the pictures handed out: NV12, BT.709 limited range, at most the input's size.
GstCaps* pictureCaps(QSize size)
{
    return gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, "NV12", "width", G_TYPE_INT, size.width(),
                               "height", G_TYPE_INT, size.height(), "pixel-aspect-ratio", GST_TYPE_FRACTION, 1, 1,
                               "colorimetry", G_TYPE_STRING, "bt709", nullptr);
}

// Bus messages of one capture pipeline, reported on the UI thread.
struct BusWatch {
    std::function<void(const QString& problem)> report; // called on the bus's thread
};

void deleteBusWatch(gpointer data)
{
    delete static_cast<BusWatch*>(data);
}

GstBusSyncReply onBusMessage(GstBus*, GstMessage* message, gpointer data)
{
    const auto& watch = *static_cast<BusWatch*>(data);
    if (GST_MESSAGE_TYPE(message) == GST_MESSAGE_ERROR) {
        GError* error = nullptr;
        gst_message_parse_error(message, &error, nullptr);
        watch.report(media::takeGErrorMessage(error));
    } else if (GST_MESSAGE_TYPE(message) == GST_MESSAGE_EOS) {
        watch.report(translated("The capture ended."));
    }
    return media::dropBusMessage(message);
}

class Capturer final : public WindowCapturer {
public:
    explicit Capturer(WindowCaptureRequest request)
        : m_request(std::move(request)),
          m_executor("window-capture")
    {
        m_watch.setInterval(kWatchIntervalMs);
        connect(&m_watch, &QTimer::timeout, this, &Capturer::check);
    }
    // stop() posts the pipelines' teardown; the executor's destructor runs it, then joins.
    ~Capturer() override { Capturer::stop(); }

    void start(PictureHandler pictures, SoundHandler sound) override
    {
        stop();
        const TopLevelWindow window = findWindow(topLevelWindows(true), m_request.app, m_request.title);
        if (!window.handle) {
            // No title: the status is logged, and titles hold names and e-mail addresses.
            fail(translated("The window is not open; waiting for it."));
            return;
        }
        if (auto ready = media::initializeGStreamer(); !ready) {
            fail(ready.error().userMessage());
            return;
        }
        m_handlers = std::make_shared<Handlers>();
        m_handlers->pictures = std::move(pictures);
        m_handlers->sound = std::move(sound);
        m_window = window.handle;
        m_size = fitted(window.size, m_request.maxSize);
        const quint64 generation = ++m_generation;

        // The picture: Windows Graphics Capture of the window's content, converted and scaled
        // on the graphics card; black borders keep the shape while the size is adjusted.
        const QString video =
            QStringLiteral("d3d11screencapturesrc capture-api=wgc window-capture-mode=client show-border=false "
                           "show-cursor=%1 window-handle=%2 ! video/x-raw(memory:D3D11Memory),framerate=%3/1 "
                           "! d3d11convert add-borders=true ! d3d11download ! capsfilter name=size "
                           "! appsink name=pictures sync=false max-buffers=2 drop=true")
                .arg(m_request.cursor ? QStringLiteral("true") : QStringLiteral("false"))
                .arg(static_cast<quint64>(window.handle))
                .arg(std::clamp(m_request.fps, 1, 60));
        m_video = launch(video, "pictures", &onPicture, generation, true);
        if (!m_video) {
            return; // fail() was called
        }
        m_sizeFilter = gst_bin_get_by_name(GST_BIN(m_video), "size");
        GstCaps* caps = pictureCaps(m_size);
        g_object_set(m_sizeFilter, "caps", caps, nullptr);
        gst_caps_unref(caps);

        // The sound of the window's application (and the programs it started), 48 kHz stereo.
        if (m_request.sound) {
            const QString audio =
                QStringLiteral("wasapi2src loopback=true loopback-mode=include-process-tree loopback-target-pid=%1 "
                               "low-latency=true ! audioconvert ! audioresample "
                               "! audio/x-raw,format=F32LE,rate=48000,channels=2,layout=interleaved "
                               "! appsink name=sound sync=false")
                    .arg(window.processId);
            m_sound = launch(audio, "sound", &onSound, generation, false);
        }
        for (GstElement* pipeline : {m_video, m_sound}) {
            if (pipeline) {
                gst_object_ref(pipeline);
                m_executor.post([pipeline]() {
                    gst_element_set_state(pipeline, GST_STATE_PLAYING);
                    gst_object_unref(pipeline);
                });
            }
        }
        m_watch.start();
        qCInfo(lcMedia).noquote() << "Capturing a window of" << m_request.app << m_size.width() << "x"
                                  << m_size.height() << (m_sound ? "with its sound" : "");
    }

    void stop() override
    {
        ++m_generation;
        m_watch.stop();
        if (m_handlers) {
            // Waits for a running handler; none is called afterwards.
            std::lock_guard lock(m_handlers->mutex);
            m_handlers->pictures = nullptr;
            m_handlers->sound = nullptr;
        }
        m_handlers.reset();
        if (m_sizeFilter) {
            gst_object_unref(std::exchange(m_sizeFilter, nullptr));
        }
        for (GstElement* pipeline : {std::exchange(m_video, nullptr), std::exchange(m_sound, nullptr)}) {
            if (pipeline) {
                m_executor.post([pipeline]() {
                    gst_element_set_state(pipeline, GST_STATE_NULL);
                    gst_object_unref(pipeline);
                });
            }
        }
        m_window = 0;
    }

private:
    using SampleCallback = GstFlowReturn (*)(GstAppSink*, gpointer);

    // A pipeline with its appsink and bus set up, not started; nullptr after fail().
    GstElement* launch(const QString& description, const char* sinkName, SampleCallback callback,
                       quint64 generation, bool video)
    {
        GError* error = nullptr;
        GstElement* pipeline = gst_parse_launch(description.toUtf8().constData(), &error);
        if (!pipeline || error) {
            const QString message = media::takeGErrorMessage(error);
            if (pipeline) {
                gst_object_unref(pipeline);
            }
            if (video) {
                fail(translated("Windows cannot capture windows here: %1").arg(message));
            } else {
                qCWarning(lcMedia).noquote() << "The sound of the window cannot be captured:" << message;
            }
            return nullptr;
        }
        gst_object_ref_sink(pipeline);
        GstElement* sink = gst_bin_get_by_name(GST_BIN(pipeline), sinkName);
        GstAppSinkCallbacks callbacks{};
        callbacks.new_sample = callback;
        gst_app_sink_set_callbacks(GST_APP_SINK(sink), &callbacks, new HandlersPtr(m_handlers), &deleteHandlers);
        gst_object_unref(sink);

        const QPointer<Capturer> self(this);
        auto* watch = new BusWatch{[self, generation, video](const QString& problem) {
            QMetaObject::invokeMethod(
                QCoreApplication::instance(),
                [self, generation, video, problem]() {
                    if (self && self->m_generation == generation) {
                        self->pipelineFailed(video, problem);
                    }
                },
                Qt::QueuedConnection);
        }};
        GstBus* bus = gst_element_get_bus(pipeline);
        gst_bus_set_sync_handler(bus, &onBusMessage, watch, &deleteBusWatch);
        gst_object_unref(bus);
        return pipeline;
    }

    void pipelineFailed(bool video, const QString& problem)
    {
        if (video) {
            qCInfo(lcMedia).noquote() << "Window capture ended:" << problem;
            fail(IsWindow(reinterpret_cast<HWND>(m_window))
                     ? problem
                     : translated("The window was closed; waiting for it."));
            return;
        }
        // Without its sound the picture goes on.
        qCWarning(lcMedia).noquote() << "The sound of the window cannot be captured:" << problem;
        if (GstElement* pipeline = std::exchange(m_sound, nullptr)) {
            m_executor.post([pipeline]() {
                gst_element_set_state(pipeline, GST_STATE_NULL);
                gst_object_unref(pipeline);
            });
        }
    }

    // Every second: the window is still there, and the pictures follow its size.
    void check()
    {
        const auto window = reinterpret_cast<HWND>(m_window);
        if (!window) {
            return;
        }
        if (!IsWindow(window)) {
            fail(translated("The window was closed; waiting for it."));
            return;
        }
        if (IsIconic(window) || !m_sizeFilter) {
            return; // minimized: no pictures until it is back
        }
        const QSize wanted = fitted(contentSize(window), m_request.maxSize);
        if (std::abs(wanted.width() - m_size.width()) <= 2 && std::abs(wanted.height() - m_size.height()) <= 2) {
            return;
        }
        m_size = wanted;
        GstElement* filter = GST_ELEMENT(gst_object_ref(m_sizeFilter));
        m_executor.post([filter, wanted]() {
            GstCaps* caps = pictureCaps(wanted);
            g_object_set(filter, "caps", caps, nullptr);
            gst_caps_unref(caps);
            gst_object_unref(filter);
        });
    }

    void fail(const QString& message)
    {
        // Not from within start(): the caller is still setting up.
        QMetaObject::invokeMethod(
            this,
            [this, message]() {
                stop();
                emit failed(message);
            },
            Qt::QueuedConnection);
    }

    WindowCaptureRequest m_request;
    core::SerialExecutor m_executor; // pipeline state changes, never on the UI thread
    QTimer m_watch;
    HandlersPtr m_handlers;
    quint64 m_generation = 0; // messages of an earlier start are ignored
    std::uintptr_t m_window = 0;
    QSize m_size;
    GstElement* m_video = nullptr;      // owned
    GstElement* m_sound = nullptr;      // owned
    GstElement* m_sizeFilter = nullptr; // owned
};

} // namespace

QList<TopLevelWindow> topLevelWindows(bool ownProcess)
{
    Enumeration enumeration;
    enumeration.ownProcess = ownProcess;
    enumeration.self = GetCurrentProcessId();
    EnumWindows(&collectWindow, reinterpret_cast<LPARAM>(&enumeration));
    return enumeration.windows;
}

TopLevelWindow findWindow(const QList<TopLevelWindow>& windows, const QString& app, const QString& title)
{
    TopLevelWindow found;
    for (const TopLevelWindow& window : windows) {
        if (window.app.compare(app, Qt::CaseInsensitive) != 0) {
            continue;
        }
        if (window.title == title) {
            return window;
        }
        if (!found.handle && application::matchesWindowTitle(title, window.title)) {
            found = window;
        }
    }
    return found;
}

std::unique_ptr<WindowCapturer> WindowsCapture::create(const WindowCaptureRequest& request)
{
    return std::make_unique<Capturer>(request);
}

void WindowsCapture::listWindows(WindowList done)
{
    QList<CapturableWindow> windows;
    for (const TopLevelWindow& window : topLevelWindows()) {
        windows.append({window.app, window.appName, window.title, window.size});
    }
    std::sort(windows.begin(), windows.end(), [](const CapturableWindow& a, const CapturableWindow& b) {
        const int byApp = a.appName.compare(b.appName, Qt::CaseInsensitive);
        return byApp != 0 ? byApp < 0 : a.title.compare(b.title, Qt::CaseInsensitive) < 0;
    });
    // Answers later, as on macOS: the caller may still be setting up.
    QMetaObject::invokeMethod(
        QCoreApplication::instance(), [done, windows]() { done(windows); }, Qt::QueuedConnection);
}

} // namespace fusion::capture
