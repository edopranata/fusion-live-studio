#pragma once

#include <QObject>
#include <QPointer>
#include <QScreen>
#include <QWindow>
#include <QtQml/qqmlregistration.h>
#include <QVariantList>

namespace fusion::core {
class AppSettings;
}
namespace fusion::power {
class DisplaySleepInhibitor;
}

namespace fusion::ui {

// Display output: the Program picture or the Multiview on a second window, fullscreen on a
// chosen screen (an extended display or a projector) or as a normal window. The window
// itself lives in QML (OutputWindow.qml); this model chooses the screen and the content,
// remembers the choice in the machine settings and closes the output when its screen is
// unplugged. It is never opened automatically at start.
class DisplayOutputModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("DisplayOutputModel is provided by the application.")
    // [{index, name, label, width, height, primary}] for the menus. Changes only when a
    // display is added or removed: a new list rebuilds the menu items.
    Q_PROPERTY(QVariantList screens READ screens NOTIFY screensChanged)
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(bool fullscreen READ fullscreen NOTIFY changed)
    // Screen of the output window (fullscreen) or null (windowed: the platform places it).
    Q_PROPERTY(QScreen* screen READ screen NOTIFY changed)
    Q_PROPERTY(QString screenLabel READ screenLabel NOTIFY changed)
    // Name of the fullscreen display (QScreen::name), empty when windowed or closed.
    Q_PROPERTY(QString screenName READ screenName NOTIFY changed)
    // "program" or "multiview".
    Q_PROPERTY(QString content READ content NOTIFY changed)
    // Multiview layout: "standard" (Preview and Program large, inputs below) or "grid".
    Q_PROPERTY(QString layout READ layout NOTIFY changed)
    // Keep the display awake (no screensaver or display sleep) while the app runs.
    Q_PROPERTY(bool keepDisplayAwake READ keepDisplayAwake NOTIFY keepDisplayAwakeChanged)
    // The fullscreen output stays above other applications' windows (a meeting that opens
    // its own full-size window on the same display).
    Q_PROPERTY(bool onTop READ onTop NOTIFY onTopChanged)
    // Shown once when the output closed by itself (screen unplugged).
    Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)

public:
    // inhibitor may be null (then keepDisplayAwake only stores the choice).
    DisplayOutputModel(core::AppSettings& settings, power::DisplaySleepInhibitor* inhibitor,
                       QObject* parent = nullptr);

    [[nodiscard]] QVariantList screens() const;
    [[nodiscard]] bool active() const { return m_active; }
    [[nodiscard]] bool fullscreen() const { return m_active && m_screen != nullptr; }
    [[nodiscard]] QScreen* screen() const { return m_screen; }
    [[nodiscard]] QString screenLabel() const;
    [[nodiscard]] QString screenName() const
    {
        return fullscreen() ? m_screen->name() : QString();
    }
    [[nodiscard]] QString content() const { return m_content; }
    [[nodiscard]] QString layout() const { return m_layout; }
    [[nodiscard]] QString notice() const { return m_notice; }
    [[nodiscard]] bool keepDisplayAwake() const;
    [[nodiscard]] bool onTop() const;

    // Fullscreen on screens()[screenIndex]; content "program" or "multiview".
    Q_INVOKABLE bool openFullscreen(int screenIndex, const QString& content);
    // Index in screens() of the display for the one-click fullscreen button: the display
    // used last if it is connected and is not mainScreenName, otherwise the first other
    // display; -1 when there is no other display.
    [[nodiscard]] Q_INVOKABLE int externalScreenIndex(const QString& mainScreenName) const;
    // A normal, movable window.
    Q_INVOKABLE void openWindow(const QString& content);
    Q_INVOKABLE void close();
    Q_INVOKABLE void setContent(const QString& content);
    Q_INVOKABLE void setLayout(const QString& layout);
    Q_INVOKABLE void clearNotice();
    Q_INVOKABLE void setKeepDisplayAwake(bool keepAwake);
    Q_INVOKABLE void setOnTop(bool onTop);
    // Puts the shown output window above every application, or back among them.
    Q_INVOKABLE void applyLevel(QWindow* window, bool above);
    // Moves window onto the output's screen, covering it, and shows it there: fullscreen,
    // or as a normal window of the screen's size. One setGeometry with the screen set
    // first: QML sets x, y, width and height one at a time, and on Windows, with displays
    // of different scale, a step could be converted with the main display's scale and the
    // window then went fullscreen on the main display.
    Q_INVOKABLE void placeOnScreen(QWindow* window, bool fullscreen);
    // Logs the screen the shown output window is on; if it is not the output's screen,
    // logs a warning and places the window once more. Returns true when it is there.
    Q_INVOKABLE bool checkScreen(QWindow* window);

signals:
    void screensChanged();
    void changed();
    void noticeChanged();
    void keepDisplayAwakeChanged();
    void onTopChanged();

private:
    void onScreenRemoved(QScreen* screen);
    void persist();
    void setNotice(const QString& notice);
    void applyKeepAwake();
    [[nodiscard]] static QString labelOf(const QScreen* screen);
    [[nodiscard]] static QString normalizedContent(const QString& content);

    core::AppSettings& m_settings;
    power::DisplaySleepInhibitor* m_inhibitor;
    bool m_active = false;
    QPointer<QScreen> m_screen;
    QString m_content;
    QString m_layout;
    QString m_notice;
};

} // namespace fusion::ui
