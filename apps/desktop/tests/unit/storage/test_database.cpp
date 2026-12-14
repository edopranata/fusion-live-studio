#include "storage/database.h"

#include <QFile>
#include <QSqlQuery>
#include <QTemporaryDir>

#include <gtest/gtest.h>

using namespace fusion;
using storage::Database;
using storage::OpenMode;

TEST(Database, CreatesNewFile)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("new.db"));

    auto opened = Database::open(path, OpenMode::CreateNew);
    ASSERT_TRUE(opened) << opened.error().toString().toStdString();
    EXPECT_TRUE(opened.value()->exec(QStringLiteral("CREATE TABLE t (x INTEGER)")));
    EXPECT_TRUE(QFile::exists(path));
}

TEST(Database, CreateNewFailsIfFileExists)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("existing.db"));
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.close();

    auto opened = Database::open(path, OpenMode::CreateNew);
    ASSERT_FALSE(opened);
    EXPECT_EQ(opened.error().code, core::ErrorCode::AlreadyExists);
}

TEST(Database, OpenExistingFailsIfMissing)
{
    QTemporaryDir dir;
    auto opened = Database::open(dir.filePath(QStringLiteral("missing.db")), OpenMode::OpenExisting);
    ASSERT_FALSE(opened);
    EXPECT_EQ(opened.error().code, core::ErrorCode::NotFound);
}

TEST(Database, RejectsFilesThatAreNotDatabases)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("garbage.flsproj"));
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(QByteArray(4096, 'x'));
    file.close();

    auto opened = Database::open(path, OpenMode::OpenExisting);
    ASSERT_FALSE(opened);
    EXPECT_EQ(opened.error().code, core::ErrorCode::InvalidData);
}

TEST(Database, EnablesForeignKeys)
{
    QTemporaryDir dir;
    auto opened = Database::open(dir.filePath(QStringLiteral("fk.db")), OpenMode::CreateNew);
    ASSERT_TRUE(opened);

    QSqlQuery query(opened.value()->connection());
    ASSERT_TRUE(query.exec(QStringLiteral("PRAGMA foreign_keys")));
    ASSERT_TRUE(query.next());
    EXPECT_EQ(query.value(0).toInt(), 1);
}

TEST(Database, TransactionRollsBackOnError)
{
    QTemporaryDir dir;
    auto opened = Database::open(dir.filePath(QStringLiteral("tx.db")), OpenMode::CreateNew);
    ASSERT_TRUE(opened);
    Database& db = *opened.value();
    ASSERT_TRUE(db.exec(QStringLiteral("CREATE TABLE t (x INTEGER)")));

    const auto result = db.runInTransaction([&]() -> core::Result<void> {
        if (auto inserted = db.exec(QStringLiteral("INSERT INTO t VALUES (1)")); !inserted) {
            return inserted;
        }
        return core::makeError(core::ErrorCode::Unknown, "test", "abort");
    });
    EXPECT_FALSE(result);

    QSqlQuery query(db.connection());
    ASSERT_TRUE(query.exec(QStringLiteral("SELECT count(*) FROM t")));
    ASSERT_TRUE(query.next());
    EXPECT_EQ(query.value(0).toInt(), 0);
}

TEST(Database, TableExists)
{
    QTemporaryDir dir;
    auto opened = Database::open(dir.filePath(QStringLiteral("te.db")), OpenMode::CreateNew);
    ASSERT_TRUE(opened);
    Database& db = *opened.value();
    ASSERT_TRUE(db.exec(QStringLiteral("CREATE TABLE present (x INTEGER)")));

    auto present = db.tableExists(QStringLiteral("present"));
    auto absent = db.tableExists(QStringLiteral("absent"));
    ASSERT_TRUE(present);
    ASSERT_TRUE(absent);
    EXPECT_TRUE(present.value());
    EXPECT_FALSE(absent.value());
}
