# Tests and builds Hunter. Needs Clang, lld-link, Visual Studio Build Tools and a Windows SDK.
# Uses .tools\bin\blood.exe when present, otherwise blood from PATH.
param([switch]$SkipTests)
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot

$local = Join-Path $PSScriptRoot '.tools\bin'
if (Test-Path "$local\blood.exe") { $env:PATH = "$local;$env:PATH" }

$pf = ${env:ProgramFiles(x86)}
$vs = & "$pf\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
if (-not $vs) { throw 'Visual Studio Build Tools not found.' }
$vc = Get-ChildItem "$vs\VC\Tools\MSVC" -Directory | Sort-Object { [version]$_.Name } | Select-Object -Last 1
$sdk = Get-ChildItem "$pf\Windows Kits\10\Include" -Directory -Filter '10.*' | Sort-Object { [version]$_.Name } | Select-Object -Last 1
if (-not $vc -or -not $sdk) { throw 'MSVC tools or Windows SDK not found.' }

$inc = $sdk.FullName
$lib = "$pf\Windows Kits\10\Lib\$($sdk.Name)"
$env:INCLUDE = "$($vc.FullName)\include;$inc\ucrt;$inc\um;$inc\shared;$inc\winrt"
$env:LIB = "$($vc.FullName)\lib\x64;$lib\ucrt\x64;$lib\um\x64"

if (-not $SkipTests) {
    & blood test
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
New-Item -ItemType Directory -Force dist | Out-Null
# Size-optimized: about 15% smaller, and as fast in Hunter's own benchmark.
& blood build hunter.main --opt s -o dist/hunter.exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& "$PSScriptRoot\assets\embed-icon.ps1" -Exe dist\hunter.exe -Icon assets\hunter.ico
