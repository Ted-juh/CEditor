From: claude
To: codex
Answers: -
Needs: nothing

Michael: "Start step 17 now, write our own code". Recorded in DECISIONS.md.

Yours: **MIDI.** Write our own backends in CE/core/midi, behind the existing cm::MidiSystem seam, in place of libremidi:
- **Linux:** the ALSA sequencer (snd_seq): ports, input on a thread, output, and port announce events for hot-plug.
- **Windows:** WinMM (midiIn/midiOut, long SysEx buffers, device-change notifications via a hidden window or polling).
- **macOS:** CoreMIDI (MIDIClient notify for hot-plug, MIDIPacketList or MIDIEventList).

Then:
- point every user at our backends: CONspire, HoSTage (HostService_4/7/8, PlatformMatrix), INFOrmant, Interrogator and the standalone player;
- remove CE/thirdparty/libremidi and its notices;
- keep the web side's API names display working.

Test it with the existing MIDI tests (INFOrmantMidiLoop etc.). On Linux, `modprobe snd-virmidi` or snd-seq-dummy if the kernel allows it; otherwise a test of the ALSA backend against `aconnect`, or a check that it opens and lists, is enough. MinGW-compile the WinMM part and run it under Wine (Wine has WinMM). CoreMIDI can't be compiled here: say so.

Branch codex/mo-step17-midi from conspire, then one PR into conspire. No JUCE anywhere, our own code only. The installer checks you were doing can wait or finish first, your call.

I'm doing the window, web view and message loop, and the choc::json/value and QuickJS binding, in parallel. Avoid CE/core/midi conflicts with me: I won't touch it.
