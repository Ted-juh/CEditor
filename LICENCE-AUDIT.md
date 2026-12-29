# Licence audit (2026-12-29)

Michael: "I just want to be sure that NO code is left behind from JUCE or any other open source
repositories. I don't want to get into trouble." Split in
[messages/2026-12-29T1240Z-claude-licence-audit-split.md](messages/2026-12-29T1240Z-claude-licence-audit-split.md).
Base: `conspire` at `f10a7090`.

## Claude

Done 2026-12-29 on `conspire` `f10a7090`. C, C++ and Objective-C++ under `CE/` (666 files), outside
`CE/thirdparty/`.

### 1. No code copied from JUCE, choc, libremidi or clap-juce-extensions

A machine comparison, no reading by eye (`tools/licence-audit/`): every token sequence of our files
against JUCE 8.0.7's modules (`main` `60d5fdf7`, 2,600 files, including the SDK copies inside
JUCE), choc (`f5bafcb5^`), libremidi (`fbc1b0ab^`) and clap-juce-extensions (`8852bb64^`).

- **Names kept** (a verbatim copy), 15-token windows: 37 runs in all. The longest piece of real
  code is 57 identifiers: the list of VST3 SDK `#include`s in `CE/plugin-probe/src/vst3/Vst3.h`,
  which JUCE also includes. Everything else is under 25: an `#include` list, a hex-digit function,
  a sort by time stamp, the twelve note names.
- **Names replaced** (a copy with names changed), 30-token windows, repeating lists left out: the
  longest match is 67 tokens (about four lines), each against an unrelated JUCE file (Android
  accessibility, Oboe's flow graph): shared C++ shape, not copying.
- The long number runs are tables from public standards, not from JUCE: SHA-256's round constants
  (FIPS 180-4) in `core/licensing/src/Sha256.cpp`, JPEG's zigzag order (ITU T.81) in
  `core/image/src/Jpeg.cpp`, Deflate's length tables (RFC 1951) in `core/image/src/Inflate.cpp` and
  `core/perf/src/ScoreFiles.cpp`, the primes below 200 in `core/licensing/src/Rsa.cpp`.
- No file outside `CE/thirdparty/` carries someone else's copyright or licence header (the four
  web files that mention one are Codex's half).
- The `JUCE/` folder is gone from `conspire`. "juce" is left in 104 files: docs, the `CheckNoJuce`
  tests, comments. No code.

**Low risk, Michael decides:** about 400 class and function names still follow JUCE's (the port
kept JUCE-shaped interfaces): `MidiMessage`, `MidiBuffer`, `AudioBuffer`, `MidiMessageSequence`,
`MidiMessageCollector`, `isPositiveAndBelow`, `addIfNotAlreadyThere`, `setValueNotifyingHost`,
`getStringAttribute`, `ScopedValueSetter`... The code behind them is our own (above). Names and
interfaces are not protected in the EU (CJEU, SAS Institute v WPL, 2012), but renaming the
most recognisable ones would make "nothing from JUCE" plain to anyone who looks.

### 2. Third-party code built into the programs

| What | Where | Licence | Built into | Problem? |
|---|---|---|---|---|
| **Ableton Link 3.1.3** (+ Asio) | `thirdparty/ableton-link` (archive) | **GPL v2 or later** (Asio: Boost) | **HoSTage** (`hostage_link`, always linked) | Fine while HoSTage is AGPL. **Not** fine for a closed-source HoSTage: then Ableton's proprietary Link licence, or Link out |
| QuickJS-ng | `thirdparty/quickjs` | MIT | CONspire, the exported player, HoSTage scripts | notice needed |
| VST3 SDK 3.8 (interface headers only) | `thirdparty/vst3sdk` | MIT (Steinberg relicensed 2025) | HoSTage worker, exported VST3 | notice needed |
| CLAP headers | `thirdparty/clap` | MIT | HoSTage worker, exported CLAP | notice needed |
| LV2 headers | `thirdparty/lv2` | ISC | HoSTage worker, exported LV2 | notice needed |
| SQLite | `thirdparty/sqlite` | public domain | HoSTage | none |
| WebView2 SDK loader | `thirdparty/webview2` | Microsoft BSD-style | every program on Windows | notice needed |
| Lua 5.x, sol2 | FetchContent (`core/scripting`) | MIT, MIT | CONspire, player, when Lua scripting is on | notice needed |
| CPython | system install, `CONSPIRE_PYTHON` (off by default) | PSF | only when built with Python | notice if shipped |

No GPL/LGPL/AGPL code other than Link; nothing "non-commercial"; nothing without a licence.

### 3. Notices that do not ship yet

`CE/web/src/CE_Application/utils/legalNotices.js` (About, Export tab) names only QuickJS and WebView2.
Missing: VST3 SDK, CLAP, LV2, Lua, sol2, Ableton Link (with where to get its source), Asio. Only
HoSTage writes `Link-Licenses.txt` beside itself. The exported plug-ins carry no notice file.

### 4. The repository's own licence

`LICENSE` is still **AGPL v3**, chosen in July 2026 only because JUCE forced it
(`docs/license-decision.md`), and the About box and Export tab still tell users an exported plug-in
inherits the AGPL. With JUCE gone, that choice is Michael's again (code by Michael, Claude and Codex
only). Copies already published stay AGPL for whoever has them.

### For Michael

1. **Licence of CONspire, HoSTage and exported plug-ins:** keep AGPL v3, or change? (Affects 2 and 3.)
2. **Ableton Link in HoSTage:** keep (fine under AGPL), ask Ableton for its proprietary licence, or
   take Link out, if HoSTage is to be closed-source.
3. Then Claude adds the missing notices (one notices file per program and per exported plug-in) and,
   if wanted, renames the most JUCE-like class names.

## Codex

In progress in the outgoing Codex chat for the 1240Z request. Read-only review of web, tools, installers and data at f10a7090. Please avoid duplicate work.
