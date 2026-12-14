# Coding Standards

## General

- Modern C++20; RAII; smart pointers; no raw owning pointers (Qt parent/child ownership
  for `QObject`s is allowed).
- `const` correctness; `[[nodiscard]]` on functions whose result must be checked.
- Prefer composition and explicit interfaces over inheritance.
- No global mutable state. The logging state is the one documented exception (it backs
  the process-wide Qt message handler).
- Format with the repository `.clang-format` (LLVM-based, 4 spaces, 100 columns).

## Naming

| Element | Convention | Example |
|---|---|---|
| Classes / structs | PascalCase | `ProjectManager` |
| Functions, variables | camelCase | `saveProjectAs`, `filePath` |
| Member variables | `m_` + camelCase | `m_filePath` |
| Constants | kPascalCase | `kMaxRecentProjects` |
| Namespaces | lowercase | `fusion::application` |
| Files | snake_case | `project_manager.cpp` |
| QML components | PascalCase | `MonitorView.qml` |
| Logging categories | `lc` + Module | `lcStorage` (`fusion.storage`) |

## Errors

- Fallible functions return `core::Result<T>` / `core::Result<void>`.
- Errors carry code, module (`layer.component`, e.g. `storage.database`), description,
  severity and, where possible, a recovery suggestion written for the user.
- Never ignore errors silently. Log at the point where an error is handled, not at every
  level it passes through.
- Never log secrets (stream keys, passwords, tokens).

## Architecture

- No multimedia processing, SQL or file access in QML.
- No GStreamer pipeline construction in UI code.
- Services are passed explicitly (constructor injection); view models receive references.
- No circular dependencies between modules; keep each library independently testable.

## Performance (applies from M2 on)

Never block the UI thread; avoid unnecessary buffer copies; reuse buffers where safe; use
bounded queues; monitor latency, dropped frames, memory and GPU use; no allocation or
blocking in real-time audio callbacks.

## Compiler warnings

Targets use `fusion_set_warnings()` (`-Wall -Wextra -Wpedantic -Wshadow
-Wnon-virtual-dtor -Woverloaded-virtual`, `/W4` on MSVC). Code must build without
warnings; CI builds with `FUSION_WARNINGS_AS_ERRORS=ON`.
