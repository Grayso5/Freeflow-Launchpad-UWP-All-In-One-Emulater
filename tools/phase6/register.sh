#!/usr/bin/env bash
# Registers FreeFlow Launchpad for local, developer-mode testing on this PC.
#
# The project builds the AppContainer executable but cannot produce a signed .msix yet (see
# PROGRESS.md, Phase 6), so this assembles a loose layout with a valid AppxManifest.xml and
# registers it in place. Requires Developer Mode; no certificate is needed for loose registration.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
bash "$ROOT/tools/phase6/stamp.sh" >/dev/null  # version + EntryPoint in the generated manifest
OUT="$ROOT/build/host/Release"
# One layout per version: a running instance locks its own copy, and deleting a locked layout is
# what silently produced an install with no cores folder. A fresh directory never collides.
LAYOUT="$ROOT/build/appx-$(grep -oE 'Version="[0-9.]+' "$ROOT/apps/FreeFlowLaunchpad/Package.appxmanifest" | head -1 | grep -oE '[0-9.]+')"

if [[ ! -f "$OUT/FreeFlowLaunchpad.exe" ]]; then
  echo "build first: bash tools/build-host.sh Release" >&2
  exit 1
fi

# The registered app runs out of this directory, so it has to stop before the layout is replaced.
powershell.exe -NoProfile -Command "Stop-Process -Name FreeFlowLaunchpad -ErrorAction SilentlyContinue" >/dev/null 2>&1 || true
for _ in 1 2 3 4 5 6 7 8 9 10; do
  [[ -z "$(powershell.exe -NoProfile -Command 'Get-Process FreeFlowLaunchpad -ErrorAction SilentlyContinue')" ]] && break
  sleep 1
done

rm -rf "$LAYOUT"
mkdir -p "$LAYOUT"

cp "$OUT/FreeFlowLaunchpad.exe" "$LAYOUT/"
cp "$OUT/resources.pri" "$LAYOUT/" 2>/dev/null || true
cp "$OUT/AppxManifest.xml" "$LAYOUT/"

# Content (Assets, cores, Sys) is staged in a subfolder by the deployment file list; the package
# layout wants it beside the executable.
# Content comes from the project, not from MSBuild's staging folder: a file still mapped by a
# dying process there makes cp skip it silently, which produced a layout with no cores at all.
for dir in Assets Sys cores; do
  [[ -d "$ROOT/apps/FreeFlowLaunchpad/$dir" ]] && cp -R "$ROOT/apps/FreeFlowLaunchpad/$dir" "$LAYOUT/"
done
if [[ ! -f "$LAYOUT/cores/ff_core_dolphin.dll" ]]; then
  echo "layout is missing cores/ff_core_dolphin.dll" >&2
  exit 1
fi

# The generated manifest keeps the $targetnametoken$ placeholder when packaging is disabled.
sed -i 's/\$targetnametoken\$/FreeFlowLaunchpad/g' "$LAYOUT/AppxManifest.xml"

# Deployment requires an EntryPoint beside Executable. Native UWP apps never use the value
# (wWinMain in App.cpp is the entry point); it only has to be present and well formed.
sed -i 's|<Application Id="FreeFlowLaunchpad" Executable="FreeFlowLaunchpad.exe">|<Application Id="FreeFlowLaunchpad" Executable="FreeFlowLaunchpad.exe" EntryPoint="FreeFlowLaunchpad.App">|' "$LAYOUT/AppxManifest.xml"

WLAYOUT="$(cygpath -w "$LAYOUT")"
powershell.exe -NoProfile -ExecutionPolicy Bypass -Command "
  \$ErrorActionPreference = 'Stop';
  Add-AppxPackage -Register '$(printf '%s' "$WLAYOUT" | sed "s/'/''/g")\\AppxManifest.xml' -ForceUpdateFromAnyVersion;
  \$p = Get-AppxPackage -Name 'FreeFlow.Launchpad';
  Write-Output ('PFN=' + \$p.PackageFamilyName);
  Write-Output ('INSTALLED=' + \$p.InstallLocation);
"
