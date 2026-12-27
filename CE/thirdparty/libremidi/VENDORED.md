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
are upstream. Left out: `tests/` (34 MB), `examples/`, `book/`, `bindings/`.

## Local patch: closing a JACK port while JACK's cycle runs

One local change, marked `LOCAL PATCH` in `include/libremidi/backends/jack/helpers.hpp`,
`jack/midi_in.hpp`, `jack/midi_out.hpp`, `jack_ump/midi_in.hpp` and `jack_ump/midi_out.hpp`.

In v5.4.3, closing a JACK port can crash in libjack's own thread. The process callback checks the port
and then `process()` reads it again, and `close_port()` can clear it in between. And its wait for the
running cycle (`semaphore_pair_lock`) does not wait: every cycle releases a binary semaphore that is
already full (undefined behaviour in C++), so the close finds it released and unregisters a port a
cycle may still be using. INFOrmant's JACK end-to-end test crashed this way, about one run in 28, as
its ports closed.

What the patch changes:

- Every `process()` (JACK and JACK UMP, in and out) reads the port once and does nothing if it is null.
- **For a client libremidi opens itself** (no `configuration.context`, which is how INFOrmant uses it):
  the callback marks the cycle (`in_cycle`) before it reads the port, and no longer touches
  `thread_lock`. `do_close_port()` waits for `in_cycle` instead. If a cycle is still running after one
  second (a wedged server), it frees nothing and returns `timed_out`; the port stays, unused, until
  the object is destroyed.
- **It then closes that client instead of unregistering the port.** JACK2 itself (1.9.21, checked
  against its source) has a race here: `jack_port_unregister` erases the port from the client's port
  list on the calling thread, while the client's notification thread may be walking the same list
  for a latency callback (`JackClient::PortUnRegister` and `HandleLatencyCallback`). INFOrmant's test
  crashed there, one run in about 47, when a synth's client went away just as INFOrmant closed its
  input. `jack_client_close` stops the notification thread before it frees the ports, and libremidi
  gives every port a client of its own. Opening a port again on the same object opens a new client
  (`create_local_port`). Upstream's newer code does not change this; it is JACK's own race.

What it does not change: a client handed in through `configuration.context` keeps upstream's
`thread_lock` handshake, flaw and all. INFOrmant never passes one.

Upstream's main line fixed the same after v5.4.3 (`process(jack_port_t* port, ...)`, and a `port_state`
with `in_cycle`). Drop this patch when updating to a release with that fix. Only the JACK back-end is
touched, and INFOrmant uses JACK only when built with `INFORMANT_JACK=ON`.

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
