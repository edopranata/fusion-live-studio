# Installs build dependencies on Windows (CI, or a developer's PC).
# Qt comes from the official Qt archives via aqtinstall (MIT); GStreamer from its official
# MSVC installer (runtime and development files); pkg-config comes with GStreamer and Ninja
# with Visual Studio, else they come from Chocolatey or winget. Needs Python 3; the GStreamer
# installer asks for administrator rights.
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

# Downloads go to the runner's temporary folder on CI, else to the user's.
$tempDir = if ($env:RUNNER_TEMP) { $env:RUNNER_TEMP } else { $env:TEMP }

# Qt (MSVC 2022, 64-bit) with Qt Multimedia, Qt WebEngine (browser and text inputs, and the
# built-in presentation converter; needs Qt Positioning and Qt WebChannel) and Qt PDF
# (document inputs).
if (Test-Path "$QtRoot\$QtVersion\msvc2022_64\bin\Qt6WebEngineCore.dll") {
    Write-Host "Qt $QtVersion already present in $QtRoot (cache hit)"
} else {
    python -m pip install --quiet --no-warn-script-location aqtinstall
    if ($LASTEXITCODE -ne 0) { throw "pip install aqtinstall failed" }
    # aqtinstall writes aqtinstall.log into the current folder: keep it out of the repository.
    Push-Location $tempDir
    try {
        python -m aqt install-qt windows desktop $QtVersion win64_msvc2022_64 `
            -m qtmultimedia qtwebengine qtpositioning qtwebchannel qtpdf --outputdir $QtRoot
        if ($LASTEXITCODE -ne 0) { throw "aqtinstall failed" }
    } finally {
        Pop-Location
    }
}

# GStreamer: since 1.28 one Inno Setup installer; /TYPE=devel = runtime and headers.
if (Test-Path "$GstRoot\bin\gst-inspect-1.0.exe") {
    Write-Host "GStreamer already present in $GstRoot (cache hit)"
} else {
    $installer = Join-Path $tempDir "gstreamer-$GstVersion.exe"
    $url = "https://gstreamer.freedesktop.org/data/pkg/windows/$GstVersion/msvc/gstreamer-1.0-msvc-x86_64-$GstVersion.exe"
    Write-Host "Downloading $url"
    Invoke-WebRequest -Uri $url -OutFile $installer
    $process = Start-Process -FilePath $installer -Wait -PassThru -ArgumentList `
        "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/ALLUSERS", "/TYPE=devel", "/DIR=$GstRoot"
    if ($process.ExitCode -ne 0) { throw "GStreamer installer failed: $($process.ExitCode)" }
    if (-not (Test-Path "$GstRoot\bin\gst-inspect-1.0.exe")) { throw "GStreamer not found in $GstRoot after installing" }
}

# pkg-config (CMake finds GStreamer with it) and Ninja (the CMake presets use it). Visual
# Studio's C++ tools bring Ninja: it is on the PATH of the developer shell used for building.
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$visualStudioNinja = $null
if (Test-Path $vswhere) {
    $visualStudioNinja = & $vswhere -latest -products * -find "Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe" |
        Select-Object -First 1
}
$tools = @(
    @{ Command = "pkg-config"; Choco = "pkgconfiglite"; Winget = "bloodrock.pkg-config-lite"; VisualStudio = $null },
    @{ Command = "ninja"; Choco = "ninja"; Winget = "Ninja-build.Ninja"; VisualStudio = $visualStudioNinja }
)
foreach ($tool in $tools) {
    if (Get-Command $tool.Command -ErrorAction SilentlyContinue) {
        Write-Host "$($tool.Command) found"
    } elseif (Test-Path "$GstRoot\bin\$($tool.Command).exe") {
        Write-Host "$($tool.Command) comes with GStreamer"
    } elseif ($tool.VisualStudio) {
        Write-Host "$($tool.Command) comes with Visual Studio (in its developer shell)"
    } elseif (Get-Command choco -ErrorAction SilentlyContinue) {
        choco install $tool.Choco -y --no-progress
        if ($LASTEXITCODE -ne 0) { throw "choco install $($tool.Choco) failed" }
    } elseif (Get-Command winget -ErrorAction SilentlyContinue) {
        winget install --id $tool.Winget -e --accept-source-agreements --accept-package-agreements
        if ($LASTEXITCODE -ne 0) { throw "winget install $($tool.Winget) failed" }
    } else {
        throw "$($tool.Command) not found: install it (Chocolatey or winget), then run this script again"
    }
}
