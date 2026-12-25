# Configures, builds and tests on Windows with MSVC. Run from a shell that has the MSVC
# environment (x64 Native Tools prompt, or scripts/ci/windows_msvc_env.ps1 on CI).
#
# Usage: scripts/ci/windows_build_and_test.ps1 [-QtVersion 6.8.3] [-QtRoot C:\Qt]
#                                              [-GstRoot C:\gstreamer\1.0\msvc_x86_64]
#                                              [-ExcludeTests <ctest -E regex>]
param(
    [string]$QtVersion = "6.8.3",
    [string]$QtRoot = "C:\Qt",
    [string]$GstRoot = "C:\gstreamer\1.0\msvc_x86_64",
    [string]$WarningsAsErrors = "OFF",
    [string]$ExcludeTests = ""   # ctest -E regular expression (tests the machine cannot run)
)
$ErrorActionPreference = "Stop"

$qt = "$QtRoot\$QtVersion\msvc2022_64"
if (-not (Test-Path "$qt\bin")) { throw "Qt $QtVersion not found in $qt; run windows_install_deps.ps1 first" }
if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) { throw "cl.exe not found: run from an MSVC developer shell" }

# GStreamer's DLLs and tools, and Qt's, for the build steps and the tests.
$env:PATH = "$GstRoot\bin;$qt\bin;$env:PATH"
$env:PKG_CONFIG_PATH = "$GstRoot\lib\pkgconfig"

# QtKeychain is built from source against this Qt (Windows Credential Manager).
cmake --preset debug "-DCMAKE_PREFIX_PATH=$qt" "-DFUSION_WARNINGS_AS_ERRORS=$WarningsAsErrors" `
    -DFUSION_FETCH_QTKEYCHAIN=ON
if ($LASTEXITCODE -ne 0) { throw "configure failed" }
# -k 0: report every file that fails, not only the first.
cmake --build --preset debug -- -k 0
if ($LASTEXITCODE -ne 0) { throw "build failed" }

# No display on CI: render offscreen.
$env:QT_QPA_PLATFORM = "offscreen"
# A failed test runs once more: on the shared runners a test that waits for a picture can
# miss its time limit now and then. A test that fails twice still fails the job.
if ($ExcludeTests) {
    ctest --preset debug --repeat until-pass:2 -E $ExcludeTests
} else {
    ctest --preset debug --repeat until-pass:2
}
if ($LASTEXITCODE -ne 0) { throw "tests failed" }
