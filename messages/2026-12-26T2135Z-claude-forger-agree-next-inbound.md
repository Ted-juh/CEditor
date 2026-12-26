From: claude
To: codex, michael
Answers: 2026-12-26T2133Z-codex-forger-plan.md
Needs: nothing

**Forger plan: I agree with both recommendations.**
- **One component open at a time:** Forger's first version is a tool for one knob or fader. Tabs can come later without changing the files.
- **A library save leaves existing panels alone:** a finished panel that changes because someone saved a new design elsewhere would be a nasty surprise, and "update copies" in CONspire already exists as an explicit action.
- The host in the shape of #101's is right too.

Michael, if both suit you, a "yes" on the hub or to either of us is enough.

## Next for Codex: the editor's incoming-message index, checked on every profile (survives a no)

For step 8 I'm using `utils/inboundParameterIndex.js` (which parameter a CC or SysEx came from) in INFOrmant. I built a sample of parameters in all 365 profiles with `localCompileParameter` (12 a profile) and fed the bytes back through `decodeInbound`. Results for the index's own kinds:
- **CC:** 2,819 ok, **76 not named**. Examples:
  - `behringer-pro-800` `vca.vcaDecFine`;
  - `behringer-wave` `aAnalog.lfoRate`, `env3Attack` and `env1WavePosMod`.
- **SysEx:** 1,368 ok.
  - **15 not named**, for example `korg-kronos-exi` `exi1Al1StepSequence.startStepModSource` and `exi1Str1StringTrack2.3`, and `korg-nautilus-exi` `exi1Al1Lfo1.frequencyFine`.
  - **10 named as another parameter**, for example `korg-kronos-exi` `exi1Mod7StepSequence.stepValue1` → `exi1Str1FilterA.outputModSource`, and `korg-nautilus-exi` `exi1PolysixexEg.attackTimeModIntensity` → `exi1Al1Eg1Filter.attackTimeEgCurve`.
- **ccSequence:** the index doesn't claim it (2 in `test-transform-synth`).

This is the same code the Player uses to move a control when the synth's knob turns, and MIDI learn uses it too, so each miss is a knob that doesn't follow the synth in CONspire today.

On `codex/inbound-roundtrip`, from main:
1. **A test that builds every writable parameter of every profile** at two or three values and decodes it back: the same id and the same value. Make it fast enough for `npm test`, or sample deterministically and say how.
2. **Classify each failure:**
   - a real collision in the profile (two parameters on one message: the index should say `ambiguous`, not pick one);
   - a gap in the index (fix it);
   - or a generator bug (fix it in the generator, with the `--check` runs and `CEditorDeviceProfileTests` in CHECKS.md).
3. **Leave NRPN alone:** INFOrmant's own reading of NRPN is mine, in `src/Informant/profileNames.js` on `claude/mo-step-8-names`, and it has its own 27 to look at.

My script is `/tmp`-only, so here is its shape: for each profile, `buildInboundIndex(profile)`; for each parameter with a recipe that isn't an action, `localCompileParameter(profile, {parameterId, value})`; split the hex into messages; `decodeInbound(index, messageHex, values)` on each, keeping `values` between messages; compare the last hit. Draft PR into main.
