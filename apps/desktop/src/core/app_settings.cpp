#include "core/app_settings.h"

#include "core/logging.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>
#include <utility>

namespace fusion::core {

namespace {

constexpr auto kModule = "core.settings";

QString normalizedPath(const QString& path)
{
    return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}

} // namespace

AppSettings::AppSettings(QString filePath) : m_filePath(std::move(filePath)) {}

QString AppSettings::defaultFilePath()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation))
        .filePath(QStringLiteral("settings.json"));
}

QString AppSettings::defaultOutputFolder()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::MoviesLocation))
        .filePath(QStringLiteral("Fusion Live Studio"));
}

QString AppSettings::effectiveOutputFolder() const
{
    return m_data.outputFolder.isEmpty() ? defaultOutputFolder() : m_data.outputFolder;
}

void AppSettings::setOutputFolder(const QString& folder)
{
    const QString cleaned = folder.trimmed().isEmpty() ? QString() : QDir::cleanPath(folder.trimmed());
    m_data.outputFolder = cleaned == QDir::cleanPath(defaultOutputFolder()) ? QString() : cleaned;
}

Result<void> AppSettings::load()
{
    m_data = AppSettingsData{};

    QFile file(m_filePath);
    if (!file.exists()) {
        return {};
    }
    if (!file.open(QIODevice::ReadOnly)) {
        return makeError(ErrorCode::IoError, kModule,
                         QStringLiteral("Cannot read settings file '%1': %2")
                             .arg(m_filePath, file.errorString()),
                         QStringLiteral("Default settings are used."), ErrorSeverity::Warning);
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        return makeError(ErrorCode::InvalidData, kModule,
                         QStringLiteral("Settings file '%1' is not valid JSON: %2")
                             .arg(m_filePath, parseError.errorString()),
                         QStringLiteral("Default settings are used; the file is replaced on the "
                                        "next save."),
                         ErrorSeverity::Warning);
    }

    const QJsonObject root = document.object();
    const int version = root.value(QStringLiteral("version")).toInt(kFormatVersion);
    if (version > kFormatVersion) {
        qCWarning(lcCore) << "Settings file has newer format version" << version
                          << "; reading known fields only";
    }

    for (const QJsonValue& value : root.value(QStringLiteral("recent_projects")).toArray()) {
        const QString path = value.toString();
        if (!path.isEmpty() && !m_data.recentProjects.contains(path) &&
            m_data.recentProjects.size() < kMaxRecentProjects) {
            m_data.recentProjects.append(path);
        }
    }
    m_data.lastProjectDirectory = root.value(QStringLiteral("last_project_directory")).toString();

    const QJsonObject video = root.value(QStringLiteral("default_video")).toObject();
    const int width = video.value(QStringLiteral("width")).toInt(m_data.defaultVideoWidth);
    const int height = video.value(QStringLiteral("height")).toInt(m_data.defaultVideoHeight);
    const int fps = video.value(QStringLiteral("fps")).toInt(m_data.defaultFrameRate);
    if (width > 0 && height > 0 && fps > 0) {
        m_data.defaultVideoWidth = width;
        m_data.defaultVideoHeight = height;
        m_data.defaultFrameRate = fps;
    }

    const QJsonObject monitor = root.value(QStringLiteral("audio_monitor")).toObject();
    m_data.monitorEnabled = monitor.value(QStringLiteral("enabled")).toBool(true);
    m_data.monitorDeviceId = monitor.value(QStringLiteral("device_id")).toString();
    m_data.monitorVolume =
        std::clamp(monitor.value(QStringLiteral("volume")).toDouble(1.0), 0.0, 1.0);
    setMonitorSource(monitor.value(QStringLiteral("source")).toString());
    m_data.monitorExclusive = monitor.value(QStringLiteral("exclusive")).toBool(false);
    const QJsonObject masterOut = root.value(QStringLiteral("master_output")).toObject();
    setMasterOutput(masterOut.value(QStringLiteral("enabled")).toBool(false),
                    masterOut.value(QStringLiteral("device_id")).toString(),
                    masterOut.value(QStringLiteral("volume")).toDouble(1.0));
    m_data.masterOutExclusive = masterOut.value(QStringLiteral("exclusive")).toBool(false);

    const QJsonObject display = root.value(QStringLiteral("display_output")).toObject();
    setDisplayOutput(display.value(QStringLiteral("screen")).toString(),
                     display.value(QStringLiteral("content")).toString(),
                     display.value(QStringLiteral("multiview_layout")).toString());
    m_data.keepDisplayAwake = root.value(QStringLiteral("keep_display_awake")).toBool(true);
    m_data.exclusiveRefusedDevices.clear();
    for (const QJsonValue& device : root.value(QStringLiteral("exclusive_refused_devices")).toArray()) {
        if (device.isString() && !device.toString().isEmpty()) {
            m_data.exclusiveRefusedDevices.append(device.toString());
        }
    }
    const QJsonObject start = root.value(QStringLiteral("start")).toObject();
    setWindowMode(start.value(QStringLiteral("window")).toString());
    m_data.openLastProject = start.value(QStringLiteral("open_last_project")).toBool(false);
    setUiScale(root.value(QStringLiteral("ui_scale")).toInt(100));
    setOutputFolder(root.value(QStringLiteral("output_folder")).toString());
    m_data.countdownTarget = QDateTime::fromString(
        root.value(QStringLiteral("countdown_target")).toString(), Qt::ISODate);
    const QJsonObject autosave = root.value(QStringLiteral("autosave")).toObject();
    m_data.autosave = autosave.value(QStringLiteral("enabled")).toBool(true);
    setAutosaveSeconds(autosave.value(QStringLiteral("seconds")).toInt(30));
    setSwitcherKeys(root.value(QStringLiteral("switcher_keys")).toString());
    setTileFps(root.value(QStringLiteral("tile_fps")).toInt(15));
    m_data.preflightOnStream = root.value(QStringLiteral("preflight_on_stream")).toBool(true);
    setLoudnessTarget(root.value(QStringLiteral("loudness_target")).toInt(-14));
    setAudioLatency(root.value(QStringLiteral("audio_latency")).toString());
    m_data.outputOnTop = root.value(QStringLiteral("output_on_top")).toBool(true);
    setSlideConverter(root.value(QStringLiteral("slide_converter")).toString());
    m_data.downloadFonts = root.value(QStringLiteral("download_fonts")).toBool(true);
    setPtzPadStyle(root.value(QStringLiteral("ptz_pad_style")).toString());
    setNdiOutputName(root.value(QStringLiteral("ndi_output")).toObject().value(QStringLiteral("name")).toString());
    const QJsonObject midi = root.value(QStringLiteral("midi")).toObject();
    m_data.midiPort = midi.value(QStringLiteral("port")).toString();
    m_data.midiMappings = midi.value(QStringLiteral("mappings")).toArray();
    setGuestPort(root.value(QStringLiteral("remote_guest")).toObject().value(QStringLiteral("port")).toInt(7443));
    m_data.asioChannels = root.value(QStringLiteral("asio_channels")).toObject();
    return {};
}

Result<void> AppSettings::save() const
{
    const QFileInfo info(m_filePath);
    if (!QDir().mkpath(info.absolutePath())) {
        return makeError(ErrorCode::IoError, kModule,
                         QStringLiteral("Cannot create settings directory '%1'.")
                             .arg(info.absolutePath()));
    }

    QJsonObject video;
    video.insert(QStringLiteral("width"), m_data.defaultVideoWidth);
    video.insert(QStringLiteral("height"), m_data.defaultVideoHeight);
    video.insert(QStringLiteral("fps"), m_data.defaultFrameRate);

    QJsonObject monitor;
    monitor.insert(QStringLiteral("enabled"), m_data.monitorEnabled);
    monitor.insert(QStringLiteral("device_id"), m_data.monitorDeviceId);
    monitor.insert(QStringLiteral("volume"), m_data.monitorVolume);
    monitor.insert(QStringLiteral("source"), m_data.monitorSource);
    monitor.insert(QStringLiteral("exclusive"), m_data.monitorExclusive);

    QJsonObject root;
    root.insert(QStringLiteral("version"), kFormatVersion);
    root.insert(QStringLiteral("recent_projects"), QJsonArray::fromStringList(m_data.recentProjects));
    root.insert(QStringLiteral("last_project_directory"), m_data.lastProjectDirectory);
    root.insert(QStringLiteral("default_video"), video);
    root.insert(QStringLiteral("audio_monitor"), monitor);
    root.insert(QStringLiteral("master_output"),
                QJsonObject{{QStringLiteral("enabled"), m_data.masterOutEnabled},
                            {QStringLiteral("device_id"), m_data.masterOutDeviceId},
                            {QStringLiteral("volume"), m_data.masterOutVolume},
                            {QStringLiteral("exclusive"), m_data.masterOutExclusive}});
    root.insert(QStringLiteral("display_output"),
                QJsonObject{{QStringLiteral("screen"), m_data.displayScreen},
                            {QStringLiteral("content"), m_data.displayContent},
                            {QStringLiteral("multiview_layout"), m_data.multiviewLayout}});
    root.insert(QStringLiteral("keep_display_awake"), m_data.keepDisplayAwake);
    root.insert(QStringLiteral("exclusive_refused_devices"), QJsonArray::fromStringList(m_data.exclusiveRefusedDevices));
    root.insert(QStringLiteral("start"),
                QJsonObject{{QStringLiteral("window"), m_data.windowMode},
                            {QStringLiteral("open_last_project"), m_data.openLastProject}});
    root.insert(QStringLiteral("ui_scale"), m_data.uiScale);
    root.insert(QStringLiteral("output_folder"), m_data.outputFolder);
    root.insert(QStringLiteral("countdown_target"),
                m_data.countdownTarget.isValid()
                    ? m_data.countdownTarget.toUTC().toString(Qt::ISODate)
                    : QString());
    root.insert(QStringLiteral("autosave"), QJsonObject{{QStringLiteral("enabled"), m_data.autosave},
                                                        {QStringLiteral("seconds"), m_data.autosaveSeconds}});
    root.insert(QStringLiteral("switcher_keys"), m_data.switcherKeys);
    root.insert(QStringLiteral("tile_fps"), m_data.tileFps);
    root.insert(QStringLiteral("preflight_on_stream"), m_data.preflightOnStream);
    root.insert(QStringLiteral("loudness_target"), m_data.loudnessTarget);
    root.insert(QStringLiteral("audio_latency"), m_data.audioLatency);
    root.insert(QStringLiteral("output_on_top"), m_data.outputOnTop);
    root.insert(QStringLiteral("slide_converter"), m_data.slideConverter);
    root.insert(QStringLiteral("download_fonts"), m_data.downloadFonts);
    root.insert(QStringLiteral("ptz_pad_style"), m_data.ptzPadStyle);
    root.insert(QStringLiteral("ndi_output"), QJsonObject{{QStringLiteral("name"), m_data.ndiOutputName}});
    root.insert(QStringLiteral("midi"), QJsonObject{{QStringLiteral("port"), m_data.midiPort},
                                                    {QStringLiteral("mappings"), m_data.midiMappings}});
    root.insert(QStringLiteral("remote_guest"), QJsonObject{{QStringLiteral("port"), m_data.guestPort}});
    root.insert(QStringLiteral("asio_channels"), m_data.asioChannels);

    QSaveFile file(m_filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        return makeError(ErrorCode::IoError, kModule,
                         QStringLiteral("Cannot write settings file '%1': %2")
                             .arg(m_filePath, file.errorString()));
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        return makeError(ErrorCode::IoError, kModule,
                         QStringLiteral("Cannot save settings file '%1': %2")
                             .arg(m_filePath, file.errorString()));
    }
    return {};
}

void AppSettings::setSlideConverter(const QString& converter)
{
    m_data.slideConverter = converter == QStringLiteral("powerpoint") ? converter : QStringLiteral("builtin");
}

void AppSettings::setAutosaveSeconds(int seconds)
{
    constexpr int kChoices[] = {15, 30, 60, 120, 300};
    m_data.autosaveSeconds = std::find(std::begin(kChoices), std::end(kChoices), seconds) != std::end(kChoices) ? seconds : 30;
}

void AppSettings::setSwitcherKeys(const QString& keys)
{
    m_data.switcherKeys = keys == QStringLiteral("shift") || keys == QStringLiteral("off") ? keys : QStringLiteral("plain");
}

void AppSettings::setUiScale(int percent)
{
    constexpr int kChoices[] = {80, 90, 100, 110, 125, 150};
    m_data.uiScale = std::find(std::begin(kChoices), std::end(kChoices), percent) != std::end(kChoices) ? percent : 100;
}

void AppSettings::setTileFps(int fps)
{
    m_data.tileFps = fps == 5 || fps == 1 ? fps : 15;
}

void AppSettings::setLoudnessTarget(int lufs)
{
    m_data.loudnessTarget = lufs == -16 || lufs == -23 ? lufs : -14;
}

void AppSettings::setAudioLatency(const QString& latency)
{
    m_data.audioLatency = latency == QLatin1String("low") || latency == QLatin1String("lowest")
                              ? latency
                              : QStringLiteral("normal");
}

void AppSettings::setPtzPadStyle(const QString& style)
{
    m_data.ptzPadStyle = style == QStringLiteral("joystick") ? style : QStringLiteral("buttons");
}

void AppSettings::addRecentProject(const QString& filePath)
{
    if (filePath.isEmpty()) {
        return;
    }
    const QString path = normalizedPath(filePath);
    m_data.recentProjects.removeAll(path);
    m_data.recentProjects.prepend(path);
    while (m_data.recentProjects.size() > kMaxRecentProjects) {
        m_data.recentProjects.removeLast();
    }
}

void AppSettings::removeRecentProject(const QString& filePath)
{
    m_data.recentProjects.removeAll(normalizedPath(filePath));
}

void AppSettings::setLastProjectDirectory(const QString& directory)
{
    m_data.lastProjectDirectory = directory;
}

void AppSettings::setDefaultVideoFormat(int width, int height, int frameRate)
{
    if (width > 0 && height > 0 && frameRate > 0) {
        m_data.defaultVideoWidth = width;
        m_data.defaultVideoHeight = height;
        m_data.defaultFrameRate = frameRate;
    }
}

void AppSettings::setMonitorSource(const QString& source)
{
    const bool known = source == QStringLiteral("bus_a") || source == QStringLiteral("bus_b");
    m_data.monitorSource = known ? source : QStringLiteral("master");
}

void AppSettings::setDisplayOutput(const QString& screen, const QString& content, const QString& layout)
{
    m_data.displayScreen = screen;
    m_data.displayContent = content == QStringLiteral("multiview") ? content : QStringLiteral("program");
    m_data.multiviewLayout = layout == QStringLiteral("grid") ? layout : QStringLiteral("standard");
}

void AppSettings::setMonitor(bool enabled, const QString& deviceId, double volume)
{
    m_data.monitorEnabled = enabled;
    m_data.monitorDeviceId = deviceId;
    m_data.monitorVolume = std::clamp(volume, 0.0, 1.0);
}

void AppSettings::setMasterOutput(bool enabled, const QString& deviceId, double volume)
{
    m_data.masterOutEnabled = enabled;
    m_data.masterOutDeviceId = deviceId;
    m_data.masterOutVolume = std::clamp(volume, 0.0, 1.0);
}

void AppSettings::setWindowMode(const QString& mode)
{
    const bool known = mode == QStringLiteral("windowed") || mode == QStringLiteral("maximized");
    m_data.windowMode = known ? mode : QStringLiteral("fullscreen");
}

void AppSettings::setNdiOutputName(const QString& name)
{
    const QString simplified = name.simplified();
    m_data.ndiOutputName = simplified.isEmpty() ? AppSettingsData{}.ndiOutputName : simplified;
}

void AppSettings::setAsioChannels(const QString& clsid, const QString& driver, const QStringList& inputs,
                                  const QStringList& outputs)
{
    m_data.asioChannels.insert(clsid, QJsonObject{{QStringLiteral("driver"), driver},
                                                  {QStringLiteral("inputs"), QJsonArray::fromStringList(inputs)},
                                                  {QStringLiteral("outputs"), QJsonArray::fromStringList(outputs)}});
}

} // namespace fusion::core
