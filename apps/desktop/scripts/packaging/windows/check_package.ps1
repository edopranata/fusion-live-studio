# Starts a packaged Fusion Live Studio offscreen (--screenshot) with a PATH that holds only
# Windows itself, and checks that it uses the GStreamer of the package, that GStreamer finds
# its plugins and that the main window opens. Used by package.ps1; also on an installed copy:
#
#   scripts/packaging/windows/check_package.ps1 -Folder "C:\Program Files\Fusion Live Studio"
#
# Writes the application's log and settings to the user's AppData, like a normal start.
param([Parameter(Mandatory = $true)][string]$Folder)
$ErrorActionPreference = "Stop"

$exe = Join-Path $Folder "FusionLiveStudio.exe"
if (-not (Test-Path $exe)) { throw "$exe not found" }
# The virtual camera's component runs in Windows' camera service: it may only need Windows
# itself (its C++ runtime is linked in).
$vcam = Join-Path $Folder "fusion_vcam.dll"
if (-not (Test-Path $vcam)) { throw "$vcam not found" }
$vcamText = [System.Text.Encoding]::ASCII.GetString([System.IO.File]::ReadAllBytes($vcam))
foreach ($foreign in @("Qt6Core.dll", "gstreamer-1.0-0.dll", "VCRUNTIME140.dll", "MSVCP140.dll")) {
    if ($vcamText -match [regex]::Escape($foreign)) { throw "fusion_vcam.dll depends on $foreign" }
}
$png = Join-Path ([System.IO.Path]::GetTempPath()) "fusion-package-check.png"
Remove-Item $png -ErrorAction SilentlyContinue

# Nothing of a development setup may help the package: only Windows on the PATH.
$saved = @{}
foreach ($name in @("PATH", "QT_PLUGIN_PATH", "QML2_IMPORT_PATH", "GST_PLUGIN_PATH", "GST_PLUGIN_PATH_1_0",
                    "GST_PLUGIN_SYSTEM_PATH_1_0", "GST_PLUGIN_SCANNER_1_0", "GIO_MODULE_DIR", "QT_QPA_PLATFORM")) {
    $saved[$name] = [Environment]::GetEnvironmentVariable($name)
    [Environment]::SetEnvironmentVariable($name, $null)
}
$env:PATH = "$env:SystemRoot\system32;$env:SystemRoot"
$env:QT_QPA_PLATFORM = "offscreen"
$started = Get-Date
try {
    $process = Start-Process -FilePath $exe -ArgumentList "--screenshot", "`"$png`"" -PassThru
    if (-not $process.WaitForExit(180000)) {
        $process.Kill()
        throw "The application did not finish within 3 minutes"
    }
    $exitCode = $process.ExitCode
} finally {
    foreach ($name in $saved.Keys) { [Environment]::SetEnvironmentVariable($name, $saved[$name]) }
}

$logs = Join-Path ([Environment]::GetFolderPath("ApplicationData")) "FusionLiveStudio\FusionLiveStudio\logs"
$log = Get-ChildItem $logs -File -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -ge $started } |
    Sort-Object LastWriteTime | Select-Object -Last 1
if (-not $log) { throw "No log written in $logs (exit code $exitCode)" }
$text = Get-Content -Raw $log.FullName
Write-Host "---- $($log.FullName)"
Write-Host $text
Write-Host "----"

$problems = @()
if ($exitCode -ne 0) { $problems += "exit code $exitCode" }
if ($text -notmatch "Using the GStreamer of the application package") { $problems += "the package's GStreamer was not used" }
if ($text -notmatch "Initialized GStreamer") { $problems += "GStreamer was not initialized" }
if ($text -match 'module "[^"]+" is not installed|module .* not found') { $problems += "a QML module is missing" }
if (-not (Test-Path $png)) { $problems += "no screenshot of the main window" }
$registry = Join-Path ([Environment]::GetFolderPath("LocalApplicationData")) "FusionLiveStudio\FusionLiveStudio\cache\gstreamer-registry.bin"
if (-not (Test-Path $registry)) {
    $problems += "no GStreamer registry"
} elseif ((Get-Item $registry).Length -lt 1MB) {
    $problems += "GStreamer registry of $((Get-Item $registry).Length) bytes: plugins did not load"
} else {
    Write-Host ("GStreamer registry: {0:N1} MB" -f ((Get-Item $registry).Length / 1MB))
}
if ($problems.Count -gt 0) { throw "Package check failed: $($problems -join '; ')" }
Write-Host "Package check passed"
