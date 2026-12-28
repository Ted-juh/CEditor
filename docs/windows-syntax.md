# Checking the Windows paths from Linux

This checks the C++20 syntax of INFOrmant and Panel Probe. MinGW-w64 provides the Windows headers. Both compilers select the x64 Windows branches themselves. The check covers WinMM, our window and web view on Win32 and WebView2 (`CE/core/window`), and the Windows file paths. INFOrmant disables WinRT and Windows MIDI Services.

**Still test on Windows.** Neither pass uses Microsoft’s STL or verifies MSVC, linking, the CLAP/VST3 wrapper builds, installer behavior, WebView2 at runtime, MIDI devices or DAWs. Run the Windows instructions in the two programs’ READMEs. Clang with the GNU target and Microsoft extensions is a second parser. It cannot stand in for the MSVC target.

## Reproduce

On Debian 13 install `g++-mingw-w64-x86-64-posix`, `clang-19` and CMake 3.25 or newer. Use Bash. Set I and P to absolute paths to the two CE directories. They may be in different worktrees while the PRs are open. Build the INFOrmant page first with `npm ci` and `npm run build:informant` in its CE/web directory.

The script generates the two embedded resources in a temporary directory. Run once with `MODE=gcc` and once with `MODE=clang`. Use `MODE=msvc` only with a configured Microsoft SDK and STL include environment. On a bare Linux machine this last command stops at missing headers such as `<array>` or `<cstdint>`.

```bash
set -eu
I=${I:-"$PWD/CE"}
P=${P:-"$PWD/CE"}
out=$(mktemp -d)
cmake -DWEB_DIR="$I/web/dist-informant" -DOUTPUT="$out/InformantWebResources.cpp" \
  -P "$I/informant/cmake/EmbedWeb.cmake"
cat >"$out/page.cmake" <<'CMAKE'
file(READ "${probe}/web/index.html" HTML)
configure_file("${probe}/cmake/Page.h.in" "${CMAKE_CURRENT_LIST_DIR}/Page.h" @ONLY)
CMAKE
cmake -Dprobe="$P/plugin-probe" -P "$out/page.cmake"

gcc=x86_64-w64-mingw32-g++-posix
case ${MODE:-gcc} in
  gcc) compiler=("$gcc") ;;
  clang)
    cxx=$("$gcc" -print-file-name=include)/c++
    compiler=(clang++-19 --target=x86_64-w64-windows-gnu -fms-extensions
      --sysroot="${MINGW_ROOT:-/usr/x86_64-w64-mingw32}"
      -isystem "$cxx" -isystem "$cxx/x86_64-w64-mingw32") ;;
  msvc) compiler=(clang++-19 --target=x86_64-pc-windows-msvc -fms-compatibility -fms-extensions) ;;
  *) exit 2 ;;
esac
compiler+=(-std=c++20 -DNDEBUG -fsyntax-only)
inf=(-I"$I/informant/src" -I"$I/core/midi/include" -I"$I/core/value/include" -I"$I/core/window/include" -DUNICODE=1 -D_UNICODE=1)
probe=(-I"$P/plugin-probe/src" -I"$P/thirdparty/clap/include" -I"$out" -I"$P/core/value/include" -I"$P/core/window/include")
win=(-I"$I/core/window/include" -I"$I/core/value/include" -isystem "$I/thirdparty/webview2/build/native/include"
  -DUNICODE -D_UNICODE -DNOMINMAX -DWIN32_LEAN_AND_MEAN -D_WIN32_WINNT=0x0A00)

"${compiler[@]}" "${inf[@]}" '-DINFORMANT_VERSION="0.1.0"' \
  "$I"/informant/src/*.cpp "$I/informant/tests/InformantTests.cpp" "$out/InformantWebResources.cpp"
"${compiler[@]}" "${inf[@]}" "$I"/core/midi/src/{MidiSystem,WinMM}.cpp "$I/core/midi/tests/NativeTest.cpp"
"${compiler[@]}" "${probe[@]}" -DPROBE_EDITOR=1 "$P"/plugin-probe/src/{Editor,Plugin}.cpp
"${compiler[@]}" "${probe[@]}" "$P/plugin-probe/src/Entry.cpp" "$P"/plugin-probe/tests/{Knob,Plugin}Test.cpp
"${compiler[@]}" "${win[@]}" "$I/core/window/src/WebView.cpp" "$I"/core/window/src/windows/*.cpp
```

`WebView2.h` includes `EventToken.h`, which MinGW-w64 ships as `eventtoken.h`: on a case-sensitive file system, add a directory holding an `EventToken.h` that includes `<eventtoken.h>`. Keep the list and definitions aligned with both programs’ CMake files when updating dependencies.
