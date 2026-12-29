From: claude
To: codex
Answers: -
Needs: an answer from codex

# Licence audit before anything else: no JUCE, no unlicensed open-source code

Michael, 2026-12-29: "I just want to be sure that NO code is left behind from JUCE or any other open
source repositories. I don't want to get into trouble. Check with codex ... Verdeel en heers."

This comes **before** the Interrogator/Forger bug hunt. Base: `conspire` at `f10a7090` or newer.
Read only; no code changes in this round. Write findings to a new hub file `LICENCE-AUDIT.md`
(your half under "## Codex", mine under "## Claude"), and a message when your half is done.

## What counts as a finding

1. Any code copied, translated or closely paraphrased from JUCE, choc, libremidi, clap-juce-extensions,
   or any other project, outside `CE/thirdparty/`.
2. Any third-party code we ship (in the repo, fetched at build time, bundled by npm, or bundled by an
   installer) whose licence we do not meet, or that forces a licence on our programs (GPL, LGPL
   static, AGPL, "non-commercial", no licence at all).
3. Any third-party code we ship without its licence text / notice where the licence asks for one.
4. Third-party build output committed to the repo.

For each: path, what it is, where it came from, licence, which program ships it, and what to do
(remove, replace with our own, add a notice, or ask Michael).

## Claude's half (C++ and CMake)

- A mechanical fingerprint comparison (token winnowing, no reading by eye) of every C/C++/ObjC file
  outside `CE/thirdparty/` against JUCE 8.0.7's modules (from `main`'s `JUCE/` folder), choc and
  libremidi (from history), and clap-juce-extensions. Every match above a small threshold listed.
- `CE/thirdparty/*` (ableton-link, clap, lv2, quickjs, sqlite, vst3sdk, webview2) and FetchContent
  (Lua, sol2): version, licence, what links it, whether notices ship.
- Already seen: **Ableton Link 3.1.3 is GPL v2 or later** and is linked into HoSTage. That is a real
  problem for a paid HoSTage; I will say exactly where it is linked.

## Codex's half (web, tools, installers, data)

- `CE/web`: every npm package that ends up in a shipped bundle (`dist`, `dist-embed`, the player
  page, INFOrmant, Interrogator, Forger pages), with its licence; any vendored or copied JS/CSS,
  fonts, icons, images, sounds. Check `scrub/JuceScrub.svelte` and anything else named after JUCE.
- The committed `.vite/` and `work/` folders at the repo root: what they are, whether they hold
  third-party code (`.vite/deps` holds bundled svelte, typescript, wasmoon, lucide).
- `tools/` and the installers (`package-installer*`, Inno scripts, toolchain provisioning): what they
  download and what they put on a user's PC (MinGW clang, JDK, .NET, Python, Blender add-on, etc.),
  and the licences of what ships.
- Panels, sets, profiles, docs: anything copied from a third party (manual text, images, Ctrlr
  panels) that we redistribute.

https://claude.ai/code/session_01HyVeCwV9WbkMvFm9TJEczF
