#include "viewmodels/app_settings_model.h"

#include "core/app_settings.h"
#include "core/logging.h"

namespace fusion::ui {

AppSettingsModel::AppSettingsModel(core::AppSettings& settings, QObject* parent)
    : QObject(parent), m_settings(settings)
{
}

int AppSettingsModel::uiScale() const
{
    return m_settings.data().uiScale;
}

void AppSettingsModel::setUiScale(int percent)
{
    if (percent == uiScale()) {
        return;
    }
    m_settings.setUiScale(percent);
    qCInfo(lcUi) << "Interface size" << m_settings.data().uiScale << "%";
    save();
}

QString AppSettingsModel::outputFolder() const
{
    return m_settings.effectiveOutputFolder();
}

QString AppSettingsModel::defaultOutputFolder() const
{
    return core::AppSettings::defaultOutputFolder();
}

void AppSettingsModel::setOutputFolder(const QString& folder)
{
    const QString before = m_settings.data().outputFolder;
    m_settings.setOutputFolder(folder);
    if (m_settings.data().outputFolder == before) {
        return;
    }
    qCInfo(lcUi) << "Output folder changed" << (m_settings.data().outputFolder.isEmpty() ? "(default)" : "");
    save();
}

QString AppSettingsModel::folderFromUrl(const QUrl& url) const
{
    return url.isLocalFile() ? url.toLocalFile() : url.toString();
}

QString AppSettingsModel::windowMode() const
{
    return m_settings.data().windowMode;
}

bool AppSettingsModel::openLastProject() const
{
    return m_settings.data().openLastProject;
}

void AppSettingsModel::setWindowMode(const QString& mode)
{
    if (mode == windowMode()) {
        return;
    }
    m_settings.setWindowMode(mode);
    save();
}

void AppSettingsModel::setOpenLastProject(bool open)
{
    if (open == openLastProject()) {
        return;
    }
    m_settings.setOpenLastProject(open);
    save();
}

bool AppSettingsModel::autosave() const
{
    return m_settings.data().autosave;
}

int AppSettingsModel::autosaveSeconds() const
{
    return m_settings.data().autosaveSeconds;
}

void AppSettingsModel::setAutosave(bool enabled)
{
    if (enabled == autosave()) {
        return;
    }
    m_settings.setAutosave(enabled);
    save();
}

void AppSettingsModel::setAutosaveSeconds(int seconds)
{
    if (seconds == autosaveSeconds()) {
        return;
    }
    m_settings.setAutosaveSeconds(seconds);
    save();
}

QString AppSettingsModel::switcherKeys() const
{
    return m_settings.data().switcherKeys;
}

void AppSettingsModel::setSwitcherKeys(const QString& keys)
{
    if (keys == switcherKeys()) {
        return;
    }
    m_settings.setSwitcherKeys(keys);
    save();
}

int AppSettingsModel::tileFps() const
{
    return m_settings.data().tileFps;
}

void AppSettingsModel::setTileFps(int fps)
{
    if (fps == tileFps()) {
        return;
    }
    m_settings.setTileFps(fps);
    save();
}

bool AppSettingsModel::preflightOnStream() const
{
    return m_settings.data().preflightOnStream;
}

void AppSettingsModel::setPreflightOnStream(bool enabled)
{
    if (enabled == preflightOnStream()) {
        return;
    }
    m_settings.setPreflightOnStream(enabled);
    save();
}

int AppSettingsModel::loudnessTarget() const
{
    return m_settings.data().loudnessTarget;
}

void AppSettingsModel::setLoudnessTarget(int lufs)
{
    if (lufs == loudnessTarget()) {
        return;
    }
    m_settings.setLoudnessTarget(lufs);
    save();
}

QString AppSettingsModel::audioLatency() const
{
    return m_settings.data().audioLatency;
}

void AppSettingsModel::setAudioLatency(const QString& latency)
{
    if (latency == audioLatency()) {
        return;
    }
    m_settings.setAudioLatency(latency);
    save();
}

QString AppSettingsModel::slideConverter() const
{
    return m_settings.data().slideConverter;
}

void AppSettingsModel::setSlideConverter(const QString& converter)
{
    if (converter == slideConverter()) {
        return;
    }
    m_settings.setSlideConverter(converter);
    save();
}

bool AppSettingsModel::downloadFonts() const
{
    return m_settings.data().downloadFonts;
}

void AppSettingsModel::setDownloadFonts(bool download)
{
    if (download == downloadFonts()) {
        return;
    }
    m_settings.setDownloadFonts(download);
    save();
}

QString AppSettingsModel::ptzPadStyle() const
{
    return m_settings.data().ptzPadStyle;
}

void AppSettingsModel::setPtzPadStyle(const QString& style)
{
    if (style == ptzPadStyle()) {
        return;
    }
    m_settings.setPtzPadStyle(style);
    save();
}

void AppSettingsModel::save()
{
    if (auto saved = m_settings.save(); !saved) {
        qCWarning(lcUi).noquote() << saved.error().toString();
        emit errorOccurred(saved.error().userMessage());
    }
    emit changed();
}

} // namespace fusion::ui
