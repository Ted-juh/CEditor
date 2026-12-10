# Total Recall — hardware that behaves like a plugin

> Status: **design, 2026-08-11.** Tier 1 #2 in
> [`docs/beta-differentiation.md`](../beta-differentiation.md). Companion to
> [`panel-export-pipeline-plan.md`](panel-export-pipeline-plan.md). Smaller and better-defined than
> the other two Tier-1 items — most of this is finishing things that are already three-quarters
> written.

## The promise

Open a project from six months ago and the hardware comes back with it: right patch, right knob
positions, automation intact, no hunting for which preset slot it was on. This is the single
most-complained-about fact of hardware-in-a-DAW life, and an exported CEditor panel is the natural
place to fix it.

## What already works — more than the completeness review suggested

Worth stating precisely, because the gap is smaller and sharper than "no session recall":

`PluginProcessor::getStateInformation` (`CE/src/Player/PluginProcessor.h:222`) already writes a
`CEDITOR_PLUGIN_STATE` tree carrying **the APVTS state** (every exported parameter's value), **the
device role→port mapping**, **script state** via `onDawSaveState`, and **`ce.storage` panel-scope
settings** — each kept separate so one script cannot overwrite another's keys. `setStateInformation`
restores all four, settings before script state because a script's restore hook may well read one
back, with a backward-compatibility path for APVTS-only state from an older build.

`PanelParameter` (`PanelParameters.h`) carries `deviceRole` and `deviceParameterId`, so the
processor can send MIDI for automation **with the plugin window closed** — the hard part of
window-closed operation is done.

So the session remembers. That is not the gap.

## The gap, in four parts

### 1. Nothing tells the hardware

`setStateInformation` restores the values and reconnects the ports — and then stops. The APVTS holds
the patch; the synth holds whatever it was left on. The state is *known* and *not transmitted*, which
from the user's chair is indistinguishable from not being saved at all.

The fix is a **restore push**: after `setStateInformation` completes and the device session reports
ready, compile and send the restored values through the existing paced transaction path — the same
thing `syncDirection: push` already does. Two constraints make it correct rather than merely
present:

- **It cannot run inside `setStateInformation`.** That call can arrive before ports are open, before
  `prepareToPlay`, and on a thread with no business sending SysEx. Set a pending-restore flag; fire
  it when the device session becomes ready.
- **It must be a stated policy, not a default.** A plugin that blasts SysEx at whatever is plugged in
  whenever a project opens is a bad citizen — the device may be a different synth today, or the same
  synth mid-take. Offer **Ask / Always / Never**, panel-authored with a user override, defaulting to
  Ask on the first restore per device and remembering the answer. "Restore hardware from session?"
  with a device name in it is a one-click question and a good first impression; a silent transmission
  is a support ticket.

### 2. The APVTS is not the patch

`buildParameterLayout` builds one parameter per entry in `exportParameters` — the controls the
author chose to expose to the host. That is the right set for *automation* and the wrong set for
*recall*: a synth patch has hundreds of parameters and a sensible panel exports a few dozen.

So full recall needs the **dump**, not the parameter list. Which is exactly the third stub:

```cpp
// PluginProcessor.h:809
cb.buildDump = [] (const juce::String&) { return juce::var(); };
```

Implemented, `buildDump` lets the processor capture complete device state as bytes, window closed,
and that blob rides along in `CEDITOR_PLUGIN_STATE` beside the APVTS. Restore then has two layers
and should use both: **send the dump** (the whole patch, exactly), then **apply the APVTS** (the
automation-visible values, which the host may have moved since). Dump first, values second — the
same ordering rule the Setlist already follows when it sends MIDI before values, and for the same
reason: the stored values belong to the patch that is being restored, so the patch has to land
first.

### 3. No host-visible programs

```cpp
int getNumPrograms() override { return 1; }      // :213
void setCurrentProgram (int) override {}         // :215
const juce::String getProgramName (int) override { return {}; }
```

The preset librarian exists — `stores/presetLibrarian.js` has persisted banks, ROM-write blocking,
recall, and `.syx`/JSON export — but it lives in the editor's web layer and the plugin never sees it.
Bake the selected bank into the exported panel document, and the three overrides become a thin
adapter over it: `getNumPrograms` returns the bank size, `getProgramName` returns the stored slot
name, and `setCurrentProgram` recalls the slot and sends it. That gives the DAW a program menu, a
host-automatable program change, and a `.vstpreset` story — with essentially no new machinery, just
a bridge between two things that already work.

Note the honest limit: this is a *panel-authored* bank, not a live view of the synth's memory. That
is the right trade for a plugin — the alternative is a scan on every project load — but the UI
should say which it is.

### 4. Parameters read as anonymous floats

```cpp
// PanelParameters.h — every entry:
layout.add (std::make_unique<juce::AudioParameterFloat> (…));
```

The JS side already carries `choiceMode` / `choiceValues`, so the information is present and thrown
away at the boundary. A combobox that shows `0.4700` in the automation lane instead of `Saw`, and a
toggle that reads `1.0000` instead of `On`, make a competent export look like a debug build. Emit
`AudioParameterChoice` where choices exist and `AudioParameterBool` for two-state parameters,
keeping `AudioParameterFloat` for continuous ones.

Two cautions, both of which bite later if ignored: parameter **type changes break saved automation**
in some hosts, so this wants doing before the format is in the wild rather than after — which is an
argument for the beta, not against it. And `PanelParameter` is parsed from the baked
`exportParameters` list, so carrying `choiceMode`/`choiceValues` across means touching
`collectExportParameters` on the JS side too; the single-source-of-truth pattern is worth keeping.

## Stages

**S1 — Typed parameters.** ✅ **Done, 2026-08-23.** Every derived parameter now carries an explicit
`valueKind` (`float` / `bool` / `choice`) and `choiceLabels` ride on every selector, not only the
store-by-name ones; `PanelParameters.h` branches on it into `AudioParameterChoice` /
`AudioParameterBool` / `AudioParameterFloat`. The explicit kind was unavoidable: a toggle and a plain
0..1 knob have identical ranges, so nothing could be inferred. The two shipped hardware panels gained
32 (GAIA) and 58 (AN1x) named menus that had been anonymous numbers. Migration holds — a panel baked
before the field reads as `float`, which is exactly what it had — and `PanelParametersTests` asserts
the concrete `juce::AudioParameter*` class the layout produces, not just that a string parsed.

**S2 — Restore push.** ✅ **Done, 2026-08-23.** `setStateInformation` arms a pending flag and sends
nothing — that call can arrive before the ports are open, before `prepareToPlay`, and on a thread
with no business emitting SysEx. The message-thread timer then asks `ce::decideRestore` on every
tick until the question is settled.

The rules live in their own header (`CE/src/Player/RestorePolicy.h`) as a pure function, because
they are all ordering and timing and `PluginProcessor.h` needs WebView2 and does not build off
Windows. `RestorePolicyTests` drives every ordering this section warns about on any machine —
including the two that are easy to get backwards: a remembered *never* outranks a panel that says
*always* (the author states a default, the person at the desk states a decision about the hardware
actually plugged in), and an unanswered question is **not** timed out, because a restore waiting on
a person is not a stalled one and dropping it would silently lose the patch.

Ask/Always/Never is authored in the Export tab (`exportSettings.restoreHardware`) and defaults to
Ask, which is also what a panel exported before the key existed reads as — strictly more than the
nothing it used to do. The answer is saved with the project rather than globally: the decision was
made about this session's patch and this session's synth.

The question is a bar in the Player, not a modal — the panel behind it is what the question is
about, and a modal over a plugin window in a DAW is a good way to lose a take. "Not now" sends
nothing and leaves the restore pending, so it is offered again next time.

Every path that does not push logs why. A restore that silently did not happen is the failure this
whole feature exists to prevent.

**S3 — `buildDump`.** Full-patch capture into session state; restore sends dump then values.
*Codec done, 2026-08-23* on both sides — C++ (`DeviceProfileEngine::buildDumpMessage`) and the
editor preview (`localBuildDumpMessage`, declared layouts). What S3 still wants is the session-state
half. Previously: the codec exists — `DeviceProfileEngine::buildDumpMessage`, round-trip
tested against the GAIA profile, and wired to `ce.device.buildDump` in the Player. What S3 still
wants is the session-state half: capturing the built dump into `getStateInformation` and sending it
before the values on restore.

**S4 — Programs.** ✅ **Done, 2026-08-23.** The Export tab offers the preset librarian's banks for
whichever profile the panel requires; choosing one bakes `panel.programBank` into the document, and
`CE/src/Player/ProgramBank.h` reads it back in the plugin. `getNumPrograms` returns the bank size,
`getProgramName` the stored slot name, `setCurrentProgram` queues the recall.

Baking is not only plumbing around browser storage. A plugin should not scan an instrument's memory
on every project load, so the alternative to baking is worse — and the honest limit follows and is
stated in the Export tab: a *panel-authored* bank is a list somebody curated, not a live view of
what is in the synth now.

Three things the reading had to get right, all of them invisible in a build:

- **Never zero programs.** Some hosts refuse to instantiate a plugin that claims none, and JUCE
  assumes at least one. A panel with no bank reports the single unnamed program it always did.
- **Out-of-range names answer rather than assert.** Hosts do ask past the count they were given,
  usually while rebuilding a menu.
- **`setCurrentProgram` sends nothing.** A host may call it from the audio thread — VST3 maps a
  program change onto a parameter — and the send path runs a script's `interceptMidiOut` filter,
  which is message-thread work. It sets an atomic flag; the timer performs the recall, the same
  discipline S2 follows.

Recall has two kinds, and the difference is the librarian's own: an entry that captured the patch
sends THAT, so the synth ends up on the sound somebody saved; a name-only entry sends the profile's
recall action for the slot, which is weaker and honest — it tells the synth which of its own
patches to load, and what is in that slot today is the synth's business.

Restoring a saved program index deliberately does NOT fire a change: the restore push is about to
put the whole patch back, and a program change on top of it recalls a slot over the patch that was
just restored.

**All four stages are done.** A reopened project puts the whole patch back on the synth, the DAW
sees named programs it can automate between, and every parameter arrives as the right kind of host
parameter rather than an anonymous float.

What has NOT happened is a test against hardware. Everything here is reasoned from the profile and
driven by unit tests; no restore in this build has reached a synth.

## The rack host's own total recall — built, 2026-09-01

Everything above is about an **exported panel**: a Player instance driving a synth it has a device
profile for, where "the patch" is something CEditor can build, parse and name. That is the strong
version, and it only works for the instruments somebody wrote a profile for.

The rack host has the same problem and cannot make that assumption. A hardware part is any synth
with a MIDI socket — a Juno, a rack module from 1989, something a person built. It remembered its
port, its channel, its audio return, its program number and its device-profile link, and it forgot
the one thing that makes it *that sound*: the patch. Six months later the session opens, the synth
is on whatever the last person left it on, and the program number points at a slot whose contents
have moved.

So the rack host takes the weak version of the same promise, and takes it for every synth ever made:

**Capture is armed, and it is armed for a reason.** `captureHardwarePatch` opens a listening window;
`finishHardwarePatchCapture` closes it and keeps what arrived. There is no automatic collection,
because a patch dump is indistinguishable on the wire from any other system-exclusive traffic — an
editor's handshake, a librarian's backup, the synth's own chatter. The window is the only thing that
says which messages you meant. While nothing is armed the MIDI thread does not even look at a SysEx
message (`patchCaptureListening`, an atomic, gates it before anything else happens).

**The bytes are kept and deliberately not understood.** `RackPart::hardwarePatchBase64` is the
concatenation of the raw messages, base64'd into the session file. Nothing parses it, nothing
validates it against a profile, nothing renames its fields. Refusing to understand it is exactly
what makes this work for a synth nobody has written a profile for — the same bet the generic
controller drawing makes, and it is the bet worth making twice. `splitSysexBlob` puts the messages
back by walking `F0 … F7`, which is lossless because system-exclusive is self-delimiting.

**The patch never crosses the bridge.** The state carries `hardwarePatchName` and
`hardwarePatchBytes`; the blob stays native. It is opaque manufacturer data of unbounded length —
a bank dump is megabytes — and the WebView has no reader for it and every reason not to carry it on
every state push.

**Sending is paced, not blasted.** One message per `drainParameterEvents` tick, roughly 30 a second,
through the part's existing `MidiSendProcessor` sink. An older synth's input buffer is small and a
bank dump pushed at once is a synth that hangs or drops the tail. Pressing Send twice replaces the
queued send rather than transmitting the patch twice.

**Ask / Always / Never, and the default is Ask** — the same rule S2 arrived at, for the same reason
and with one addition: a session written before this existed has no policy field, and an absent
policy reads as Ask, so opening an old session can never start transmitting. `never` is silent
including the question; `ask` emits `instrumentHostHardwarePatchPrompt` and transmits nothing until
somebody answers; `always` queues the send on load.

Covered by `testHardwareTotalRecall` in `CE/tests/InstrumentHostServiceTests.cpp`, which drives all
three policies across three separate service lifetimes reading the same session off disk, and
asserts the returned bytes are identical to the captured ones, in order.

What this does **not** do, and the exported-panel path above does: name the patch's contents, show
its parameters, or notice that the synth on the other end is a different one today. Those need a
profile. This needs a cable.

### The patch in the Library — built, 2026-09-01

A captured patch lived only on its part, which made it a setting rather than a sound. Now
`saveUserPreset` accepts a hardware part and writes a `preset` record with
`sourceType: "hardwarePatch"`: the bytes as the blob, the synth's name as `instrument`, and a
target of `hw:<device profile id>` or, unlinked, `hw:<port name>`. The `hw:` prefix keeps it out of
the catalogue's namespace, and the availability check leaves such records alone — a hardware patch
has no class to be missing, it needs a synth on a cable, which the library cannot see and must not
pretend to.

So "warm pad" finds the Serum preset and the Juno patch in one list, and a hardware part gets the
front-panel prev/next walk VIP had for plug-ins: `walkPartPreset` walks the patches captured from
the same synth, sending each. Loading a record onto a hardware part stores it and sends it; onto an
empty part it makes a hardware part carrying the patch with the port still to choose; onto a part
with a plug-in it refuses, because turning that into a hardware part would unload somebody's
instrument for bytes it could never play. `testHardwarePatchesInTheLibrary` covers all of it
across a restart, bytes compared exactly.

### Synths that answer — built, 2026-12-10

"Sending is paced, not blasted" assumed the synth listens and says nothing. Some answer every message
and want the next one held until they have: the AMYboard sends `AK` (`F0 00 03 45 41 4B F7`) after
each control frame, fully processed, and its web editor waits up to 5 s for it. Korg answers a dump
with DATA LOAD COMPLETED or DATA LOAD ERROR. The MIDI Sample Dump and File Dump standards have ACK,
NAK and WAIT. Sent one message per tick, a slow one drops the tail, a refusal looks like success, and
a capture records the synth's own `AK`s as part of the patch, which restore then sends back to it.

`SysexHandshake.h` is the answer, and it keeps the bet: the patch is still not read. A handshake is
three lists of patterns (ack, refusal, wait) and three rules (how long to wait, whether silence or a
refusal stops the send, how often a refused message is retried). A pattern is hex bytes with `??` for
any byte, `3?` for any low digit, and `*` for any run, which covers a channel in a status nibble,
model ids of varying length and an AMYboard traceback of any size. The whole message must match.

- **Which synth needs which.** A part's `hardwareHandshake` is `auto` (absent in older sessions),
  `none`, a preset's id, or `custom`. Auto chooses only a preset that the port name identifies, and
  only the AMYboard has port hints. Korg is offered and never guessed, because plenty of Korg gear
  never answers. The state carries both what was asked for and what it comes to on this port
  (`hardwareHandshakeResolved`).
- **Sending.** With a handshake, a message counts as done only when it is acknowledged, refused, or
  passed over by the timeout. The next message goes out on the same tick as the acknowledgement, so
  a synth that answers quickly still gets about 30 messages a second. The MIDI thread queues
  system-exclusive for the send only while one is waiting (`patchSendAwaitingReply`), and that gate
  opens before the message goes out, because a reply can come back within 3 ms. An acknowledgement
  is checked before a refusal, so a hand-written refusal pattern that also covers the ack does not
  turn an ack into a refusal.
- **A synth that never answers.** If the first two messages both time out without a word, the rest
  goes out paced, and the result says so (`stoppedWaiting`). A wrong guess costs two timeouts, not
  one per message.
- **What the AMYboard's `X` means.** It is a sketch's traceback and can come from the running sketch
  rather than the frame just sent, so the AMYboard preset counts it and carries on. Korg's errors stop
  the send and name the message.
- **Capture.** Messages that match the part's handshake are left out of the patch.
- **What a person sees.** A finished send that went cleanly leaves nothing behind, as before. One that
  was refused, timed out, or stopped waiting stays on the part until the next send and says how many
  messages were acknowledged, refused and unanswered.

The replies arrive on whichever input the synth is connected to, and nothing maps a part's output to an
input. That is why the patterns, and not the port, decide what counts as an answer.

Covered by `testHardwarePatchHandshake` in `CE/tests/InstrumentHostServiceTests.cpp`, which uses an
injected clock (`Options::clockMs`) so that five-second timeouts take no time.

### Asking for the patch, and loading a dump that is not its load format — built, 2026-12-10

Two things the handshake work left undone, both added to the same handshake setting rather than
to a new one, because both belong to the synth and not to the patch.

**The request.** A handshake can carry `dumpRequest`: literal system-exclusive bytes, sent when
a capture is armed, so the player does not have to find the synth's own Send button. They are
sent after the capture window opens, so the first reply cannot arrive before anything is listening.
`dumpEnd` patterns recognise the reply that finishes the dump, and the capture event reports
`requested` and `complete` so the panel can say "Asked the synth for its patch…" and then "Got the
whole patch". The AMYboard preset asks with `zDZ`. A custom handshake can carry any request (a
Roland RQ1, a Korg dump request with the model id filled in), and it is checked when set: F0 …
F7, with data bytes below 80 inside, because these bytes go to the synth as written.

**The load format.** Only the AMYboard needs this so far. Its dump comes back as base64 in `0`,
or `C` … `E`, reply frames. The text inside is newline-separated AMY wire commands, and the board
loads a wire command sent as a frame's whole payload. Sending the reply frames back loads nothing.
`handshake::toLoadMessages` converts one into the other, following the board's own host client
(`tools/amyboardctl` in tulipcc):

- Each frame's base64 is decoded on its own, and the pieces are joined in order. A `0` starts over.
- The result is one `F0 00 03 45 <line> F7` per line, with a `Z` added to any line that lacks one.
- It is preceded by `zPimport amy; amy.reset()Z`, the way the board's own loader starts. The dump
  is the whole state, and replaying it over another state would layer the two.

The conversion happens when the patch is sent, not when it is captured. The stored bytes stay
what the synth sent, so compare and the library see the board's own dump, and a patch captured
before this existed converts the same way. A capture with no dump frames in it goes back as it
came.

Covered by `testHardwarePatchDumpRequest`: `zDZ` on arming, a `C`/`E` dump split mid-line with
the request's AK left out, a one-frame `0` dump, a synth with no request, and a custom request
refused and then accepted.

Not verified on a board: whether every line of a real dump is a single wire command the board
takes in one frame. A very long line (a `patch_string`) may be more than its SysEx buffer holds.
The protocol says nothing about that, and the board's own client has never replayed a dump.

### Patch compare — built, 2026-09-01

The one thing that can be said about the bytes without reading them is where two dumps of the same
synth differ, and it turns out to be most of what a person wants to know. `compareHardwarePatches`
sets the part's captured patch against a library patch (or two library patches against each
other) and answers with `identical`, the sizes, and a list of `{ message, offset, before, after }`
— capped at 512 with the true count beside it. "Is the patch on the part the one I saved?" is one
boolean; "what did I change since?" is a short list a person who knows the synth reads against its
manual. Messages are compared one against one, in order, because a multi-message dump is one
message per bank slot or parameter block and the same offset in the same message means the same
thing; comparing the concatenation would report a one-byte length change as every byte after it
having changed, which is true and useless. `PatchDiff.h` is juce_core only and pure, and it is
the byte-diff the Capture Session below needs: a byte that moves when one knob moves is that
knob's address.

## Where the patch comes from at startup — built, 2026-09-24

Restore answered "push the project at the synth". It left the other direction unstated, and the
Player filled the gap badly: 600ms after any port opened it read every bound parameter with a
hand-built RQ1, reopened project or not, so with the window open the synth's values overwrote the
ones the project had just restored. Opening the window also committed every restored value to the
synth, whatever the policy said, and closing it resent them all. Meanwhile the Player connected
every panel as `mainSynth` with the slim demo profile, while the GAIA panel binds its own role, so
the processor's restore waited for a role nobody mapped and gave up after 30 seconds.

The rule now has two halves, one per source of truth:

- **A new plugin instance** has nothing of its own, so the synth is the truth. When the port opens,
  the Player runs the profile's own `startup.sync` chain (identity, then every block of the patch).
  A profile whose chain only identifies falls back to the per-parameter read.
- **A reopened project** is the patch that song was made with, so it is never read over. The Player
  only sends the identity request, which changes nothing and is what makes the role *ready*; the
  restore policy then decides. The bar offers **Send saved sound** (remembered as "always"),
  **Load from <synth>** (a one-off read; what arrives becomes the project's values), **Not now**
  and **Never**.

The processor tells the Player which case it is before the panel loads (`__CE_PLAYER_SESSION__`),
and again with `sessionRestored` if a host restores state into an open window. The first host value
per parameter after a load is a seed: it moves the control and sends nothing. Closing the window
takes current values as sent instead of resending them. The Player connects under the role and
profile the panel declares (`requiredProfiles`, else its most-bound role).

The editor does not read on its own: when a synth connects it asks once per role and port, "Read
the current patch from …?", because a read that replaced values under an author's hands would be
the wrong surprise. Code: `utils/playerStartup.js`, `stores/deviceReadOffer.js`; checks:
`test/playerStartup.test.js`, `browser-checks/playerStartup.mjs`, `browser-checks/deviceReadOffer.mjs`.
Like the rest of this plan, not yet exercised against a real synth in a real DAW.

## Verification

The failure modes here are all timing and ordering, so test those rather than the happy path:

- **Save → reload → assert transmission.** A mock MIDI destination captures what the plugin sends on
  restore; assert the compiled bytes match the stored patch, and that ordering is dump-then-values.
- **Restore before ports exist.** Deliver `setStateInformation` with no device session and assert the
  push is deferred, not dropped and not sent to nothing.
- **Restore with the policy set to Never** — assert absolute silence on the wire.
- **Backward compatibility.** An APVTS-only state blob from an older build must still load; there is
  already a path for it and it must survive every change here.
- **Typed-parameter round trip.** A choice parameter saved and restored lands on the same choice,
  including at the ends of the range where float↔index rounding is worst.
- **Window-closed automation** with typed parameters — the existing path, re-asserted, because that
  is the one this change could quietly break.

## Open questions

- Should the stored dump be **per-device-role**? A panel driving two synths has two patches, and one
  blob will not do.
- What happens when the restored dump's profile no longer matches the connected device — different
  synth, different firmware? The identity-mismatch machinery and the override flow already exist in
  the Device tab; restore should reuse them rather than invent a second answer.
- Does `getNumPrograms` reporting a bank size upset hosts that cache program counts across sessions
  when the panel's bank later changes size?
- Should **Ask** be per-project or per-device? Per-device is fewer prompts; per-project is more
  predictable. Probably per-device with a project-level override, but this wants a real user rather
  than a guess.
