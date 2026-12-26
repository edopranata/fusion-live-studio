# Builds the release application and packages it as an installer for Windows (x64):
# apps/desktop/dist/FusionLiveStudio-<version>-Windows-x64-Setup.exe.
#
# The package carries Qt (windeployqt, with Qt WebEngine and Qt PDF), GStreamer with its
# plugins and plugin scanner, the GIO TLS module and CA certificates (RTMPS), and the
# Visual C++ runtime, so it runs on a PC without Qt or GStreamer installed. It is not
# signed: Windows SmartScreen asks once (More info > Run anyway). See docs/PACKAGING.md.
#
# Run from a shell with the MSVC environment (x64 Native Tools prompt, or
# scripts/ci/windows_msvc_env.ps1 on CI), after scripts/ci/windows_install_deps.ps1. Needs Inno Setup 6.
#
# Usage: scripts/packaging/windows/package.ps1 [-QtVersion 6.8.3] [-QtRoot C:\Qt]
#                                              [-GstRoot C:\gstreamer\1.0\msvc_x86_64] [-SkipBuild]
param(
    [string]$QtVersion = "6.8.3",
    [string]$QtRoot = "C:\Qt",
    [string]$GstRoot = "C:\gstreamer\1.0\msvc_x86_64",
    [switch]$SkipBuild
)
$ErrorActionPreference = "Stop"

$Root = (Resolve-Path "$PSScriptRoot\..\..\..").Path   # apps/desktop
$Repo = (Resolve-Path "$Root\..\..").Path              # repository root (licenses)
$Qt = "$QtRoot\$QtVersion\msvc2022_64"
$Version = (Select-String -Path "$Root\CMakeLists.txt" -Pattern '^\s*VERSION\s+([0-9.]+)' |
    Select-Object -First 1).Matches[0].Groups[1].Value
$Out = "$Root\dist"
$Stage = "$Out\work\Fusion Live Studio"
# Plugins left out: they need GTK, Python or GStreamer's own Qt build, which the package
# does not carry.
$ExcludedPlugins = @("gstgtk.dll", "gstgtk4.dll", "gstpython.dll", "gstqml6.dll", "gstqmlgl.dll")

function Step($text) { Write-Host "`n== $text" }

if (-not (Test-Path "$Qt\bin\windeployqt.exe")) { throw "Qt $QtVersion not found in $Qt" }
if (-not (Test-Path "$GstRoot\bin\gstreamer-1.0-0.dll")) { throw "GStreamer not found in $GstRoot" }
$env:PATH = "$GstRoot\bin;$Qt\bin;$env:PATH"
$env:PKG_CONFIG_PATH = "$GstRoot\lib\pkgconfig"

Push-Location $Root
try {
    if (-not $SkipBuild) {
        Step "Release build"
        if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) { throw "cl.exe not found: run from an MSVC developer shell" }
        cmake --preset release "-DCMAKE_PREFIX_PATH=$Qt" -DFUSION_BUILD_TESTS=OFF -DFUSION_FETCH_QTKEYCHAIN=ON
        if ($LASTEXITCODE -ne 0) { throw "configure failed" }
        cmake --build --preset release --target fusion_live_studio
        if ($LASTEXITCODE -ne 0) { throw "build failed" }
    }

    Step "Application folder"
    if (Test-Path "$Out\work") { Remove-Item -Recurse -Force "$Out\work" }
    New-Item -ItemType Directory -Force $Stage | Out-Null
    # Where the executable lands depends on the generator and Qt's project setup: look for it.
    $exe = Get-ChildItem -Recurse "$Root\build\release" -Filter "FusionLiveStudio.exe" |
        Where-Object { $_.FullName -notmatch "\\_deps\\" } | Select-Object -First 1
    if (-not $exe) { throw "FusionLiveStudio.exe not found under build\release" }
    Write-Host $exe.FullName
    Copy-Item $exe.FullName $Stage
    # The virtual camera's component, registered by the installer (Windows' camera service
    # loads it from the application folder).
    $vcam = Join-Path $exe.DirectoryName "fusion_vcam.dll"
    if (-not (Test-Path $vcam)) { throw "fusion_vcam.dll not found next to FusionLiveStudio.exe" }
    Copy-Item $vcam $Stage

    Step "Qt (windeployqt)"
    # The second folder names the QML modules that C++ code loads (Qt WebEngine for web pages).
    & "$Qt\bin\windeployqt.exe" --release --qmldir "$Root\app\qml" `
        --qmldir "$Root\scripts\packaging\qml_imports" "$Stage\FusionLiveStudio.exe"
    if ($LASTEXITCODE -ne 0) { throw "windeployqt failed" }
    foreach ($item in @("qml\QtWebEngine", "qml\QtQuick\Controls", "qml\QtQuick\Dialogs", "QtWebEngineProcess.exe", "Qt6Pdf.dll")) {
        if (-not (Test-Path "$Stage\$item")) { throw "Qt part $item is missing" }
    }
    # The offscreen platform, for --screenshot and checks of the package (windeployqt adds
    # only the Windows one).
    Copy-Item "$Qt\plugins\platforms\qoffscreen.dll" "$Stage\platforms\"

    Step "GStreamer libraries, plugins and scanner"
    # Beside the executable: Windows finds a plugin's DLLs in the application folder.
    $count = 0
    foreach ($dll in Get-ChildItem "$GstRoot\bin\*.dll") {
        $target = Join-Path $Stage $dll.Name
        if (-not (Test-Path $target)) { Copy-Item $dll.FullName $target; $count++ }  # Qt's own copies stay
    }
    Write-Host "$count libraries"
    New-Item -ItemType Directory -Force "$Stage\lib\gstreamer-1.0" | Out-Null
    $count = 0
    foreach ($plugin in Get-ChildItem "$GstRoot\lib\gstreamer-1.0\*.dll") {
        if ($ExcludedPlugins -contains $plugin.Name) { continue }
        Copy-Item $plugin.FullName "$Stage\lib\gstreamer-1.0\"
        $count++
    }
    Write-Host "$count plugins"
    $scanner = Get-ChildItem -Recurse "$GstRoot\libexec" -Filter "gst-plugin-scanner.exe" | Select-Object -First 1
    if (-not $scanner) { throw "gst-plugin-scanner.exe not found under $GstRoot\libexec" }
    Copy-Item $scanner.FullName $Stage

    Step "TLS for RTMPS: GIO modules and CA certificates"
    if (Test-Path "$GstRoot\lib\gio\modules") {
        New-Item -ItemType Directory -Force "$Stage\lib\gio\modules" | Out-Null
        Copy-Item "$GstRoot\lib\gio\modules\*.dll" "$Stage\lib\gio\modules\"
        Get-ChildItem "$Stage\lib\gio\modules" | ForEach-Object { Write-Host $_.Name }
    } else {
        Write-Warning "No GIO modules in $GstRoot\lib\gio\modules: RTMPS will not connect"
    }
    $certificates = Get-ChildItem -Recurse "$GstRoot\etc" -Filter "ca-certificates.crt" -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if ($certificates) {
        New-Item -ItemType Directory -Force "$Stage\etc\ssl\certs" | Out-Null
        Copy-Item $certificates.FullName "$Stage\etc\ssl\certs\ca-certificates.crt"
    } else {
        Write-Warning "No ca-certificates.crt under $GstRoot\etc: RTMPS uses the TLS library's default"
    }

    Step "Visual C++ runtime (app-local)"
    if (-not $env:VCToolsRedistDir) { throw "VCToolsRedistDir not set: run from an MSVC developer shell" }
    $crt = Get-ChildItem "$env:VCToolsRedistDir\x64" -Directory -Filter "Microsoft.VC*.CRT" | Select-Object -First 1
    if (-not $crt) { throw "Visual C++ runtime not found in $env:VCToolsRedistDir\x64" }
    Copy-Item "$($crt.FullName)\*.dll" $Stage -Force

    Step "Licenses"
    New-Item -ItemType Directory -Force "$Stage\licenses" | Out-Null
    Copy-Item "$Repo\THIRD_PARTY.md", "$Repo\LICENSE" "$Stage\licenses\"
    $pptx = "$Root\third_party\pptx-renderer"
    foreach ($file in @("LICENSE", "THIRD_PARTY_NOTICES.md")) {
        if (Test-Path "$pptx\$file") { Copy-Item "$pptx\$file" "$Stage\licenses\pptx-renderer-$file" }
    }
    if (Test-Path "$pptx\licenses") { Copy-Item -Recurse "$pptx\licenses" "$Stage\licenses\pptx-renderer" }

    Step "Check: the package starts with its own GStreamer"
    & "$PSScriptRoot\check_package.ps1" -Folder $Stage

    Step "Installer (Inno Setup)"
    $iscc = Get-Command iscc.exe -ErrorAction SilentlyContinue
    $isccPath = if ($iscc) { $iscc.Source } else { "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe" }
    if (-not (Test-Path $isccPath)) { throw "Inno Setup 6 not found (choco install innosetup)" }
    $defines = @("/DAppVersion=$Version", "/DSourceDir=$Stage", "/DOutputDir=$Out", "/DRepoDir=$Repo")
    # On CI the project page comes from the workflow (never written into the repository).
    if ($env:FUSION_PROJECT_URL) { $defines += "/DAppUrl=$env:FUSION_PROJECT_URL" }
    & $isccPath @defines "$PSScriptRoot\fusion_live_studio.iss"
    if ($LASTEXITCODE -ne 0) { throw "Inno Setup failed" }
    Remove-Item -Recurse -Force "$Out\work"
    $setup = Get-Item "$Out\FusionLiveStudio-$Version-Windows-x64-Setup.exe"
    Write-Host ("{0} ({1:N0} MB)" -f $setup.FullName, ($setup.Length / 1MB))
} finally {
    Pop-Location
}
