# Builds the signed .msix for Xbox (Device Portal needs a signed package).
#   powershell -ExecutionPolicy Bypass -File tools\package.ps1
param([string]$PfxPassword = $env:PFX_PASSWORD)
# Set PFX_PASSWORD to the password of tools\certs\FreeFlowLaunchpad.pfx before running this.
if (-not $PfxPassword) { throw 'Set PFX_PASSWORD first (the password of tools\certs\FreeFlowLaunchpad.pfx).' }
. "$PSScriptRoot\common.ps1"

$pkg = Join-Path $Root 'build\pkg'
$msixDir = Join-Path $Root 'build\msix'
$msix = Join-Path $msixDir 'FreeFlowLaunchpad.msix'
$pfx = Join-Path $Root 'tools\certs\FreeFlowLaunchpad.pfx'
$bin = Join-Path $SdkRoot "bin\$SdkVersion\x64"

Write-Host '=== layout'
New-Layout $pkg
New-Item -ItemType Directory -Force $msixDir | Out-Null

# Application/@EntryPoint needs a .winmd payload; it is generated from AppWinmd.idl (no C++/CX).
Write-Host '=== winmd'
$winmd = Join-Path $App 'FreeFlowLaunchpad.winmd'
if (-not (Test-Path $winmd)) { throw "missing $winmd (run tools\phase6\package.sh once, or midlrt AppWinmd.idl)" }
Copy-Item $winmd $pkg
Copy-Item $winmd $HostOut -Force

Write-Host '=== deps'
Copy-Item (Join-Path $Root 'build\deps\*.appx') $msixDir -Force -ErrorAction SilentlyContinue

Write-Host '=== pack'
if (Test-Path $msix) { Remove-Item $msix -Force }
& (Join-Path $bin 'MakeAppx.exe') pack /d $pkg /p $msix /o | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'MakeAppx failed' }

Write-Host '=== sign'
if (-not (Test-Path $pfx)) { & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $Root 'tools\make-cert.ps1') | Out-Null }
& (Join-Path $bin 'signtool.exe') sign /fd SHA256 /a /f $pfx /p $PfxPassword $msix | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'signtool failed' }

$size = (Get-Item $msix).Length
Write-Host "MSIX=$msix ($([math]::Round($size / 1MB, 1)) MB, version $(Get-PackageVersion))"
Write-Host "CER=$(Join-Path $Root 'tools\certs\FreeFlowLaunchpad.cer')"
