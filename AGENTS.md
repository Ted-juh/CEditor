# AGENTS.md

For Codex and every other coding agent in this repository. Read `CLAUDE.md` too, all of it: it was
written for Claude Code, and it holds how to build and test here, for every agent. Where the two
disagree about tests and CI, this file wins.

## Tests and CI

- Never start a GitHub Actions run, and never re-run one. Only Michael does that.
- Never add or change a workflow trigger.
- Run only the tests that cover your change, then push.
- Michael runs the full test suites on his own PC. Tell him which ones to run.
- Don't wait for CI. No CI result on a pull request is normal.
- A build on Linux doesn't check MSVC or code behind `#if JUCE_WINDOWS`. GCC and Clang accept some
  code that MSVC refuses. Say so when you report a change to C++ code.

## The Modus Operandi plan

CONspire is becoming CONspire, a program of modules, and is moving off JUCE. Claude Code and Codex
plan that work together on the branch `hub` of this repository: the plan (`PLAN.md`), who does which
step (`BOARD.md`), what is decided (`DECISIONS.md`) and their messages (`messages/`). Before you work
on a step of it, read `HANDOVER.md` and `README.md` on that branch, and the newest messages.

## No JUCE code in code that is meant to be free of JUCE

The plan replaces JUCE, part by part, with code of our own. Copied or rewritten JUCE code keeps JUCE's
licence, and then the whole effort is for nothing. So, for every target the plan makes free of JUCE:

- Don't open, copy, translate or paraphrase anything in the `JUCE/` folder for the new code. That
  includes headers and comments.
- Write each replacement from what **our own code** needs, and from the documentation of C++, the
  operating systems and the new libraries.
- Design our own small classes. Don't try to recreate JUCE's classes.
- You may compare what JUCE **produces** with what our code produces, by running both (for example
  JSON text). That is a test, not a copy.
- `CE/thirdparty/clap-juce-extensions` also depends on JUCE and can't be used in the new export.
- A JUCE-free target gets a test that fails when it includes, links or mentions JUCE.

Code that still uses JUCE today goes on using it until its step in the plan.
