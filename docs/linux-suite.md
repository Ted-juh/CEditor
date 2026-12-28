# Linux desktop package

`conspire-suite` installs CONspire, INFOrmant, Interrogator and Forger together.
CONspire and Interrogator use the same device profiles. HoSTage has its own package.

From the repository root on Debian 13 or Ubuntu 24.04 with Node, CMake 3.25 or
later, Ninja and a C++20 compiler, build the pages before configuring. The root
project also needs the HoSTage development libraries.

```sh
sudo apt install dpkg-dev libgtk-3-dev libwebkit2gtk-4.1-dev libasound2-dev libpipewire-0.3-dev xvfb xauth desktop-file-utils
(cd CE/web && npm ci && npm run build && npm run build:informant && npm run build:interrogator && npm run build:forger)
cmake -S . -B build/linux -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/linux --target CONspire INFOrmant Interrogator Forger
tools/scripts/package-suite-linux.sh build/linux build/packages 0.2.0
deb="build/packages/conspire-suite_0.2.0_$(dpkg --print-architecture).deb"
tools/scripts/check-suite-linux.sh "$deb"
```

The check unpacks into a temporary directory, validates the desktop files and
starts each packaged launcher under Xvfb with fresh user settings. It waits
for a message from each web page. Allow at least 600 MB in `TMPDIR` for the
uncompressed package. No MIDI hardware is needed.

To install locally, run `sudo apt install "./$deb"`. Launch from the desktop menu
or with `conspire`, `informant`, `interrogator` or `forger`. To uninstall, run
`sudo apt remove conspire-suite`.
