// Window capture on Windows (Windows Graphics Capture through GStreamer), with a window of
// the test process itself.

#include "capture/windows_capture.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTest>
#include <QUuid>

#include <gtest/gtest.h>

#include <windows.h>

#include <atomic>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

using namespace fusion;

namespace {

constexpr int kTimeoutMs = 10000;
constexpr wchar_t kWindowClass[] = L"FusionCaptureTestWindow";

// A window of this process filled with one colour. Behind the other windows and never
// activated, so it does not disturb whoever sits at the computer.
class ColouredWindow {
public:
    ColouredWindow(const QString& title, COLORREF colour)
        : m_brush(CreateSolidBrush(colour)),
          m_title(title.toStdWString())
    {
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc = DefWindowProcW;
        windowClass.hInstance = GetModuleHandleW(nullptr);
        windowClass.lpszClassName = kWindowClass;
        RegisterClassW(&windowClass); // fails harmlessly when already registered
        // On the screen (Windows draws no window that is entirely off it), behind all others:
        // Windows Graphics Capture captures covered windows too.
        m_window = CreateWindowExW(WS_EX_NOACTIVATE, kWindowClass, m_title.c_str(), WS_OVERLAPPEDWINDOW, 0, 0, 660,
                                   420, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        SetClassLongPtrW(m_window, GCLP_HBRBACKGROUND, reinterpret_cast<LONG_PTR>(m_brush));
        SetWindowPos(m_window, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        UpdateWindow(m_window);
    }
    ~ColouredWindow()
    {
        close();
        DeleteObject(m_brush);
    }
    ColouredWindow(const ColouredWindow&) = delete;
    ColouredWindow& operator=(const ColouredWindow&) = delete;

    // Paints the window in another colour (a change: Windows Graphics Capture sends a new picture).
    void setColour(COLORREF colour)
    {
        HBRUSH brush = CreateSolidBrush(colour);
        SetClassLongPtrW(m_window, GCLP_HBRBACKGROUND, reinterpret_cast<LONG_PTR>(brush));
        DeleteObject(std::exchange(m_brush, brush));
        InvalidateRect(m_window, nullptr, TRUE);
        UpdateWindow(m_window);
    }

    void close()
    {
        if (m_window) {
            DestroyWindow(m_window);
            m_window = nullptr;
        }
    }
    [[nodiscard]] HWND handle() const { return m_window; }

private:
    HBRUSH m_brush;
    std::wstring m_title;
    HWND m_window = nullptr;
};

QString ownProgram()
{
    return QFileInfo(QCoreApplication::applicationFilePath()).fileName().toLower();
}

QString uniqueTitle()
{
    return QStringLiteral("Fusion capture test %1").arg(QUuid::createUuid().toString(QUuid::Id128).left(8));
}

} // namespace

TEST(WindowsCaptureTest, ListsOrdinaryWindowsButNotItsOwn)
{
    const QString title = uniqueTitle();
    ColouredWindow window(title, RGB(255, 0, 0));
    ASSERT_NE(window.handle(), nullptr);

    const auto withOwn = capture::topLevelWindows(true);
    const capture::TopLevelWindow found = capture::findWindow(withOwn, ownProgram(), title);
    ASSERT_EQ(found.handle, reinterpret_cast<std::uintptr_t>(window.handle()));
    EXPECT_EQ(found.processId, GetCurrentProcessId());
    EXPECT_GE(found.size.width(), 600);
    EXPECT_GE(found.size.height(), 300);
    EXPECT_FALSE(found.appName.isEmpty());

    // The picker never offers Fusion Live Studio's own windows.
    const auto listed = capture::topLevelWindows();
    EXPECT_EQ(capture::findWindow(listed, ownProgram(), title).handle, 0u);
}

TEST(WindowsCaptureTest, TitlesFromAnotherMeetingFindTheWindow)
{
    QList<capture::TopLevelWindow> windows;
    windows.append({1, 10, QStringLiteral("ms-teams.exe"), QStringLiteral("Microsoft Teams"),
                    QStringLiteral("Chat | Microsoft Teams"), {800, 600}});
    windows.append({2, 10, QStringLiteral("ms-teams.exe"), QStringLiteral("Microsoft Teams"),
                    QStringLiteral("Meeting join | Tuesday"), {800, 600}});
    windows.append({3, 11, QStringLiteral("other.exe"), QStringLiteral("Other"),
                    QStringLiteral("Meeting join | Monday"), {800, 600}});
    EXPECT_EQ(capture::findWindow(windows, QStringLiteral("MS-Teams.exe"), QStringLiteral("Meeting join | Monday")).handle, 2u)
        << "same application, next meeting";
    EXPECT_EQ(capture::findWindow(windows, QStringLiteral("other.exe"), QStringLiteral("Meeting join | Monday")).handle, 3u)
        << "the exact title";
    EXPECT_EQ(capture::findWindow(windows, QStringLiteral("ms-teams.exe"), QStringLiteral("Calendar")).handle, 0u)
        << "never another window of the application";
}

TEST(WindowsCaptureTest, CapturesTheWindowUntilItCloses)
{
    const QString title = uniqueTitle();
    auto window = std::make_unique<ColouredWindow>(title, RGB(255, 0, 0));
    ASSERT_NE(window->handle(), nullptr);

    capture::WindowsCapture system;
    media::WindowCaptureRequest request;
    request.app = ownProgram();
    request.title = title;
    request.maxSize = {640, 360};
    request.fps = 30;
    auto capturer = system.create(request);
    QSignalSpy failed(capturer.get(), &media::WindowCapturer::failed);

    std::mutex mutex;
    std::atomic<int> pictures{0};
    int width = 0;
    int height = 0;
    int y = 0;
    int u = 0;
    int v = 0;
    capturer->start(
        [&](const media::WindowCapturer::Picture& picture) {
            std::lock_guard lock(mutex);
            width = picture.width;
            height = picture.height;
            const int cx = picture.width / 2;
            const int cy = picture.height / 2;
            y = picture.luma[static_cast<std::size_t>(cy) * picture.lumaStride + static_cast<std::size_t>(cx)];
            const std::size_t chroma = static_cast<std::size_t>(cy / 2) * picture.chromaStride + static_cast<std::size_t>(cx / 2) * 2;
            u = picture.chroma[chroma];
            v = picture.chroma[chroma + 1];
            ++pictures;
        },
        {});

    // Windows Graphics Capture sends a picture when the window changes, not at a fixed rate.
    const bool captured = QTest::qWaitFor([&]() { return pictures.load() >= 1 || !failed.isEmpty(); }, kTimeoutMs);
    ASSERT_TRUE(failed.isEmpty()) << failed.constFirst().constFirst().toString().toStdString();
    ASSERT_TRUE(captured) << "no pictures";
    const auto colourIs = [&](int wantY, int wantU, int wantV) {
        std::lock_guard lock(mutex);
        return std::abs(y - wantY) <= 12 && std::abs(u - wantU) <= 12 && std::abs(v - wantV) <= 12;
    };
    // Red in BT.709 limited range: Y 63, Cb 102, Cr 240.
    EXPECT_TRUE(QTest::qWaitFor([&]() { return colourIs(63, 102, 240); }, kTimeoutMs))
        << "red: " << y << " " << u << " " << v;
    {
        std::lock_guard lock(mutex);
        EXPECT_LE(width, 640);
        EXPECT_LE(height, 360);
        EXPECT_EQ(height, 360) << "narrower than 16:9: the height fills the limit";
        EXPECT_EQ(width % 2, 0);
    }

    // Blue: Y 32, Cb 240, Cr 118.
    window->setColour(RGB(0, 0, 255));
    EXPECT_TRUE(QTest::qWaitFor([&]() { return colourIs(32, 240, 118); }, kTimeoutMs))
        << "follows the window: " << y << " " << u << " " << v;

    window->close();
    EXPECT_TRUE(QTest::qWaitFor([&]() { return !failed.isEmpty(); }, 3000)) << "a closed window is reported";
    capturer->stop();
}

TEST(WindowsCaptureTest, AWindowThatIsNotOpenIsReported)
{
    capture::WindowsCapture system;
    media::WindowCaptureRequest request;
    request.app = ownProgram();
    request.title = uniqueTitle();
    request.maxSize = {640, 360};
    auto capturer = system.create(request);
    QSignalSpy failed(capturer.get(), &media::WindowCapturer::failed);
    capturer->start([](const media::WindowCapturer::Picture&) {}, {});
    ASSERT_TRUE(QTest::qWaitFor([&]() { return !failed.isEmpty(); }, kTimeoutMs));
    const QString message = failed.constFirst().constFirst().toString();
    EXPECT_FALSE(message.isEmpty());
    // The message is logged with the input's status: never the title (names, e-mail addresses).
    EXPECT_FALSE(message.contains(request.title));
}
