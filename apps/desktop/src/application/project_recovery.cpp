#include "application/project_recovery.h"

#include "application/project_manager.h"
#include "core/logging.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>

namespace fusion::application {

namespace {

constexpr auto kModule = "application.recovery";
constexpr auto kKeyProjectFile = "project_file";
constexpr auto kKeyWrittenAt = "written_at";

QString samePathForm(const QString& path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    return canonical.isEmpty() ? info.absoluteFilePath() : canonical;
}

} // namespace

ProjectRecovery::ProjectRecovery(ProjectManager& projectManager, QString folder, int intervalMs,
                                 QObject* parent)
    : QObject(parent), m_projectManager(projectManager), m_folder(std::move(folder))
{
    m_timer.setInterval(intervalMs);
    connect(&m_timer, &QTimer::timeout, this, &ProjectRecovery::writeNow);
    m_timer.start();

    connect(&m_projectManager, &ProjectManager::projectOpened, this, &ProjectRecovery::onProjectOpened);
    // Saved: the copy is no longer needed.
    connect(&m_projectManager, &ProjectManager::projectSaved, this, [this]() {
        m_changedSinceCopy = false;
        removeCopy(currentProjectId());
        setAvailable(std::nullopt);
    });
    for (auto signal : {&ProjectManager::projectChanged, &ProjectManager::inputsChanged,
                        &ProjectManager::transitionChanged, &ProjectManager::scenesChanged,
                        &ProjectManager::audioChanged, &ProjectManager::outputsChanged,
                        &ProjectManager::ptzCamerasChanged, &ProjectManager::inputGroupsChanged}) {
        connect(&m_projectManager, signal, this, &ProjectRecovery::onChange);
    }
    removeOldCopies();
}

void ProjectRecovery::setEnabled(bool enabled)
{
    if (m_enabled == enabled) {
        return;
    }
    m_enabled = enabled;
    if (enabled) {
        m_timer.start();
    } else {
        m_timer.stop();
    }
    qCInfo(lcApplication) << "Recovery copies" << (enabled ? "on" : "off");
}

void ProjectRecovery::setIntervalMs(int intervalMs)
{
    m_timer.setInterval(std::max(1000, intervalMs));
}

core::Result<void> ProjectRecovery::restore()
{
    if (!m_available) {
        return core::makeError(core::ErrorCode::NotFound, kModule,
                               QStringLiteral("There are no unsaved changes to restore."));
    }
    const Copy copy = *m_available;
    setAvailable(std::nullopt);
    m_restoring = true;
    auto restored = m_projectManager.restoreFrom(copy.filePath);
    m_restoring = false;
    // The copy stays until the project is saved or its changes discarded.
    m_changedSinceCopy = false;
    return restored;
}

void ProjectRecovery::discard()
{
    m_changedSinceCopy = false;
    removeCopy(currentProjectId());
    setAvailable(std::nullopt);
}

bool ProjectRecovery::writeNow()
{
    if (!m_enabled || !m_changedSinceCopy || !m_projectManager.hasProject() || !m_projectManager.isDirty()) {
        return true;
    }
    const QString id = currentProjectId();
    if (!QDir().mkpath(m_folder)) {
        qCWarning(lcApplication) << "Cannot create the recovery folder" << m_folder;
        return false;
    }
    QElapsedTimer took;
    took.start();
    if (auto written = m_projectManager.writeRecoveryCopy(copyPath(id)); !written) {
        qCWarning(lcApplication).noquote() << "Recovery copy not written:" << written.error().toString();
        return false;
    }
    const QJsonObject info{
        {QLatin1String(kKeyProjectFile), samePathForm(m_projectManager.currentFilePath())},
        {QLatin1String(kKeyWrittenAt), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}};
    QFile file(infoPath(id));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
        file.write(QJsonDocument(info).toJson(QJsonDocument::Compact)) < 0) {
        qCWarning(lcApplication) << "Recovery note not written:" << file.errorString();
        return false;
    }
    m_changedSinceCopy = false;
    // A copy of this run replaces the one left from before.
    setAvailable(std::nullopt);
    qCDebug(lcApplication) << "Recovery copy written in" << took.elapsed() << "ms";
    return true;
}

void ProjectRecovery::onProjectOpened()
{
    m_changedSinceCopy = false;
    if (m_restoring) {
        return;
    }
    std::optional<Copy> found;
    const QString id = currentProjectId();
    QFile file(infoPath(id));
    if (!id.isEmpty() && QFileInfo::exists(copyPath(id)) && file.open(QIODevice::ReadOnly)) {
        const QJsonObject info = QJsonDocument::fromJson(file.readAll()).object();
        const QDateTime writtenAt =
            QDateTime::fromString(info.value(QLatin1String(kKeyWrittenAt)).toString(), Qt::ISODateWithMs);
        const QString projectFile = samePathForm(m_projectManager.currentFilePath());
        const QDateTime fileTime = QFileInfo(projectFile).lastModified();
        // Only for this file (a copy of the project elsewhere has the same id), and only
        // when the copy is newer than what was saved.
        if (writtenAt.isValid() && info.value(QLatin1String(kKeyProjectFile)).toString() == projectFile &&
            writtenAt > fileTime) {
            found = Copy{copyPath(id), writtenAt};
            qCInfo(lcApplication) << "Unsaved changes found from" << writtenAt.toString(Qt::ISODate);
        }
    }
    setAvailable(found);
}

void ProjectRecovery::onChange()
{
    if (m_projectManager.isDirty()) {
        m_changedSinceCopy = true;
    }
}

QString ProjectRecovery::copyPath(const QString& projectId) const
{
    return QDir(m_folder).filePath(projectId + QStringLiteral(".flsproj"));
}

QString ProjectRecovery::infoPath(const QString& projectId) const
{
    return QDir(m_folder).filePath(projectId + QStringLiteral(".json"));
}

QString ProjectRecovery::currentProjectId() const
{
    const auto& project = m_projectManager.currentProject();
    return project ? project->id.toString(QUuid::WithoutBraces) : QString();
}

void ProjectRecovery::removeCopy(const QString& projectId)
{
    if (projectId.isEmpty()) {
        return;
    }
    const bool hadCopy = QFile::exists(copyPath(projectId));
    QFile::remove(copyPath(projectId));
    QFile::remove(infoPath(projectId));
    if (hadCopy) {
        qCInfo(lcApplication) << "Recovery copy deleted";
    }
}

void ProjectRecovery::removeOldCopies()
{
    const QDateTime oldest = QDateTime::currentDateTimeUtc().addDays(-kKeepDays);
    const QFileInfoList files = QDir(m_folder).entryInfoList({QStringLiteral("*.flsproj"), QStringLiteral("*.json")},
                                                             QDir::Files);
    for (const QFileInfo& file : files) {
        if (file.lastModified() < oldest) {
            QFile::remove(file.absoluteFilePath());
        }
    }
}

void ProjectRecovery::setAvailable(std::optional<Copy> copy)
{
    const bool changed = m_available.has_value() != copy.has_value() ||
                         (copy && m_available && copy->filePath != m_available->filePath);
    m_available = std::move(copy);
    if (changed) {
        emit availableChanged();
    }
}

} // namespace fusion::application
