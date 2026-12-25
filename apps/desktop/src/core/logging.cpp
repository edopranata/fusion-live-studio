#include "core/logging.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMutex>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QThread>

#include <cstdio>
#include <memory>

namespace fusion {

Q_LOGGING_CATEGORY(lcCore, "fusion.core")
Q_LOGGING_CATEGORY(lcStorage, "fusion.storage")
Q_LOGGING_CATEGORY(lcApplication, "fusion.application")
Q_LOGGING_CATEGORY(lcUi, "fusion.ui")
Q_LOGGING_CATEGORY(lcInputs, "fusion.inputs")
Q_LOGGING_CATEGORY(lcMedia, "fusion.media")
Q_LOGGING_CATEGORY(lcSwitcher, "fusion.switcher")
Q_LOGGING_CATEGORY(lcScenes, "fusion.scenes")
Q_LOGGING_CATEGORY(lcAudio, "fusion.audio")
Q_LOGGING_CATEGORY(lcOutput, "fusion.output")
Q_LOGGING_CATEGORY(lcPtz, "fusion.ptz")
Q_LOGGING_CATEGORY(lcMidi, "fusion.midi")
Q_LOGGING_CATEGORY(lcGuest, "fusion.guest")

} // namespace fusion

namespace fusion::core::logging {

namespace {

constexpr auto kModule = "core.logging";

struct LogState {
    QMutex mutex;
    std::unique_ptr<QFile> file;
    bool writeToConsole = true;
    bool installed = false;
    QtMessageHandler previousHandler = nullptr;
};

LogState& state()
{
    static LogState instance;
    return instance;
}

const char* levelName(QtMsgType type)
{
    switch (type) {
    case QtDebugMsg:
        return "debug";
    case QtInfoMsg:
        return "info";
    case QtWarningMsg:
        return "warning";
    case QtCriticalMsg:
        return "critical";
    case QtFatalMsg:
        return "fatal";
    }
    return "unknown";
}

void messageHandler(QtMsgType type, const QMessageLogContext& context, const QString& message)
{
    const QString line =
        QStringLiteral("%1 [%2] %3 (thread %4): %5\n")
            .arg(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs),
                 QLatin1String(levelName(type)),
                 QLatin1String(context.category ? context.category : "default"),
                 QString::number(reinterpret_cast<quintptr>(QThread::currentThreadId()), 16),
                 redactSecrets(message));
    const QByteArray bytes = line.toUtf8();

    LogState& s = state();
    QMutexLocker lock(&s.mutex);
    if (s.writeToConsole) {
        std::fwrite(bytes.constData(), 1, static_cast<std::size_t>(bytes.size()), stderr);
        std::fflush(stderr);
    }
    if (s.file) {
        s.file->write(bytes);
        s.file->flush();
    }
}

void pruneOldLogs(const QDir& directory, int maxFiles)
{
    if (maxFiles <= 0) {
        return;
    }
    const QFileInfoList files = directory.entryInfoList({QStringLiteral("fusion-*.log")},
                                                        QDir::Files, QDir::Time);
    for (qsizetype i = maxFiles; i < files.size(); ++i) {
        QFile::remove(files.at(i).absoluteFilePath());
    }
}

} // namespace

Result<void> initialize(const LoggingOptions& options)
{
    LogState& s = state();
    {
        QMutexLocker lock(&s.mutex);
        s.writeToConsole = options.writeToConsole;
        s.file.reset();

        if (!options.logDirectory.isEmpty()) {
            QDir directory(options.logDirectory);
            if (!directory.mkpath(QStringLiteral("."))) {
                return makeError(ErrorCode::IoError, kModule,
                                 QStringLiteral("Cannot create log directory '%1'.")
                                     .arg(options.logDirectory),
                                 QStringLiteral("Check that the directory is writable."));
            }
            // Prune before creating the new file so the current session's log is never removed.
            pruneOldLogs(directory, options.maxLogFiles - 1);

            const QString fileName =
                QStringLiteral("fusion-%1.log")
                    .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")));
            auto file = std::make_unique<QFile>(directory.filePath(fileName));
            if (!file->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
                return makeError(ErrorCode::IoError, kModule,
                                 QStringLiteral("Cannot open log file '%1': %2")
                                     .arg(file->fileName(), file->errorString()),
                                 QStringLiteral("Check that the log directory is writable."));
            }
            s.file = std::move(file);
        }

        if (!s.installed) {
            s.previousHandler = qInstallMessageHandler(&messageHandler);
            s.installed = true;
        }
    }

    qCInfo(lcCore) << "Logging initialized; log file:" << currentLogFilePath();
    return {};
}

void shutdown()
{
    LogState& s = state();
    QMutexLocker lock(&s.mutex);
    if (s.installed) {
        qInstallMessageHandler(s.previousHandler);
        s.previousHandler = nullptr;
        s.installed = false;
    }
    s.file.reset();
}

QString currentLogFilePath()
{
    LogState& s = state();
    QMutexLocker lock(&s.mutex);
    return s.file ? s.file->fileName() : QString();
}

QString redactSecrets(const QString& message)
{
    // thread_local: the handler may be called from any thread.
    thread_local const QRegularExpression keyValue(
        QStringLiteral(R"((stream[_ -]?key|streamid|passphrase|password|passwd|secret|token|api[_-]?key)(\s*[=:]\s*)("[^"]*"|'[^']*'|[^\s,;&]+))"),
        QRegularExpression::CaseInsensitiveOption);
    // RTMP(S) URLs carry the stream key as the path segment after the application name.
    thread_local const QRegularExpression rtmpUrl(
        QStringLiteral(R"((rtmps?://[^\s/]+/[^\s/]+/)([^\s]+))"),
        QRegularExpression::CaseInsensitiveOption);

    QString result = message;
    result.replace(keyValue, QStringLiteral("\\1\\2<redacted>"));
    result.replace(rtmpUrl, QStringLiteral("\\1<redacted>"));
    return result;
}

} // namespace fusion::core::logging
