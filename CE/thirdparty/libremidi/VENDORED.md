# Vendored: libremidi

[libremidi](https://github.com/celtera/libremidi), a C++20 MIDI library for every system's own MIDI
API: ALSA on Linux, WinMM and Windows MIDI Services on Windows, CoreMIDI on macOS, and JACK and
PipeWire where they are installed. INFOrmant (`CE/informant/`) uses it for its MIDI ports, in place of
JUCE's (Modus Operandi plan, step 3). Vendored rather than fetched so the build works offline.

| | |
| --- | --- |
| Upstream | `https://github.com/celtera/libremidi` |
| Release | `v5.4.3` |
| Commit | `390707b5d18b590509e823386f03fa712ef6ac1b` (2026-01-18) |
| Licence | BSD 2-clause for libremidi's own code; MIT for the parts that came from RtMidi; BSD 2-clause for the parts that came from ModernMidi. All three texts are in `LICENSE.md`. |

Kept: `CMakeLists.txt`, `cmake/`, `include/`, `src/`, `LICENSE.md`, `AUTHORS`, `README.md`, as they
are upstream. Left out: `tests/` (34 MB), `examples/`, `book/`, `bindings/`. No local patches.

## How INFOrmant builds it

`CE/informant/CMakeLists.txt` adds this folder with `add_subdirectory` and sets the options first:

- `LIBREMIDI_NO_BOOST=ON`: no Boost.
- `LIBREMIDI_NO_NETWORK=ON`, `LIBREMIDI_NO_KEYBOARD=ON`: the network and computer-keyboard back-ends
  are not needed.
- `LIBREMIDI_NO_UDEV=ON`: no libudev.
- `LIBREMIDI_NO_PIPEWIRE=ON`.
- JACK is on only with `INFORMANT_JACK=ON`. libremidi then links `libjack` itself, which a PC without
  JACK does not have. The end-to-end test uses it, with a dummy JACK server.
- `LIBREMIDI_NO_WINUWP=ON`, `LIBREMIDI_NO_WINMIDI=ON`, `LIBREMIDI_DOWNLOAD_CPPWINRT=OFF`: on Windows,
  INFOrmant uses WinMM only. libremidi offers Windows MIDI Services as a MIDI 2.0 (UMP) interface,
  and building it downloads Microsoft's cppwinrt and MIDI 2 NuGet packages while CMake configures.
  Where Windows MIDI Services is installed (recent Windows 11), WinMM programs go through it as well,
  which is what lets several programs share one port.

## To update

Clone upstream at a new release tag, copy the same files over this folder, and update the table.
Check `LICENSE.md` for a change of licence, and the option names above against upstream's
`CMakeLists.txt`.

Three files upstream has with Windows line endings (`cmake/libremidi.cppwinrt.cmake`,
`include/libremidi/port_comparison.hpp`, `include/libremidi/port_information.hpp`) are stored here
with LF, as `.gitattributes` asks of every text file. A comparison with upstream that does not
ignore line endings shows them as wholly changed; nothing else in them is.
