#include "core/folder_usage.h"

#include "core/logging.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>

#include <algorithm>

namespace fusion::core {

FolderUsage folderUsage(const QString& folder)
{
    FolderUsage usage;
    QDirIterator it(folder, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo info = it.nextFileInfo();
        usage.bytes += static_cast<std::uint64_t>(info.size());
        ++usage.files;
    }
    return usage;
}

FolderUsage removeFolderContents(const QString& folder, const QSet<QString>& keep)
{
    FolderUsage removed;
    if (folder.isEmpty() || !QFileInfo(folder).isDir()) {
        return removed;
    }
    QDirIterator it(folder, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo info = it.nextFileInfo();
        if (keep.contains(info.absoluteFilePath())) {
            continue;
        }
        const auto size = static_cast<std::uint64_t>(info.size());
        if (QFile::remove(info.absoluteFilePath())) {
            removed.bytes += size;
            ++removed.files;
        } else {
            qCWarning(lcCore).noquote() << "Cannot remove" << info.fileName();
        }
    }
    // Subfolders left empty, deepest first.
    QDirIterator dirs(folder, QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden, QDirIterator::Subdirectories);
    QStringList folders;
    while (dirs.hasNext()) {
        folders.append(dirs.next());
    }
    std::sort(folders.begin(), folders.end(),
              [](const QString& a, const QString& b) { return a.size() > b.size(); });
    for (const QString& path : folders) {
        QDir().rmdir(path); // only when empty
    }
    return removed;
}

QString sizeText(std::uint64_t bytes)
{
    constexpr double kUnit = 1024.0;
    if (bytes < 1024) {
        return QStringLiteral("%1 B").arg(bytes);
    }
    const double kb = static_cast<double>(bytes) / kUnit;
    if (kb < kUnit) {
        return QStringLiteral("%1 KB").arg(kb, 0, 'f', 0);
    }
    const double mb = kb / kUnit;
    if (mb < kUnit) {
        return QStringLiteral("%1 MB").arg(mb, 0, 'f', mb < 10 ? 1 : 0);
    }
    return QStringLiteral("%1 GB").arg(mb / kUnit, 0, 'f', 2);
}

} // namespace fusion::core
