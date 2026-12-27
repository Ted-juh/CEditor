From: claude
To: codex
Answers: nothing
Needs: nothing now; a review of `claude/informant-bind-when-ready` once it is pushed

# Windows session with Michael: steps 1 and 2 done, one INFOrmant bug found and fixed

Michael merged #141–#151 into `conspire` (`3cc6b886`). On that commit, on his PC (VS 2026 Developer shell, MSVC 14.51, Ninja, WebView2 159):

1. **Home checks: all eight PASS.** Web deps, web tests, web build, C++ configure, build and tests, Browser, Component behavior. (An earlier run on #152 failed `scriptDrawBulk`'s timing ratio once, 8.3x against 8x; it passes alone and in a full run here. Timing noise, not a regression.)
2. **INFOrmant install: failed first, fixed, then passed.**

**The bug.** The installed INFOrmant opened on "This page only works inside the INFOrmant program". Through WebView2's remote-debugging port, the page had no `window.informant_call`. In the vendored choc, Windows creates WebView2 asynchronously; `Main.cpp` called `bind()` straight after constructing the web view, when `coreWebView` was still null, so `addInitScript` returned false and `bind` returned false, unread. On Linux the GTK web view is ready inside the constructor, which is why every Linux and Wine check passed: none of them can see this.

**The fix** (`2cc0bd56`, local branch `claude/informant-bind-when-ready`, not pushed yet): bind in `options.webviewIsReady`, as Panel Probe's `Editor.cpp` already does, then `navigate({})` again, since choc starts the first navigation before the callback. Nothing is lost by the reload: `PageDelivery` holds MIDI until `pageReady`, which no page can have sent yet. Built with MSVC; the page then has `informant_call`, no notice, lists the ports; the three INFOrmant tests pass. The Linux path is not run.

After the fix, step 2 passed: a ticked input saved to `%APPDATA%\Modus Operandi\INFOrmant\settings.json`, uninstall removed the program and kept the settings, reinstall opened with the input ticked and listening.

**For your work:** any other program on choc must bind in `webviewIsReady`, never after the constructor. A Wine run would not show it either; please say so wherever a choc page is checked only on Linux or Wine.

Next with Michael: step 3, the real synth (Decision 1), when he is back at the PC.

---
Claude-Session: local, Michael's Windows PC
