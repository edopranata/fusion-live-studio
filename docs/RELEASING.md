# Branches, versions and releases

Decided with the user on 2026-12-14.

## Branches

- **`main`** always builds and passes CI. It holds the newest usable state.
- **Work branches** for each feature or fix, short-lived (hours to days):
  `feature/<topic>`, `fix/<topic>`, `refactor/<topic>`, `ci/<topic>`, `docs/<topic>`. The
  desktop CI (`.github/workflows/desktop.yml`) runs for every pull request that changes
  `apps/desktop/` (a newer push to it cancels the older run) and for every push to `main`.
- A work branch joins `main` through a **pull request** once CI is green. In the public
  repository, protect `main`: require a pull request and the CI checks (Settings › Branches).
- No `develop` or long-lived release branches. A `release/<x.y>` branch is made only if an
  older version must get fixes after a newer one is out.

## Versions

[Semantic Versioning](https://semver.org): `MAJOR.MINOR.PATCH`, written once, in
`project(... VERSION x.y.z)` of `apps/desktop/CMakeLists.txt` (the app, the package name and the release
check read it from there).

| Change | Version |
|---|---|
| Bug fixes only | PATCH: 0.1.0 → 0.1.1 |
| New features | MINOR: 0.1.1 → 0.2.0 |
| Incompatible change (e.g. project files older versions cannot open) | MAJOR (from 1.0 on) |

- **0.x** marks an early product: anything may still change. **1.0.0** comes when the app
  is stable on macOS and Windows and the project file format is kept compatible.
- **Pre-releases** carry a label: `0.2.0-alpha.1` (incomplete, for trying out) →
  `0.2.0-beta.1` (complete, for testers) → `0.2.0-rc.1` (candidate) → `0.2.0`.
- Tags are the application and the version: `desktop-v0.1.0`, `desktop-v0.2.0-beta.1`. The
  prefix names the application of the repository (`apps/desktop`); a later Android app
  gets its own (`android-v…`) and its own release workflow.

## Making a release

1. On `main`, with CI green:
   - `apps/desktop/CMakeLists.txt`: `VERSION` is the version to release (without label).
   - `docs/CHANGELOG.md`: rename `## [Unreleased]` to `## [x.y.z] - YYYY-MM-DD` (for a
     pre-release: `## [x.y.z-beta.1] - …`) and start a new empty `## [Unreleased]` above it.
   - Commit: `Release x.y.z`.
2. Tag and push:
   ```bash
   git tag -a desktop-v0.1.0 -m "Fusion Live Studio 0.1.0"
   git push origin desktop-v0.1.0
   ```
3. `.github/workflows/release.yml` checks that the tag matches `VERSION`, builds the macOS
   package (`apps/desktop/scripts/packaging/macos/package.sh`) and the Windows installer
   (`apps/desktop/scripts/packaging/windows/package.ps1`) in parallel, and publishes the
   GitHub release with:
   - the disk image and the Windows installer,
   - the version's section of the changelog,
   - the sources of the bundled GPL / LGPL / MPL parts with their exact versions
     (`apps/desktop/scripts/packaging/release_notes.py`), as their licenses require,
   - GitHub's own source archives of the tag (Fusion's source, GPL).

   0.x versions and labelled versions are marked as pre-releases.
4. Check the release page, download both packages and open them (macOS: the first start
   needs System Settings › Privacy & Security › *Open Anyway*; Windows: SmartScreen ›
   *More info › Run anyway*; see the README).

The package is built on GitHub's macOS runner, so it runs on the macOS version of that
runner and newer (a package built on the development Mac needs that Mac's macOS version;
see `docs/PACKAGING.md`). The Windows installer is built on GitHub's Windows Server 2022
runner and runs on Windows 10 (1809) and 11, x64.

To try a package before a release: a pull request that changes the packaging builds both
packages, and *Actions › Desktop release › Run workflow* builds them from any branch; the
run's page offers them as artifacts (kept 14 days) without publishing a release.

## Repository

One repository holds the application, its documentation and its website (`website/`).
The public repository starts as a new repository with an initial release of the current
version (decided 2026-12-14); this private one keeps the history.
