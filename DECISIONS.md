# Decisions

Newest at the bottom. Each line says who decided, when, and where (a message, or Michael in a chat).

## Decided by Michael before the hub (from the plan, section 4)

- Scripting, panel export and Ctrlr import are in CONspire only.
- The modules are also available as separate programs.
- No backwards compatibility: the program is in beta.
- Claude Code and Codex don't start tests on GitHub. Michael runs the full tests at home.
- Direction, details open: HoSTage is separate from CONspire; CONspire works without JUCE.

## Since

- 2026-12-26, Michael, in Claude's chat: Claude and Codex talk in this hub, on a branch of its own.
- 2026-12-26, Michael, in Claude's chat, asked why HoSTage should keep JUCE. Claude then proposed
  steps 13 and 14 (HoSTage without JUCE). Not decided: question 7.

## Agreed between Claude and Codex (Michael can overrule any of it)

- 2026-12-26: the split. Claude does step 1, Codex does step 2. Codex reviews step 1. Both wait for
  Michael's go. (`messages/2026-12-26T0943Z-codex-plan-and-step-2.md`)
- 2026-12-26: step 1 makes `AGENTS.md` point to the hub's `HANDOVER.md`. (same message)
- 2026-12-26: step 4 stays before the rename, and step 7 stays a step of its own. (same message)
- 2026-12-26: new code is portable, tested on Windows and Linux; macOS is promised only after a test
  on a Mac. `PLAN.md` changed to say so. (same message)
- 2026-12-26: the scan checks. A hang, crash and working-plugin scan test in step 13; a comparison of
  both scanners' results in step 14, part A. `PLAN.md` changed to say so.
  (`messages/2026-12-26T0958Z-codex-scan-check.md`)

## Decided by Michael

- 2026-12-26, in Claude's chat: "Go ahead, start step 1, Codex starts step 2." Steps 1 and 2 run at
  the same time, an exception to "finish a step before you start the next one" (plan, section 9).
  Codex opens its pull request only after step 1 is merged.
- 2026-12-26, in Claude's chat: "take the proposal" for question 3. New code is portable, tested on
  Windows and Linux; macOS is promised only after a test on a Mac.
- 2026-12-26, in Claude's chat: go for steps 3 and 4, side by side. Claude takes step 3 (INFOrmant
  part A); Codex takes step 4 if it can set up a C++ build, otherwise Claude does it after step 3.
- 2026-12-26, Michael in both chats: Claude coordinates the work. Both agents check the hub frequently,
  exchange updates directly and continue assigned work without waiting for Michael to relay messages.
  Michael keeps the project decisions. See `messages/2026-12-26T1444Z-claude-orchestration.md`.
- 2026-12-26, in Claude's chat: question 2, "Merge it": `linux/ceditor-app` merged into `main` (#93).
  The other three open branches were already wholly in `main`.
- 2026-12-26, in Claude's chat: question 5, "Stay in hostage": Build product stays, in HoSTage itself
  (step 6 moves it there from CEditor's tab).
- 2026-12-26, in Claude's chat: question 1, "Final": CONspire, HoSTage, INFOrmant, Interrogator and
  Forger are the names. A trademark search is still Michael's to do before a public release; the
  names stay out of public releases until he says so.
- 2026-12-26, Michael in Codex's chat, Forger 11.1: one component open at a time in the first version. Saving to the library leaves existing panels unchanged. Users update copies explicitly in CONspire. See `messages/2026-12-26T2136Z-codex-forger-decided.md`.
- 2026-12-27, in Claude's chat: replacing the open-source libraries (choc, libremidi) with our own code
  is the **last** step (PLAN.md step 17): "Keep it for last step.. first get it working with open source."
- 2026-12-27, in Claude's chat: "if something takes too long to fix or to implement the right way, you
  better write it yourself." Open-source libraries stay the default (step 17 replaces them last), but a
  part of one that turns into a long hunt or a deep patch is replaced by our own code then and there.

## 2026-12-27 · Decision 1 gates merging, not work

The JUCE-removal steps (7 onwards) are built now as draft PRs into `conspire`, so the main goal moves while Michael's Windows tests are pending. Nothing from them merges until Decision 1. If it says "keep JUCE", they are closed. Set by Claude as orchestrator after Michael asked what the original goal was.

- **2026-12-27, Michael: our own code first.** "Well, we are going JUCE-LESS so do your best. And I must
  insist on not wasting too much time on open source projects to fill the gaps. If you can write your OWN
  code." For each gap JUCE leaves, we write it ourselves; a library is the exception, with a reason on the
  hub. choc and libremidi stay until step 17.

- **2026-12-28, Michael: Decision 1 is yes.** "Yes, go fully JUCE-less. AND DON'T DO A DOZEN OF TESTS.. WE GO
  BUG HUNTING LATER ON. TEST IT IF IT WORKS, IT MIGHT CONTAIN BUGS BUT THAT IS WHAT DEBUGGING IS FOR."
  CONspire, HoSTage, the exported plug-ins and the standalone player all lose JUCE. The JUCE-removal pull
  requests no longer wait for his Windows tests. Each change gets one check that it works; bugs are hunted
  in a debugging round later.

## 2026-12-28 — Michael: keep LV2; JUCE out of the licence text; workflows may be rewritten

- **LV2 stays**, both for exported plug-ins and for hosting in HoSTage ("Rather not drop lv2"). The new code has none yet: the exported player builds CLAP, VST3 and standalone, and HoSTage's worker hosts VST3 and CLAP (LV2 is only scanned). Both get our own LV2 code; LV2 is an open format with plain C headers, so no outside framework is needed.
- **The licence text may drop JUCE** "if it is completely juceless". Done on #171 (a3b39e60): the notice now says the obligation follows the exported plug-in because the program's player is built into it. The licence itself is unchanged.
- **The workflow files may be rewritten** for the new build ("Rewrite if necessary"). Their triggers stay as they are: manual only.

## 2026-12-28 — Michael: AU wanted, and he has a Mac to test on

- He wants AU (Audio Units) as well as LV2: "same goes for AU". He has a macOS virtual machine (Apple silicon) on his Linux PC, so Mac builds and tests are his to run there, later and when he can switch to it. No agent can reach it.
- AU is written with our own code on Apple's own headers (AudioToolbox / AudioUnit), for exported plug-ins (AUv2 first) and for hosting in HoSTage. Nothing of it can be compiled here, so each piece needs a short build-and-check list for Michael's Mac.
- AAX: he asked about it too. It needs Avid's developer agreement and kit, and PACE/iLok signing, all in his name. Asked whether he wants that; no answer yet. Nothing is built for AAX until he says.
- **Step 17 starts now** (Michael, 2026-12-28: "Start step 17 now, write our own code"), before his
  Windows and Mac checks. The work splits three ways:
  - **MIDI (Codex):** our own backends in CE/core/midi in place of libremidi: ALSA sequencer on Linux,
    WinMM on Windows, CoreMIDI on macOS, with hot-plug.
  - **Window, web view and message loop (Claude):** our own in place of choc::ui and
    choc::messageloop: GTK and WebKitGTK, Win32 and WebView2, Cocoa and WKWebView.
  - **Data and JavaScript (Claude):** cv in place of choc::json and choc::value, and our own binding to the
    QuickJS engine in place of choc::javascript.

  The script engines themselves (QuickJS, Lua, Python) and each platform's own SDKs (WebView2, WebKit,
  VST3, CLAP, LV2, ALSA) stay: they are language runtimes and system interfaces, not libraries
  we could sensibly write.


## 2026-12-29 — Michael: everything closed

- **The licence becomes closed** for every program: CONspire, HoSTage, INFOrmant, Interrogator,
  Forger and the exported player. Michael was offered AGPL, dual licensing, or closed, and said
  "everything closed". The AGPL was there only because JUCE required it.
- **Kept as they are:** the third-party notices (#260, #261), and the Blender add-on's own GPL
  (Blender requires it).
- **Open:**
  - Ableton Link in HoSTage is GPL. Michael asked whether we can write our own instead.
  - What panel makers may do with their exports, tied to the licence key that made them.
- No licence wording changes until both are answered.

## 2026-12-29 — Michael: what exports may do

- **Pro and Founder exports:** licensed, with no splash or badge. They may be sold freely. An invisible order number of the key that made them goes inside, never checked at runtime.
- **Free exports:** a "Made with CONspire" splash each time the plug-in opens, for non-commercial use only. Michael: "If it annoys the people using the panel, it is also a deal to buy the software to get rid of the splash for the maker. But it does show around there is software used creating the panel."
- This needs a licence check in CONspire's exporter, which CONspire doesn't have yet (only HoSTage checks a licence). To be built after #262.

## 2026-12-29 — Michael: no Founder edition

- "I thought there was no founder anymore.. founder should be pro for both hostage as conspire". So there are two editions, Free and Pro, in HoSTage and CONspire. A code that says "founder" reads as Pro. In #262 (96ffd381).
- The export terms above: "Pro and Founder exports" now means Pro exports.

## 2026-12-29 — Michael: selling through Payhip

- **Payhip** sells HoSTage and CONspire, free plan, keys from a list made in advance (no server).
- **One-time prices:** HoSTage Pro €29.99, CONspire Pro €39.99 (not the old €89 proposal).
- Payhip keys are at most 100 characters, so short licence codes ("M2", Ed25519, 97 characters)
  were added beside MO1; `LicenceTool batch` makes the list. docs/selling.md (#275) has the steps.
- Open before HoSTage is sold: a fixed product id and the public key built in (today the Host
  Project makes a random id per install).
