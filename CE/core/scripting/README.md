# The scripting runtime, with no framework under it (Modus Operandi plan, step 10)

The panel-scripting runtime from `CE/core/scripting/src/`, ported to the standard library and `cv::Value`
(`CE/core/value`). It builds as a CMake project of its own, and `ScriptingHasNoJuce` fails if the
old framework comes back into a source file, the test program or the build's cache.

    cmake -S CE/core/scripting -B build/scripting -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build/scripting
    ctest --test-dir build/scripting --output-on-failure

The first configure needs the network: FetchContent pulls Lua 5.4 and sol2, as the root build does.
`-DCONSPIRE_PYTHON=ON` adds the embedded CPython engine (3.12 or later, development files needed)
and its test; `-DCONSPIRE_NATIVE_HANDLERS=ON` adds the native-handler loader and its test.

## What is here

| File | From | Notes |
| --- | --- | --- |
| `src/ScriptRuntime.{h,cpp}` | `CE/core/scripting/src/` | The runtime and the host interface (`ScriptHostApi`, `ScriptEngine`). |
| `src/LuaScriptEngine.cpp` | same | Lua 5.4 through sol2. |
| `src/JsScriptEngine.cpp` | same | QuickJS, from `CE/thirdparty/choc/choc/javascript/`, by its C API. |
| `src/PythonScriptEngine.cpp` | same | CPython; its watchdog is a `std::thread`. |
| `src/NativeHandlerEngine.cpp`, `NativeHandlerAbi.h`, `NativeHandlerCrashGuard.{c,h}` | same | dlopen/LoadLibrary and `std::filesystem` for the module and its private copy. |
| `src/TimerManager.h` | same | Driven by the host: see below. |
| `src/MidiInDecoder.h`, `src/ScriptColours.h`, `src/BridgeScriptHost.h` | same | |
| `src/ProfileChecksums.h` | `CE/src/DeviceProfile/` | A copy, until the device-profile port gives it one home. |
| `../base/include/cb/Text.h` | new | UTF-8 `std::string` helpers, `conspire::txt` (moved to cb, shared with HoSTage). |
| `../base/include/cb/Values.h` | new | Conversions on `cv::Value` with the old value type's rules (see below); `conspire::values`, seen from `conspire::scripting`. |

## Conventions the rest of the port should follow

- **Text is `std::string`, UTF-8.** Case folding (`txt::toLowerCase`, `equalsIgnoreCase`) is ASCII
  only; every name a script compares that way (languages, scopes, action names) is ASCII.
- **A value is `cv::Value`, and it is a value.** The old type shared objects and lists by
  reference, so code written for it kept pointers into temporaries and mutated copies expecting
  the original to change. `Values.h` deletes `objectOf` and `arrayOf` of a temporary, and `prop` of
  a temporary returns by value, so the compiler finds the first kind; two such pointers in
  `ScriptRuntime.cpp` read freed memory before that.
- **Conversions keep the old rules** (`textOf`, `intOf`, `doubleOf`, `boolOf`): a whole decimal is
  written "64.0", a decimal its shortest round-trip digits, plainly between 1e-5 and 1e6 and with an
  exponent outside ("1.0e21"); text becomes a number by its leading digits ("12abc" is 12, "1e3" is
  1 as a whole number and 1000 as a decimal); text is true when its number is not 0 or it reads
  "true" or "yes". `tests/SupportTests.cpp` pins each, with the results taken from the old type.
- **JSON is `cv::write`**: compact (`{"k":1}` where the old writer put spaces after `,` and `:`),
  and a decimal round-trips exactly (the old writer kept 15 decimals). Non-finite numbers are null.
- **No message loop of its own.** `TimerManager` asks its host to call `poll()` every `tickMs` while
  a timer runs (`setTicker`), and a test drives it with `setClock` and `pollAt`. `ScriptRuntime`
  records the thread it was made on and asserts that every entry point runs there.
- **Log lines** that had no host to go to (`writeLog`) go to `std::clog`.

## What the tests cover

- `ScriptRuntime` (`tests/ScriptRuntimeTests.cpp`): the old `CONspireScriptingTests`, check for
  check: 907 checks, the same 907 the old build passes on Linux. Two blocks used the player's
  `PanelValueModel`; they use `TestPanelModel`, a stand-in in the test with the three calls they need.
- `ScriptSupport` (`tests/SupportTests.cpp`): text and value conversions, JSON, the timers, colours.
- `MidiInDecoder` (`tests/MidiInDecoderTests.cpp`): the shared fixture
  `CE/core/scripting/tests/fixtures/midiInCases.json`, 10 of 10, as the old test.
- `PythonScriptEngine` (`tests/PythonScriptEngineTests.cpp`, with `CONSPIRE_PYTHON`): the old
  `CONspirePythonScriptTests`, 97 of 97, the same checks the old build passes.
- `NativeHandlerEngine` (`tests/NativeHandlerEngineTests.cpp`, with `CONSPIRE_NATIVE_HANDLERS`): the
  checks of `tools/scripts/nativeHandlers/cpp/verify-host.mjs`, against `tests/native/HandlerModule.cpp`
  built beside the test program, 12 of 12. The same program also passes against a module made by
  the exporter's own generator (`genCpp.mjs`), which was checked by hand on 2026-12-28.
- `ScriptingHasNoJuce`.

Not checked: MSVC and Windows. The code behind `_WIN32` (module paths, `LoadLibraryW`, the SEH
crash guard) was not compiled here, and GCC accepts some code MSVC refuses.
