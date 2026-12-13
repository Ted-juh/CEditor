# Ubuntu preview 65 and the November 19 Build handover

The November 19 archive contains two rounds. The first round has its own [implementation history](hostage-implementation-progress.md). The second round has [18 approved features](hostage-build-features-2.md). The nine design records and their mockups describe the intended product. This checklist describes the implementation in preview 65.

## Where to find the changes

In Build, select a rack instrument and open its chain. **DRUMS** and **LINE** appear before the MIDI inserts. Create a kit, enable some hits, create its clip and launch it. Opening **KIT** from the kit editor sends the selected pattern to the CTRL49. A kit plays the instrument assigned to each lane. For a built-in source, use **Patterns → Sample pads → Add sample instrument**, load a sound and set its MIDI key. The first sample pad defaults to MIDI note 36, the first lane of a new kit.

In Practice, each song track has independent **Show** and **Rig** checkboxes. The hand choice controls how visible notes are presented. The new Build pattern importer reads a chosen set of measures into editable lanes. Opening a song for piano practice still goes through Practice.

## Coverage by handover item

| Item | Available in this preview | Still open against the design |
| --- | --- | --- |
| 1 · Drum machine | Part-chain drum grid, GM starting kit, editable steps, existing variation and clip engine. Desktop opens DRUMS, KIT and PATTERN on the controller. | Plug-in drum-name discovery, dedicated pad lighting and full mockup layouts. |
| 2 · Note repeat | The audio engine schedules eighths, sixteenths, thirty-seconds and triplets. Repeat uses written timing nudges and swing. | Pressure modulation where supported and an on-screen pressure capability indicator. Physical timing and release acceptance. |
| 3 · Kit from multiple parts | Each lane targets a rack instrument and MIDI channel. Choke groups release earlier pattern hits within a clip and earlier auditioned pad notes within a kit. | Unified choke across live and sequenced hits, measured compensation for external drum hardware and per-drum leveling. |
| 4 · Split outputs | A multi-output instrument can create an effects bus for each extra pair and a common kit bus, with recall and solo routing. | Per-output pan and sends, measured leveling, identification of the actual drum on each output and disconnect/reconnect acceptance. |
| 5 · Energy | Deterministic thinning, softer midpoint hits or donor-pattern hits, a live energy control, keeping the result as a pattern, and section start/end/rise controls. | Five density previews, shared live knob for simultaneous patterns, line thinning and full section-transition acceptance. |
| 6 · MIDI into a pattern | Choose track, measures, instrument, straight/triplet or automatic grid, feel, velocity treatment and destination. Keep new lanes or skip them. Reports collisions and skipped lanes. Melodic import retains the single strongest note per grid cell. | Visual overview before import and direct handoff from this dialog to whole-song backing. |
| 7 · Groove from playing | KIT remembers played pad hits against the moving transport. Capture 4, 8 or 16 bars, correct for reported output latency, reject large slips and average dynamics per drum. | Capture feedback for the omitted positions and rejected hits, dedicated GROOVE controller page and measured timing comparison. |
| 8 · Beatbox | Choose a live microphone part. Teach four examples per drum, capture with a count-in, review uncertain-hit count and keep the take as a new pattern. Microphone training saves feature vectors. | Individual uncertain-hit correction in the review, measured round-trip calibration, a dedicated hardware page and microphone acceptance. |
| 9 · Step effects | Parameter lanes support jumps/glides, absolute or relative values, range, restoration on stop, and sharing by instrument across patterns. | Sample-timestamped plug-in automation, dedicated ramped audio gate and STEPS hardware view. |
| 10 · Kick ducks bass | Choose a target part per drum lane, depth in dB and release in sixteenths. Pattern and repeat hits carry sample offsets to the target gain processor. Live kit hits trigger the next audio block. | Multiple targets per trigger, variable hold/attack, hardware-return compensation, additional source modes and the DUCK controller view. |
| 11 · Melodic lines | Part-chain line grid, piano-roll editing, accents, overlapping-note slides, portamento CC switching, held-key/chord following and a LINE controller page. | Pitch-bend slides with range checking, synth glide discovery, scale-filtered roll, more exact held-key source and fallback choices, and controller acceptance. |
| 12 · Samples | An eight-pad built-in instrument with MIDI key ranges, pitched playback, one-shot or held behavior, trim, fades, level, velocity response and choke groups. Show collection includes sample files. | Waveform trimming, library kits, bulk-drop GM naming, hardware SAMPLES/KEYS pages and missing-asset repair. |
| 13 · Full strength | A kit option forces pad velocity to 127. | Physical pad and recall acceptance. |
| 14 · One drum on eight pads | Eight strengths or eight successive pitches from one selected drum. | Physical pad acceptance and shared display of all spread assignments. |
| 15 · Held erase | During clip playback, holding a KIT pad marks the steps passed. The audio engine suppresses them and release commits the erase as one edit. | Hardware hold, Undo and transport-seek acceptance. |
| 16 · Drum mute | KIT mute mode switches individual pattern lanes and shows muted desktop pads. | Hardware LED feedback and distinction between live-only and saved mutes. |
| 17 · Pad response | Normal hardware pad hits keep their incoming velocity. Desktop pad clicks use an adjustable fixed velocity. | Explicit detection/reporting of velocity-less hardware. |
| 18 · Double pattern | Duplicates every lane, including step locks. The operation refuses the whole edit if a lane would exceed 64 steps. | Controller-only access and visual confirmation on a real rig. |

## Verification

The Ubuntu build passed 22 drum and sampler checks, 17 Practice checks, 586 performance-engine checks and 41 controller display tests. The package executable matched the release binary byte for byte and its linked libraries resolved on this Ubuntu installation.

The automated checks cover 3/4 triplet import, overlapping hits, failed import preserving the original destination, doubling with a length cap, energy thresholds, sample-offset repeat timing, note release, one-shot audio and state recall. The Practice regression suite covers visible and audible tracks independently. Desktop preview tests exercise Lua display entry points. A physical CTRL49, a microphone and real multi-output instruments are separate acceptance checks. Keep previously tested Ubuntu playback and controller behavior in the first-round record.

The broader browser suite reported 12 failures. Each also failed when run against the preceding Git commit. The controller protocol, reducer and stage-page suites passed. The separate screen-lab test still fails its Lua compression-ratio assertion. The source at the preceding commit already missed that threshold (75,451 bytes after stripping, from 100,712). Preview 65 strips to 76,002 bytes from 101,385. Physical screen upload needs confirmation.
