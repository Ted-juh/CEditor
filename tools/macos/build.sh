#!/bin/bash
# Run explicitly on macOS. Does not install packages, publish, sign, or start CI.
set -euo pipefail
[[ "$(uname -s)" == Darwin ]] || { echo 'Run this script inside macOS.' >&2; exit 1; }
repo=$(cd "$(dirname "$0")/../.." && pwd)
mode=${1:-intel}
case "$mode" in intel|universal) ;; *) echo 'Usage: bash tools/macos/build.sh [intel|universal]' >&2; exit 2;; esac
for tool in cmake ninja node npm git xcrun; do
    command -v "$tool" >/dev/null || { echo "Missing tool: $tool" >&2; exit 1; }
done
xcrun --find clang++ >/dev/null
jobs=${CMAKE_BUILD_PARALLEL_LEVEL:-2}
tools="$repo/build/macos-tools"
if [[ ! -x "$tools/bin/juceaide" ]]; then
    echo 'Build native JUCE 8.0.7 tools first: bash tools/macos/bootstrap-tools.sh' >&2
    exit 1
fi
cd "$repo/CE/web"
npm ci
npm run build
cd "$repo"
cmake --preset "hostage-macos-$mode"
cmake --build --preset "hostage-macos-$mode-release" --parallel "$jobs"
echo "Built (not signed/notarized): build/hostage-macos-$mode/CEHostStandalone_artefacts/Release/HoSTage.app"
