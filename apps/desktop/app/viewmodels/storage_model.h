#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <cstdint>
#include <functional>

namespace fusion::ui {

// Cache and log files of the application, for the Cache and Logs dialog (user request,
// 2026-12-14): their size, and removing them by hand. Nothing of a project, recording or
// setting is ever removed here.
class StorageModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("StorageModel is provided by the application.")
    // Converted presentations and downloaded fonts.
    Q_PROPERTY(QString cacheSize READ cacheSize NOTIFY changed)
    Q_PROPERTY(int cacheFiles READ cacheFiles NOTIFY changed)
    // Whether this build has a cache at all (presentations need Qt PDF and Qt WebEngine).
    Q_PROPERTY(bool hasCache READ hasCache CONSTANT)
    Q_PROPERTY(QString logsSize READ logsSize NOTIFY changed)
    Q_PROPERTY(int logFiles READ logFiles NOTIFY changed)
    // Log files of earlier sessions (the one of this session is kept).
    Q_PROPERTY(int oldLogFiles READ oldLogFiles NOTIFY changed)

public:
    struct Cache {
        QStringList folders;
        // Removes what is not in use; false when it cannot now (a conversion runs).
        std::function<bool()> clear;
    };

    StorageModel(Cache cache, QString logFile, QObject* parent = nullptr);

    [[nodiscard]] QString cacheSize() const;
    [[nodiscard]] int cacheFiles() const { return m_cacheFiles; }
    [[nodiscard]] bool hasCache() const { return !m_cache.folders.isEmpty(); }
    [[nodiscard]] QString logsSize() const;
    [[nodiscard]] int logFiles() const { return m_logFiles; }
    [[nodiscard]] int oldLogFiles() const { return m_logFiles > 0 && !m_logFile.isEmpty() ? m_logFiles - 1 : m_logFiles; }

    // Measures the folders again (when the dialog opens).
    Q_INVOKABLE void refresh();
    // Removes the cache; false (with errorOccurred) while a presentation is being converted.
    Q_INVOKABLE bool clearCache();
    // Removes the log files of earlier sessions.
    Q_INVOKABLE void deleteOldLogs();
    // Opens the folder of the log files in the file manager (Finder, Explorer).
    Q_INVOKABLE void openLogsFolder();

signals:
    void changed();
    void errorOccurred(const QString& message);

private:
    [[nodiscard]] QString logsFolder() const;

    Cache m_cache;
    QString m_logFile;
    std::uint64_t m_cacheBytes = 0;
    int m_cacheFiles = 0;
    std::uint64_t m_logBytes = 0;
    int m_logFiles = 0;
};

} // namespace fusion::ui
