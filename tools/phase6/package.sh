#!/usr/bin/env bash
# Builds the signed .msix for Xbox deployment.
#
# Xbox installs through Device Portal, which needs a signed package; Developer Mode loose
# registration (tools/phase6/register.sh) only works on a PC. The package needs a .winmd payload
# because the manifest declares Application/@EntryPoint, and this project has no C++/CX, so the
# metadata is generated from AppWinmd.idl with midlrt.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
bash "$ROOT/tools/phase6/stamp.sh" >/dev/null  # version + EntryPoint in the generated manifest
APP="$ROOT/apps/FreeFlowLaunchpad"
OUT="$ROOT/build/host/Release"
PKG="$ROOT/build/pkg"
MSIX="$ROOT/build/msix/FreeFlowLaunchpad.msix"
PFX="$ROOT/tools/certs/FreeFlowLaunchpad.pfx"
CER="$ROOT/tools/certs/FreeFlowLaunchpad.cer"
PFX_PASSWORD="${PFX_PASSWORD:?Set PFX_PASSWORD to the password of tools/certs/FreeFlowLaunchpad.pfx}"

SDK="C:/Program Files (x86)/Windows Kits/10"
SDKVER="10.0.26100.0"
MIDLRT="$SDK/bin/$SDKVER/x64/midlrt.exe"
MAKEAPPX="$SDK/bin/$SDKVER/x64/MakeAppx.exe"
SIGNTOOL="$SDK/bin/$SDKVER/x64/signtool.exe"
METADATA="C:\\Program Files (x86)\\Windows Kits\\10\\UnionMetadata\\$SDKVER"

# midlrt runs cl.exe as its preprocessor, so the MSVC toolchain has to be on PATH.
VCROOT="$(ls -d "/c/Program Files/Microsoft Visual Studio/2022"/*/VC/Tools/MSVC/* | sort -V | tail -1)"
export PATH="$(cygpath -u "$VCROOT")/bin/Hostx64/x64:$PATH"
export INCLUDE="$(cygpath -w "$VCROOT")/include;$SDK/Include/$SDKVER/ucrt;$SDK/Include/$SDKVER/um;$SDK/Include/$SDKVER/shared;$SDK/Include/$SDKVER/winrt"

update_progress() { :; }

echo "=== layout"
rm -rf "$PKG"
mkdir -p "$PKG" "$(dirname "$MSIX")"
cp "$OUT/FreeFlowLaunchpad.exe" "$PKG/"
cp "$OUT/resources.pri" "$PKG/" 2>/dev/null || true
cp "$OUT/AppxManifest.xml" "$PKG/"
for dir in Assets Sys cores; do
  [[ -d "$APP/$dir" ]] && cp -R "$APP/$dir" "$PKG/"
done
if [[ ! -f "$PKG/cores/ff_core_dolphin.dll" ]]; then
  echo "package layout is missing cores/ff_core_dolphin.dll" >&2
  exit 1
fi
sed -i 's/\$targetnametoken\$/FreeFlowLaunchpad/g' "$PKG/AppxManifest.xml"
sed -i 's|<Application Id="FreeFlowLaunchpad" Executable="FreeFlowLaunchpad.exe">|<Application Id="FreeFlowLaunchpad" Executable="FreeFlowLaunchpad.exe" EntryPoint="FreeFlowLaunchpad.App">|' "$PKG/AppxManifest.xml"

echo "=== winmd"
(cd "$APP" && MSYS2_ARG_CONV_EXCL='*' "$MIDLRT" AppWinmd.idl /winmd FreeFlowLaunchpad.winmd /h AppWinmd_h.h /nomidl /metadata_dir "$METADATA" >/dev/null)
cp "$APP/FreeFlowLaunchpad.winmd" "$PKG/"
cp "$APP/FreeFlowLaunchpad.winmd" "$OUT/"  # matches what MSBuild expects from a packaged build

echo "=== deps"
cp "$ROOT/build/deps/"*.appx "$(dirname "$MSIX")/" 2>/dev/null || true

echo "=== pack"
MSYS2_ARG_CONV_EXCL='*' "$MAKEAPPX" pack /d "$(cygpath -w "$PKG")" /p "$(cygpath -w "$MSIX")" /o >/dev/null

echo "=== sign"
if [[ ! -f "$PFX" ]]; then
  powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$(cygpath -w "$ROOT/tools/make-cert.ps1")" >/dev/null
fi
MSYS2_ARG_CONV_EXCL='*' "$SIGNTOOL" sign /fd SHA256 /a /f "$(cygpath -w "$PFX")" /p "$PFX_PASSWORD" "$(cygpath -w "$MSIX")" >/dev/null

echo "=== verify"
MSYS2_ARG_CONV_EXCL='*' "$SIGNTOOL" verify /pa "$(cygpath -w "$MSIX")" | grep -E "Successfully verified|SignTool Error" || true

echo "MSIX=$MSIX"
echo "CER=$CER"
ls -la "$MSIX"
