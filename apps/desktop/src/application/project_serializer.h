#pragma once

#include "application/project.h"
#include "core/result.h"

#include <QJsonObject>
#include <QString>

namespace fusion::application {

inline constexpr auto kProjectJsonFormat = "fusion-live-studio-project";
inline constexpr int kProjectJsonFormatVersion = 1;

// Portable JSON representation of a project configuration (see DATABASE_SCHEMA.md).
// Only sections backed by implemented features are written.
[[nodiscard]] QJsonObject projectToJson(const Project& project);

// Reads and validates project settings from the JSON representation.
// "frame_rate" {numerator, denominator} is preferred; an integer "fps" is accepted.
[[nodiscard]] core::Result<ProjectSettings> projectSettingsFromJson(const QJsonObject& root);

// Writes the JSON representation atomically.
[[nodiscard]] core::Result<void> exportProjectJson(const Project& project, const QString& filePath);

} // namespace fusion::application
