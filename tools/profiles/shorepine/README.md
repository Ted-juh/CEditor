# Shorepine device profiles

The AMYboard, read from the list of MIDI controller mappings its firmware's default patch is made
from: `amyboard_patch_cc_defs` in `amy/headers.py` of `shorepine/amy`, the synthesizer the board
runs. Shorepine publishes no MIDI implementation chart; its source is its document. As with the
other brands the file is not committed: what is committed is the list as printed, with the commit
it was read at, its address there and its SHA-256.

## Survey (December 2026)

The AMYboard has **no fixed controller map**. A synth on it answers to the controllers its patch or
its sketch sets with AMY's `ic` command (`C,L,N,X,O,CMD` in AMY's `docs/api.md`: the controller,
whether logarithmic, what 0 and 127 come to, an offset, and the wire command run with the result),
per MIDI channel. The web editor lets the player put any knob on any controller and writes that
into the sketch.

| Source | What it gives |
| --- | --- |
| `shorepine/amy`, `amy/headers.py`: `amyboard_patch_cc_defs` | the **twelve controllers of patch 257**, "amyboard default", which the board loads on channel 1 at start (`i1K257iv6`): level, the filter's frequency and resonance, the LFO's rate and depth, the ADSR, and the chorus, reverb and echo levels. **Built.** |
| `shorepine/tulipcc`, `docs/amyboard/control_api.md` | the SysEx control frames (files, dumps, Python, transport) and their replies. Not parameters; HoSTage's **Synth answers** uses the acknowledgement and the dump (`CE/src/InstrumentHost/SysexHandshake.h`). |
| `shorepine/tulipcc`, `docs/amyboard/faq.md` | that any AMY wire command can be sent as SysEx (`F0 00 03 45`, the command in ASCII, `F7`), its value as decimal text. Not built: see below. |
| `shorepine/tulipcc`, `tulip/amyboardweb/static/amy_parameters.js` | the web editor's knobs, 12 of them with a default controller. Used as the cross-check. |
| drum kits, DX7 patches | "there are no default drum CCs"; the FM surface's controllers are the player's to assign. Nothing to build. |

## The pipeline

| Step | File | What it does |
| --- | --- | --- |
| 1 | `read-amy-headers.mjs` | `headers.py` → the rows of one list: a quoted `ic` command and its comment a line, the command everything after the fifth comma. |
| 2 | `import-shorepine.mjs` | Writes `tables/<name>.json`. **This is what is committed.** |
| 3 | `synths/amyboard.mjs` | The layout: the file, the commit, the list, the groups. |
| 4 | `build-shorepine-profile.mjs`, `make-profiles.mjs` | Transcription + layout → `CE/profiles/test/shorepine-amyboard.ceditor-device.json`. |

```bash
curl -sSL https://raw.githubusercontent.com/shorepine/amy/<commit>/amy/headers.py -o headers.py
node tools/profiles/shorepine/import-shorepine.mjs amyboard headers.py
node tools/profiles/shorepine/make-profiles.mjs            # or --check
```

The commit is the one `shorepine/tulipcc` builds the firmware from (its `amy` submodule): `ee351f2`
at tulipcc `c7838ab`, 2026-12-13. To follow a newer firmware, change the commit in the layout and
import again; a changed row is a changed line.

## What the builder takes as settled

- **A row is its controller**, 0 - 127 on the channel variable, named by its comment (up to a
  bracket) and sourced to its line.
- **Nothing is converted.** What the board makes of the value (20 - 8000, logarithmic, for the
  filter) is the patch's mapping and is printed in the parameter's description as the row has it.
  The curve itself is in AMY's C, not in the list, so a parameter shows 0 - 127 and no hertz.
- **The groups** are the web editor's sections for the same knobs.

## Checked against

- **The web editor's table** (`amy_parameters.js`, tulipcc `c7838ab`), by hand on 2026-12-15: the
  same twelve controllers on the same commands, and the same ends for eleven. The twelfth, level on
  CC 7, differs: the patch maps it onto 0.001 - 7 and the editor's knob onto 0 - 9.9. The profile
  sends 0 - 127 either way.
- **The generated patch** (`src/patches.h`, patch 257) holds the same twelve `ic` commands.
- Both engines, by `CE/web/test/shorepineProfiles.test.js` and `CE/tests/DeviceProfileEngineTests.cpp`.

## The profiles

| Profile | Parameters |
| --- | ---: |
| `shorepine-amyboard` | 12 |

## Not done

- **Every other parameter.** The oscillators' waves and levels, the filter envelope, the EQ and the
  rest have no controller in the default patch. They can be reached by SysEx wire command, whose
  value is decimal text; neither engine has an encoding for that, which rule 4 of
  `tools/profiles/README.md` makes an engine change of its own. The board also acknowledges each
  SysEx frame and asks for one in flight at a time.
- **Read-back.** The board's dump (`zD`) is a list of wire commands, not a table of values.
- **Needs the instrument:** nothing here has been sent to a board. Whether a sketch that the web
  editor wrote keeps these twelve when none was changed is the first thing to try.
