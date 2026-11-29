# Builds FreeFlow Launchpad: the requested core DLLs, stages them (and what they load at runtime)
# into apps\FreeFlowLaunchpad\cores, then the host app.
#
#   powershell -ExecutionPolicy Bypass -File tools\build.ps1                 # dolphin + host
#   powershell -ExecutionPolicy Bypass -File tools\build.ps1 -Cores all      # every core + host
#   powershell -ExecutionPolicy Bypass -File tools\build.ps1 -Cores none     # host only
#   powershell -ExecutionPolicy Bypass -File tools\build.ps1 -Cores retro    # classic consoles + host
param(
  [string[]]$Cores = @('dolphin'),
  [string]$Configuration = 'Release'
)
. "$PSScriptRoot\common.ps1"

if ($Cores -contains 'all') { $Cores = @('dolphin', 'wiiu', '3ds', 'retro', 'n64') }
if ($Cores -contains 'none') { $Cores = @() }
$env:AppxGeneratePrisForPortableLibrariesEnabled = 'false'
$CoresDir = Join-Path $App 'cores'
New-Item -ItemType Directory -Force $CoresDir | Out-Null

function Invoke-CoreBuild([string]$Name, [string]$BuildDir, [string]$Target) {
  $log = Join-Path $Logs "core-$Name.log"
  Write-Host "=== $Name ($Target) $(Get-Date -Format HH:mm:ss)"
  & $CMake --build $BuildDir --config $Configuration --target $Target *> $log
  if ($LASTEXITCODE -ne 0) {
    Select-String -Path $log -Pattern ' error |error LNK' | Select-Object -First 25 | ForEach-Object { Write-Host $_.Line }
    throw "$Name core build failed, see $log"
  }
}

foreach ($core in $Cores) {
  switch ($core) {
    'dolphin' {
      $build = Join-Path $Root 'build\dolphin'
      Invoke-CoreBuild 'dolphin' $build 'ff_core_dolphin'
      Copy-Item -Force (Join-Path $build 'Binaries\ff_core_dolphin.dll') $CoresDir
      Copy-Item -Force (Join-Path $Root 'emulaters\dolphin-uwp-uwp\Externals\FFmpeg-uwp\bin\*.dll') $CoresDir
      # Dolphin resolves its Sys directory next to the executable.
      $sys = Join-Path $App 'Sys'
      if (-not (Test-Path $sys)) {
        Copy-Item -Recurse (Join-Path $Root 'emulaters\dolphin-uwp-uwp\Data\Sys') $sys
        Remove-Item -Recurse -Force (Join-Path $sys 'Themes') -ErrorAction SilentlyContinue
      }
    }
    'wiiu' {
      $build = Join-Path $Root 'build\cemu'
      Invoke-CoreBuild 'wiiu' $build 'ff_core_wiiu'
      $cemu = Join-Path $Root 'emulaters\Cemu-UWP-uwp-d3d12'
      Copy-Item -Force (Join-Path $cemu 'bin\ffcore\ff_core_wiiu.dll') $CoresDir
      # Cemu looks for its data in the package root: resources (fonts, shaders), game profiles,
      # and the DXC compiler its D3D12 renderer loads.
      $resources = Join-Path $App 'resources'
      if (Test-Path $resources) { Remove-Item -Recurse -Force $resources }
      Copy-Item -Recurse (Join-Path $cemu 'bin\resources') $resources
      Copy-Item -Recurse -Force (Join-Path $cemu 'src\uwp\assets\*') $resources
      $profiles = Join-Path $App 'gameProfiles'
      if (Test-Path $profiles) { Remove-Item -Recurse -Force $profiles }
      Copy-Item -Recurse (Join-Path $cemu 'bin\gameProfiles') $profiles
      $rootDlls = Join-Path $App 'root'
      New-Item -ItemType Directory -Force $rootDlls | Out-Null
      foreach ($name in 'dxcompiler.dll', 'dxil.dll') {
        $found = @("$SdkRoot\bin\$SdkVersion\x64\$name", "$SdkRoot\Redist\D3D\x64\$name") | Where-Object { Test-Path $_ } | Select-Object -First 1
        if ($found) { Copy-Item -Force $found $rootDlls } else { Write-Warning "$name not found; D3D12 shader compilation may fail" }
      }
    }
    '3ds' {
      $build = Join-Path $Root 'build\azahar'
      Invoke-CoreBuild '3ds' $build 'ff_core_3ds'
      $ffcore = Join-Path $build 'ffcore'
      Copy-Item -Force (Join-Path $ffcore 'ff_core_3ds.dll') $CoresDir
      Copy-Item -Force (Join-Path $ffcore 'av*-*.dll'), (Join-Path $ffcore 'sw*-*.dll') $CoresDir
      # mesa-uwp's OpenGL is loaded by name by the system loader, so it sits in the package root
      # where it wins over any opengl32.dll of the OS.
      $rootDlls = Join-Path $App 'root'
      New-Item -ItemType Directory -Force $rootDlls | Out-Null
      foreach ($name in 'opengl32.dll', 'libgallium_wgl.dll', 'z-1.dll', 'dxil.dll', 'compatibility_list.json') {
        Copy-Item -Force (Join-Path $ffcore $name) $rootDlls
      }
    }
    'retro' {
      # The classic consoles: ff_core_retro.dll plus one libretro DLL per emulator in
      # cores\libretro\ (the launcher's core scan does not look in subfolders).
      $build = Join-Path $Root 'build\retro'
      if (-not (Test-Path (Join-Path $build 'CMakeCache.txt'))) {
        $ErrorActionPreference = 'Continue'  # CMake prints warnings on stderr
        & $CMake -S (Join-Path $Root 'cores\retro') -B $build -G 'Visual Studio 17 2022' -A x64 '-DCMAKE_SYSTEM_NAME=WindowsStore' '-DCMAKE_SYSTEM_VERSION=10.0' *> (Join-Path $Logs 'retro-configure.log')
        $ErrorActionPreference = 'Stop'
        if ($LASTEXITCODE -ne 0) { throw "retro configure failed, see $Logs\retro-configure.log" }
      }
      Invoke-CoreBuild 'retro' $build 'ALL_BUILD'
      # mGBA builds its libretro core with its own CMake (frontends and optional libraries off).
      $mgba = Join-Path $Root 'build\mgba'
      if (-not (Test-Path (Join-Path $mgba 'CMakeCache.txt'))) {
        $mgbaArgs = @('-S', (Join-Path $Root 'emulaters\new\mgba-master'), '-B', $mgba, '-G', 'Visual Studio 17 2022', '-A', 'x64',
          '-DCMAKE_SYSTEM_NAME=WindowsStore', '-DCMAKE_SYSTEM_VERSION=10.0', '-DBUILD_LIBRETRO=ON', '-DSKIP_LIBRARY=ON',
          '-DBUILD_QT=OFF', '-DBUILD_SDL=OFF', '-DBUILD_GL=OFF', '-DBUILD_GLES2=OFF', '-DBUILD_GLES3=OFF', '-DUSE_EPOXY=OFF',
          '-DUSE_FFMPEG=OFF', '-DUSE_ZLIB=OFF', '-DUSE_MINIZIP=OFF', '-DUSE_PNG=OFF', '-DUSE_LIBZIP=OFF', '-DUSE_SQLITE3=OFF',
          '-DUSE_ELF=OFF', '-DUSE_LUA=OFF', '-DUSE_JSON_C=OFF', '-DUSE_FREETYPE=OFF', '-DUSE_LZMA=OFF', '-DUSE_DISCORD_RPC=OFF',
          '-DUSE_EDITLINE=OFF', '-DBUILD_UPDATER=OFF', '-DSKIP_GIT=ON',
          '-DCMAKE_C_FLAGS=/sdl- /Zi /D_WIN32_WINNT=0x0A00 /D_CRT_SECURE_NO_WARNINGS /D_CRT_NONSTDC_NO_DEPRECATE',
          '-DCMAKE_CXX_FLAGS=/sdl- /EHsc /D_WIN32_WINNT=0x0A00 /D_CRT_SECURE_NO_WARNINGS',
          '-DCMAKE_SHARED_LINKER_FLAGS=/DEBUG /MAP /OPT:REF /OPT:ICF')
        $ErrorActionPreference = 'Continue'
        & $CMake @mgbaArgs *> (Join-Path $Logs 'mgba-configure.log')
        $ErrorActionPreference = 'Stop'
        if ($LASTEXITCODE -ne 0) { throw "mGBA configure failed, see $Logs\mgba-configure.log" }
      }
      Invoke-CoreBuild 'mgba' $mgba 'mgba_libretro'
      Copy-Item -Force (Join-Path $build 'out\ff_core_retro.dll') $CoresDir
      $libretro = Join-Path $CoresDir 'libretro'
      New-Item -ItemType Directory -Force $libretro | Out-Null
      Copy-Item -Force (Join-Path $build 'out\libretro\*.dll') $libretro
      if (Test-Path (Join-Path $mgba 'Release\mgba_libretro.dll')) { Copy-Item -Force (Join-Path $mgba 'Release\mgba_libretro.dll') $libretro }
    }
    'n64' {
      # Nintendo 64: ff_core_n64.dll plus the plugin DLLs and Project64's data in cores\n64\.
      # (OpenGL comes from the mesa-uwp files that the 3ds core stages in apps\FreeFlowLaunchpad\root.)
      $build = Join-Path $Root 'build\n64'
      if (-not (Test-Path (Join-Path $build 'CMakeCache.txt'))) {
        $ErrorActionPreference = 'Continue'
        & $CMake -S (Join-Path $Root 'cores\n64') -B $build -G 'Visual Studio 17 2022' -A x64 '-DCMAKE_SYSTEM_NAME=WindowsStore' '-DCMAKE_SYSTEM_VERSION=10.0' *> (Join-Path $Logs 'n64-configure.log')
        $ErrorActionPreference = 'Stop'
        if ($LASTEXITCODE -ne 0) { throw "n64 configure failed, see $Logs\n64-configure.log" }
      }
      Invoke-CoreBuild 'n64' $build 'ALL_BUILD'
      Copy-Item -Force (Join-Path $build 'out\ff_core_n64.dll') $CoresDir
      $n64 = Join-Path $CoresDir 'n64'
      New-Item -ItemType Directory -Force $n64 | Out-Null
      Copy-Item -Force (Join-Path $build 'out\plugins\*.dll') $n64
      Copy-Item -Recurse -Force (Join-Path $Root 'cores\n64\data\Config') $n64
    }
    default { throw "unknown core $core (dolphin, wiiu, 3ds, retro, n64, all, none)" }
  }
}

Write-Host "=== host $(Get-Date -Format HH:mm:ss)"
$msbuild = Get-MSBuild
$log = Join-Path $Logs "host-$Configuration.log"
& $msbuild (Join-Path $App 'FreeFlowLaunchpad.vcxproj') -nologo -m -v:minimal "-p:Configuration=$Configuration" -p:Platform=x64 *> $log
if ($LASTEXITCODE -ne 0) {
  Select-String -Path $log -Pattern 'error' | Select-Object -First 25 | ForEach-Object { Write-Host $_.Line }
  throw "host build failed, see $log"
}
Update-GeneratedManifest (Join-Path $HostOut 'AppxManifest.xml')
Write-Host "BUILD OK $(Get-Date -Format HH:mm:ss) version $(Get-PackageVersion)"
