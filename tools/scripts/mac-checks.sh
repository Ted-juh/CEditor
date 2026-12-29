#!/bin/sh
# Quit audio hosts first. From a full checkout run sh tools/scripts/mac-checks.sh
# Requires Xcode command line tools, Node/npm, CMake 3.25+ and Ninja.
set -u
cd "$(dirname "$0")/../.." || exit 1
out=$PWD/build/mac-checks
suite=$out/suite
host=$suite/CE/hostage
au=$out/gaia
panel='CE/panels/Roland GAIA SH-01.conspire'
mkdir -p "$out" || exit 1
log=$out/checks.log
table=$out/results.txt
: >"$log" && : >"$table" || exit 1
failed=0

step() {
    label=$1
    shift
    printf 'Checking %s...\n' "$label"
    printf '\n--- %s ---\n' "$label" >>"$log"
    if "$@" >>"$log" 2>&1; then
        printf 'PASS  %s\n' "$label" >>"$table"
        return 0
    fi
    printf 'FAIL  %s\n' "$label" >>"$table"
    failed=1
    return 1
}

finish() {
    tee -a "$log" <"$table"
    printf 'Report: %s\n' "$log"
    exit "$failed"
}

tools() {
    [ "$(uname -s)" = Darwin ] || { echo 'Run this on macOS.'; return 1; }
    sw_vers && uname -m && xcrun --sdk macosx --show-sdk-path &&
        xcrun clang++ --version && cmake --version && ninja --version &&
        node --version && npm --version && command -v auval && command -v codesign
}

pages() (
    cd CE/web && npm ci && npm run build && npm run build:informant
)

configure() {
    src=$1
    dest=$2
    shift 2
    cmake -S "$src" -B "$dest" -G Ninja -DCMAKE_BUILD_TYPE=Release "$@"
}

scan() {
    "$host/HoSTagePluginScanner" --scan AudioUnit:system >"$out/au-scan.xml" || return 1
    grep -o 'ceId="AU-[^"]*"' "$out/au-scan.xml" | head -20
    grep -q 'ceId="AU-aumu-dls -appl"' "$out/au-scan.xml" &&
        grep -q 'ceId="AU-aufx-dely-appl"' "$out/au-scan.xml"
}

exercise() {
    "$host/HoSTageWorkerProgramsTests" "$host/HoSTagePluginScanner" \
        "$host/HoSTagePluginWorker" AudioUnit:system "$1"
}

# The Mac template builds CLAP and VST3. PanelAU requires a baked document.
gaia() {
    mkdir -p "$au" &&
    node tools/scripts/prepare-export-panel.mjs "$panel" "$au/panel.conspire" || return 1
    codes=$(node --input-type=module - "$panel" <<'JS'
import { readFileSync } from 'node:fs';
import { panelId } from './tools/scripts/lib/playerData.mjs';
import { deriveIdentity } from './CE/web/src/CE_Application/utils/exportIdentity.js';
const {panelGuid, exportSettings} = JSON.parse(readFileSync(process.argv[2], 'utf8'));
const {auSubtype} = deriveIdentity(panelGuid, 'Gaia', exportSettings.vendor,
    exportSettings.manufacturerCode, exportSettings.version);
console.log(panelId(panelGuid), auSubtype, exportSettings.manufacturerCode);
JS
    ) || return 1
    id=${codes%% *}
    pair=${codes#* }
    subtype=${pair%% *}
    maker=${pair#* }
    configure CE/plugin-probe "$au" "-DCE_VST_PANEL_PATH=$au/panel.conspire" \
        -DPANEL_REQUIRE_ENGINES=ON -DPANEL_NAME=Gaia "-DPANEL_ID=$id" \
        "-DPANEL_AU_SUBTYPE=$subtype" "-DPANEL_AU_MANUFACTURER=$maker" &&
        cmake --build "$au" --target PanelAU &&
        codesign --verify --strict "$au/plugins/Gaia.component"
}

registered() {
    awk -v s="$subtype" -v m="$maker" '$1=="aumu" && $2==s && $3==m {found=1} END {exit !found}' "$out/registered.txt"
}

validate() (
    # Never validate a pre-existing copy by mistake or replace a user's component.
    auval -a >"$out/registered.txt" || exit 1
    if registered; then
        echo "Already registered: aumu $subtype $maker. Use a clean VM account."
        exit 1
    fi
    components=$HOME/Library/Audio/Plug-Ins/Components
    testBundle=$components/CONspire-Gaia-check-$$.component
    mkdir -p "$components" && mkdir "$testBundle" || exit 1
    trap 'rm -rf "$testBundle"' 0
    trap 'exit 1' HUP INT TERM
    ditto "$au/plugins/Gaia.component" "$testBundle" || exit 1
    # The registrar can notice the new bundle asynchronously.
    tries=0
    while [ "$tries" -lt 10 ]; do
        auval -a >"$out/registered.txt" && registered && break
        tries=$((tries + 1))
        sleep 1
    done
    echo "auval -v aumu $subtype $maker"
    auval -v aumu "$subtype" "$maker"
)

step 'Mac tools' tools || finish
step 'Web pages' pages || finish
if step 'Suite configure' configure . "$suite" -DHOSTAGE_TEST_PLUGIN:STRING=AudioUnit:system \
    '-DHOSTAGE_TEST_PLUGIN_CLASS:STRING=AU-aumu-dls -appl'; then
    step 'Suite build' cmake --build "$suite" -- -k 0 &&
        step 'CTest including DLS synth' ctest --test-dir "$suite" -C Release --output-on-failure --no-tests=error
    if step 'Worker and scanner' cmake --build "$suite" --target HoSTagePluginScanner HoSTagePluginWorker HoSTageWorkerProgramsTests; then
        step 'Apple AU scan' scan
        step 'AUDelay audio and state' exercise AU-aufx-dely-appl
        step 'MatrixReverb presets' exercise AU-aufx-mrev-appl
    fi
fi
step 'Template configure' configure CE/plugin-probe "$out/template" -DCONSPIRE_TEMPLATE_PLAYER=ON &&
    step 'Template build' cmake --build "$out/template" --target PanelProbe_clap PanelProbe_vst3
step 'GAIA AU build and signature' gaia && step 'GAIA AU validation' validate
finish
