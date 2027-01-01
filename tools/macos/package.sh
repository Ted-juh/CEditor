#!/bin/bash
# Package an already built app. The destination must not exist; the build tree stays untouched.
# Local preview: bash tools/macos/package.sh build/hostage build/mac-preview
# Then, for an installer: bash tools/macos/installer.sh build/mac-preview
# Signed distribution: set HOSTAGE_SIGN_IDENTITY and optionally HOSTAGE_NOTARY_PROFILE.
set -euo pipefail
[[ "$(uname -s)" == Darwin ]] || { echo 'Packaging requires macOS.' >&2; exit 1; }
repo=$(cd "$(dirname "$0")/../.." && pwd)
build=${1:?Supply the CMake build directory}
out=${2:?Supply a new output directory}
[[ ! -e "$out" ]] || { echo 'Output already exists; choose a new directory.' >&2; exit 1; }
# HoSTage built on its own (cmake -S CE/hostage) or as part of the whole repository.
app=
for candidate in "$build/HoSTage.app" "$build/CE/hostage/HoSTage.app"; do
    if [[ -d "$candidate" ]]; then app=$candidate; break; fi
done
[[ -n "$app" ]] || { echo "App missing: no HoSTage.app in $build or $build/CE/hostage" >&2; exit 1; }
[[ -f "$app/Contents/Resources/web/dist/host.html" ]] || { echo "The app has no page: $app/Contents/Resources/web/dist/host.html" >&2; exit 1; }
for binary in HoSTage HoSTagePluginScanner HoSTagePluginWorker; do
    [[ -x "$app/Contents/MacOS/$binary" ]] || { echo "Missing executable: $binary" >&2; exit 1; }
done
mkdir -p "$out"
out=$(cd "$out" && pwd)
/usr/bin/ditto "$app" "$out/HoSTage.app"
app="$out/HoSTage.app"
identity=${HOSTAGE_SIGN_IDENTITY:--}
profile=${HOSTAGE_NOTARY_PROFILE:-}
if [[ -n "$profile" && "$identity" == - ]]; then
    echo 'Notarization needs a Developer ID Application identity.' >&2; exit 1
fi
flags=(--force --sign "$identity")
if [[ "$identity" != - ]]; then flags+=(--options runtime --timestamp); fi
for helper in HoSTagePluginScanner HoSTagePluginWorker; do
    /usr/bin/codesign "${flags[@]}" --entitlements "$repo/tools/macos/worker.entitlements.plist" "$app/Contents/MacOS/$helper"
done
/usr/bin/codesign "${flags[@]}" --entitlements "$repo/tools/macos/hostage.entitlements.plist" "$app"
/usr/bin/codesign --verify --deep --strict --verbose=2 "$app"
/usr/bin/ditto -c -k --keepParent "$app" "$out/HoSTage-macOS.zip"
if [[ -n "$profile" ]]; then
    xcrun notarytool submit "$out/HoSTage-macOS.zip" --keychain-profile "$profile" --wait
    xcrun stapler staple "$app"
    xcrun stapler validate "$app"
    /usr/sbin/spctl --assess --type execute --verbose=2 "$app"
    /usr/bin/ditto -c -k --keepParent "$app" "$out/HoSTage-macOS.zip"
else
    echo 'Not notarized. This archive is a development preview, not a public release.'
fi
(cd "$out" && /usr/bin/shasum -a 256 HoSTage-macOS.zip > SHA256SUMS.txt)
echo "$out/HoSTage-macOS.zip"
