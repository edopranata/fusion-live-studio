#include "storage/database.h"

#include "core/logging.h"

#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

#include <utility>

namespace fusion::storage {

using core::ErrorCode;
using core::makeError;
using core::Result;

namespace {

constexpr auto kModule = "storage.database";
constexpr auto kDriver = "QSQLITE";

} // namespace

core::Error makeDatabaseError(const QString& description, const QSqlError& sqlError)
{
    return makeError(ErrorCode::DatabaseError, kModule,
                     QStringLiteral("%1: %2").arg(description, sqlError.text()));
}

Database::Database(QString connectionName, QString filePath)
    : m_connectionName(std::move(connectionName)), m_filePath(std::move(filePath))
{
}

Database::~Database()
{
    {
        QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
        if (db.isOpen()) {
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(m_connectionName);
}

Result<std::unique_ptr<Database>> Database::open(const QString& filePath, OpenMode mode)
{
    if (filePath.isEmpty()) {
        return makeError(ErrorCode::InvalidArgument, kModule,
                         QStringLiteral("Database path is empty."));
    }

    const QFileInfo info(filePath);
    const QString absolutePath = info.absoluteFilePath();
    if (mode == OpenMode::OpenExisting && !info.exists()) {
        return makeError(ErrorCode::NotFound, kModule,
                         QStringLiteral("File '%1' does not exist.").arg(absolutePath),
                         QStringLiteral("Check the file path or choose another file."));
    }
    if (mode == OpenMode::CreateNew && info.exists()) {
        return makeError(ErrorCode::AlreadyExists, kModule,
                         QStringLiteral("File '%1' already exists.").arg(absolutePath));
    }
    if (mode == OpenMode::CreateNew && !info.absoluteDir().exists()) {
        return makeError(ErrorCode::NotFound, kModule,
                         QStringLiteral("Directory '%1' does not exist.").arg(info.absolutePath()));
    }
    if (!QSqlDatabase::isDriverAvailable(QString::fromLatin1(kDriver))) {
        return makeError(ErrorCode::DatabaseError, kModule,
                         QStringLiteral("The Qt SQLite driver (QSQLITE) is not available."),
                         QStringLiteral("Reinstall the application; the Qt SQL plugins are "
                                        "missing."),
                         core::ErrorSeverity::Critical);
    }

    const QString connectionName =
        QStringLiteral("fusion-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QString::fromLatin1(kDriver), connectionName);
        db.setDatabaseName(absolutePath);
        if (!db.open()) {
            const QSqlError error = db.lastError();
            db = QSqlDatabase();
            QSqlDatabase::removeDatabase(connectionName);
            return makeDatabaseError(QStringLiteral("Cannot open '%1'").arg(absolutePath), error);
        }
    }

    // From here on the destructor owns cleanup of the connection.
    std::unique_ptr<Database> database(new Database(connectionName, absolutePath));

    // SQLite opens lazily; the first read detects files that are not databases.
    if (auto check = database->tableExists(QStringLiteral("sqlite_master")); !check) {
        return makeError(ErrorCode::InvalidData, kModule,
                         QStringLiteral("'%1' is not a valid database file.").arg(absolutePath),
                         QStringLiteral("Choose a Fusion Live Studio project file (*.flsproj)."));
    }
    if (auto result = database->exec(QStringLiteral("PRAGMA foreign_keys = ON")); !result) {
        return result.error();
    }

    qCDebug(lcStorage) << "Opened database" << absolutePath;
    return database;
}

QSqlDatabase Database::connection() const
{
    return QSqlDatabase::database(m_connectionName, false);
}

Result<void> Database::exec(const QString& sql)
{
    QSqlQuery query(connection());
    if (!query.exec(sql)) {
        return makeDatabaseError(QStringLiteral("Statement failed (%1)").arg(sql.simplified()),
                                 query.lastError());
    }
    return {};
}

Result<bool> Database::tableExists(const QString& tableName) const
{
    QSqlQuery query(connection());
    // sqlite_master is always present; reading it also validates the file format.
    if (!query.prepare(QStringLiteral(
            "SELECT count(*) FROM sqlite_master WHERE type = 'table' AND name = ?"))) {
        return makeDatabaseError(QStringLiteral("Cannot inspect schema"), query.lastError());
    }
    query.addBindValue(tableName);
    if (!query.exec() || !query.next()) {
        return makeDatabaseError(QStringLiteral("Cannot inspect schema"), query.lastError());
    }
    return tableName == QStringLiteral("sqlite_master") || query.value(0).toInt() > 0;
}

Result<void> Database::runInTransaction(const std::function<Result<void>()>& work)
{
    QSqlDatabase db = connection();
    if (!db.transaction()) {
        return makeDatabaseError(QStringLiteral("Cannot begin transaction"), db.lastError());
    }
    Result<void> result = work();
    if (!result) {
        db.rollback();
        return result;
    }
    if (!db.commit()) {
        const QSqlError error = db.lastError();
        db.rollback();
        return makeDatabaseError(QStringLiteral("Cannot commit transaction"), error);
    }
    return {};
}

} // namespace fusion::storage
