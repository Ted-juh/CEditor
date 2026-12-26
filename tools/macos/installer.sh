#!/bin/bash
# Make a Mac installer (.pkg) from the app that package.sh made.
# Local preview: bash tools/macos/installer.sh build/mac-preview
# Signed distribution: set HOSTAGE_INSTALLER_IDENTITY ('Developer ID Installer: ...') and
# optionally HOSTAGE_NOTARY_PROFILE, for an app package.sh signed with a Developer ID.
#
# The installer offers "for all users" (/Applications, asks for an administrator) and "for me
# only" (~/Applications, no password). An older HoSTage in that place is replaced; racks,
# presets and settings are not in the app and stay. To uninstall, drag the app to the Trash.
set -euo pipefail
[[ "$(uname -s)" == Darwin ]] || { echo 'Making the installer requires macOS.' >&2; exit 1; }
package=${1:?Supply the directory package.sh made}
package=$(cd "$package" && pwd)
app="$package/HoSTage.app"
[[ -d "$app" ]] || { echo "App missing: $app" >&2; exit 1; }
/usr/bin/codesign --verify --deep --strict "$app"

info() { /usr/bin/plutil -extract "$1" raw -o - "$app/Contents/Info.plist"; }
bundle=$(info CFBundleIdentifier)
version=$(info CFBundleShortVersionString)
# The deployment target the app was linked for; the bundle does not state it itself.
minimum=$(xcrun vtool -show-build "$app/Contents/MacOS/HoSTage" | awk '$1 == "minos" { print $2 }' | sort -V | tail -1)
[[ -n "$minimum" ]] || { echo 'The app names no minimum macOS version' >&2; exit 1; }
archs=$(xcrun lipo -archs "$app/Contents/MacOS/HoSTage")
for helper in CEditorPluginScanner CEditorPluginWorker; do
    [[ "$(xcrun lipo -archs "$app/Contents/MacOS/$helper")" == "$archs" ]] || { echo "$helper has other architectures than the app" >&2; exit 1; }
done
case "$archs" in
    arm64) label=Apple-Silicon;;
    x86_64) label=Intel;;
    *) label=Universal;;
esac
pkg="$package/HoSTage-$version-macOS-$label.pkg"
[[ ! -e "$pkg" ]] || { echo "Installer already exists: $pkg" >&2; exit 1; }

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/root/Applications" "$work/packages"
/usr/bin/ditto "$app" "$work/root/Applications/HoSTage.app"
# Not relocatable: without this, Installer updates any copy of the app it finds, such as the
# one in the build directory, and leaves the chosen place empty.
/usr/bin/pkgbuild --analyze --root "$work/root" "$work/components.plist" >/dev/null
/usr/bin/plutil -replace 0.BundleIsRelocatable -bool NO "$work/components.plist"
/usr/bin/pkgbuild --root "$work/root" --component-plist "$work/components.plist" \
    --identifier "$bundle.pkg" --version "$version" --install-location / "$work/packages/HoSTage.pkg"
cat > "$work/distribution.xml" <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>HoSTage $version</title>
    <options customize="never" require-scripts="false" hostArchitectures="${archs// /,}"/>
    <domains enable_anywhere="false" enable_currentUserHome="true" enable_localSystem="true"/>
    <volume-check><allowed-os-versions><os-version min="$minimum"/></allowed-os-versions></volume-check>
    <choices-outline><line choice="hostage"/></choices-outline>
    <choice id="hostage" title="HoSTage"><pkg-ref id="$bundle.pkg"/></choice>
    <pkg-ref id="$bundle.pkg" version="$version" onConclusion="none">HoSTage.pkg</pkg-ref>
    <pkg-ref id="$bundle.pkg"><must-close><app id="$bundle"/></must-close></pkg-ref>
</installer-gui-script>
XML
sign=()
identity=${HOSTAGE_INSTALLER_IDENTITY:-}
if [[ -n "$identity" ]]; then sign=(--sign "$identity" --timestamp); fi
/usr/bin/productbuild --distribution "$work/distribution.xml" --package-path "$work/packages" ${sign[@]+"${sign[@]}"} "$pkg"

profile=${HOSTAGE_NOTARY_PROFILE:-}
if [[ -n "$identity" && -n "$profile" ]]; then
    xcrun notarytool submit "$pkg" --keychain-profile "$profile" --wait
    xcrun stapler staple "$pkg"
    /usr/sbin/spctl --assess --type install --verbose=2 "$pkg"
else
    echo 'Not notarized. macOS warns about this installer once it has been downloaded; it is a development preview.'
fi
(cd "$package" && /usr/bin/shasum -a 256 "$(basename "$pkg")" >> SHA256SUMS.txt)
echo "$pkg"
