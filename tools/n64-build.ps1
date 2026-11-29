# Builds the Project64-based N64 libraries/core for UWP.
#   powershell -ExecutionPolicy Bypass -File tools\n64-build.ps1 [-Target pj_core]
param([string]$Target = 'pj_core')
$root = (Resolve-Path "$PSScriptRoot\..").Path
$cmake = Join-Path $root 'emulaters\Cemu-UWP-uwp-d3d12\dependencies\vcpkg\downloads\tools\cmake-4.3.2-windows\cmake-4.3.2-windows-x86_64\bin\cmake.exe'
$ErrorActionPreference = 'Continue'
New-Item -ItemType Directory -Force "$root\logs" | Out-Null
& $cmake -S "$root\cores\n64" -B "$root\build\n64" -G 'Visual Studio 17 2022' -A x64 '-DCMAKE_SYSTEM_NAME=WindowsStore' '-DCMAKE_SYSTEM_VERSION=10.0' *> "$root\logs\n64-configure.log"
if ($LASTEXITCODE -ne 0) {
  Select-String "$root\logs\n64-configure.log" -Pattern 'CMake Error' -Context 0,3 | Select -First 3 | % { $_.Line; $_.Context.PostContext }
  exit 1
}
& $cmake --build "$root\build\n64" --config Release --target $Target -- /m:4 /clp:ErrorsOnly *> "$root\logs\n64-core.log"
"build exit $LASTEXITCODE"
$errs = Select-String "$root\logs\n64-core.log" -Pattern ' error ' | % { ($_.Line -replace '\[.*$','').Trim() -replace [regex]::Escape("$root\emulaters\project64\"),'' } | Sort-Object -Unique
"unique errors: $($errs.Count)"
$errs | Select -First 30
