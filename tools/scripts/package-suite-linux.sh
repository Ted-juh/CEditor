#!/usr/bin/env bash
# One shared profile tree for CONspire and Interrogator. HoSTage ships separately.
#
#   package-suite-linux.sh <root build> <output dir> [version] [template build]
#
# The template build is CE/plugin-probe configured with -DCONSPIRE_TEMPLATE_PLAYER=ON and built
# (targets PanelProbe_vst3 PanelProbe_clap PanelLV2 PanelPlayer). Given one, the package carries
# CONspire's export templates and the exporter beside the program, as the Windows installer does,
# and CONspire exports from them; without one it carries neither.
set -euo pipefail
umask 022
build=$(realpath "${1:?pass the root CMake build directory}")
out=$(realpath -m "${2:?pass the package output directory}")
version=${3:-0.2.0}
template_build=${4:+$(realpath "$4")}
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

install -Dm644 "$repo/CE/thirdparty/quickjs/LICENSE" "$root/usr/share/doc/conspire-suite/quickjs.txt"

binaries=()
for name in CONspire INFOrmant Interrogator Forger; do
    id=${name,,}
    install -m755 "$build/CE/$id/$name" "$app/$name"
    install -Dm644 "$build/CE/$id/THIRD-PARTY-NOTICES.txt" "$root/usr/share/doc/conspire-suite/$name-THIRD-PARTY-NOTICES.txt"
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

if [[ -n $template_build ]]; then
    # Exports::installedTemplates finds templates/ and tools/scripts/export-panel-template.mjs
    # beside the program. Each plug-in's editor is conspire-editor-gtk.so (in the host's process)
    # or the conspire-editor helper (in a GTK 2 host), beside its binary: inside the VST3 and LV2
    # bundles, and beside the CLAP, from where the exporter copies them into each CLAP's folder.
    players="$template_build/plugins"
    templates="$app/templates"
    mkdir -p "$templates"
    cp -R "$players/ConspireTemplate.vst3" "$players/ConspireTemplate.lv2" "$templates/"
    install -m755 "$players/ConspireTemplate.clap" "$players/ConspireTemplate" "$players/conspire-editor" \
                  "$players/conspire-editor-gtk.so" "$templates/"
    install -m644 "$players/THIRD-PARTY-NOTICES.txt" "$templates/"
    for binary in "$templates"/ConspireTemplate.clap "$templates"/ConspireTemplate.vst3/Contents/*-linux/ConspireTemplate.so \
                  "$templates"/ConspireTemplate.lv2/player.so; do
        for part in conspire-editor conspire-editor-gtk.so; do
            test -s "$(dirname "$binary")/$part" || { echo "Missing $part beside $binary." >&2; exit 1; }
        done
    done
    mkdir -p "$app/tools/scripts/shared/utils" "$app/CE"
    cp -R "$repo/tools/scripts/." "$app/tools/scripts"
    for helper in product.js utils/exportIdentity.js utils/panelIdentityInputs.js; do
        install -m644 "$repo/CE/web/src/CE_Application/$helper" "$app/tools/scripts/shared/$helper"
    done
    echo '{"type":"module"}' > "$app/tools/scripts/shared/package.json"
    ln -s ../profiles "$app/CE/profiles"   # the exporter reads CE/profiles/test under its root
    chmod -R u=rwX,go=rX "$templates" "$app/tools"
fi

# The browser backend looks for unversioned library names at run time.
for lib in libwebkit2gtk-4.1 libjavascriptcoregtk-4.1 libsoup-3.0 libglib-2.0 libgtk-3; do
    ln -s "/usr/lib/$triplet/$lib.so.0" "$app/web-libs/$lib.so"
done
cd "$stage"
printf 'Source: conspire-suite\n\nPackage: conspire-suite\nArchitecture: any\n' > debian/control
dependencies=$(dpkg-shlibdeps -O "${binaries[@]}")
cat > "$root/DEBIAN/control" <<CONTROL
Package: conspire-suite
Version: $version
Architecture: $arch
Section: sound
Priority: optional
Maintainer: CONspire project <noreply@github.com>
Depends: ${dependencies#shlibs:Depends=}, xwayland | xserver-xorg-core${template_build:+, nodejs}
Description: CONspire MIDI panel editor and companion applications
 Includes INFOrmant, Interrogator, Forger and shared device profiles.
CONTROL
dpkg-deb -Zxz -z1 --root-owner-group --build "$root" "$out/conspire-suite_${version}_${arch}.deb"
