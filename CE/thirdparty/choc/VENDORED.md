# Vendored: choc (twenty-one headers)

Headers from Tracktion's [choc](https://github.com/Tracktion/choc), ISC licence (`LICENSE.md`
beside this file). Header-only; the root `CMakeLists.txt` exposes them as the `ce_choc` interface
target, and INFOrmant (`CE/informant/`) adds `CE/thirdparty/choc` to its include path itself.
Vendored rather than fetched for the same reason as JUCE and SQLite: the build works offline.

Three uses:

- **The player plug-in's script-MIDI output queue**, `CE/src/Player/ScriptMidiOutQueue.h`:
  `containers/choc_VariableSizeFIFO.h`, `threading/choc_SpinLock.h`, `platform/choc_Assert.h`.
- **INFOrmant's window and web view** (Modus Operandi plan, step 3): `gui/choc_DesktopWindow.h`,
  `gui/choc_WebView.h`, `gui/choc_MessageLoop.h`, and the headers they include
  (`containers/choc_Value.h`, `math/`, `platform/`, `text/`).
- **QuickJS for the scripting runtime** (`CE/core/scripting/`, plan step 10): `javascript/choc_javascript.h`
  and `javascript/choc_javascript_QuickJS.h`, the latter included by `JsScriptEngine.cpp` alone. The
  rest of `javascript/` (Duktape, V8) is left out, as are `audio/`, `network/` and `memory/`.

| | |
| --- | --- |
| Upstream | `https://github.com/Tracktion/choc`, `VERSION.txt` 1.0.1 |
| Commit | `80dac825ed75fc0d44dfe5cf79439f7b5344cbb4` (2026-12-07), all headers but the FIFO |
| FIFO commit | `9606a6615b592605993d92733cdfd6ca6ecbd825` (2026-08-16), with the patches below |
| `choc/threading/choc_SpinLock.h` SHA-256 | `cd1bd0e1599dbc3949d4752dc2ee2a13c4c4ba82728c24f3b3d7bbba86a8f525`, unmodified, the same at both commits |
| `choc/platform/choc_Assert.h` SHA-256 | `3d26633e425cd35f74f740bcbae146a75078d8ffa71b94cc5157078d737fb01e`, unmodified, the same at both commits |
| `choc/containers/choc_VariableSizeFIFO.h` SHA-256, upstream at the FIFO commit | `6fb4d3ad3ef1be0a6ddd6ed92f9594a87c43926acb74afd645319ab99fd4d8ce` |
| `choc/containers/choc_VariableSizeFIFO.h` SHA-256, as patched here | `577d4f0cbc31176cd8f3967ebe61da2d277d939a13e631a3410a19ea9022e683` |
| `choc/javascript/choc_javascript.h` SHA-256 | `30442e3ff5b6991ccded15a28066d0a5224a9d5c6923e31b2232f50be5298e66`, unmodified, at the commit above |
| `choc/javascript/choc_javascript_QuickJS.h` SHA-256, upstream at the commit above | `c7b521f264a98cb172360d82fc81a3a56b2c9e87754868eaaf8adb5430bbb06e` |
| `choc/javascript/choc_javascript_QuickJS.h` SHA-256, as patched here | `0da66913e20612f7be8edb3cae2b9e47a507399cc0287893fb9c4863ce964a32` |

**The Windows web view carries Microsoft's WebView2Loader.** `gui/choc_WebView.h` embeds the bytes
of `WebView2Loader.dll` (so INFOrmant needs no WebView2 SDK), under Microsoft's own BSD-style
licence, which the header quotes in full near the end. INFOrmant's About panel lists it.

**Two open reports from the plan, checked 2026-12-26 against the commit above.** Keyboard focus in
the Windows web view (choc pull request 117) is fixed upstream: `f39ff4d`, "Windows WebView: pass
keyboard focus to the WebView2 control when its host window gets focus" (2026-12-07). Several web
views opened at the same moment (choc issue 116): no commit names it. INFOrmant opens one.

## Local patches

Patches 1 to 3 are in `choc_VariableSizeFIFO.h`, each marked `CEditor patch N` in the file; patch 4
is in `gui/choc_WebView.h`, and patch 5 in `choc_javascript_QuickJS.h`, marked `CONspire patch 1`. The
first two were found by stress-testing the FIFO under AddressSanitizer before using it
(`docs/design/checkers-run-2026-10-02.md`); both are still in upstream at the commit above.

1. **A full FIFO could read as empty.** `push` accepted an item ending exactly at `capacity`,
   which wraps the write position to 0. With the read position also at 0, the two are equal, which
   is how the FIFO says "empty": every queued item was lost, then overwritten. `>` became `>=`, so
   such an item wraps to the start instead, or is refused when there is no room there.
   `ScriptMidiOutQueueTests` "four messages that fill the queue to the byte" fails without it.
2. **A write past the end of the buffer.** When an item does not fit at the end, `push` writes a
   4-byte "skip to the start" header at the write position, which can be within 4 bytes of the end.
   The buffer had one spare byte. It now has a whole header's worth. AddressSanitizer reported the
   overrun on the first random stress run; in a plain build it lands in allocator slack and nothing
   shows.
3. **A missing include.** The header uses `std::memcpy` and `std::memset` without `<cstring>`,
   and compiles only where something else included it first.
4. **Page zoom** (`gui/choc_WebView.h`, CONspire's interface size, Settings → General). choc's
   web view had no way to scale the page. `WebView::setZoom (factor)` calls each system's own:
   WebView2's `put_ZoomFactor`, WebKitGTK's `webkit_web_view_set_zoom_level`, WKWebView's
   `setPageZoom:`. Upstream has nothing like it; keep it when updating.
5. **A variable read through a Proxy never threw "not defined".** The JavaScript prelude keeps a
   name a script assigns without declaring it in that script's own context, behind a Proxy in the
   global object's prototype chain. QuickJS (2021-03-27, as choc carries it) hands a variable read
   that reaches an exotic object to its `get` trap without the "throw if absent" flag (its own
   comment says "XXX: should pass throw_ref_error"), so reading another script's undeclared name
   gave `undefined` where the old runtime's QuickJS threw `'tally' is not defined`. The read now
   asks the object's `has` first. `typeof` does not pass the flag and is unchanged. The
   ScriptRuntime check "reading another script's undeclared name fails as a name that is not
   defined" fails without it.

## To update

Copy the same headers and `LICENSE.md` from a new commit, and update the table.

**The FIFO is kept at its old commit on purpose.** Upstream fixed patch 1 itself in `2d51fb6`
("Resolve edge case where FIFO can overflow"), differently: it refuses an item that would end
exactly at `capacity` only while the read position is 0, where patch 1 always wraps it. It also
enlarged the buffer for patch 2. `<cstring>` (patch 3) is still missing upstream. Taking upstream's
FIFO changes the player's MIDI queue, so do it as a change of its own: copy it in, re-apply patch 3,
then run `CEditorScriptMidiOutTests` in a plain build and under AddressSanitizer and
ThreadSanitizer, and `tools/rtsan/run.sh sysex`, which should report nothing.
