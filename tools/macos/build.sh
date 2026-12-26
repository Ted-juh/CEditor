#!/bin/bash
# Run explicitly on macOS. Does not install packages, publish, sign, or start CI.
set -euo pipefail
[[ "$(uname -s)" == Darwin ]] || { echo 'Run this script inside macOS.' >&2; exit 1; }
repo=$(cd "$(dirname "$0")/../.." && pwd)
mode=${1:-intel}
case "$mode" in intel|arm64|universal) ;; *) echo 'Usage: bash tools/macos/build.sh [intel|arm64|universal]' >&2; exit 2;; esac
# HOSTAGE_WEB_PREBUILT=1 uses the web interface already in CE/web/dist-embed, built from the
# same commit on another system (it is the same on every platform), so no Node is needed.
prebuilt=${HOSTAGE_WEB_PREBUILT:-0}
needed=(cmake ninja git xcrun)
if [[ "$prebuilt" != 1 ]]; then needed+=(node npm); fi
for tool in "${needed[@]}"; do
    command -v "$tool" >/dev/null || { echo "Missing tool: $tool" >&2; exit 1; }
done
xcrun --find clang++ >/dev/null
jobs=${CMAKE_BUILD_PARALLEL_LEVEL:-2}
tools="$repo/build/macos-tools"
if [[ ! -x "$tools/bin/juceaide" ]]; then
    echo 'Build native JUCE 8.0.7 tools first: bash tools/macos/bootstrap-tools.sh' >&2
    exit 1
fi
if [[ "$prebuilt" == 1 ]]; then
    for page in player.html.gz host.html.gz; do
        [[ -f "$repo/CE/web/dist-embed/$page" ]] || { echo "Prebuilt web interface incomplete: CE/web/dist-embed/$page" >&2; exit 1; }
    done
else
    cd "$repo/CE/web"
    npm ci
    npm run build
    cd "$repo"
fi
cmake --preset "hostage-macos-$mode"
cmake --build --preset "hostage-macos-$mode-release" --parallel "$jobs"
echo "Built (not signed/notarized): build/hostage-macos-$mode/CEHostStandalone_artefacts/Release/HoSTage.app"
