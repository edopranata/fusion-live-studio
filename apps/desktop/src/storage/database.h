#pragma once

#include "core/result.h"

#include <QSqlDatabase>
#include <QString>

#include <functional>
#include <memory>

class QSqlError;

namespace fusion::storage {

enum class OpenMode {
    OpenExisting, // Fail if the file does not exist.
    CreateNew,    // Fail if the file already exists.
};

// RAII owner of one SQLite connection (Qt SQL, QSQLITE driver).
// A Database must be used only from the thread that opened it.
class Database {
public:
    [[nodiscard]] static core::Result<std::unique_ptr<Database>> open(const QString& filePath,
                                                                      OpenMode mode);
    ~Database();

    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;
    Database(Database&&) = delete;
    Database& operator=(Database&&) = delete;

    [[nodiscard]] QSqlDatabase connection() const;
    [[nodiscard]] const QString& filePath() const { return m_filePath; }

    // Executes a single statement without results.
    core::Result<void> exec(const QString& sql);
    [[nodiscard]] core::Result<bool> tableExists(const QString& tableName) const;

    // Runs work inside a transaction; commits on success, rolls back on error.
    core::Result<void> runInTransaction(const std::function<core::Result<void>()>& work);

private:
    Database(QString connectionName, QString filePath);

    QString m_connectionName;
    QString m_filePath;
};

[[nodiscard]] core::Error makeDatabaseError(const QString& description, const QSqlError& sqlError);

} // namespace fusion::storage
