#include "viewmodels/storage_model.h"

#include "core/folder_usage.h"
#include "core/logging.h"

#include <QDesktopServices>
#include <QFileInfo>
#include <QUrl>

#include <utility>

namespace fusion::ui {

StorageModel::StorageModel(Cache cache, QString logFile, QObject* parent)
    : QObject(parent), m_cache(std::move(cache)), m_logFile(std::move(logFile))
{
    refresh();
}

QString StorageModel::cacheSize() const
{
    return core::sizeText(m_cacheBytes);
}

QString StorageModel::logsSize() const
{
    return core::sizeText(m_logBytes);
}

QString StorageModel::logsFolder() const
{
    return m_logFile.isEmpty() ? QString() : QFileInfo(m_logFile).absolutePath();
}

void StorageModel::refresh()
{
    m_cacheBytes = 0;
    m_cacheFiles = 0;
    for (const QString& folder : std::as_const(m_cache.folders)) {
        const core::FolderUsage usage = core::folderUsage(folder);
        m_cacheBytes += usage.bytes;
        m_cacheFiles += usage.files;
    }
    const core::FolderUsage logs = logsFolder().isEmpty() ? core::FolderUsage{} : core::folderUsage(logsFolder());
    m_logBytes = logs.bytes;
    m_logFiles = logs.files;
    emit changed();
}

bool StorageModel::clearCache()
{
    if (!m_cache.clear) {
        return false;
    }
    if (!m_cache.clear()) {
        emit errorOccurred(tr("A presentation is being converted. Try again when it is shown."));
        refresh();
        return false;
    }
    qCInfo(lcUi) << "Cache cleared by the user";
    refresh();
    return true;
}

void StorageModel::deleteOldLogs()
{
    if (logsFolder().isEmpty()) {
        return;
    }
    const core::FolderUsage removed =
        core::removeFolderContents(logsFolder(), {QFileInfo(m_logFile).absoluteFilePath()});
    qCInfo(lcUi).noquote() << "Old log files deleted by the user:" << removed.files << "files,"
                           << core::sizeText(removed.bytes);
    refresh();
}

void StorageModel::openLogsFolder()
{
    if (logsFolder().isEmpty()) {
        emit errorOccurred(tr("No log files are written in this session."));
        return;
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(logsFolder()))) {
        qCWarning(lcUi) << "Cannot open the logs folder";
        emit errorOccurred(tr("Cannot open the logs folder: %1").arg(logsFolder()));
    }
}

} // namespace fusion::ui
