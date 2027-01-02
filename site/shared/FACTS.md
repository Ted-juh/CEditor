# Facts for the Modus Operandi site (use only these; invent nothing)

Brand: **Modus Operandi**. A family of MIDI programs. Every program has a crime name; every program does a MIDI job.
The site must make "these are MIDI programs" obvious on the first screen. The crime names are the fun part, not the message.

| Program | The name | What it does | Price |
|---|---|---|---|
| INFOrmant | someone who passes on information | MIDI monitor: shows every message a synth or controller sends. Can save captured SysEx as a .syx file and send it back. | Free |
| Interrogator | asks questions until the synth talks | Makes a device profile: a description of what a synth understands (its SysEx, its CCs, its parameters). | Free |
| Forger | to forge: to make, and to fake | Design knobs, sliders, buttons and whole control sets. | Free |
| CONspire | planning together; con as in control | Build a control panel for a synth, script it, and export it as a plugin (VST3, CLAP, LV2) or a standalone program. Holds the three programs above as modules. | Free, or Pro €39.99 once. Free exports show a "Made with CONspire" splash and are for non-commercial use. |
| HoSTage | someone held; host | Plays plugins and hardware synths live: a rack of parts, keyboard splits and layers, a mixer. | Free, or Pro €29.99 once |

Write the names exactly like that (INFOrmant, HoSTage, CONspire, Interrogator, Forger).

How they work together: Synth → INFOrmant (see the messages) → Interrogator (turn them into a device profile) → CONspire (build the panel; Forger supplies the controls) → HoSTage (play it live).

Platforms: Windows and Linux. (Do not mention macOS.) No version numbers, no release dates, no user counts, no quotes, no logos of others: none exist yet.
Downloads come from GitHub Releases of a public downloads repository; the forum is GitHub Discussions on that same repository. Source code is not public; the licence is closed. Do not say "open source".

## Copy rules (the owner's own)
- Plain, short English. The owner's first language is not English. Say what the program does.
- No marketing words: unleash, seamless, powerful, elevate, revolutionary, effortless, next-level, supercharge, "your workflow", "take control", etc. No rhetorical questions, no "X, not Y" slogans, no em dashes.
- Crime wording only as a light touch (a heading or a label), never instead of saying what the thing does.

## Shared material (copy what you use into your own folder)
- `shared/js/midi-monitor.js` : a working MIDI monitor (Web MIDI). The page signature: "Plug in a keyboard and this page shows what it sends", like INFOrmant does. Before the visitor connects, it may run `demo()` (example messages, which must be labelled as examples).
- `shared/js/releases.js` : loads the downloads from GitHub Releases; the repository does not exist yet, so the page must read well when it returns an error ("No downloads yet").
- `shared/img/hostage-rack.png` (2792x1584): HoSTage's rack, with keyboard, parts and sound browser. Real design picture of the program.
- `shared/img/hostage-desk.png` (1374x780): HoSTage's mixer page.
- `shared/img/forger-arp.png, forger-envelope.png, forger-matrix.png, forger-drumpads.png`: controls made in the program (small, 600-680 px wide; do not enlarge past their size).
- INFOrmant, Interrogator and CONspire have no picture: show INFOrmant with the live monitor; for the other two, build a small true-to-life piece in HTML (e.g. a profile's parameter list: "Filter cutoff, SysEx F0 41 10 00 00 41 12 10 00 01 0C vv cs F7, range 0-127" for a Roland GAIA SH-01) or leave them as text. No stock photos of people, no photos of crime scenes.
