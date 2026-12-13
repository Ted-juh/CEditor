#!/bin/bash
# Build only native build-time tools; the app keeps this repository's patched JUCE modules.
set -euo pipefail
[[ "$(uname -s)" == Darwin ]] || { echo 'Run this script inside macOS.' >&2; exit 1; }
repo=$(cd "$(dirname "$0")/../.." && pwd)
base="$repo/build/macos-tools"
source="$base/JUCE-8.0.7"
for tool in cmake ninja git xcrun; do command -v "$tool" >/dev/null; done
xcrun --find clang++ >/dev/null
mkdir -p "$base/bin"
if [[ ! -d "$source" ]]; then
    git clone --depth 1 --branch 8.0.7 https://github.com/juce-framework/JUCE.git "$source"
fi
[[ "$(git -C "$source" describe --tags --exact-match)" == 8.0.7 ]] || { echo 'Expected JUCE tag 8.0.7' >&2; exit 1; }
cmake -S "$source" -B "$base/native" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DJUCE_BUILD_HELPER_TOOLS=ON \
    -DJUCE_BUILD_EXAMPLES=OFF -DJUCE_BUILD_EXTRAS=OFF
cmake --build "$base/native" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-2}" --target juceaide
install -m755 "$base/native/extras/Build/juceaide/juceaide_artefacts/Release/juceaide" "$base/bin/juceaide"
echo "Native juceaide installed at $base/bin/juceaide"
