# Vendored third-party SDKs

## choc

Header-only C++ helpers from Tracktion, ISC licence. The window and web view of every program (CONspire, HoSTage,
INFOrmant, Interrogator, Forger, the exported player), and the player's script-MIDI output queue. Being
replaced by our own code (Modus Operandi plan, step 17): its JSON, values and JavaScript already are. Which
headers, which commits, and the local patches to the FIFO are in
[`choc/VENDORED.md`](choc/VENDORED.md).

## libremidi

MIDI ports on every system's own MIDI API, BSD 2-clause and MIT. The MIDI ports of every program, through
CE/core/midi. The release, what was left out and the build options INFOrmant sets are in
[`libremidi/VENDORED.md`](libremidi/VENDORED.md).

## quickjs

QuickJS-ng, the JavaScript engine that runs panel scripts, MIT licence, used by its C API from
`CE/core/scripting/src/JsScriptEngine.cpp`. The release, why this one, the files kept and the one local patch are in
[`quickjs/VENDORED.md`](quickjs/VENDORED.md).

## lv2

The C headers of the LV2 plug-in specification, ISC licence. HoSTage's plug-in worker hosts LV2 plug-ins on
them; the Turtle reader and the hosting are our own code, and no LV2 library (lilv, serd, suil...) is built.
The release and commit are in [`lv2/VENDORED.md`](lv2/VENDORED.md).
