# Installs build dependencies on Windows (CI, or a developer's PC).
# Qt comes from the official Qt archives via aqtinstall (MIT); GStreamer from its official
# MSVC installer (runtime and development files); pkg-config and Ninja from Chocolatey when
# they are missing. Needs Python 3 and, for Chocolatey, an administrator shell.
#
# Usage: scripts/ci/windows_install_deps.ps1 [-QtVersion 6.8.3] [-QtRoot C:\Qt]
#                                            [-GstVersion 1.28.9] [-GstRoot C:\gstreamer\1.0\msvc_x86_64]
param(
    [string]$QtVersion = "6.8.3",
    [string]$QtRoot = "C:\Qt",
    [string]$GstVersion = "1.28.9",
    [string]$GstRoot = "C:\gstreamer\1.0\msvc_x86_64"
)
$ErrorActionPreference = "Stop"

# Qt (MSVC 2022, 64-bit) with Qt Multimedia, Qt WebEngine (browser and text inputs, and the
# built-in presentation converter; needs Qt Positioning and Qt WebChannel) and Qt PDF
# (document inputs).
if (Test-Path "$QtRoot\$QtVersion\msvc2022_64\bin\Qt6WebEngineCore.dll") {
    Write-Host "Qt $QtVersion already present in $QtRoot (cache hit)"
} else {
    python -m pip install --quiet aqtinstall
    python -m aqt install-qt windows desktop $QtVersion win64_msvc2022_64 `
        -m qtmultimedia qtwebengine qtpositioning qtwebchannel qtpdf --outputdir $QtRoot
    if ($LASTEXITCODE -ne 0) { throw "aqtinstall failed" }
}

# GStreamer: since 1.28 one Inno Setup installer; /TYPE=devel = runtime and headers.
if (Test-Path "$GstRoot\bin\gst-inspect-1.0.exe") {
    Write-Host "GStreamer already present in $GstRoot (cache hit)"
} else {
    $installer = Join-Path $env:RUNNER_TEMP "gstreamer-$GstVersion.exe"
    if (-not $env:RUNNER_TEMP) { $installer = Join-Path $env:TEMP "gstreamer-$GstVersion.exe" }
    $url = "https://gstreamer.freedesktop.org/data/pkg/windows/$GstVersion/msvc/gstreamer-1.0-msvc-x86_64-$GstVersion.exe"
    Write-Host "Downloading $url"
    Invoke-WebRequest -Uri $url -OutFile $installer
    $process = Start-Process -FilePath $installer -Wait -PassThru -ArgumentList `
        "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/ALLUSERS", "/TYPE=devel", "/DIR=$GstRoot"
    if ($process.ExitCode -ne 0) { throw "GStreamer installer failed: $($process.ExitCode)" }
    if (-not (Test-Path "$GstRoot\bin\gst-inspect-1.0.exe")) { throw "GStreamer not found in $GstRoot after installing" }
}

# pkg-config (CMake finds GStreamer with it) and Ninja (the CMake presets use it).
foreach ($tool in @(@{ Command = "pkg-config"; Package = "pkgconfiglite" }, @{ Command = "ninja"; Package = "ninja" })) {
    if (Get-Command $tool.Command -ErrorAction SilentlyContinue) {
        Write-Host "$($tool.Command) found"
    } elseif (Test-Path "$GstRoot\bin\$($tool.Command).exe") {
        Write-Host "$($tool.Command) comes with GStreamer"
    } else {
        choco install $tool.Package -y --no-progress
        if ($LASTEXITCODE -ne 0) { throw "choco install $($tool.Package) failed" }
    }
}
