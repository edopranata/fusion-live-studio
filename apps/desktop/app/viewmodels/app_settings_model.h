#pragma once

#include <QObject>
#include <QString>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

namespace fusion::core {
class AppSettings;
}

namespace fusion::ui {

// How the application starts and converts slides, for the Application Settings dialog. Machine settings
// (AppSettings), not part of a project; each change is saved at once.
class AppSettingsModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("AppSettingsModel is provided by the application.")
    // Main window at start: "windowed", "maximized" or "fullscreen".
    Q_PROPERTY(QString windowMode READ windowMode WRITE setWindowMode NOTIFY changed)
    // Size of the main window's interface in percent (80, 90, 100, 110, 125, 150).
    Q_PROPERTY(int uiScale READ uiScale WRITE setUiScale NOTIFY changed)
    // Folder of recordings and snapshots (a project's own recording folder wins).
    Q_PROPERTY(QString outputFolder READ outputFolder WRITE setOutputFolder NOTIFY changed)
    Q_PROPERTY(QString defaultOutputFolder READ defaultOutputFolder CONSTANT)
    // Open the project used last at start (unless one is given on the command line).
    Q_PROPERTY(bool openLastProject READ openLastProject WRITE setOpenLastProject NOTIFY changed)
    // Recovery copy of unsaved project changes, and how often (seconds: 15, 30, 60, 120, 300).
    Q_PROPERTY(bool autosave READ autosave WRITE setAutosave NOTIFY changed)
    Q_PROPERTY(int autosaveSeconds READ autosaveSeconds WRITE setAutosaveSeconds NOTIFY changed)
    // Keys of CUT and AUTO: "plain" (Enter, Space), "shift" (Shift+Enter, Shift+Space) or "off".
    Q_PROPERTY(QString switcherKeys READ switcherKeys WRITE setSwitcherKeys NOTIFY changed)
    // Pictures a second of the Inputs panel's tiles: 15, 5 or 1.
    Q_PROPERTY(int tileFps READ tileFps WRITE setTileFps NOTIFY changed)
    // Pre-flight check when STREAM is pressed.
    Q_PROPERTY(bool preflightOnStream READ preflightOnStream WRITE setPreflightOnStream NOTIFY changed)
    // Loudness target of the master in LUFS: −14, −16 or −23.
    Q_PROPERTY(int loudnessTarget READ loudnessTarget WRITE setLoudnessTarget NOTIFY changed)
    // Audio latency: "normal" or "low".
    Q_PROPERTY(QString audioLatency READ audioLatency WRITE setAudioLatency NOTIFY changed)
    // What converts PowerPoint files: "builtin" or "powerpoint".
    Q_PROPERTY(QString slideConverter READ slideConverter WRITE setSlideConverter NOTIFY changed)
    // Download free fonts that presentations need.
    Q_PROPERTY(bool downloadFonts READ downloadFonts WRITE setDownloadFonts NOTIFY changed)
    // PTZ Controller pan / tilt: "buttons" or "joystick".
    Q_PROPERTY(QString ptzPadStyle READ ptzPadStyle WRITE setPtzPadStyle NOTIFY changed)

public:
    explicit AppSettingsModel(core::AppSettings& settings, QObject* parent = nullptr);

    [[nodiscard]] QString windowMode() const;
    [[nodiscard]] int uiScale() const;
    [[nodiscard]] QString outputFolder() const;
    [[nodiscard]] QString defaultOutputFolder() const;
    [[nodiscard]] bool openLastProject() const;
    [[nodiscard]] bool autosave() const;
    [[nodiscard]] int autosaveSeconds() const;
    [[nodiscard]] QString switcherKeys() const;
    [[nodiscard]] int tileFps() const;
    [[nodiscard]] bool preflightOnStream() const;
    [[nodiscard]] int loudnessTarget() const;
    [[nodiscard]] QString audioLatency() const;
    [[nodiscard]] QString slideConverter() const;
    [[nodiscard]] bool downloadFonts() const;
    [[nodiscard]] QString ptzPadStyle() const;

    void setWindowMode(const QString& mode);
    void setUiScale(int percent);
    // Empty: the default folder.
    void setOutputFolder(const QString& folder);
    void setOpenLastProject(bool open);
    void setAutosave(bool enabled);
    void setAutosaveSeconds(int seconds);
    void setSwitcherKeys(const QString& keys);
    void setTileFps(int fps);
    void setPreflightOnStream(bool enabled);
    void setLoudnessTarget(int lufs);
    void setAudioLatency(const QString& latency);
    void setSlideConverter(const QString& converter);
    void setDownloadFonts(bool download);
    void setPtzPadStyle(const QString& style);

    // A folder picked in a folder dialog, as a local path.
    Q_INVOKABLE QString folderFromUrl(const QUrl& url) const;
    // A local folder as a URL for a folder dialog.
    Q_INVOKABLE QUrl urlFromFolder(const QString& folder) const { return QUrl::fromLocalFile(folder); }

signals:
    void changed();
    void errorOccurred(const QString& message);

private:
    void save();

    core::AppSettings& m_settings;
};

} // namespace fusion::ui
