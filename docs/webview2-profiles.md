# WebView2 profile folders

Every CONspire webview on Windows — a player panel in a DAW, the standalone player, the instrument
host — runs in Microsoft's WebView2, and WebView2 needs a *profile folder* (its "user data folder")
for cache, cookies and settings. This page says which folder each webview gets, why the copies of a
panel in one DAW share one engine, and what clears the folders up. The code is
`CE/src/WebViewProfileFolders.h`.

## The folders, and the sweep

Webviews get their folders under `%TEMP%\CONspirePlayer_WebView2\` (the instrument host uses its own
base folder the same way), named `p<pid>-<start>-<module>-<n>`:

| Part | What it is |
| --- | --- |
| `pid` | the process the webview lives in |
| `start` | when that process started, the same for every plug-in binary loaded into it |
| `module` | a token drawn by the plug-in binary, so two binaries in one process never pick the same name |
| `n` | `0` for the binary's one shared folder (the default, below), or a counter per webview |

Never a fixed folder, because one shared across processes once blanked the second panel: WebView2
would not create a webview on a folder another process (the standalone, or a second DAW) already had.

Nothing used to delete them, so every player window ever opened left a WebView2 profile in `%TEMP%`.
Now the first webview a plug-in binary makes sweeps the base folder of what is no longer anyone's:

- a folder whose process has gone;
- one with this process's id but another start time (the id came round again, so its owner has gone);
- one in the name older builds used (`<hex ticks>_<n>`) made more than 30 days ago.

A live process's folders are never touched, whichever binary in it made them, and neither is
anything not named like these. A folder WebView2 still holds open is left for the next sweep. The
sweep stops after 200 ms and carries on at the next start.

## One engine per process (on by default)

WebView2 runs one browser process per profile folder, with its own GPU, network and utility
processes, so a folder per webview meant a whole engine per plug-in copy. Every webview one plug-in
binary makes in one process now uses the same folder (`…-0`), and the copies of a panel in one DAW
share one engine. A second binary (another panel, or the same panel as CLAP beside VST3) still gets
its own folder, and so does every other process: the standalone, or a DAW that runs each plug-in in a
process of its own. The instrument host's webviews go the same way, with the same WebView2 options.

It was off by default until October 2026, because a shared folder is what blanked panels before. The
engine probe (below) then ran on Windows with WebView2, three copies of a small panel in one process:

| | WebView2 engines | Private memory, 3 windows |
| --- | --- | --- |
| A folder per webview | 3 | 563–747 MB |
| One folder per process | 1 | 307–331 MB |

Every panel was shown, through three rounds of closing and reopening every window at once, and a
second process with the same panel showed its own beside them. The saving grows with the panel and
with the number of copies.

`CONSPIRE_WEBVIEW2_SHARED=0` (or `false`, `off`, `no`) in the environment gives every webview a folder
of its own again, as before. `1`, which testers set while sharing was off by default, still means on.

### What the log says

Every player window writes three lines about its webview to `%TEMP%\conspire-player-scripts.log`,
under the instance's tag:

```
[GAIA SH-01 3f2a]  [webview] opened, profile p4120-1d9a3f-7c01b2e4-0
[GAIA SH-01 3f2a]  [webview] page ready, profile p4120-1d9a3f-7c01b2e4-0, 2890 ms after opening
[GAIA SH-01 3f2a]  [webview] panel shown, profile p4120-1d9a3f-7c01b2e4-0, 3410 ms after opening
```

By default every copy in one DAW names the same folder, ending in `-0`; with
`CONSPIRE_WEBVIEW2_SHARED=0` each names its own. A window that logs `opened` and nothing after never got a working webview — the
blank panel this section is about — and `opened, no webview` means the WebView2 runtime is missing.

### The engine probe

`CONspireWebViewEngineProbe` (tests/WebViewEngineProbe.cpp) does what a tester would do in a DAW,
in one process of its own: loads an exported player plug-in three times, opens every editor in a
window, leaves them open for 10 s, minimises them all for 30 s and restores them (reporting WebView2's memory by
process at each point, the 10 s shown being what tells minimising from time passing), closes one and reopens it, closes all three and reopens them at once (three times), and
starts a second process with the same panel while the windows are open, once as a program started
from Explorer is and once as one started from a terminal. Each window has to log `panel shown`. On Windows it also counts the WebView2 engines it owns, one per profile folder in use, and
prints their memory. Build it beside a player plug-in and run it as it is and opted out:

```
cmake --preset native -DCONSPIRE_WEBVIEW_ENGINE_PROBE=ON "-DCE_VST_PANEL_PATH=<export payload>"
cmake --build --preset native-release --target CONspireWebViewEngineProbe CONspirePlayerVST_VST3
build\native\Release\CONspireWebViewEngineProbe.exe "build\native\CONspirePlayerVST_artefacts\Release\VST3\<name>.vst3"
set CONSPIRE_WEBVIEW2_SHARED=0
build\native\Release\CONspireWebViewEngineProbe.exe "build\native\CONspirePlayerVST_artefacts\Release\VST3\<name>.vst3"
```

`--copies`, `--cycles` and `--timeout` (seconds per stage) change the defaults of 3, 3 and 120. It
runs on Linux too, where the webview is WebKitGTK and the switch only changes the folder's name; that
proves the probe, not WebView2. `.github/workflows/release-checks.yml` runs it both ways on Windows.

It is not a DAW: a host's own threads and windows are still worth a look, which is what follows.

### What minimising gives back

Most of what the pages hold, and it no longer grows. The probe's minimise stage (QA-08, three
windows, the shared engine; the renderers are the pages, and the GPU, browser and utility processes
stay flat), before anything was done, with the monitor log dropped, and with the page told:

| | before (#14) | CPU | log dropped (#19) | CPU | told (#20) | CPU |
| --- | --- | --- | --- | --- | --- | --- |
| just opened | 193 MB | | 190 MB | | 197 MB | |
| after 10 s shown | 743 MB | 7.0 s | 749 MB | 6.0 s | 712 MB | 6.6 s |
| then 10 s minimised | 865 MB | 2.2 s | 812 MB | 1.3 s | 712 MB | 0.6 s |
| 20 s minimised | 992 MB | 1.9 s | 790 MB | 1.1 s | 687 MB | 0.8 s |
| 30 s minimised | 1149 MB | 2.9 s | 866 MB | 1.2 s | 394 MB | 0.9 s |
| 3 s after restoring | 1205 MB | | 902 MB | | 421 MB | 0.5 s |

Opted out, #20 goes from 722 MB shown to 379 MB after 30 s minimised, where #19 went from 779 to 896
and back. Inside each page (the page watcher below) the JS heap stays at 43 to 53 MB used where it
climbed past 120, and falls to about 33 MB while minimised. What the pages were doing, as the
watcher saw it (release checks #17):

- **They were sent the MIDI monitor log.** The device service pushed the whole log, up to 500
  events, with every MIDI message, at up to 20 a second, and QA-08's free-running controls send 17
  a second: each window was pushed 2 to 9 MB of it every 5 s, to compile and parse, for a page that
  shows no monitor. `PlayerHost::emitToWebView` drops it. This was the growth. The service now
  sends only the events that are new (`DeviceProfileService::publishMonitorEvents`), and the whole
  log only to a page that asks for it or clears it, so the editor's own monitor is no longer sent
  500 events to show one either.
- **They were never told they were minimised.** A plug-in's window is a child of the host's, and
  Windows tells a child nothing when the top-level window is minimised, nor when a host hides its
  plug-in window. JUCE never learns the webview is not showing, so the pages stay `visible` and
  draw at sixty frames a second throughout. Hiding the webview while the host's window is
  minimised was tried (release checks #18: 349 MB after 30 s minimised, on 0.2 s of CPU) and taken
  out: a hidden component drops every event sent to it, and a hidden page gets no frames and runs
  its timers once a second, while the window-open page is what drives free-running modulators,
  panel scripts' timers and automation out to the hardware. The processor takes those over only
  when the editor is closed.

So the page is told, and nothing is hidden. On Windows `PlayerHost` looks four times a second at
whether its window is visible and the top-level window above it is not minimised, and sends the
page `hostWindow` when that changes, and again when a page loaded behind a minimised host asks for
its panel. While the window is unseen, every clock that only redraws stands still: the preview's
shared frame (the clock and the steps shown, which redraw the running controls), the meter's peak
decay, the step sequencer's playhead and the LCD and pixel displays' own. Their loops run on, so
shown again everything is where it would have been. The tickers (Orbit, Arp, Looper, the step
sequencer and the rest) send their values, notes, MIDI and script events from those loops, and
carry on. In #20 the watcher saw a page's work fall from 2.2 s to 0.2 s in every 5 s when
`hostWindow` arrived, with the MIDI it sent unchanged at 18 messages a second; it still asks for
frames, being `visible` to Chromium, and they do nothing. `CE/web/test/playerPageTraffic.test.js`
holds all of this in place. Off Windows the page is never told and draws as before.

Asking WebView2 for its low memory target while hidden (`MemoryUsageTargetLevel`, tried as part of
JUCE patch 9) made no difference and came out.

To see inside the pages, release checks watch the first shared run with
`tools/scripts/watch-webview-pages.mjs`. WebView2 is started with a debugging port of its own
choosing (`--remote-debugging-port=0`, so a second process cannot collide with the first), and the
watcher finds each browser's port in its profile folder and reports every page's visibility, the
frames and timers it asked for, the events the plug-in pushed in and the page sent out, its heap,
and what allocated, with the time, so its lines can be set beside the probe's. The switch goes in
through WebView2's policy for extra browser arguments, per machine: the runtime on the runner ignored
the `WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS` variable (#15) and the per-user policy (#16), and took the
per-machine one with values for the executable and for any (#17). On a Windows machine, the same by
hand, from an elevated prompt:

```
set KEY=HKLM\Software\Policies\Microsoft\Edge\WebView2\AdditionalBrowserArguments
reg add %KEY% /v CONspireWebViewEngineProbe.exe /d --remote-debugging-port=0 /f
reg add %KEY% /v * /d --remote-debugging-port=0 /f
start "" build\native\Release\CONspireWebViewEngineProbe.exe "<plug-in>.vst3"
node tools\scripts\watch-webview-pages.mjs --root "%TEMP%\CONspirePlayer_WebView2"
reg delete %KEY% /v CONspireWebViewEngineProbe.exe /f
reg delete %KEY% /v * /f
```

The `*` value opens a debugging port in every WebView2 on the machine while it is there, which is
why it goes again straight after.

### Checking it in a DAW

On a Windows machine with an exported player plug-in installed:

1. Start the DAW.
2. Put three instances of the same panel on three tracks and open all three windows.
3. Check that every panel draws and responds, and that closing and reopening a window still works.
4. Start the standalone player with the same panel while the DAW is running, and check both draw.
5. In Task Manager, the DAW's `msedgewebview2.exe` processes: there should be one browser process
   (and its helpers) for the three windows, not three sets.
6. In `%TEMP%\conspire-player-scripts.log`, every window should have logged `panel shown`, all with
   the same `…-0` folder (see *What the log says*).

A panel that stays blank or white is the failure to report, with the DAW and its version and those
log lines. To see whether sharing is the cause, run `setx CONSPIRE_WEBVIEW2_SHARED 0` in a Command
Prompt and start the DAW from a fresh session (setx affects programs started afterwards; signing out
and in is the sure way). `setx CONSPIRE_WEBVIEW2_SHARED ""` undoes it.
