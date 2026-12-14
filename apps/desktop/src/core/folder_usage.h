#pragma once

#include <QSet>
#include <QString>

#include <cstdint>

namespace fusion::core {

// Room taken on disk by a folder of the application (cache, logs; user request 2026-12-14).
struct FolderUsage {
    std::uint64_t bytes = 0;
    int files = 0;
};

// Every file under the folder, subfolders included. A missing folder takes no room.
[[nodiscard]] FolderUsage folderUsage(const QString& folder);

// Removes the files under the folder, subfolders included, except those in keep
// (absolute paths); empty subfolders go too, the folder itself stays. Returns what was
// removed; a file that cannot be removed is logged and left.
FolderUsage removeFolderContents(const QString& folder, const QSet<QString>& keep = {});

// "0 B", "512 KB", "9.5 MB", "22 MB", "3.20 GB".
[[nodiscard]] QString sizeText(std::uint64_t bytes);

} // namespace fusion::core
