# Michael’s home checks

Start in the repository root on `conspire`. Include `git log -1 --oneline` and the OS version with any failure. Paste the first error with a few lines around it.

## Windows

1. **MSVC and tests.** In Visual Studio x64 Developer PowerShell run `.\tools\scripts\home-checks.ps1 -Only web,cxx`. This runs `npm run test:all`, builds Release and runs CTest. Expect all steps to pass with MSVC. Send the generated `home-checks-*.txt` and first failure.
2. **Installer.** With Inno Setup 6 installed, run `.\build-conspire.cmd none`. Run the new `CONspire-Setup-*.exe` in `build\package\installer`. Open CONspire and load GAIA. Expect a working panel. Send the error from `build-conspire.log` or a screenshot.
3. **Exports.** Export GAIA as VST3, CLAP, LV2 and standalone. Run the standalone and load each plug-in in a DAW that supports it. Move cutoff, save and reopen the project. Expect a visible panel, responsive knob and restored value. Send the format, DAW version and failing step.
4. **Real GAIA.** Run `.\build\native\CE\informant\Release\INFOrmant.exe`. Select GAIA input and its profile. Turn Tone 1 cutoff and check the named event. Close INFOrmant, map both GAIA ports in CONspire and start preview. The knob should follow the synth and control it. Send port names, direction and MIDI bytes.

## Linux

1. **Suite.** Follow [linux-suite.md](https://github.com/Ted-juh/CEditor/blob/conspire/docs/linux-suite.md) through `check-suite-linux.sh`, then run `sudo apt install "./$deb"` in the same shell. Expect all four apps to open. Send the failed command and output.
2. **HoSTage.** Use the same build directory.

   ```sh
   cmake --build build/linux --target HoSTage HoSTagePluginScanner HoSTagePluginWorker
   tools/scripts/package-hostage-linux.sh build/linux build/packages 0.2.0
   sudo apt install "./build/packages/hostage_0.2.0_$(dpkg --print-architecture).deb"
   hostage
   ```

   Scan and play an instrument. Expect sound and a working editor. Send terminal errors, plug-in name and audio settings.
3. **MIDI.** Run `informant`, select a real input and play a note. Expect note-on and note-off. Send the port name and monitor screenshot.

## Mac

Follow [mac-checklist.md](https://github.com/Ted-juh/CEditor/blob/conspire/docs/mac-checklist.md) on Apple silicon, including `ctest --test-dir build/mac -C Release --output-on-failure`. Expect passing tests, working apps, sound, file dialogs and Audio Units. Send the first failed step and its error or screenshot.
