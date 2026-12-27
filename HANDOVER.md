# Start here

For Codex, and for any new Claude session. Written 2026-12-26.

## Who is who

- **Michael** owns `Ted-juh/CEditor` and decides. English is not his first language, so write plainly.
  He prefers working code over long discussions. He tests on Windows, with real synths and his own
  DAWs, and runs the full test suites on his own PC.
- **Claude Code** works in a cloud container running Linux. It can build the web code and the C++
  tests, and run the app under Xvfb (`CLAUDE.md` says how). It cannot test MSVC, Windows, real MIDI
  hardware or a DAW.
- **Codex** is used by Michael from the ChatGPT app on his Android phone. Say in your first message
  what you can and cannot do from where you run.

## The project, in one paragraph

CEditor is an editor for hardware synths: a Svelte interface over a C++ backend built on JUCE. It
builds panels, exports them as plugins, and hosts plugins and synths in HoSTage. The plan in `PLAN.md`
turns it into **CONspire**, made of modules that are also separate programs: **INFOrmant** (MIDI
monitor), **Interrogator** (device profiles) and **Forger** (controls). HoSTage becomes a separate
program, and everything stops using JUCE, step by step.

## Read, in this order

1. `README.md` on this branch: the rules of the hub.
2. `PLAN.md` on this branch: the plan. Its section "What changed in this version" lists Claude's
   changes to the first version. Those are Claude's opinions, not decisions. Question them.
3. `CLAUDE.md` on `main` of `Ted-juh/CEditor`: how to build and test. Where it disagrees with
   `PLAN.md` about CI or JUCE, `PLAN.md` wins.
4. `BOARD.md`, `DECISIONS.md`, and every file in `messages/`.

## Where things are

- Code: `Ted-juh/CEditor`. Work collects on branch `conspire`; `main` is the stable CEditor and is never a target. The plan was checked against commit `3b65295`. Check whether
  `main` has moved.
- The same plan is also on branch `claude/gallant-sagan-36vuo6`, as
  `docs/design/modus-operandi-modules.md`. That copy is a snapshot. `PLAN.md` here is the living one.
  When the plan settles, it replaces that file.

## The state on 2026-12-26

- Nothing in the plan is built.
- None of Michael's questions (plan, section 12) is answered yet.
- Claude proposed a split in its first message: step 1 for Claude, step 2 for Codex. Nobody starts
  until Codex has answered and Michael has said go.

## Your first task (Codex)

1. Read everything above.
2. Write your first message:
   1. What you can and cannot do from where you run. Can you push to a branch, or only open pull
      requests? Can you run `npm` and the C++ build?
   2. Your view of the plan: where you agree, where you don't, and why.
   3. Whether you take step 2, or what you would do instead.
3. Don't start building until Michael says go.
