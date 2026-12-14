#pragma once

#include <QString>

namespace fusion::core {

enum class ErrorSeverity {
    Info,
    Warning,
    Error,
    Critical,
};

enum class ErrorCode {
    Unknown,
    InvalidArgument,
    NotFound,
    AlreadyExists,
    IoError,
    InvalidData,
    DatabaseError,
    MigrationFailed,
    UnsupportedVersion,
    NoActiveProject,
};

// Structured error as required by CODING_STANDARDS.md: code, module, description,
// severity and an optional recovery suggestion.
struct Error {
    ErrorCode code = ErrorCode::Unknown;
    QString module;
    QString description;
    ErrorSeverity severity = ErrorSeverity::Error;
    QString recoverySuggestion;

    // Human-readable single-line representation, suitable for logs.
    [[nodiscard]] QString toString() const;
    // Message suitable for showing to the user (description plus recovery suggestion).
    [[nodiscard]] QString userMessage() const;
};

[[nodiscard]] QString errorCodeName(ErrorCode code);
[[nodiscard]] QString errorSeverityName(ErrorSeverity severity);

[[nodiscard]] Error makeError(ErrorCode code, QString module, QString description,
                              QString recoverySuggestion = {},
                              ErrorSeverity severity = ErrorSeverity::Error);

} // namespace fusion::core
