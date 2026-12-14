#include "storage/migrations.h"

#include "core/logging.h"
#include "storage/database.h"

#include <QDateTime>
#include <QFile>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>

namespace fusion::storage {

using core::ErrorCode;
using core::makeError;
using core::Result;

namespace {

constexpr auto kModule = "storage.migrations";

struct BuiltInMigration {
    int version;
    const char* name;
    const char* resourcePath;
};

constexpr BuiltInMigration kBuiltInMigrations[] = {
    {1, "initial_schema", ":/database/migrations/0001_initial_schema.sql"},
    {2, "inputs", ":/database/migrations/0002_inputs.sql"},
    {3, "transition", ":/database/migrations/0003_transition.sql"},
    {4, "scenes", ":/database/migrations/0004_scenes.sql"},
    {5, "audio", ":/database/migrations/0005_audio.sql"},
    {6, "outputs", ":/database/migrations/0006_outputs.sql"},
    {7, "recording_conversion", ":/database/migrations/0007_recording_conversion.sql"},
    {8, "audio_routing", ":/database/migrations/0008_audio_routing.sql"},
    {9, "ptz_cameras", ":/database/migrations/0009_ptz_cameras.sql"},
    {10, "stream_destinations", ":/database/migrations/0010_stream_destinations.sql"},
    {11, "input_groups", ":/database/migrations/0011_input_groups.sql"},
    {12, "program_layers", ":/database/migrations/0012_program_layers.sql"},
};

Result<void> ensureMigrationTable(Database& database)
{
    return database.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS %1 ("
                                        "version INTEGER PRIMARY KEY NOT NULL, "
                                        "name TEXT NOT NULL, "
                                        "applied_at TEXT NOT NULL)")
                             .arg(QLatin1String(kMigrationTable)));
}

Result<void> recordMigration(Database& database, const Migration& migration)
{
    QSqlQuery query(database.connection());
    query.prepare(QStringLiteral("INSERT INTO %1 (version, name, applied_at) VALUES (?, ?, ?)")
                      .arg(QLatin1String(kMigrationTable)));
    query.addBindValue(migration.version);
    query.addBindValue(migration.name);
    query.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    if (!query.exec()) {
        return makeDatabaseError(QStringLiteral("Cannot record migration %1").arg(migration.version),
                                 query.lastError());
    }
    return {};
}

} // namespace

Result<std::vector<Migration>> loadBuiltInMigrations()
{
    std::vector<Migration> migrations;
    for (const BuiltInMigration& builtIn : kBuiltInMigrations) {
        QFile file(QString::fromLatin1(builtIn.resourcePath));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            return makeError(ErrorCode::IoError, kModule,
                             QStringLiteral("Cannot load embedded migration '%1'.")
                                 .arg(file.fileName()),
                             QStringLiteral("The application build is incomplete; rebuild it."),
                             core::ErrorSeverity::Critical);
        }
        migrations.push_back(Migration{builtIn.version, QString::fromLatin1(builtIn.name),
                                       QString::fromUtf8(file.readAll())});
    }
    return migrations;
}

QStringList splitSqlStatements(const QString& script)
{
    static const QRegularExpression lineComment(QStringLiteral("--[^\\n]*"));
    QString withoutComments = script;
    withoutComments.remove(lineComment);

    QStringList statements;
    for (const QString& part : withoutComments.split(QLatin1Char(';'))) {
        const QString statement = part.trimmed();
        if (!statement.isEmpty()) {
            statements.append(statement);
        }
    }
    return statements;
}

Result<bool> isManagedDatabase(const Database& database)
{
    return database.tableExists(QLatin1String(kMigrationTable));
}

Result<int> currentSchemaVersion(Database& database)
{
    if (auto ensured = ensureMigrationTable(database); !ensured) {
        return ensured.error();
    }
    QSqlQuery query(database.connection());
    if (!query.exec(QStringLiteral("SELECT COALESCE(MAX(version), 0) FROM %1")
                        .arg(QLatin1String(kMigrationTable))) ||
        !query.next()) {
        return makeDatabaseError(QStringLiteral("Cannot read schema version"), query.lastError());
    }
    return query.value(0).toInt();
}

Result<void> applyMigrations(Database& database, const std::vector<Migration>& migrations)
{
    int previousVersion = 0;
    for (const Migration& migration : migrations) {
        if (migration.version <= previousVersion) {
            return makeError(ErrorCode::InvalidArgument, kModule,
                             QStringLiteral("Migrations must have strictly increasing versions "
                                            "(found %1 after %2).")
                                 .arg(migration.version)
                                 .arg(previousVersion));
        }
        previousVersion = migration.version;
    }
    const int latestVersion = previousVersion;

    auto current = currentSchemaVersion(database);
    if (!current) {
        return current.error();
    }
    if (current.value() > latestVersion) {
        return makeError(ErrorCode::UnsupportedVersion, kModule,
                         QStringLiteral("The file uses schema version %1, but this version of the "
                                        "application supports up to version %2.")
                             .arg(current.value())
                             .arg(latestVersion),
                         QStringLiteral("Open the file with a newer version of Fusion Live "
                                        "Studio."));
    }

    for (const Migration& migration : migrations) {
        if (migration.version <= current.value()) {
            continue;
        }
        auto applied = database.runInTransaction([&]() -> Result<void> {
            for (const QString& statement : splitSqlStatements(migration.sql)) {
                if (auto result = database.exec(statement); !result) {
                    return result;
                }
            }
            return recordMigration(database, migration);
        });
        if (!applied) {
            return makeError(ErrorCode::MigrationFailed, kModule,
                             QStringLiteral("Migration %1 (%2) failed: %3")
                                 .arg(migration.version)
                                 .arg(migration.name, applied.error().description));
        }
        qCInfo(lcStorage) << "Applied migration" << migration.version << migration.name << "to"
                          << database.filePath();
    }
    return {};
}

} // namespace fusion::storage
