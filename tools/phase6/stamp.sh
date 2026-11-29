#!/usr/bin/env bash
# Keeps build/host/Release/AppxManifest.xml in step with Package.appxmanifest.
#
# MSBuild only regenerates AppxManifest.xml during a packaging build, and this project packages
# with AppxPackage=false (the packaged copy is made by tools/phase6/package.sh). Without this the
# generated manifest keeps the version and entry point of whenever it was last packaged, and a
# console then sees an update as the same version and refuses it.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SRC="$ROOT/apps/FreeFlowLaunchpad/Package.appxmanifest"
OUT="$ROOT/build/host/Release/AppxManifest.xml"

[[ -f "$OUT" ]] || exit 0

VERSION="$(grep -oE 'Version="[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+"' "$SRC" | head -1 | grep -oE '[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+')"

# Identity is the first element, so replace the first Version="..." in the document.
sed -i -E "0,/Version=\"[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+\"/s//Version=\"$VERSION\"/" "$OUT"

# Deployment needs an EntryPoint beside Executable; native apps never use the value, but the
# manifest is invalid without it.
sed -i "s|<Application Id=\"FreeFlowLaunchpad\" Executable=\"FreeFlowLaunchpad.exe\">|<Application Id=\"FreeFlowLaunchpad\" Executable=\"FreeFlowLaunchpad.exe\" EntryPoint=\"FreeFlowLaunchpad.App\">|" "$OUT"

echo "appx manifest stamped: version $VERSION"
