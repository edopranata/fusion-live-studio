#include "storage/database.h"
#include "storage/migrations.h"

#include <QSqlQuery>
#include <QTemporaryDir>

#include <gtest/gtest.h>

using namespace fusion;
using storage::Database;
using storage::Migration;
using storage::OpenMode;

namespace {

class MigrationsTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        auto opened = Database::open(m_dir.filePath(QStringLiteral("m.db")), OpenMode::CreateNew);
        ASSERT_TRUE(opened) << opened.error().toString().toStdString();
        m_db = std::move(opened).value();
    }

    int rowCount(const QString& table) const
    {
        QSqlQuery query(m_db->connection());
        if (!query.exec(QStringLiteral("SELECT count(*) FROM %1").arg(table)) || !query.next()) {
            return -1;
        }
        return query.value(0).toInt();
    }

    QTemporaryDir m_dir;
    std::unique_ptr<Database> m_db;
};

} // namespace

TEST(SqlSplitter, SplitsStatementsAndStripsComments)
{
    const QString script = QStringLiteral("-- header; with semicolon\n"
                                          "CREATE TABLE a (x INTEGER); -- trailing\n"
                                          "\n"
                                          "CREATE TABLE b (y TEXT);\n"
                                          ";\n");
    const QStringList statements = storage::splitSqlStatements(script);
    ASSERT_EQ(statements.size(), 2);
    EXPECT_EQ(statements.at(0), QStringLiteral("CREATE TABLE a (x INTEGER)"));
    EXPECT_EQ(statements.at(1), QStringLiteral("CREATE TABLE b (y TEXT)"));
}

TEST(BuiltInMigrations, AreEmbeddedAndOrdered)
{
    auto migrations = storage::loadBuiltInMigrations();
    ASSERT_TRUE(migrations) << migrations.error().toString().toStdString();
    ASSERT_FALSE(migrations.value().empty());
    EXPECT_EQ(migrations.value().front().version, 1);
    EXPECT_TRUE(migrations.value().front().sql.contains(QStringLiteral("CREATE TABLE projects")));
}

TEST_F(MigrationsTest, AppliesBuiltInMigrationsOnce)
{
    auto migrations = storage::loadBuiltInMigrations();
    ASSERT_TRUE(migrations);

    ASSERT_TRUE(storage::applyMigrations(*m_db, migrations.value()));
    ASSERT_TRUE(storage::applyMigrations(*m_db, migrations.value())); // idempotent

    auto version = storage::currentSchemaVersion(*m_db);
    ASSERT_TRUE(version);
    EXPECT_EQ(version.value(), migrations.value().back().version);
    EXPECT_EQ(rowCount(QStringLiteral("schema_migrations")),
              static_cast<int>(migrations.value().size()));
    EXPECT_EQ(rowCount(QStringLiteral("projects")), 0);

    auto managed = storage::isManagedDatabase(*m_db);
    ASSERT_TRUE(managed);
    EXPECT_TRUE(managed.value());
}

TEST_F(MigrationsTest, AppliesOnlyPendingMigrations)
{
    const std::vector<Migration> first = {{1, "one", "CREATE TABLE one (x INTEGER)"}};
    const std::vector<Migration> both = {{1, "one", "CREATE TABLE one (x INTEGER)"},
                                         {2, "two", "CREATE TABLE two (x INTEGER)"}};
    ASSERT_TRUE(storage::applyMigrations(*m_db, first));
    ASSERT_TRUE(storage::applyMigrations(*m_db, both));

    auto version = storage::currentSchemaVersion(*m_db);
    ASSERT_TRUE(version);
    EXPECT_EQ(version.value(), 2);
    EXPECT_EQ(rowCount(QStringLiteral("two")), 0);
}

TEST_F(MigrationsTest, FailedMigrationIsRolledBack)
{
    const std::vector<Migration> migrations = {
        {1, "broken", "CREATE TABLE good (x INTEGER); THIS IS NOT SQL"}};
    const auto result = storage::applyMigrations(*m_db, migrations);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, core::ErrorCode::MigrationFailed);

    auto good = m_db->tableExists(QStringLiteral("good"));
    ASSERT_TRUE(good);
    EXPECT_FALSE(good.value());
    auto version = storage::currentSchemaVersion(*m_db);
    ASSERT_TRUE(version);
    EXPECT_EQ(version.value(), 0);
}

TEST_F(MigrationsTest, RejectsDatabaseNewerThanApplication)
{
    const std::vector<Migration> newer = {{1, "one", "CREATE TABLE one (x INTEGER)"},
                                          {2, "two", "CREATE TABLE two (x INTEGER)"}};
    ASSERT_TRUE(storage::applyMigrations(*m_db, newer));

    const std::vector<Migration> older = {{1, "one", "CREATE TABLE one (x INTEGER)"}};
    const auto result = storage::applyMigrations(*m_db, older);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, core::ErrorCode::UnsupportedVersion);
}

TEST_F(MigrationsTest, RejectsUnorderedMigrations)
{
    const std::vector<Migration> unordered = {{2, "two", "SELECT 1"}, {1, "one", "SELECT 1"}};
    const auto result = storage::applyMigrations(*m_db, unordered);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, core::ErrorCode::InvalidArgument);
}
