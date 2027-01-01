#!/bin/bash
# Build HoSTage on a Mac and make its installer: bash build-hostage-mac.sh
# The installer ends up in build/mac-installer and opens by itself. The whole build's output is
# in build/build-hostage-mac.log; a build that stops shows the lines that say why.
set -uo pipefail
cd "$(dirname "$0")" || exit 1
[[ "$(uname -s)" == Darwin ]] || { echo 'This one is for a Mac.'; exit 1; }

missing=()
xcrun --find clang++ >/dev/null 2>&1 || missing+=("Apple's compiler:      xcode-select --install")
for tool in cmake ninja node; do
    command -v "$tool" >/dev/null || missing+=("$tool:  brew install $tool")
done
if [[ ${#missing[@]} -gt 0 ]]; then
    echo 'This Mac still needs:'
    printf '  %s\n' "${missing[@]}"
    exit 1
fi

mkdir -p build
log=$PWD/build/build-hostage-mac.log
out=build/mac-installer
{ sw_vers; uname -m; xcrun clang++ --version; cmake --version; node --version; git log -1 --oneline; } >"$log" 2>&1

step() {
    echo "$1..."
    shift
    printf '\n--- %s\n' "$*" >>"$log"
    "$@" >>"$log" 2>&1 && return
    echo
    echo 'It stopped. The lines that say why:'
    grep -nE 'error:|Error|FAILED|ld: |missing|Missing' "$log" | head -30
    echo
    echo "Everything is in $log"
    exit 1
}
pages() { (cd CE/web && npm ci && npm run build && npm run build:informant && npm run build:interrogator && npm run build:forger); }

step 'Web pages' pages
step 'Configuring' cmake -S . -B build/mac -G Ninja -DCMAKE_BUILD_TYPE=Release
step 'Building HoSTage (this is the long one)' cmake --build build/mac --target HoSTage -- -k 0
rm -rf "$out"   # only ever this script's own
step 'Packaging' bash tools/macos/package.sh build/mac "$out"
step 'Installer' bash tools/macos/installer.sh "$out"

pkg=$(ls "$out"/*.pkg)
echo "Done: $pkg"
open "$pkg"
