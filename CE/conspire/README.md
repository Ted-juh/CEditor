# CONspire on choc and our own code

Plan step 10: CONspire without JUCE. This program shows the same page as the old one (`CE/web`) and
answers it over its own bridge, `window.__conspire__` (`src/Bridge.cpp`). Nothing here includes,
links or names JUCE, and the `CONspireHasNoJuce` test fails if anything ever does.

```bash
(cd CE/web && npm ci && npm run build)
cmake -S CE/conspire -B build/conspire -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/conspire
ctest --test-dir build/conspire --output-on-failure
build/conspire/CONspire
```

On Linux it needs `libgtk-3-dev libwebkit2gtk-4.1-dev`; on Windows the WebView2 runtime, which
Windows 11 has.

| Variable | Does |
|---|---|
| `CONSPIRE_WEB_ROOT` | Shows that built `dist` folder instead of the one found beside or above the program |
| `CONSPIRE_DEV_URL` | Shows the Vite dev server (`http://localhost:5173`) |
| `CONSPIRE_DATA_DIR` | Keeps settings there instead of `Modus Operandi/CONspire` in the user's data folder |
| `CONSPIRE_LOG` | Writes what happens to stderr, including every event that has no handler yet |
| `CONSPIRE_DEBUG` | Lets the web view's inspector open |

## What it answers so far

Settings (`settings.json`, new and empty in beta), the open panels and script workspaces, saving a
panel the person chose, opening a panel by path, file data and file information, and quitting
only when the page agrees. The page reads and writes only files the person chose, opened before,
or pictures and fonts beside a document they opened (`src/FileAccess.cpp`).

The rest of the page's events come in streams (the hub's `BOARD.md`, "Step 10 streams"): file
dialogs and windows here next, then the device-profile engine, MIDI, scripting, OSC, the player
and export. `CONSPIRE_LOG=1` names each event the page sends that has no handler yet.
