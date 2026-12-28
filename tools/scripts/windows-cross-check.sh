#!/usr/bin/env bash
# Linux to Windows x64. Keep the build and Wine prefix separate from native builds.
set -euo pipefail
cd "$(dirname "$0")/../.."
hostage=false
if [[ ${1:-} == --hostage ]]; then
    hostage=true
    shift
fi
if (( $# > 1 )) || [[ ${1:-} == -* ]]; then
    echo "Usage: $0 [--hostage] [output-directory]" >&2
    exit 2
fi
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
# Wine names files through the Linux locale: without UTF-8 a path with a letter outside ASCII
# (the tests use one on purpose) cannot be made at all, and the tests fail for Wine's sake.
export LANG=C.UTF-8 LC_ALL=C.UTF-8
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

if [[ $hostage == true ]]; then
    # Only the eight hardware-free tests. The existing Windows PanelScan tools
    # use VST3 SDK headers under JUCE/. The PanelScan test uses only standard C++.
    build="$out/hostage"
    mkdir -p "$build"
    surface=CE/src/ControlSurface
    for unit in Ctrl49Protocol Ctrl49Reducer Ctrl49Session Ctrl49StagePages \
                Ctrl49RackDisplay Ctrl49PerformanceDisplay SurfaceBrowse; do
        "$cxx" -std=c++23 -ICE/src -c "$surface/$unit.cpp" -o "$build/$unit.o"
    done

    run_test() {
        local name=$1 standard=c++23
        if [[ $name == MachOArchitectures ]]; then standard=c++20; fi
        shift
        echo "Checking $name"
        "$cxx" "-std=$standard" -ICE/src "CE/tests/${name}Tests.cpp" "$@" -o "$build/$name.exe"
        "$wine" "$build/$name.exe"
    }

    # Wine starts in the repository root. Keep the lab path relative so its
    # sibling Lua sources can be read even when the checkout path has spaces.
    protocol="$build/Ctrl49Protocol.o"
    reducer=("$protocol" "$build/Ctrl49Reducer.o" "$build/Ctrl49Session.o")
    run_test Ctrl49Protocol "$protocol"
    run_test Ctrl49Reducer "${reducer[@]}"
    run_test Ctrl49ScreenLab '-DCTRL49_LAB_DIR="tools/ctrl49/screen-lab"'
    run_test Ctrl49PanelScan
    run_test Ctrl49StagePages "$build/Ctrl49StagePages.o"
    run_test Ctrl49RackDisplay "${reducer[@]}" "$build/Ctrl49RackDisplay.o" \
        "$build/Ctrl49PerformanceDisplay.o" "$build/SurfaceBrowse.o"
    run_test Ctrl49Preset "$protocol"
    run_test MachOArchitectures
    exit 0
fi

for project in plugin-probe informant conspire; do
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
