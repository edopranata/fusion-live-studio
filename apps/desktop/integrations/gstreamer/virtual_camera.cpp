#include "gstreamer/virtual_camera.h"

#include "core/logging.h"
#include "gstreamer/gst_program_output.h"
#include "gstreamer/sample_hub.h"

#include <QElapsedTimer>
#include <QFileInfo>

#include <gst/gst.h>
#include <gst/video/video.h>

#ifdef _WIN32
#include "virtualcam/vcam_shared.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <mfapi.h>
#include <mfvirtualcamera.h>
#include <wrl/client.h>
#else
namespace fusion::vcam {
class SharedFrames {};
} // namespace fusion::vcam
#endif

namespace fusion::media {

namespace {

// How often the camera is checked for an application that shows it.
constexpr int kReaderCheckMs = 1000;

#ifdef _WIN32
// At most about 60 pictures a second go to the camera.
constexpr qint64 kMinWriteIntervalMs = 15;

qint64 monotonicMs()
{
    static const QElapsedTimer timer = []() {
        QElapsedTimer started;
        started.start();
        return started;
    }();
    return timer.elapsed();
}

using CreateVirtualCamera = HRESULT(WINAPI*)(MFVirtualCameraType, MFVirtualCameraLifetime, MFVirtualCameraAccess,
                                             LPCWSTR, LPCWSTR, const GUID*, ULONG, IMFVirtualCamera**);
using IsVirtualCameraTypeSupported = HRESULT(WINAPI*)(MFVirtualCameraType, BOOL*);

// The functions are looked up, not linked: Windows 10 has the library without them.
FARPROC sensorGroupFunction(const char* name)
{
    static HMODULE library = LoadLibraryExW(L"mfsensorgroup.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return library ? GetProcAddress(library, name) : nullptr;
}

// Path of the registered component, or empty.
QString registeredComponent()
{
    const std::wstring key = std::wstring(L"Software\\Classes\\CLSID\\") + vcam::kSourceClsid + L"\\InprocServer32";
    wchar_t path[MAX_PATH] = {};
    DWORD size = sizeof(path);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), nullptr, RRF_RT_REG_SZ, nullptr, path, &size) != ERROR_SUCCESS) {
        return {};
    }
    return QString::fromWCharArray(path);
}

QString hrText(HRESULT hr)
{
    return QStringLiteral("0x%1").arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
}
#endif

} // namespace

QString virtualCameraStateName(VirtualCameraState state)
{
    switch (state) {
    case VirtualCameraState::Off:
        return QStringLiteral("off");
    case VirtualCameraState::Starting:
        return QStringLiteral("starting");
    case VirtualCameraState::On:
        return QStringLiteral("on");
    case VirtualCameraState::Error:
        return QStringLiteral("error");
    }
    return QStringLiteral("off");
}

struct VirtualCamera::Registration {
#ifdef _WIN32
    Microsoft::WRL::ComPtr<IMFVirtualCamera> camera;
    bool comStarted = false;
    bool mediaFoundationStarted = false;
#endif
};

VirtualCamera::VirtualCamera(SampleHub& videoHub, QObject* parent)
    : QObject(parent),
      m_videoHub(videoHub),
      m_registration(std::make_shared<Registration>()),
      m_executor(std::make_unique<core::SerialExecutor>("virtual-camera"))
{
#ifdef _WIN32
    m_executor->post([registration = m_registration]() {
        registration->comStarted = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        registration->mediaFoundationStarted = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
    });
#endif
    m_consumer = m_videoHub.addConsumer([this](const QUuid& id, GstSample* sample) {
        if (id == GstProgramOutput::programId()) {
            writePicture(sample);
        }
    });
    m_readerTimer.setInterval(kReaderCheckMs);
    connect(&m_readerTimer, &QTimer::timeout, this, &VirtualCamera::checkReader);
}

VirtualCamera::~VirtualCamera()
{
    m_videoHub.removeConsumer(m_consumer);
    shutdown(3000);
#ifdef _WIN32
    m_executor->post([registration = m_registration]() {
        if (registration->mediaFoundationStarted) {
            MFShutdown();
        }
        if (registration->comStarted) {
            CoUninitialize();
        }
    });
#endif
    m_executor.reset(); // runs the tasks, then joins
}

QString VirtualCamera::unavailableReason()
{
#ifdef _WIN32
    auto isSupported = reinterpret_cast<IsVirtualCameraTypeSupported>(
        sensorGroupFunction("MFIsVirtualCameraTypeSupported"));
    BOOL supported = FALSE;
    if (!isSupported || FAILED(isSupported(MFVirtualCameraType_SoftwareCameraSource, &supported)) || !supported) {
        return tr("The virtual camera needs Windows 11.");
    }
    const QString component = registeredComponent();
    if (component.isEmpty() || !QFileInfo::exists(component)) {
        return tr("The virtual camera is not installed on this computer. Install Fusion Live Studio again for "
                  "all users (this needs administrator rights): its installer sets the camera up.");
    }
    return {};
#else
    return tr("The virtual camera is available on Windows 11 only. On this computer, send Program with the NDI "
              "output and use the virtual camera of NDI Tools.");
#endif
}

void VirtualCamera::start()
{
    if (isActive()) {
        return;
    }
    if (const QString reason = unavailableReason(); !reason.isEmpty()) {
        qCWarning(lcOutput).noquote() << "Virtual camera:" << reason;
        setState(VirtualCameraState::Error, reason);
        emit errorOccurred(reason);
        return;
    }
    setState(VirtualCameraState::Starting);
    m_executor->post([this, registration = m_registration]() {
        QString error;
#ifdef _WIN32
        auto create = reinterpret_cast<CreateVirtualCamera>(sensorGroupFunction("MFCreateVirtualCamera"));
        HRESULT hr = create ? create(MFVirtualCameraType_SoftwareCameraSource, MFVirtualCameraLifetime_Session,
                                     MFVirtualCameraAccess_CurrentUser, vcam::kCameraName, vcam::kSourceClsid,
                                     nullptr, 0, &registration->camera)
                            : E_NOTIMPL;
        if (SUCCEEDED(hr)) {
            hr = registration->camera->Start(nullptr);
        }
        if (FAILED(hr)) {
            if (registration->camera) {
                registration->camera->Shutdown();
                registration->camera.Reset();
            }
            error = tr("Windows did not add the virtual camera (error %1).").arg(hrText(hr));
        }
#endif
        QMetaObject::invokeMethod(this, [this, error]() { onRegistered(error); }, Qt::QueuedConnection);
    });
}

void VirtualCamera::onRegistered(const QString& error)
{
    if (m_state != VirtualCameraState::Starting) {
        return; // stopped meanwhile
    }
    if (!error.isEmpty()) {
        qCWarning(lcOutput).noquote() << "Virtual camera:" << error;
        setState(VirtualCameraState::Error, error);
        emit errorOccurred(error);
        return;
    }
    m_framesAtStart = 0;
    m_sending.store(true);
    setState(VirtualCameraState::On);
    qCInfo(lcOutput) << "Virtual camera \"Fusion Live Studio\" is on";
    m_readerTimer.start();
    checkReader();
}

void VirtualCamera::stop()
{
    if (m_state == VirtualCameraState::Off) {
        return;
    }
    const bool wasOn = isActive();
    m_sending.store(false);
    m_readerTimer.stop();
    quint64 written = 0;
    {
        std::lock_guard lock(m_framesMutex);
        if (m_frames) {
#ifdef _WIN32
            written = m_frames->framesWritten() - m_framesAtStart;
#endif
        }
        m_frames.reset();
    }
    if (wasOn) {
        m_executor->post([registration = m_registration]() {
#ifdef _WIN32
            if (registration->camera) {
                registration->camera->Stop();
                registration->camera->Remove();
                registration->camera->Shutdown();
                registration->camera.Reset();
            }
#else
            (void)registration;
#endif
        });
        qCInfo(lcOutput) << "Virtual camera off;" << written << "pictures sent";
    }
    if (m_inUse) {
        m_inUse = false;
        emit inUseChanged();
    }
    setState(VirtualCameraState::Off);
}

void VirtualCamera::shutdown(int timeoutMs)
{
    Q_UNUSED(timeoutMs); // removing the camera is quick; the shutdown watchdog guards it
    stop();
    m_executor->waitIdle();
}

void VirtualCamera::setState(VirtualCameraState state, const QString& error)
{
    if (m_state == state && m_error == error) {
        return;
    }
    m_state = state;
    m_error = error;
    emit stateChanged();
}

void VirtualCamera::checkReader()
{
    bool reading = false;
#ifdef _WIN32
    {
        std::lock_guard lock(m_framesMutex);
        if (!m_frames) {
            // The component makes the shared memory when an application opens the camera.
            m_frames = vcam::SharedFrames::open();
            if (m_frames) {
                m_framesAtStart = m_frames->framesWritten();
            }
        }
        reading = m_frames && m_frames->readerActive();
    }
#endif
    if (reading != m_inUse) {
        m_inUse = reading;
        qCInfo(lcOutput) << (reading ? "Virtual camera: an application shows it"
                                     : "Virtual camera: no application shows it any more");
        emit inUseChanged();
    }
}

void VirtualCamera::writePicture(void* data)
{
#ifdef _WIN32
    if (!m_sending.load()) {
        return;
    }
    const qint64 now = monotonicMs();
    if (now - m_lastWriteMs.load() < kMinWriteIntervalMs) {
        return;
    }
    std::unique_lock lock(m_framesMutex, std::try_to_lock);
    if (!lock.owns_lock() || !m_frames || !m_frames->readerActive()) {
        return;
    }
    m_lastWriteMs.store(now);
    auto* sample = static_cast<GstSample*>(data);
    GstCaps* caps = gst_sample_get_caps(sample);
    GstBuffer* buffer = gst_sample_get_buffer(sample);
    GstVideoInfo info;
    if (!caps || !buffer || !gst_video_info_from_caps(&info, caps)) {
        return;
    }
    if (GST_VIDEO_INFO_FORMAT(&info) != GST_VIDEO_FORMAT_NV12) {
        if (!m_wrongFormatLogged.exchange(true)) {
            qCWarning(lcOutput) << "Virtual camera: Program is not NV12 but"
                                << gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(&info)) << "; nothing is sent";
        }
        return;
    }
    GstVideoFrame frame;
    if (!gst_video_frame_map(&frame, &info, buffer, GST_MAP_READ)) {
        return;
    }
    const vcam::Nv12Picture picture{static_cast<std::uint8_t*>(GST_VIDEO_FRAME_PLANE_DATA(&frame, 0)),
                                    GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0),
                                    static_cast<std::uint8_t*>(GST_VIDEO_FRAME_PLANE_DATA(&frame, 1)),
                                    GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 1),
                                    GST_VIDEO_FRAME_WIDTH(&frame) & ~1,
                                    GST_VIDEO_FRAME_HEIGHT(&frame) & ~1};
    m_frames->write(picture);
    gst_video_frame_unmap(&frame);
#else
    Q_UNUSED(data);
    // Used on Windows only (clang warns about private members used nowhere).
    Q_UNUSED(m_lastWriteMs);
    Q_UNUSED(m_wrongFormatLogged);
#endif
}

} // namespace fusion::media
