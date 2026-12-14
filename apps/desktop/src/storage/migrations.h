#pragma once

#include "core/result.h"

#include <QString>
#include <QStringList>

#include <vector>

namespace fusion::storage {

class Database;

struct Migration {
    int version = 0;
    QString name;
    QString sql;
};

inline constexpr auto kMigrationTable = "schema_migrations";

// Loads the migrations embedded in the application resources, ordered by version.
[[nodiscard]] core::Result<std::vector<Migration>> loadBuiltInMigrations();

// Splits a SQL script into statements. Removes '--' comments.
// Limitation: does not understand ';' or '--' inside string literals or triggers.
[[nodiscard]] QStringList splitSqlStatements(const QString& script);

// True if the database has been initialized by Fusion Live Studio (has the migration table).
[[nodiscard]] core::Result<bool> isManagedDatabase(const Database& database);

// Highest applied migration version, 0 if none.
[[nodiscard]] core::Result<int> currentSchemaVersion(Database& database);

// Applies all migrations newer than the current schema version, each in its own
// transaction. Fails with UnsupportedVersion if the database is newer than the newest
// known migration.
core::Result<void> applyMigrations(Database& database, const std::vector<Migration>& migrations);

} // namespace fusion::storage
