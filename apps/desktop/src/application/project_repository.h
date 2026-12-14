#pragma once

#include "application/project.h"
#include "core/result.h"

namespace fusion::storage {
class Database;
}

namespace fusion::application {

// Maps Project to and from the `projects` table. A project file holds exactly one row.
[[nodiscard]] core::Result<void> insertProject(storage::Database& database, const Project& project);
[[nodiscard]] core::Result<void> updateProject(storage::Database& database, const Project& project);
[[nodiscard]] core::Result<Project> loadProject(storage::Database& database);

} // namespace fusion::application
