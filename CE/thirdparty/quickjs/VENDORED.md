# Vendored: QuickJS-ng

[QuickJS-ng](https://github.com/quickjs-ng/quickjs), the JavaScript engine that runs panel scripts in
CONspire, HoSTage and the exported plug-ins (`CE/core/scripting`). It replaces the QuickJS that choc
carried inside `choc_javascript_QuickJS.h` (Fabrice Bellard's release of 2021-03-27), as step 17 of
the Modus Operandi plan: our own code in place of choc, and the engine taken from its source.

The engine stays third-party, since writing a JavaScript engine is out of scope. The binding to it was
already our own and is unchanged: the bottom of `CE/core/scripting/src/JsScriptEngine.cpp`, on the
C API in `quickjs.h` (the 2 s limit on a call, the 512 KiB stack, depth 64, no module loader and no
job pump). Vendored rather than fetched, as every library here is, so the build works offline.

| | |
| --- | --- |
| Upstream | `https://github.com/quickjs-ng/quickjs` |
| Release | `v0.19.0` |
| Commit | `1be9d97be830a174ac53ff64fa3d819d264c62df` |
| Tarball | `https://codeload.github.com/quickjs-ng/quickjs/tar.gz/refs/tags/v0.19.0`, SHA-256 `99e20b45dc75293abad3a795957de1a5302e16bdbc707c93550aaf20c9891baf` |
| Licence | MIT (`LICENSE`, checked in the release itself): Fabrice Bellard, Charlie Gordon, Ben Noordhuis, Saúl Ibarra Corretgé |
| `quickjs.h` SHA-256 | `4776d697ac12b4ce8e6568c7f7a234dd9028d003e0ec7e610af1dec2d501a82f`, unmodified |
| `quickjs.c` SHA-256, upstream | `32679631ebfb4cf759f09271f4f68972a8898e89ec596fa715c2841688c13ad6` |
| `quickjs.c` SHA-256, as patched here | `b7ba4aeb8e74d64b70cb966c401d3e5e564867d5897cca5e165cdee12a55c632` |

## Why QuickJS-ng, not Bellard's 2021-03-27 that choc carried

Both are MIT. Bellard's 2021-03-27 source is C that relies on GCC extensions (computed gotos,
GCC builtins and attributes) that MSVC does not have. choc made it build with MSVC by turning the
whole engine into C++ inside its header, with its own changes. Taking that release from its source
would break the MSVC build of every program with scripting (the Windows programs are built with
MSVC); taking choc's C++ conversion would keep choc's code. QuickJS-ng is Bellard's engine carried
forward by a fork that builds with MSVC, GCC and Clang from the same C source, keeps the C API the
binding uses (four calls changed shape: `JS_IsArray`, `JS_IsError`, the interrupt handler's first
argument, and a string can be a rope, `JS_TAG_STRING_ROPE`), and makes regular releases.

## What is here

The engine's library sources, as they are in the release: `quickjs.c`, `quickjs.h`,
`quickjs-atom.h`, `quickjs-opcode.h`, `quickjs-c-atomics.h`, `cutils.h`, `list.h`, `dtoa.{c,h}`,
`libregexp.{c,h}`, `libregexp-opcode.h`, `libunicode.{c,h}`, `libunicode-table.h` and the three
`builtin-*.h` files `quickjs.c` includes, with `LICENSE`.

Left out: `quickjs-libc` (files, the OS module, workers: panel scripts get none of these), the `qjs`
and `qjsc` programs, the tests, test262, the docs, the examples and upstream's build files.
`CMakeLists.txt` here is our own: the `conspire_quickjs` static library, with the flags upstream
builds with (C11, `-funsigned-char`, and on MSVC `/experimental:c11atomics`).

## One local patch

In `quickjs.c`, marked `CONspire patch 1`, the same change the old QuickJS carried in choc:

**A variable read through a Proxy never threw "not defined".** The JavaScript prelude keeps a name a
script assigns without declaring it in that script's own context, behind a Proxy in the global
object's prototype chain. QuickJS hands a variable read that reaches an exotic object to its `get`
trap without the "throw if absent" flag (its own comment says "XXX: should pass throw_ref_error",
still there in v0.19.0), so reading another script's undeclared name gave `undefined` instead of
`'tally' is not defined`. The read now asks the object's `has` first. `typeof` does not pass the flag
and is unchanged. The ScriptRuntime check "reading another script's undeclared name fails as a name
that is not defined" fails without it.

## To update

Download a new release, copy the same files over these, re-apply the patch above (search for
`should pass throw_ref_error`), and update the table. Check `LICENSE`, and that the file list
`quickjs.c` includes has not grown. Then run the scripting tests (`ctest -R "ScriptRuntime|ScriptSupport"`).
