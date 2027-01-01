#pragma once

#include "core/result.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace fusion::core {

struct AppSettingsData {
    QStringList recentProjects;
    QString lastProjectDirectory;
    int defaultVideoWidth = 1920;
    int defaultVideoHeight = 1080;
    int defaultFrameRate = 30;
    // Audio monitoring (headphones/speakers) of this machine; on by default (user choice,
    // 2026-12-11), to the system default output.
    bool monitorEnabled = true;
    QString monitorDeviceId; // empty: system default output
    double monitorVolume = 1.0;
    // Bus heard on the monitor: "master", "bus_a" or "bus_b" (Milestone 7c).
    QString monitorSource = QStringLiteral("master");
    // Windows: the monitor's and the master output's devices opened exclusively
    // (audio::OutputSettings::exclusive); off by default.
    bool monitorExclusive = false;
    // The master played on an output of this machine (the venue's sound system, separate
    // from the monitor); off until switched on (2026-12-17).
    bool masterOutEnabled = false;
    QString masterOutDeviceId; // empty: system default output
    double masterOutVolume = 1.0;
    bool masterOutExclusive = false;
    // Output devices that did not keep their rate in exclusive mode: always opened shared
    // (audio::AudioEngine::setExclusiveRefused) until the Exclusive box is ticked again.
    QStringList exclusiveRefusedDevices;
    // Display output (Milestone 7b): the screen chosen last (QScreen name), what it shows
    // ("program" or "multiview") and the multiview layout ("standard" or "grid"). The
    // output is never opened automatically at start.
    QString displayScreen;
    QString displayContent = QStringLiteral("program");
    QString multiviewLayout = QStringLiteral("standard");
    // Keep the display awake (no screensaver, display sleep or idle system sleep) while
    // the application runs; on by default (user request, 2026-12-11).
    bool keepDisplayAwake = true;
    // The fullscreen output stays above the windows of other applications.
    bool outputOnTop = true;
    // The main window at start: "windowed", "maximized" or "fullscreen" (default: user
    // request, 2026-12-12).
    QString windowMode = QStringLiteral("fullscreen");
    // Open the most recent project at start.
    bool openLastProject = false;
    // Size of the main window's interface in percent (user request, 2026-12-14): 80, 90,
    // 100, 110, 125 or 150. Changes at once; pictures sent out are not affected.
    int uiScale = 100;
    // Folder of recordings, ISO files, MP4 copies and snapshots (user request, 2026-12-14);
    // empty: defaultOutputFolder(). A project's own recording folder (Output Settings) wins.
    QString outputFolder;
    // Countdown in the header to this time (the start of the show; user request,
    // 2026-12-14). Invalid: no countdown. Kept, so it survives a restart.
    QDateTime countdownTarget;
    // A recovery copy of unsaved project changes, written every autosaveSeconds and offered
    // after a crash (user request, 2026-12-14). Seconds: 15, 30, 60, 120 or 300.
    bool autosave = true;
    int autosaveSeconds = 30;
    // Keys of CUT and AUTO (user request, 2026-12-14): "plain" (Enter, Space), "shift"
    // (Shift+Enter, Shift+Space: a key pressed by mistake changes nothing on air) or
    // "off" (the buttons only). Keys 1–9 (Preview) work in every case.
    QString switcherKeys = QStringLiteral("plain");
    // Pictures a second of the Inputs panel's tiles: 15, 5 or 1 (user request,
    // 2026-12-14: less work with many inputs). Monitors and outputs are not affected.
    int tileFps = 15;
    // Pre-flight check when STREAM is pressed (user request, 2026-12-14): problems and
    // warnings are shown before going live; with none the stream starts at once.
    bool preflightOnStream = true;
    // Loudness the master aims at, in LUFS (user request, 2026-12-14): −14 (YouTube,
    // Facebook and most streaming platforms), −16 (podcasts) or −23 (EBU R128 broadcast).
    int loudnessTarget = -14;
    // How long the audio engine holds the sound before the outputs play it (user request,
    // 2027-01-01): "normal" (about 55 ms; safe with network sources and a busy computer),
    // "low" (about 35 ms; for hearing microphones through Fusion on a sound card's ASIO
    // driver) or "lowest" (about 15 ms; for a sound card's ASIO driver). Sound
    // from the network keeps its own allowance in all of them.
    QString audioLatency = QStringLiteral("normal");
    // What converts PowerPoint files of document inputs (Milestone 7l): "builtin" or "powerpoint".
    QString slideConverter = QStringLiteral("builtin");
    // Free fonts that presentations need are downloaded from Google Fonts (user choice, 2026-12-12).
    bool downloadFonts = true;
    // Pan / tilt control of the PTZ Controller: "buttons" (eight arrows) or "joystick"
    // (user request, 2026-12-14).
    QString ptzPadStyle = QStringLiteral("buttons");
    // NDI output (Milestone 7d): source name on the network ("MACHINE (name)"). The output
    // is never started automatically.
    QString ndiOutputName = QStringLiteral("Fusion Live Studio");
    // MIDI controller of this machine (user request, 2026-12-25): the input port chosen
    // (empty: none) and the mappings of its buttons and faders (midi::mappingsToJson).
    QString midiPort;
    QJsonArray midiMappings;
    // Remote guests (M7): port of the guest server (HTTPS) on this machine.
    int guestPort = 7443;
    // The channel names of this computer's ASIO drivers (Windows), read from the drivers when
    // the user asks (loading a driver to list them takes the sound card from other programs
    // for a moment): {"<CLSID>": {"driver": name, "inputs": [...], "outputs": [...]}}.
    QJsonObject asioChannels;

    bool operator==(const AppSettingsData&) const = default;
};

// Application-wide settings persisted as JSON. Not thread-safe: use from the UI thread.
class AppSettings {
public:
    static constexpr int kFormatVersion = 1;
    static constexpr int kMaxRecentProjects = 10;

    explicit AppSettings(QString filePath);

    // Default location: <AppConfigLocation>/settings.json.
    [[nodiscard]] static QString defaultFilePath();
    // <Movies>/Fusion Live Studio.
    [[nodiscard]] static QString defaultOutputFolder();
    // The chosen output folder, or the default one.
    [[nodiscard]] QString effectiveOutputFolder() const;

    // Loads settings. A missing file is not an error (defaults are used).
    // On a corrupt file, defaults are used and an error is returned.
    Result<void> load();
    // Writes settings atomically.
    Result<void> save() const;

    [[nodiscard]] const AppSettingsData& data() const { return m_data; }
    [[nodiscard]] const QString& filePath() const { return m_filePath; }

    // Moves (or inserts) the path to the front of the recent list.
    void addRecentProject(const QString& filePath);
    void removeRecentProject(const QString& filePath);
    void setLastProjectDirectory(const QString& directory);
    void setDefaultVideoFormat(int width, int height, int frameRate);
    // Volume is clamped to 0–1.
    void setMonitor(bool enabled, const QString& deviceId, double volume);
    void setMasterOutput(bool enabled, const QString& deviceId, double volume);
    void setMonitorExclusive(bool exclusive) { m_data.monitorExclusive = exclusive; }
    void setMasterOutExclusive(bool exclusive) { m_data.masterOutExclusive = exclusive; }
    void setExclusiveRefusedDevices(const QStringList& deviceIds) { m_data.exclusiveRefusedDevices = deviceIds; }
    // Unknown names fall back to "master".
    void setMonitorSource(const QString& source);
    // Unknown content or layout names fall back to the defaults.
    void setDisplayOutput(const QString& screen, const QString& content, const QString& layout);
    void setKeepDisplayAwake(bool keepAwake) { m_data.keepDisplayAwake = keepAwake; }
    void setOutputOnTop(bool onTop) { m_data.outputOnTop = onTop; }
    // Unknown names fall back to "fullscreen".
    void setWindowMode(const QString& mode);
    void setOpenLastProject(bool open) { m_data.openLastProject = open; }
    // Other values fall back to 100.
    void setUiScale(int percent);
    // Empty, or the default folder itself: the default.
    void setOutputFolder(const QString& folder);
    // An invalid time clears the countdown.
    void setCountdownTarget(const QDateTime& target) { m_data.countdownTarget = target; }
    void setAutosave(bool enabled) { m_data.autosave = enabled; }
    // Other values fall back to 30.
    void setAutosaveSeconds(int seconds);
    // Unknown names fall back to "plain".
    void setSwitcherKeys(const QString& keys);
    // Other values fall back to 15.
    void setTileFps(int fps);
    void setPreflightOnStream(bool enabled) { m_data.preflightOnStream = enabled; }
    // Other values fall back to −14.
    void setLoudnessTarget(int lufs);
    // Unknown names fall back to "normal".
    void setAudioLatency(const QString& latency);
    // Unknown names fall back to "builtin".
    void setSlideConverter(const QString& converter);
    void setDownloadFonts(bool download) { m_data.downloadFonts = download; }
    // Unknown styles fall back to "buttons".
    void setPtzPadStyle(const QString& style);
    // An empty name falls back to the default.
    void setNdiOutputName(const QString& name);
    void setMidiPort(const QString& port) { m_data.midiPort = port; }
    // 1024-65535; anything else keeps the default.
    void setGuestPort(int port) { m_data.guestPort = port >= 1024 && port <= 65535 ? port : 7443; }
    void setMidiMappings(const QJsonArray& mappings) { m_data.midiMappings = mappings; }
    // The channel names of the ASIO driver with the CLSID `clsid`, replacing those kept before.
    void setAsioChannels(const QString& clsid, const QString& driver, const QStringList& inputs,
                         const QStringList& outputs);

private:
    QString m_filePath;
    AppSettingsData m_data;
};

} // namespace fusion::core
