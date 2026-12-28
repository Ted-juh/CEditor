# Build and run CONspire on Linux

The filename survives for existing links. The editor builds natively with
CMake and uses GTK and WebKitGTK. The earlier Wine bootstrap is obsolete.

For an editor-only build, start at the repository root with Node, npm,
CMake, Ninja and a C++20 compiler. On Debian or Ubuntu install the development
headers before configuring.

```sh
sudo apt install libgtk-3-dev libwebkit2gtk-4.1-dev libasound2-dev xvfb xauth
(cd CE/web && npm ci && npm run build)
cmake -S CE/conspire -B build/conspire -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/conspire --target CONspire
CONSPIRE_LOG=1 xvfb-run -a build/conspire/CONspire
```

On a desktop omit `xvfb-run -a`. Leave `CONSPIRE_DEV_URL` unset. Check the
reported page directory and open a panel. A running process alone cannot
confirm that the editor loaded. On a headless machine, keep the terminal
open while checking the log and stop the process with Ctrl+C.

For the whole suite see [the root build](../CLAUDE.md). The root build also
needs the INFOrmant page, HoSTage dependencies and network access for
scripting dependencies on first configure.

Linux exercises the native bridge and WebKitGTK. Check WebView2 and MSVC on
Windows, and verify physical MIDI devices and host-specific behaviour on
the machine where the panel will run.
