# Shared paths and helpers for the PowerShell build scripts. Dot-source it: . "$PSScriptRoot\common.ps1"
$ErrorActionPreference = 'Stop'

$Root = (Resolve-Path "$PSScriptRoot\..").Path
$App = Join-Path $Root 'apps\FreeFlowLaunchpad'
$HostOut = Join-Path $Root 'build\host\Release'
$Logs = Join-Path $Root 'logs'
New-Item -ItemType Directory -Force $Logs | Out-Null

# CMake 4.3.2 is required by the cores (see PROGRESS.md, "Environment facts").
$CMake = Join-Path $Root 'emulaters\Cemu-UWP-uwp-d3d12\dependencies\vcpkg\downloads\tools\cmake-4.3.2-windows\cmake-4.3.2-windows-x86_64\bin\cmake.exe'

$SdkRoot = "${env:ProgramFiles(x86)}\Windows Kits\10"
$SdkVersion = '10.0.26100.0'

function Get-MSBuild {
  $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
  if (-not (Test-Path $vswhere)) { throw 'vswhere not found; install Visual Studio 2022 with the UWP workload' }
  $msbuild = & $vswhere -latest -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
  if (-not $msbuild) { throw 'MSBuild not found' }
  return $msbuild
}

function Get-PackageVersion {
  $text = Get-Content (Join-Path $App 'Package.appxmanifest') -Raw
  if ($text -match '<Identity[^>]*Version="([0-9.]+)"') { return $Matches[1] }
  throw 'no Identity version in Package.appxmanifest'
}

# MSBuild only regenerates AppxManifest.xml in a packaging build. Keep its version and entry point
# in step with Package.appxmanifest so a console accepts the update.
function Update-GeneratedManifest([string]$Path) {
  if (-not (Test-Path $Path)) { return }
  $version = Get-PackageVersion
  $text = [IO.File]::ReadAllText($Path)
  $text = [regex]::new('Version="[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+"').Replace($text, "Version=`"$version`"", 1)
  $text = $text.Replace('$targetnametoken$', 'FreeFlowLaunchpad')
  $text = $text.Replace('<Application Id="FreeFlowLaunchpad" Executable="FreeFlowLaunchpad.exe">',
    '<Application Id="FreeFlowLaunchpad" Executable="FreeFlowLaunchpad.exe" EntryPoint="FreeFlowLaunchpad.App">')
  [IO.File]::WriteAllText($Path, $text, (New-Object Text.UTF8Encoding($false)))
}

# Copies the executable, manifest and content folders into a package layout.
function New-Layout([string]$Layout) {
  if (Test-Path $Layout) { Remove-Item -Recurse -Force $Layout }
  New-Item -ItemType Directory -Force $Layout | Out-Null
  Copy-Item (Join-Path $HostOut 'FreeFlowLaunchpad.exe') $Layout
  if (Test-Path (Join-Path $HostOut 'resources.pri')) { Copy-Item (Join-Path $HostOut 'resources.pri') $Layout }
  Copy-Item (Join-Path $HostOut 'AppxManifest.xml') $Layout
  foreach ($dir in 'Assets', 'Sys', 'cores', 'licenses', 'resources', 'gameProfiles') {
    $source = Join-Path $App $dir
    if (Test-Path $source) { Copy-Item -Recurse $source $Layout }
  }
  # DLLs loaded by name (DXC for Cemu, mesa-uwp's OpenGL for Azahar) sit beside the executable.
  $rootFiles = Join-Path $App 'root'
  if (Test-Path $rootFiles) { Copy-Item (Join-Path $rootFiles '*') $Layout }
  Update-GeneratedManifest (Join-Path $Layout 'AppxManifest.xml')
  if (-not (Test-Path (Join-Path $Layout 'cores\ff_core_dolphin.dll'))) { throw "layout $Layout is missing cores\ff_core_dolphin.dll" }
}
