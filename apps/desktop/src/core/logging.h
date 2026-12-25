#pragma once

#include "core/result.h"

#include <QLoggingCategory>
#include <QString>

namespace fusion {

Q_DECLARE_LOGGING_CATEGORY(lcCore)
Q_DECLARE_LOGGING_CATEGORY(lcStorage)
Q_DECLARE_LOGGING_CATEGORY(lcApplication)
Q_DECLARE_LOGGING_CATEGORY(lcUi)
Q_DECLARE_LOGGING_CATEGORY(lcInputs)
Q_DECLARE_LOGGING_CATEGORY(lcMedia)
Q_DECLARE_LOGGING_CATEGORY(lcSwitcher)
Q_DECLARE_LOGGING_CATEGORY(lcScenes)
Q_DECLARE_LOGGING_CATEGORY(lcAudio)
// Streaming and recording.
Q_DECLARE_LOGGING_CATEGORY(lcOutput)
// PTZ camera control.
Q_DECLARE_LOGGING_CATEGORY(lcPtz)
// MIDI controllers.
Q_DECLARE_LOGGING_CATEGORY(lcMidi)
// Remote guests (guest server and calls).
Q_DECLARE_LOGGING_CATEGORY(lcGuest)

} // namespace fusion

namespace fusion::core::logging {

struct LoggingOptions {
    // Directory for log files. Empty disables file logging.
    QString logDirectory;
    bool writeToConsole = true;
    // Oldest log files beyond this count are deleted at startup.
    int maxLogFiles = 20;
};

// Installs the application message handler. Safe to call again to reconfigure.
[[nodiscard]] Result<void> initialize(const LoggingOptions& options);

// Restores the previous message handler and closes the log file.
void shutdown();

// Path of the current log file, or empty if file logging is disabled.
[[nodiscard]] QString currentLogFilePath();

// Removes secrets (stream keys, passwords, tokens) from a log message.
// Stream keys must never appear in logs (FEATURES.md, Streaming Engine).
[[nodiscard]] QString redactSecrets(const QString& message);

} // namespace fusion::core::logging
