#include "core/error.h"

#include <utility>

namespace fusion::core {

QString errorCodeName(ErrorCode code)
{
    switch (code) {
    case ErrorCode::Unknown:
        return QStringLiteral("Unknown");
    case ErrorCode::InvalidArgument:
        return QStringLiteral("InvalidArgument");
    case ErrorCode::NotFound:
        return QStringLiteral("NotFound");
    case ErrorCode::AlreadyExists:
        return QStringLiteral("AlreadyExists");
    case ErrorCode::IoError:
        return QStringLiteral("IoError");
    case ErrorCode::InvalidData:
        return QStringLiteral("InvalidData");
    case ErrorCode::DatabaseError:
        return QStringLiteral("DatabaseError");
    case ErrorCode::MigrationFailed:
        return QStringLiteral("MigrationFailed");
    case ErrorCode::UnsupportedVersion:
        return QStringLiteral("UnsupportedVersion");
    case ErrorCode::NoActiveProject:
        return QStringLiteral("NoActiveProject");
    }
    return QStringLiteral("Unknown");
}

QString errorSeverityName(ErrorSeverity severity)
{
    switch (severity) {
    case ErrorSeverity::Info:
        return QStringLiteral("info");
    case ErrorSeverity::Warning:
        return QStringLiteral("warning");
    case ErrorSeverity::Error:
        return QStringLiteral("error");
    case ErrorSeverity::Critical:
        return QStringLiteral("critical");
    }
    return QStringLiteral("error");
}

QString Error::toString() const
{
    QString text = QStringLiteral("[%1] %2/%3: %4")
                       .arg(errorSeverityName(severity), module, errorCodeName(code), description);
    if (!recoverySuggestion.isEmpty()) {
        text += QStringLiteral(" (suggestion: %1)").arg(recoverySuggestion);
    }
    return text;
}

QString Error::userMessage() const
{
    if (recoverySuggestion.isEmpty()) {
        return description;
    }
    return description + QStringLiteral("\n\n") + recoverySuggestion;
}

Error makeError(ErrorCode code, QString module, QString description, QString recoverySuggestion,
                ErrorSeverity severity)
{
    return Error{code, std::move(module), std::move(description), severity,
                 std::move(recoverySuggestion)};
}

} // namespace fusion::core
