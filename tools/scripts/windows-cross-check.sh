#!/usr/bin/env bash
# Linux to Windows x64. Keep the build and Wine prefix separate from native builds.
set -euo pipefail
cd "$(dirname "$0")/../.."
mkdir -p "${1:-build/windows-cross}"
out=$(realpath "${1:-build/windows-cross}")
wine=$(command -v wine64 || command -v wine || echo /usr/lib/wine/wine64)
[[ -x $wine ]] || { echo "Install Wine with 64-bit support" >&2; exit 1; }
cxx=x86_64-w64-mingw32-g++-posix
cat > "$out/mingw.cmake" <<'EOF'
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR AMD64)
set(CMAKE_C_COMPILER x86_64-w64-mingw32-gcc-posix)
set(CMAKE_CXX_COMPILER x86_64-w64-mingw32-g++-posix)
set(CMAKE_RC_COMPILER x86_64-w64-mingw32-windres)
EOF

export WINEPREFIX="$out/wine"
export WINEARCH=win64
unset TMPDIR
if [[ -z ${XDG_RUNTIME_DIR:-} ]]; then
    export XDG_RUNTIME_DIR=/run/user/$(id -u)
    if [[ ! -d $XDG_RUNTIME_DIR ]]; then
        export XDG_RUNTIME_DIR="$out/runtime"
        mkdir -p -m 700 "$XDG_RUNTIME_DIR"
    fi
fi
# Discover both the versioned compiler directory and the target runtime directory.
for dll in libstdc++-6.dll libwinpthread-1.dll; do
    path=$("$cxx" -print-file-name="$dll")
    [[ -f $path ]] || { echo "MinGW could not find $dll" >&2; exit 1; }
    dir=$(dirname "$(realpath "$path")")
    export WINEPATH="Z:${dir//\//\\}${WINEPATH:+;$WINEPATH}"
done

for project in plugin-probe informant; do
    if [[ $project == informant ]]; then
        (cd CE/web && npm run build:informant)
    fi
    build="$out/$project"
    cmake -S "CE/$project" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE="$out/mingw.cmake" -DCMAKE_CROSSCOMPILING_EMULATOR="$wine"
    cmake --build "$build" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-2}"
    if [[ $project == plugin-probe ]]; then
        module="$build/plugins/VST3/Panel Probe.vst3/Contents/x86_64-win/Panel Probe.vst3"
        [[ -f $module ]] || { echo "Missing $module" >&2; exit 1; }
    fi
    ctest --test-dir "$build" --output-on-failure --no-tests=error
done
