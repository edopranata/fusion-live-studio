#include "core/folder_usage.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <gtest/gtest.h>

using namespace fusion::core;

namespace {

void writeFile(const QString& path, int bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(QByteArray(bytes, 'x'));
}

} // namespace

TEST(FolderUsage, CountsFilesInSubfoldersAndAMissingFolderIsEmpty)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    writeFile(dir.filePath(QStringLiteral("a.pdf")), 1000);
    writeFile(dir.filePath(QStringLiteral("font-400/regular.ttf")), 500);
    writeFile(dir.filePath(QStringLiteral("font-400/.complete")), 0);
    const FolderUsage usage = folderUsage(dir.path());
    EXPECT_EQ(usage.bytes, 1500u);
    EXPECT_EQ(usage.files, 3);

    const FolderUsage missing = folderUsage(dir.filePath(QStringLiteral("nothing")));
    EXPECT_EQ(missing.bytes, 0u);
    EXPECT_EQ(missing.files, 0);
}

TEST(FolderUsage, RemovesAllButTheKeptFilesAndKeepsTheFolder)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString kept = dir.filePath(QStringLiteral("shown.pdf"));
    writeFile(kept, 100);
    writeFile(dir.filePath(QStringLiteral("old.pdf")), 200);
    writeFile(dir.filePath(QStringLiteral("font-700/bold.ttf")), 300);

    const FolderUsage removed = removeFolderContents(dir.path(), {QFileInfo(kept).absoluteFilePath()});
    EXPECT_EQ(removed.bytes, 500u);
    EXPECT_EQ(removed.files, 2);
    EXPECT_TRUE(QFile::exists(kept));
    EXPECT_FALSE(QFile::exists(dir.filePath(QStringLiteral("old.pdf"))));
    EXPECT_FALSE(QDir(dir.filePath(QStringLiteral("font-700"))).exists()) << "empty subfolder removed";
    EXPECT_TRUE(QDir(dir.path()).exists());
    EXPECT_EQ(removeFolderContents(dir.filePath(QStringLiteral("nothing"))).files, 0);
}

TEST(FolderUsage, SizeText)
{
    EXPECT_EQ(sizeText(0), QStringLiteral("0 B"));
    EXPECT_EQ(sizeText(1023), QStringLiteral("1023 B"));
    EXPECT_EQ(sizeText(512 * 1024), QStringLiteral("512 KB"));
    EXPECT_EQ(sizeText(9.5 * 1024 * 1024), QStringLiteral("9.5 MB"));
    EXPECT_EQ(sizeText(22ULL * 1024 * 1024), QStringLiteral("22 MB"));
    EXPECT_EQ(sizeText(3.2 * 1024 * 1024 * 1024), QStringLiteral("3.20 GB"));
}
