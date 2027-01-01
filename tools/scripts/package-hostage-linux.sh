#!/usr/bin/env bash
# Package the release targets from a native Ubuntu build of the root CMakeLists.txt.
set -euo pipefail
umask 022
build=$(realpath "${1:?pass the CMake build directory}")
out=$(realpath -m "${2:?pass the package output directory}")
version=${3:-0.1.4~linuxpreview2}
arch=$(dpkg --print-architecture)
repo=$(cd "$(dirname "$0")/../.." && pwd)
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
root="$stage/package"
app="$root/usr/lib/hostage"
mkdir -p "$app/web-libs" "$root/usr/bin" "$root/usr/share/applications" "$root/DEBIAN" "$stage/debian" "$out"
# The root build's CE/hostage: the program, its scanner and its worker side by side.
programs="$build/CE/hostage"
install -m755 "$programs/HoSTage" "$programs/HoSTagePluginScanner" "$programs/HoSTagePluginWorker" "$app/"
if [ -d "$programs/Hardware instruments" ]; then cp -R "$programs/Hardware instruments" "$app/"; fi
install -m644 "$programs/THIRD-PARTY-NOTICES.txt" "$app/"
# The page: HoSTage shows host.html from a web/dist beside it (CE/hostage/src/Main.cpp).
web="$repo/CE/web/dist"
test -f "$web/host.html" || { echo "No $web/host.html: run npm run build in CE/web first." >&2; exit 1; }
mkdir -p "$app/web"
cp -R "$web" "$app/web/dist"
# HoSTage in a DAW: small plug-ins where hosts look, which start the program in $app.
plugins="$build/plugins/HoSTage"
mkdir -p "$root/usr/lib/vst3" "$root/usr/lib/clap" "$root/usr/lib/lv2"
cp -R "$plugins/HoSTage.vst3" "$root/usr/lib/vst3/"
install -m755 "$plugins/HoSTage.clap" "$root/usr/lib/clap/"
cp -R "$plugins/HoSTage.lv2" "$root/usr/lib/lv2/"
# Copied pages and instrument data may have been built under umask 077.
chmod -R u=rwX,go=rX "$app" "$root/usr/lib/vst3" "$root/usr/lib/clap" "$root/usr/lib/lv2"
python3 - "$repo/tools/installer/hostage-windows.json" "$app/hostage.json" <<'PY'
import json, sys
with open(sys.argv[1]) as src, open(sys.argv[2], 'w') as dest:
    product = json.load(src)
    json.dump({'role': 'editor', 'product': {'name': product['productName'], 'appId': product['appId']}}, dest)
PY
triplet=$(dpkg-architecture -qDEB_HOST_MULTIARCH)
for lib in libwebkit2gtk-4.1 libjavascriptcoregtk-4.1 libsoup-3.0 libglib-2.0 libgtk-3; do
    ln -s "/usr/lib/$triplet/$lib.so.0" "$app/web-libs/$lib.so"
done
cat > "$root/usr/bin/hostage" <<'LAUNCH'
#!/bin/sh
# WebKitGTK opens native select lists using GTK's menu palette.
export GTK_THEME="${GTK_THEME:-Adwaita:dark}"
app=$(dirname "$(readlink -f "$0")")/../lib/hostage
export LD_LIBRARY_PATH="$app/web-libs"${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}
exec "$app/HoSTage" "$@"
LAUNCH
chmod 755 "$root/usr/bin/hostage"
install -Dm644 "$repo/tools/installer/hostage.svg" "$root/usr/share/icons/hicolor/scalable/apps/hostage.svg"
cat > "$root/usr/share/applications/hostage.desktop" <<'DESKTOP'
[Desktop Entry]
Type=Application
Name=HoSTage
Exec=/usr/bin/hostage
Icon=hostage
StartupWMClass=HoSTage
Terminal=false
Categories=AudioVideo;Audio;
DESKTOP
cd "$stage"
printf 'Source: hostage\n\nPackage: hostage\nArchitecture: any\n' > debian/control
dependencies=$(dpkg-shlibdeps -O "$app/HoSTage" "$app/HoSTagePluginScanner" "$app/HoSTagePluginWorker" \
    "$root/usr/lib/clap/HoSTage.clap" "$root/usr/lib/lv2/HoSTage.lv2/HoSTage.so")
cat > "$root/DEBIAN/control" <<CONTROL
Package: hostage
Version: $version
Architecture: $arch
Section: sound
Priority: optional
Maintainer: HoSTage project <noreply@github.com>
Depends: ${dependencies#shlibs:Depends=}, libwebkit2gtk-4.1-0, libgtk-3-0t64, libx11-6, libxext6, libxcursor1, libxinerama1, libxrandr2, libxss1, xwayland | xserver-xorg-core
Description: Standalone HoSTage rack with isolated Linux VST3, LV2 and CLAP playback
 Includes the rack interface, native scanner and out-of-process plug-in worker.
CONTROL
dpkg-deb --root-owner-group --build "$root" "$out/hostage_${version}_${arch}.deb"
