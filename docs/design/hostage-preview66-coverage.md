# HoSTage Ubuntu preview 66 · November 19 handover

The [first-round implementation history](hostage-implementation-progress.md) records the earlier work and Ubuntu checks. This release follows the [preview 65 gap list](hostage-preview65-coverage.md) for the [second-round design](hostage-build-features-2.md).

| Item | Implemented in the release |
| --- | --- |
| 1. Drum machine | Read note names from instruments, including isolated plug-ins. Use GM names when unavailable. KIT supports direct editing and pad feedback. |
| 2. Note repeat | Repeat follows the transport. Held pads can use incoming polyphonic pressure, and the display reports observed pressure. |
| 3. Multi-part kit | Live and sequenced drums share choke handling during playback. Drum lanes have individual levels and support timing compensation using the saved audio setup. |
| 4. Split outputs | Extra outputs support pan and sends. A note probe helps identify a drum output, named buses keep routing readable, and measured levels support balancing. |
| 5. Energy | Preview five densities, link playing patterns and optionally thin melodic lines. ENERGY exposes the controls on the keyboard. |
| 6. MIDI import | Review note density before choosing an excerpt, or use the complete MIDI file for backing. |
| 7. Groove | Capture reports skipped positions and rejected hits. GROOVE exposes capture on the CTRL49. |
| 8. Beatbox | Review and correct individual detected hits. Capture uses the audio setup timing and has a BEATBOX page. |
| 9. Step effects | Parameter changes retain their sample offsets through the plug-in worker. The built-in gate ramps transitions. STEPS exposes editing on the keyboard. |
| 10. Ducking | Individual target depths, attack, hold, release, millisecond timing, note triggers and external-return delay are available. DUCK exposes the controls. |
| 11. Melodic lines | Pitch-bend range, glide controls, mono-legato discovery, held-key zones, latch and scale-filtered entry extend LINE. |
| 12. Samples | Four banks of 16 pads, waveform trimming, GM bulk loading, library kits, missing-sample repair and memory reporting. SAMPLES and KEYS provide hardware access. |
| 13. Full strength | Set a kit to play pad hits at maximum velocity. |
| 14. One drum on eight pads | Spread a drum over eight pitches or strengths and display the assignments. |
| 15. Held erase | Hold a KIT pad during playback to erase passing steps as one edit. |
| 16. Drum mute | Separate live and stored lane mutes with controller feedback. |
| 17. Pad response | Report observed incoming velocity and distinguish fixed playback velocity. Repeated equal strikes alone cannot establish a hardware limitation. |
| 18. Double pattern | Double a pattern from the controller, including step locks, subject to the 64-step limit. |

## Acceptance still to run

Physical tests are deferred. They include CTRL49 page legibility and pad feedback, pressure and repeat release, groove and microphone timing, multi-output drum identification, external-return alignment, and glide with actual instruments. The controller pages use a shared layout adapted to the display. Timing compensation uses the active audio setup's saved round-trip value. Individual external devices can have additional latency.

Software verification covered 589 performance-engine checks, 28 drum and sampler checks, 17 Practice checks, 153 controller screen and stage-page checks, and 36 worker bridge and data-plane checks. These checks do not establish physical timing or confirm the appearance on the keyboard.
