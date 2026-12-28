#!/usr/bin/env bash
# One shared profile tree for CONspire and Interrogator. HoSTage ships separately.
set -euo pipefail
umask 022
build=$(realpath "${1:?pass the root CMake build directory}")
out=$(realpath -m "${2:?pass the package output directory}")
version=${3:-0.2.0}
dpkg --validate-version "$version"
repo=$(cd "$(dirname "$0")/../.." && pwd)
arch=$(dpkg --print-architecture)
triplet=$(dpkg-architecture -qDEB_HOST_MULTIARCH)
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
root="$stage/package"
app="$root/usr/lib/conspire-suite"
icons="$root/usr/share/icons/hicolor/scalable/apps"
mkdir -p "$app/web-libs" "$app/web" "$root/usr/bin" "$root/usr/share/applications" \
         "$icons" "$root/DEBIAN" "$stage/debian" "$out"

for library in choc libremidi; do
    install -Dm644 "$repo/CE/thirdparty/$library/LICENSE.md" "$root/usr/share/doc/conspire-suite/$library.txt"
done

binaries=()
for name in CONspire INFOrmant Interrogator Forger; do
    id=${name,,}
    install -m755 "$build/CE/$id/$name" "$app/$name"
    binaries+=("$app/$name")
    cat > "$root/usr/bin/$id" <<LAUNCH
#!/bin/sh
set -eu
app=\$(dirname "\$(readlink -f "\$0")")/../lib/conspire-suite
export GTK_THEME="\${GTK_THEME:-Adwaita:dark}"
export LD_LIBRARY_PATH="\$app/web-libs\${LD_LIBRARY_PATH:+:\$LD_LIBRARY_PATH}"
exec "\$app/$name" "\$@"
LAUNCH
    chmod 755 "$root/usr/bin/$id"
    if [[ $id == informant ]]; then
        icon="$repo/CE/informant/packaging/informant.svg"
    else
        icon="$repo/tools/installer/$id.svg"
    fi
    install -m644 "$icon" "$icons/$id.svg"
    cat > "$root/usr/share/applications/$id.desktop" <<DESKTOP
[Desktop Entry]
Type=Application
Name=$name
Exec=/usr/bin/$id
Icon=$id
StartupWMClass=$name
Terminal=false
Categories=AudioVideo;Audio;Midi;
Keywords=MIDI;synth;
DESKTOP
done

# INFOrmant embeds its own page at compile time.
for page in dist/index.html dist-interrogator/interrogator.html dist-forger/forger.html; do
    source="$repo/CE/web/${page%/*}"
    test -s "$repo/CE/web/$page" || { echo "Missing CE/web/$page. Build the pages first." >&2; exit 1; }
    cp -R "$source/." "$app/web/${page%/*}"
done
test -d "$repo/CE/profiles/test"
cp -R "$repo/CE/profiles/." "$app/profiles"
chmod -R u=rwX,go=rX "$app/web" "$app/profiles"

# The browser backend looks for unversioned library names at run time.
for lib in libwebkit2gtk-4.1 libjavascriptcoregtk-4.1 libsoup-3.0 libglib-2.0 libgtk-3; do
    ln -s "/usr/lib/$triplet/$lib.so.0" "$app/web-libs/$lib.so"
done
cd "$stage"
printf 'Source: conspire-suite\n\nPackage: conspire-suite\nArchitecture: any\n' > debian/control
# libremidi loads ALSA by name, so shlibdeps misses it.
dependencies=$(dpkg-shlibdeps -O "${binaries[@]}")
cat > "$root/DEBIAN/control" <<CONTROL
Package: conspire-suite
Version: $version
Architecture: $arch
Section: sound
Priority: optional
Maintainer: CONspire project <noreply@github.com>
Depends: ${dependencies#shlibs:Depends=}, libasound2t64, xwayland | xserver-xorg-core
Description: CONspire MIDI panel editor and companion applications
 Includes INFOrmant, Interrogator, Forger and shared device profiles.
CONTROL
dpkg-deb -Zxz -z1 --root-owner-group --build "$root" "$out/conspire-suite_${version}_${arch}.deb"
