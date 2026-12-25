# Makes the MSVC x64 developer environment (cl, link, INCLUDE, LIB, PATH and the rest) the
# environment of the following steps of a GitHub Actions job, as the "x64 Native Tools"
# prompt of Visual Studio does. Replaces the ilammy/msvc-dev-cmd action (Node.js 20, no
# longer updated).
$ErrorActionPreference = 'Stop'

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { throw "vswhere.exe not found: $vswhere" }
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'No Visual Studio with the C++ x64 tools found' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
if (-not (Test-Path $vcvars)) { throw "vcvars64.bat not found: $vcvars" }
Write-Host "Visual Studio: $vs"

# Hash tables compare names without case, as Windows does (Path, PATH).
$before = @{}
Get-ChildItem env: | ForEach-Object { $before[$_.Name] = $_.Value }

$lines = cmd /c "`"$vcvars`" >nul && set"
if ($LASTEXITCODE -ne 0) { throw "vcvars64.bat failed with exit code $LASTEXITCODE" }

$changed = 0
foreach ($line in $lines) {
    $i = $line.IndexOf('=')
    if ($i -le 0) { continue }
    $name = $line.Substring(0, $i)
    $value = $line.Substring($i + 1)
    if ($before.ContainsKey($name) -and $before[$name] -eq $value) { continue }
    "$name=$value" | Out-File -FilePath $env:GITHUB_ENV -Append -Encoding utf8
    $changed++
}
if ($changed -eq 0) { throw 'vcvars64.bat changed no variable' }
Write-Host "MSVC environment: $changed variables set"
