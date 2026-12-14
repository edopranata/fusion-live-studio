#include "project_view_model.h"

#include "application/project_manager.h"
#include "application/project_recovery.h"
#include "core/app_settings.h"
#include "core/logging.h"

#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QStandardPaths>

namespace fusion::ui {

namespace {

QString toLocalPath(const QUrl& url)
{
    return url.isLocalFile() ? url.toLocalFile() : url.toString();
}

QString withProjectExtension(const QString& path)
{
    const QString extension = QLatin1String(application::kProjectFileExtension);
    if (QFileInfo(path).suffix().compare(extension, Qt::CaseInsensitive) == 0) {
        return path;
    }
    return path + QLatin1Char('.') + extension;
}

application::ProjectSettings makeSettings(const QString& name, int width, int height,
                                          int frameRate)
{
    application::ProjectSettings settings;
    settings.name = name;
    settings.video.width = width;
    settings.video.height = height;
    settings.video.frameRate = application::FrameRate{frameRate, 1};
    return settings;
}

} // namespace

ProjectViewModel::ProjectViewModel(application::ProjectManager& projectManager,
                                   core::AppSettings& settings, QObject* parent)
    : QObject(parent), m_projectManager(projectManager), m_settings(settings)
{
    connect(&m_projectManager, &application::ProjectManager::projectChanged, this,
            &ProjectViewModel::projectChanged);
    connect(&m_projectManager, &application::ProjectManager::dirtyChanged, this,
            &ProjectViewModel::dirtyChanged);
}

bool ProjectViewModel::hasProject() const
{
    return m_projectManager.hasProject();
}

QString ProjectViewModel::projectName() const
{
    const auto& project = m_projectManager.currentProject();
    return project ? project->settings.name : QString();
}

QString ProjectViewModel::filePath() const
{
    return m_projectManager.currentFilePath();
}

int ProjectViewModel::videoWidth() const
{
    const auto& project = m_projectManager.currentProject();
    return project ? project->settings.video.width : defaultVideoWidth();
}

int ProjectViewModel::videoHeight() const
{
    const auto& project = m_projectManager.currentProject();
    return project ? project->settings.video.height : defaultVideoHeight();
}

double ProjectViewModel::frameRate() const
{
    const auto& project = m_projectManager.currentProject();
    return project ? project->settings.video.frameRate.toDouble() : defaultFrameRate();
}

QString ProjectViewModel::formatSummary() const
{
    if (!hasProject()) {
        return {};
    }
    return QStringLiteral("%1×%2 @ %3 fps")
        .arg(videoWidth())
        .arg(videoHeight())
        .arg(QLocale::c().toString(frameRate(), 'g', 5));
}

bool ProjectViewModel::isDirty() const
{
    return m_projectManager.isDirty();
}

QStringList ProjectViewModel::recentProjects() const
{
    return m_settings.data().recentProjects;
}

QUrl ProjectViewModel::defaultFolder() const
{
    QString folder = m_settings.data().lastProjectDirectory;
    if (folder.isEmpty() || !QFileInfo(folder).isDir()) {
        folder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    }
    return QUrl::fromLocalFile(folder);
}

int ProjectViewModel::defaultVideoWidth() const
{
    return m_settings.data().defaultVideoWidth;
}

int ProjectViewModel::defaultVideoHeight() const
{
    return m_settings.data().defaultVideoHeight;
}

int ProjectViewModel::defaultFrameRate() const
{
    return m_settings.data().defaultFrameRate;
}

bool ProjectViewModel::createProject(const QUrl& fileUrl, const QString& name, int width,
                                     int height, int frameRate)
{
    const QString path = withProjectExtension(toLocalPath(fileUrl));
    if (!handle(m_projectManager.createProject(path, makeSettings(name, width, height, frameRate)))) {
        return false;
    }
    m_settings.setDefaultVideoFormat(width, height, frameRate);
    rememberCurrentProject();
    return true;
}

bool ProjectViewModel::openProject(const QUrl& fileUrl)
{
    return openRecentProject(toLocalPath(fileUrl));
}

bool ProjectViewModel::openRecentProject(const QString& filePath)
{
    const auto result = m_projectManager.openProject(filePath);
    if (!handle(result)) {
        if (result.error().code == core::ErrorCode::NotFound &&
            m_settings.data().recentProjects.contains(filePath)) {
            m_settings.removeRecentProject(filePath);
            persistSettings();
        }
        return false;
    }
    rememberCurrentProject();
    return true;
}

bool ProjectViewModel::saveProject()
{
    return handle(m_projectManager.saveProject());
}

bool ProjectViewModel::saveProjectAs(const QUrl& fileUrl)
{
    if (!handle(m_projectManager.saveProjectAs(withProjectExtension(toLocalPath(fileUrl))))) {
        return false;
    }
    rememberCurrentProject();
    return true;
}

bool ProjectViewModel::updateProjectSettings(const QString& name, int width, int height,
                                             int frameRate)
{
    const auto& project = m_projectManager.currentProject();
    if (!project) {
        return handle(m_projectManager.updateSettings({}));
    }
    application::ProjectSettings settings = project->settings;
    settings.name = name;
    settings.video.width = width;
    settings.video.height = height;
    settings.video.frameRate = application::FrameRate{frameRate, 1};
    return handle(m_projectManager.updateSettings(settings));
}

bool ProjectViewModel::exportConfiguration(const QUrl& fileUrl)
{
    return handle(m_projectManager.exportConfiguration(toLocalPath(fileUrl)));
}

void ProjectViewModel::closeProject()
{
    m_projectManager.closeProject();
}

void ProjectViewModel::setRecovery(application::ProjectRecovery* recovery)
{
    m_recovery = recovery;
    if (m_recovery) {
        connect(m_recovery, &application::ProjectRecovery::availableChanged, this,
                &ProjectViewModel::recoveryChanged);
    }
    emit recoveryChanged();
}

bool ProjectViewModel::recoveryAvailable() const
{
    return m_recovery && m_recovery->available().has_value();
}

QString ProjectViewModel::recoveryTime() const
{
    if (!recoveryAvailable()) {
        return {};
    }
    return QLocale().toString(m_recovery->available()->writtenAt.toLocalTime(), QLocale::ShortFormat);
}

bool ProjectViewModel::restoreRecovery()
{
    return m_recovery && handle(m_recovery->restore());
}

void ProjectViewModel::discardRecovery()
{
    if (m_recovery) {
        m_recovery->discard();
    }
}

void ProjectViewModel::clearError()
{
    if (!m_lastError.isEmpty()) {
        m_lastError.clear();
        emit lastErrorChanged();
    }
}

bool ProjectViewModel::handle(const core::Result<void>& result)
{
    if (result) {
        clearError();
        return true;
    }
    m_lastError = result.error().userMessage();
    emit lastErrorChanged();
    return false;
}

void ProjectViewModel::rememberCurrentProject()
{
    const QString path = m_projectManager.currentFilePath();
    m_settings.addRecentProject(path);
    m_settings.setLastProjectDirectory(QFileInfo(path).absolutePath());
    persistSettings();
}

void ProjectViewModel::persistSettings()
{
    if (auto saved = m_settings.save(); !saved) {
        qCWarning(lcUi).noquote() << saved.error().toString();
    }
    emit recentProjectsChanged();
}

} // namespace fusion::ui
