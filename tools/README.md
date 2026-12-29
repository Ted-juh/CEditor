# Helpers that are not part of the product

Kept here so a new session does not have to rebuild them. Nothing here is built or shipped.

- `mingw.cmake`: CMake toolchain for a MinGW (x86_64-w64-mingw32, posix threads) build of `conspire` on Linux.
  `cmake -S . -B build-mingw -G Ninja -DCMAKE_TOOLCHAIN_FILE=<hub>/tools/mingw.cmake -DCMAKE_EXPORT_COMPILE_COMMANDS=ON`.
  CE/web/dist-informant/informant.html must exist first (`npm run build:informant`, or a placeholder in a scratch worktree).
- `mingw-check.sh <linux-build> <file.cpp>...`: one file at a time, MinGW `-fsyntax-only` with the flags of the Linux build. `win-case-shim/` maps Windows header names in the casing MSVC accepts and MinGW lacks.
- `msvc-minmax-shim/` + `msvc-minmax-sweep.py <mingw-build> <src-root>`: shows the `std::min`/`std::max` C2589 errors MSVC gives where a file includes `<windows.h>` without NOMINMAX. Found #248's problem; the sweep of 199 files found no other.
- `live-tests/`: local hooks (never commit them) and scripts used to test exported panels inside HoSTage under jackd (dummy driver) and Xvfb.
  - `open-feedback-245/hook245-local.diff`: hookMidi (inject MIDI on HoSTage's ALSA input) and hookWatch (log host parameter changes).
  - `closed-feedback-249/`: the #249 retest: `hook249-local.diff` (hookMidi, hookWatch, pluginout on the worker bridge, plug-in internal log), `all.sh`/`run.sh` driver, `single.py`, `burst3.py`, `bulk2.py`, `control.py`, `analyze*.py`, `timeline.py`. Paths inside point at the old session's scratch folder; change them to yours.
  None of this is MSVC, and none of it is a real device.
