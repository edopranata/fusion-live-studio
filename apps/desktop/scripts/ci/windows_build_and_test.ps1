# Configures, builds and tests on Windows with MSVC. Run from a shell that has the MSVC
# environment (x64 Native Tools prompt, or ilammy/msvc-dev-cmd on CI).
#
# Usage: scripts/ci/windows_build_and_test.ps1 [-QtVersion 6.8.3] [-QtRoot C:\Qt]
#                                              [-GstRoot C:\gstreamer\1.0\msvc_x86_64]
param(
    [string]$QtVersion = "6.8.3",
    [string]$QtRoot = "C:\Qt",
    [string]$GstRoot = "C:\gstreamer\1.0\msvc_x86_64",
    [string]$WarningsAsErrors = "OFF"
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
# The CI virtual machine has no GPU: Chromium (Qt WebEngine) cannot create its GPU context
# there and draws web pages without transparency. SwiftShader, Chromium's software GPU,
# keeps it. A PC with a graphics card does not need this.
if (-not $env:QTWEBENGINE_CHROMIUM_FLAGS) {
    $env:QTWEBENGINE_CHROMIUM_FLAGS = "--use-gl=angle --use-angle=swiftshader --enable-unsafe-swiftshader"
}
ctest --preset debug
if ($LASTEXITCODE -ne 0) { throw "tests failed" }
