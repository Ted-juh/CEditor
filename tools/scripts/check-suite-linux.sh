#!/usr/bin/env bash
# Smoke-test the actual Debian payload in isolation, without installing it.
set -euo pipefail
deb=$(realpath "${1:?pass the conspire-suite .deb}")
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
dpkg-deb -x "$deb" "$work"
cd "$work"
desktop-file-validate usr/share/applications/*.desktop
test -s usr/lib/conspire-suite/profiles/test/test-cc-synth.mo-device.json
export HOME="$work/home" XDG_CONFIG_HOME="$work/config" XDG_CACHE_HOME="$work/cache" XDG_DATA_HOME="$work/data"
mkdir -p "$HOME" "$XDG_CONFIG_HOME" "$XDG_CACHE_HOME" "$XDG_DATA_HOME"
unset CONSPIRE_DATA_DIR INTERROGATOR_DATA_DIR INFORMANT_DATA_DIR
export GDK_BACKEND=x11 WEBKIT_DISABLE_COMPOSITING_MODE=1
for program in conspire informant interrogator forger; do
    unset "${program^^}_DEV_URL" "${program^^}_WEB_ROOT"
    test -s "usr/share/icons/hicolor/scalable/apps/$program.svg"
    export "${program^^}_LOG=1"
    xvfb-run -a bash -eu -c '
        "usr/bin/$1" > "$1.log" 2>&1 &
        pid=$!
        trap "kill $pid 2>/dev/null || true; wait $pid || true" EXIT
        for ((i=0; i<1200; ++i)); do
            kill -0 "$pid" 2>/dev/null || break
            if grep -Eq "page ready|the page is listening" "$1.log"; then
                echo "$1 ready"
                exit 0
            fi
            sleep 0.1
        done
        echo "$1 failed to reach page readiness" >&2
        tail -40 "$1.log" >&2
        exit 1
    ' check "$program"
done
