#!/bin/sh
# Usage: mingw-check.sh <linux-build-dir-with-compile_commands.json> <source.cpp>...
# Takes each file's -I/-D/-std flags from the Linux build, drops Linux-only ones, and runs a
# MinGW -fsyntax-only on it (Windows branches compiled, nothing linked). Not MSVC.
B="$1"; shift
for f in "$@"; do
  flags=$(python3 -I - "$B/compile_commands.json" "$(realpath "$f")" <<'PY'
import json, shlex, sys
cc = json.load(open(sys.argv[1])); target = sys.argv[2]
for e in cc:
    if e['file'] == target or e['file'].endswith(target):
        args = shlex.split(e.get('command') or ' '.join(e['arguments']))
        out, skip = [], False
        for a in args:
            if skip: skip = False; continue
            if a in ('-isystem',): skip = True; continue
            if a.startswith('-I'):
                p = a[2:]
                if any(k in p for k in ('gtk', 'glib', 'webkit', 'cairo', 'pango', 'harfbuzz', 'gdk', 'atk', 'libsoup', 'dbus', 'pipewire', 'spa-0')): continue
                out.append(a)
            elif a.startswith('-D') and a not in ('-DLINUX=1',) and 'PIPEWIRE' not in a: out.append(a)
            elif a.startswith('-std='): out.append('-std=gnu++20' if 'c++' in a else a)
        print(' '.join(shlex.quote(x) for x in out)); break
PY
)
  [ -z "$flags" ] && { echo "no compile line for $f"; continue; }
  eval x86_64-w64-mingw32-g++-posix -fsyntax-only -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 \
       -I"$(dirname "$0")/win-case-shim" $flags "\"$f\"" && echo "ok  $f" || echo "ERR $f"
done
# For what MSVC sees of <windows.h>'s min/max, add before $flags:
#   -I<hub>/tools/msvc-minmax-shim -include <hub>/tools/msvc-minmax-shim/pre.h
# (nmm-sweep.py runs that over a whole MinGW build's compile_commands.json)
