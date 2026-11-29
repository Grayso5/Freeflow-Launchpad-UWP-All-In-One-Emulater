# Registers the built app on this PC for testing (Developer Mode, loose layout, no certificate).
#   powershell -ExecutionPolicy Bypass -File tools\register.ps1
. "$PSScriptRoot\common.ps1"

# The registered app runs from its layout, so it has to stop before the layout is replaced.
Get-Process FreeFlowLaunchpad -ErrorAction SilentlyContinue | Stop-Process -Force
for ($i = 0; $i -lt 10 -and (Get-Process FreeFlowLaunchpad -ErrorAction SilentlyContinue); $i++) { Start-Sleep -Milliseconds 500 }

# One layout per version: a running instance locks its own copy.
$layout = Join-Path $Root "build\appx-$(Get-PackageVersion)"
New-Layout $layout
Add-AppxPackage -Register (Join-Path $layout 'AppxManifest.xml') -ForceUpdateFromAnyVersion
$package = Get-AppxPackage -Name 'FreeFlow.Launchpad'
Write-Host "PFN=$($package.PackageFamilyName)"
Write-Host "INSTALLED=$($package.InstallLocation)"
