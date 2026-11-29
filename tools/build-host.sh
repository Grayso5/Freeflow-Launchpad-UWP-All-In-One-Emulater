#!/usr/bin/env bash
# Builds the FreeFlow Launchpad host app for x64 UWP (Windows Store), Release by default.
# Usage: tools/build-host.sh [Debug|Release]
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
CONFIG="${1:-Release}"
LOG="$ROOT/logs/host-$CONFIG.log"
mkdir -p "$ROOT/logs"
: >"$LOG"

VSWHERE="/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe"
if [ ! -x "$VSWHERE" ]; then
  echo "vswhere not found; install Visual Studio 2022 with the UWP workload" >&2
  exit 3
fi

MSBUILD="$("$VSWHERE" -latest -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | head -1 | tr -d '\r')"
if [ -z "$MSBUILD" ] || [ ! -x "$MSBUILD" ]; then
  echo "MSBuild not found" >&2
  exit 3
fi

{
  echo "===== host : build start $(date '+%Y-%m-%d %H:%M:%S') ====="
  echo "msbuild: $MSBUILD"
  echo "configuration: $CONFIG"
} >>"$LOG"

# MSBuild accepts '-' switches as well as '/', which keeps Git Bash from rewriting them as paths.
PROJECT="$(cygpath -w "$ROOT/apps/FreeFlowLaunchpad/FreeFlowLaunchpad.vcxproj")"
MSYS2_ARG_CONV_EXCL='*' "$MSBUILD" "$PROJECT" \
  -nologo -m -v:minimal -p:Configuration="$CONFIG" -p:Platform=x64 >>"$LOG" 2>&1
BUILD_EXIT=$?
echo "BUILD_EXIT=$BUILD_EXIT" >>"$LOG"
echo "===== host : done $(date '+%Y-%m-%d %H:%M:%S') =====" >>"$LOG"

if [ "$BUILD_EXIT" -ne 0 ]; then
  grep -E "error [A-Z]+[0-9]+|error MSB" "$LOG" | head -40
fi
exit "$BUILD_EXIT"

# Keep the generated AppxManifest.xml in step with Package.appxmanifest (see tools/phase6/stamp.sh).
bash "$ROOT/tools/phase6/stamp.sh"
