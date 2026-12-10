# Animation performance: what held the Showpieces below standard

*Record, 2026-12-03; measured in Chromium and WebKitGTK, the causes fixed so far below, the rest open
as repair items.* The Showpieces (`CE/panels/Showpieces`, [the Animation Designer's
record](animation-designer.md#as-built-the-showpieces-2026-12-02), [the Deep
Zoom's](animation-designer.md#as-built-deep-zoom-2026-12-03) and [the
Storm's](animation-designer.md#as-built-storm-2026-12-03)) were built to use most of the
animation engines at once, under a hand. Filming them showed where the editor falls short of the
standard; this is what was measured, what was fixed, and what is left, each with how to make it
happen again.

## The standard

Sixty frames a second in Preview, at rest and while a hand works a control, and no frame longer than
about 50 ms, which is where a hand starts to feel the panel lag behind it. Both engines count: Windows
draws the app with Chromium (WebView2), Linux with WebKitGTK, and WebKitGTK as the app runs it does
not composite. It repaints whatever overlaps what changed, and re-runs a filter on everything it
repaints (CLAUDE.md, "WebKitGTK draws SVG differently").

## Where it stands

Frames a second (longest frame in brackets where it was taken). Chromium is headless with software
rendering, 1600 by 1000; WebKitGTK is 2.52 under Xvfb at 2400 by 1300, `WEBKIT_DISABLE_COMPOSITING_MODE=1`
as the app runs it. Both at 100% zoom, unless marked.

| Scenario | Chromium | WebKitGTK |
|---|---|---|
| Reactor, on the canvas | 60 | 61 |
| Reactor, Preview at rest (the boot done, its loops playing) | 60 | 15 to 25 (80 to 110 ms) |
| Reactor, the core knob turned up and down | **38** | **7 to 8** (190 to 250 ms) |
| Night Drive, on the canvas, settled | 60 | 62 |
| Night Drive, on the canvas, its first 4 to 5 s | — | 9 to 23 (145 ms) |
| Night Drive, Preview at rest | 60 | 60 |
| Night Drive, the road pulled slowly | 51 | **17** (204 ms) |
| Night Drive, the road coasting after a flick | 38 | 39 (160 ms) |
| Night Drive, the pointer across the sky | 58 | 50 (43 ms) |
| Deep Zoom, on the canvas, and Preview at rest | 60 | 62 |
| Deep Zoom, the wheel down the dive, a notch at a time | **36 to 38** (233 to 267 ms) | **10** (129 ms) |
| Deep Zoom, the knob turned at the bottom | 56 | 18 (194 ms) |
| Deep Zoom, the wheel back up | 40 (167 ms) | **9** (187 ms) |

So in Chromium the Reactor's turn, the Night Drive's coast and the Deep Zoom's dive fall short, by a
third, the dive with hitches of a quarter of a second. In WebKitGTK the Reactor falls short even at
rest, a hand on the Reactor's core gets a frame every quarter of a second, a hand on the road one
every fifth, and the wheel on the Deep Zoom one every tenth. Run 2026-12-03 again in WebKitGTK, the
first two panels read within a run's variance of the above (the Reactor at rest 17, its turn 7; the
road 19, its coast 44, the sky 60). After Storm's changes (item 2's first half, below), Chromium with
the same hand at 1600 by 1000: the Reactor's turn 43 (38 on the commit before, in the same run), the
road pulled slowly 53 (51), the dive 38 (36).

### How to measure it again

**Serve the editor in production mode first.** A plain `npx vite` runs Svelte's development build,
and that measured something the app never pays (the first open item below). For both engines:

```bash
cd CE/web
NODE_ENV=production CEDITOR_VITE_CACHE_DIR=/tmp/vite-prod-cache npx vite --port 5181 --strictPort --host 127.0.0.1
```

**WebKitGTK:** `browser-checks/webkitgtk/showpiecePerf.js` opens each Showpiece, measures it on the
canvas as it opens and once settled, in Preview at rest, and under a real hand through xdotool (the
core turned, the road pulled, flicked and coasting, the pointer across the sky, the wheel down the
dive a notch at a time, the knob at the bottom, the wheel back up), and notes the frame rate with the
longest frame; and the Storm, built in the page at 50, 150, 300 and 500 drops, rolling in, standing,
a hand across its sky and three strikes. `?showpieces=storm` on the URL plays only those named, and
`?drops=300` only that many. From the repository root, with Xvfb on `:97`:

```bash
DISPLAY=:97 WEBKIT_DISABLE_COMPOSITING_MODE=1 WEBKIT_DISABLE_DMABUF_RENDERER=1 LIBGL_ALWAYS_SOFTWARE=1 \
  /usr/bin/python3.12 CE/web/browser-checks/webkitgtk/meterButtonParts.py http://127.0.0.1:5181/ /tmp/shots showpiecePerf.js
```

Each command the scenario sends is numbered. The runner hears a command as the window's title
changing, and two wheel notches in a row were the same title twice, which WebKit does not report: the
first run waited at the top of the dive until it timed out, its notes lost.

**What WebKitGTK spends a frame on** (item 1) needs WebKit's own tools, since a page's timing sees
only its script. Two work here, and one does not:

- *JavaScriptCore's samples*, through WebKit's HTTP inspector: `WEBKIT_INSPECTOR_HTTP_SERVER=127.0.0.1:9222`
  in the runner's environment, and `view.get_settings().set_enable_developer_extras(True)` on the
  view. Without `GIO_USE_NETWORK_MONITOR=base GIO_USE_PROXY_RESOLVER=dummy GSETTINGS_BACKEND=memory`
  as well, the server deadlocks the UI process (GLib's network monitor, through libproxy and D-Bus).
  `http://127.0.0.1:9222/` lists the targets; a WebSocket client on `socket/1/1/WebPage` reaches the
  page through `Target.sendMessageToTarget` to its "page" target, and replies come back in
  `Target.dispatchMessageFromTarget`. `ScriptProfiler.startTracking` with `includeSamples` gives the
  samples, stacks and source places, in `ScriptProfiler.trackingComplete` after the stop. The scenario
  marks its windows with console messages the client listens for.
- *Native stacks of the main thread*: `eu-stack -p <pid> -1 -m -n 40` (elfutils), about 35 ms a
  sample, in a loop through the gesture; then each address symbolised offline with `nm -C` against
  `libwebkit2gtk-4.1-0-dbgsym` from `ddebs.ubuntu.com` (the build's id must match the library's), at
  the module's base from `/proc/<pid>/maps`.
- *Not the Timeline*: in this build every record's time is 0, whatever is started first. Its CPU
  usage by thread is right.

The harness costs nothing to speak of: each xdotool move is a 22 ms round trip, and 32 moves over the
status bar with the panel hidden ran at 51 frames a second, as the panel did at rest. Numbers vary by
about a quarter from run to run (the Reactor at rest has read 15, 17, 18, 23 and 25); compare
variants within one run.

**Chromium:** Playwright over the same server, the panel opened through `__ceImport` as the
browser checks do, a `requestAnimationFrame` counter, and CDP's `Profiler` (sampling every 200 µs)
around the gesture, with `Tracing` (`devtools.timeline`) where the time is not script. A counter
started straight after another must end the first loop for certain (a generation number, not a flag
set back on at once), or both count and the page reads 120. `page.mouse` is fine for a slow drag; a flick must go through
`Input.dispatchMouseEvent` with event times a hand's would have, or the release measures no speed
(the Showpieces' record, "Flicking for a film"). A `MutationObserver` over the body and
`document.getAnimations()` say what changes at rest. The scripts used are not kept in the tree;
each is a page of the above.

**What a write wakes** is counted, not profiled: one line in `mark_reactions`, in the Svelte chunk
the server has prebundled (`<cache>/deps/chunk-*.js`, the one that defines it), tallies each reaction
visited into a page global, by `reaction.fn` (its source says which derived or effect it is) and by
`reaction.ctx`, the component that owns it, whose `s` is its props (a `CanvasControl`'s `control`
names the control). Restart the server after patching it, and put the chunk back after. A write made
through `applyControlPatchesById` and two frames awaited is one write's flush. The profiles taken on
that server also show esbuild's `__accessCheck` under Svelte's runtime, its private fields as the
prebundle lowers them; `npm run build`'s bundle has none, so that time is the server's, not the app's.

## Storm (2026-12-03)

Storm ([its record](animation-designer.md#as-built-storm-2026-12-03)) is the Showpiece made to find
what a control costs: about 80 controls of coast, sky and instruments, and rain as many drops as it
is built with, each a Label with one looping clip, 300 in the panel as shipped. It was measured
built with 0, 50, 150, 300 and 500 drops (`stormPanel(drops)`), each from the moment its script is
trusted: the storm rolling in by itself (the fader eased to 0.6 over eight seconds), standing, a
hand sweeping the sky four times (the wind), and three strikes.

**Chromium**, headless with software rendering, 2300 by 1100, production mode. *Before* is the
commit before Storm with only the three folding fixes added (without them the drops are folded into
the still ground and never fall, which measures nothing); *after* is with everything in the record
of the Storm. Frames a second, before → after:

| Drops | Rolling in | Standing | A hand on the sky | Three strikes |
|---|---|---|---|---|
| 0 | 15.5 → 27.4 | 56.5 → 60 | 12.5 → 23.5 | 41 → 53 |
| 50 | 7.0 → 15.9 | 37.5 → 38.7 | 7.7 → 16.4 | 20 → 31 |
| 150 | 4.1 → 10.9 | 19.2 → 24.3 | 4.7 → 10.5 | 9 → 20 |
| 300 | 2.8 → 6.9 | 11.5 → 20.8 | 3.8 → 7.9 | 5 → 13 |
| 500 | 2.1 → 6.5 | 11.8 → 21.0 | 3.2 → 6.6 | 3 → 12 |

The longest frame at 300 drops went from 350 to 133 ms standing and from 667 to 217 ms through the
strikes. So the changes doubled it nearly everywhere, and it is still far from the standard: a
quarter of it under a hand at 300 drops. Where the rest goes:

- **Under a hand, it is item 2.** A sweep at 0 drops, profiled (6 s): 3.5 s of script, 3.2 s of
  it Svelte's flush after each write, `is_dirty` and `mark_reactions` over every control's
  reactions (1 s of self time) and the deriveds they re-run (1.7 s), with
  `resolveInteractiveControl`'s copy and comparison 0.5 s. The script's own pointer handler, run in
  the QuickJS sandbox, took 0.8 s over the hundred moves, 0.7 of it the writes it makes.
- **Rolling in, it is item 10.** The fader eased by the script, profiled at 0 drops (5 s): 3.2 s of
  script, 0.9 s of it the resolution's copy and comparison (`clonePlain` 0.54) and 0.5 s Svelte's
  marking, after each of the fader's writes.
- **Standing, past about 150 drops, it is not the main thread.** At 300 drops over 4 s: 2 s of
  main-thread work (script 0.9, style 0.3, the rest native), idle the other half, and 21 frames a
  second. So the frames are most likely lost in drawing, off the main thread: three hundred moving
  layers composited in software (item 11).

**Memory over a long storm** (300 drops, ten minutes, the rain at full so that it also strikes by
itself, and a click and a sweep every five seconds, 94 in all; sampled every half minute after a
garbage collection): the heap went from 114.9 MB to 118.4, about a third of a megabyte a minute.
Everything else held where it started: 48,944 DOM nodes, 3,063 listeners, 387 or 388 animations
running, 441 keyframes rules, 637 style elements. So nothing a strike, a gust or a scene leaves
behind piles up; the heap's slow rise was not traced, and a longer run would say whether it levels
off. The frame rate through it, at full rain and with a hand every five seconds, was 6 to 8.

**WebKitGTK** (`showpiecePerf.js`, `?showpieces=storm`), the same window as the table at the top,
after the changes only. Frames a second, the longest frame in brackets (ms):

| Drops | Rolling in | Standing | A hand on the sky | Three strikes |
|---|---|---|---|---|
| 50 | 7 (266) | 15 (119) | 8 (182) | 7 (384) |
| 150 | 6 (359) | 12 (154) | 7 (235) | 6 (432) |
| 300 | 5 (315) | 11 (207) | 6 (339) | 5 (386) |
| 500 | 5 (345) | 10 (185) | 6 (352) | 5 (584) |

So WebKitGTK is where Storm is furthest from the standard: a quarter of it standing at 50 drops,
an eighth under a hand or a strike, with a frame of a third of a second or more in every strike. And
it depends little on the number of drops: from 50 to 500, standing goes from 15 to 10, where
Chromium goes from 39 to 21. That fits how WebKitGTK draws (it repaints whatever overlaps what
changed, items 4 and 5): fifty drops spread over the sky already change the whole of it every frame,
so the four hundred and fifty after them add little to what is repainted. It was not profiled, so
that is a reading, not a finding. The same run measured the other three Showpieces again after
Storm's changes, and they read within a run's variance of the table at the top (the Reactor at rest
13 and its turn 7; the road pulled 22, the sky 46; the dive 10, the knob 17, back up 9), with one
exception not looked into: the road coasting after a flick, 29, against 39 and 44 before. Item 2's
first half shows in Chromium and not here, where a frame's time goes to drawing first.

## Fixed

- **A driven scene was read again from scratch on every frame it moved, and each move was
  published twice.** Dragging the Night Drive's road ran at 13 frames a second in Chromium, at 70%;
  reading each clip once by its object, sorting a scene's clips onto their controls once, and
  publishing a move only from the frame it wakes took it to 30 to 35 (dev build; 51 in production).
  The details are in [the Showpieces' record](animation-designer.md#as-built-the-showpieces-2026-12-02).
  Held by `sceneModel.test.js` and `sceneClock.test.js`.
- **A control whose props had not changed was worked out again for a write to any control** (Storm).
  The first half of item 2: the surface hands a control back the props it had when they are the same
  (`utils/keptIfSame.js`), works the panel's set out once, and each control keeps its control resolved
  for its set (`CanvasControl` `forSet`) and takes only the scenes that move it. Held by
  `keptIfSame.test.js`.
- **A looping scene restarted all its animations every lap** (Storm). Its 300 drops restarted together
  every 2.4 s, a hitch each lap, standing at 300 drops 11.5 frames a second. A clip that is the whole
  of a running loop is now one animation that loops by itself, kept across laps, and the laps are
  timed from the run's start. Standing at 300 drops, 21. Held by `sceneModel.test.js` and
  `sceneRuntime.test.js`.
- **The Display panel's Colors tab scanned the document 80 ms after every change** (Storm), so a
  running script kept it scanning. In Preview, a second.
- **Measuring text worked out the whole page's style, in WebKitGTK** (item 1). Each layout set a font
  on a new canvas, and WebKit brings the document's style up to date to set one: 13 ms a set,
  mid-frame, four a move of the Reactor's core. Text is measured in a context kept for its font
  (`utils/measuringContext.js`): 27 ms a move. Held by `measuringContext.test.js`.
- **A slow pattern repainted the panel over it every frame, in WebKitGTK** (item 4). It steps a device
  pixel at a time there and no oftener: the Reactor at rest from 14 or 15 frames a second to 17 to 22.
  Held by `patternLayers.test.js`.

## Open, as repair items

In the order I would take them: the first was the largest gap and is now explained (and a part of it
repaired), the next three are known causes with a known shape of fix, the rest are smaller. Item 9, found on the Deep Zoom
after the rest were written, belongs with 4 and 5: a known cause, its fixes still to be measured.
Items 10 and 11 came from Storm: 10 goes with 2, and 11 wants measuring on Windows before anything is
done about it.

### 1. WebKitGTK: a move of the core costs 150 to 200 ms of main thread

*Found, 2026-12-03, and a part of it repaired: the rest is painting and style, item 4's kind.* The
Reactor's core drives the panel's scene by its value, so each move re-poses most of the panel. What it
was found not to be, each measured in WebKitGTK during the same turn:

- **Not painting alone.** With every control but the core hidden (`visibility: hidden`), the turn still
  ran at 10 to 12 frames a second, against 51 at rest. (Hidden, a control's style is still worked
  out, and that is where the rest of the time went; below.)
- **Not layout.** Every geometry read the turn makes (`getBoundingClientRect`, `offset*`,
  `client*`, `getBBox`, `getCTM` and the rest, wrapped and timed): 149 calls, 6 ms in all.
  Forcing style and layout right after each move's handlers took 0.1 ms; inside the frame, 1 ms.
- **Not DOM writes.** 4,757 mutations over the seven-second turn, most of them the XY pad's trail
  (item 3), which runs at rest too.
- **Not the JavaScript engine as such.** JavaScriptCore's JIT is on: plain loops, allocation and
  JSON ran about as fast as V8 in Node (`Map` lookups up to half as slow again), and the app's own `deepClone` and `resolveInteractiveControl`
  over the Reactor's 37 controls ran 1.7 times slower than in Chromium, not five.

Each xdotool move waits for the page, so a move's cost is its share of the turn: about 200 ms as
drawn and 150 with the rest hidden. Chromium spends about 45 ms of script a move on the same turn,
and 1.7 times that is about 80. The other seventy was what a page's own timing could not see.

**What WebKit's own tools saw.** Its inspector (how, under "How to measure it again") sampled
JavaScriptCore through the turn, and a sampler outside the process took the main thread's native
stacks, symbolised against Ubuntu's debug symbols for WebKitGTK:

- **A font set that worked out the page's style.** Text was laid out on a canvas made for the purpose,
  a new one each time (`canvasControlTextLayout.js`, the LCD's and the text editor's measures, the
  script API's `measure`), and its `font` set before measuring. WebKit's `setFont` brings the
  document's style up to date first, to resolve a size like `larger`, and returns early only when the
  same font is set again on the same context. In the middle of a frame whose style was not worked out
  yet, each was the whole page's style, there and then: 53 font sets in twelve moves, 680 ms, 13 ms
  each. In a benchmark with the style up to date the same set cost nothing, which is how it hid.
- **Painting, 46% of the main thread's samples**: filling backgrounds (`BackgroundPainter`, with
  Skia's `SkScan::AntiFillRect` and `rect_memset32` under it) and putting layers back together
  (`SkCanvas::internalRestore`), all in software. Most of the panel moves at each move, and WebKitGTK
  repaints what moved and what overlaps it.
- **Style, 21%** (`Document::resolveStyle`): the re-posed controls' animations set again.
- **Script, about a quarter**: item 2's kind, as in Chromium.

**Repaired:** text is measured in a context kept for its font (`utils/measuringContext.js`), whose
font is set once, so measuring no longer forces the page's style. Alternating the two in one run, a
move went from 225 to 198 ms: about 27 ms a move, not all of the 57 the font sets took, since the
style they forced is worked out once in the frame anyway. With item 4's repair as well, a move costs
157 to 165 ms (about 200 to 225 before). `measuringContext.test.js`.

**What is left** is the panel repainted and its style worked out at every move, in software, which is
what WebKitGTK does with a panel that moves: no single cost to take away. **Repair**, if the Linux app
is to bear a gesture that re-poses a whole panel: fewer things moved at each move (a scene whose clips
are mostly still between moves); the controls a scene moves drawn as bitmaps (item 5's repair); or
WebKitGTK's compositing, which the app turns off (`WEBKIT_DISABLE_COMPOSITING_MODE`) for reasons
outside this record. Until then a Showpiece's main gesture is slow in the Linux app, though no longer
unexplained.

### 2. A write to any control wakes every control (both engines)

*Half repaired, 2026-12-03 (Storm); the waking repaired the same day, the written control's own cost
left (below, "Repaired after Storm").* Chromium's profile of the Reactor's turn, production build, 40
moves (3.2 s sampled; 1.3 s of it native: style, paint and the browser's own work):

| Where | ms |
|---|---|
| `PanelPreviewSurface` `previewPropsFor` → `resolvedPreviewFor` → `resolveInteractiveControl` (`interactionRuntime.js`), of which `deepClone` 207 and `reshareUnchanged` 111 | 275 |
| `LcdGraphicCanvas` `draw` (the Scope redrawing its dots) | 217 |
| `controlSetFamilies.js` `resolveControlForSet` → `patchFamily` → `applyPatchWhereDefault`, `resolveNode` | 141 |
| `SliderFamilyRenderer` (505, 510) → `sliderEntityFactory.js` `resolveSliderSemanticParts` → `deepClone` | 103 |
| `sceneRuntime.js` `frame` → `sceneStage.js` `publish` | 45 |

Only the core's value changed, but every control on the panel was resolved again: its preview props
deep-cloned and then compared back to the old ones key by key (`reshareUnchanged`) to keep the
unchanged parts shared, and its control-set family patched again, and from there everything drawn
from it worked out again. Storm, with 380 controls, made it plain: one meter's reading cost 300 ms.

**What is done.** The surface hands a control back the very props it had when nothing in them changed
(`utils/keptIfSame.js`), and works the panel's set out once, not once a control; each control keeps
its control resolved for its set per control object (`CanvasControl` `forSet`) and takes only the
scenes that move it. So a control whose props did not change does no more work. The Reactor's turn
went from 38 to 43 frames a second, the road from 51 to 53, the dive from 36 to 38, and Storm's
numbers doubled (below).

**What is left** is upstream of that. The surface still resolves every control's preview on every
write (the clone and the comparison, now only to find it unchanged), and Svelte still marks and checks
every control's reactions, because each control's props are one spread that reads the panel, and each
is handed the panel's list of controls besides (`panelControls`, `allControls`). Under a hand on
Storm's sky with no rain, that is 3.2 s of every 6. Keeping the resolution per control and session is
not safe as it stands: `resolvedPreviewFor` reads more than the two (another control's value for a
label or a meter that shows it, held peaks, thirty value sources, each reading what it likes).
**Repair:** give each control a view of its own, its control by id from a keyed store and the
controls it reads by name as dependencies it declares, so a write marks only the controls that read
what was written; then resolve a control's preview only when one of those changes.

**Repaired after Storm (2026-12-03): what a write wakes.** Counted with a probe in Svelte's
`mark_reactions` (production build; each visit tallied by the reaction and by the component that owns
it), one write to Storm's WIND knob at no drops visited **43,357** reactions, and the flush took 265
to 320 ms. Most of it was not work but marking. Four values every control reads were worked out from
the panel: its control set, the sets a control may name, the captions, the prefix of its drawings'
ids. A derived marks whatever reads it as maybe changed before it knows its own value is the same,
and every control's props are one spread that is read for each prop, so each of the four marked
every prop of every control at every write. They are now pinned (`utils/pinned.svelte.js`): state,
set by one effect only when what it is worked out to is not the same, so a write that leaves them as
they were marks nothing past that effect.

The same write now visits **32,357** reactions and flushes in 100 to 190 ms (four runs). By the
component that owns them: the knob itself 26,738; three meters (Barometer, Anemometer, Gauge),
1,500 to 1,800 each, which do not name the knob, so what they read that a write changes is not
traced; and 620 for the other seventy controls together. At 300 drops, 32,997: the drops cost a write
nothing. So the repair above is no longer needed for what wakes: a write reaches the control written,
three more, and next to nothing else, without a store per control.

Work a write did again for controls it had not changed, kept per control object since (a document
is immutable, so a control not written is the same object): the slider's parts, compared before
being resolved and deep-copied again (`SliderFamilyRenderer`, 200 ms of every 4.6 s under a hand on
the sky); the LCD's watched signature; the preview sessions the editor syncs at every write
(`syncPanelPreviewSessions`, 37 ms; `previewSessionSync.test.js`); each control's loops for the
status bar, whose summary is now told again only when it says something else (`loopBudgetStore.js`).
And a pattern whose speed a script sets at every move (Storm's wind on the sea) asked its element for
its animations and its computed style each time (`PatternLayers` `steadyScroll`, 160 ms of 4.6 s);
it keeps both.

Chromium, production, 2300 by 1100, frames a second, the commit before (`11480b57`) → now, two runs
of each, alternated:

| Scenario | Before | After |
|---|---|---|
| Storm, no drops, rolling in | 22.9, 25.8 | 33.5, 31.9 |
| Storm, no drops, a hand on the sky | 21.1, 23.2 | 29.2, 28.4 |
| Storm, no drops, standing; three strikes | 60; 54, 52 | 60; 53, 51 |
| Storm, 300 drops, rolling in | 6.8, 7.6 | 9.4, 9.4 |
| Storm, 300 drops, a hand on the sky | 6.9, 8.1 | 9.7, 9.5 |
| Storm, 300 drops, standing; three strikes | 18, 22; 11, 15 | 20, 19; 12, 12 |
| Reactor, the core turned (1600 by 1000) | 42.7, 44.6 | 42.3, 44.0 |
| Night Drive, the road pulled | 52, 53 | 56, 49 |
| Deep Zoom, down the dive | 37.1, 33.3 | 34.8, 36.3 |

Under a hand on Storm and as it rolls in, a third more. The other three Showpieces do not move: the
Reactor's turn writes a value that re-poses most of the panel through its scene, so most of what it
wakes it has to; the road and the dive are drawing (item 9).

**What is left** is the written control's own cost: 26,738 visits for one knob turned. Its preview
is resolved again (`resolveInteractiveControl`, its copy and comparison, about 0.6 ms), its family
patched for its set, and from the new control every part of its drawing worked out again, most of
which a value does not change (its parts' fills, their shapes, their text). **Repair:** inside the
slider's renderer, keep what the value does not reach apart from what it does, so a turn reworks the
pointer, the arc and the readout and not the face; and a copy-on-write resolver, so a written control
is not deep-copied to find out what changed.

### 3. The XY pad's comet trail rewrites every segment every frame

*Repaired in Chromium, 2026-12-03; WebKitGTK not measured again.* The trail is drawn as at most six
filled paths, one for each step of its taper (`joystickMotion.js` `trailRibbons`: each run of the
comet whose width and opacity fall in the same sixth is one outline, its sides offset along the
normal at each point, so a run tapers within itself and the steps do not show). A frame writes at most
six `d`s (a run's fill is its level's, and stays), not some 48 lines of six attributes each, and the
group's marks the checks read. The Reactor at rest in Chromium, production build, over two seconds: 3,565 mutations in the
surface, 1,491 of them the trail and 304 the Scope (item 8), where it was 40,000. Held by
`joystickMotion.test.js` and the `joystickShowcase` check (two to six runs drawn).

What follows is the item as it was found.

The Reactor's containment field is an XY pad (Vector Joystick) whose puck orbits by itself, trailing
a comet. At rest it made 40,000 attribute writes in two seconds: about 48 line segments a frame,
each with its `x1`, `y1`, `x2`, `y2`, `stroke` and `stroke-width`, and the trail's group rebuilt.
Chromium shrugs (60 at rest). In WebKitGTK, hiding the field alone took the Reactor at rest from 18
to 25 frames a second. **Repair:** draw the trail as one path whose `d` changes (one write a frame),
or into a canvas; the pad's shadow is already a bitmap (`ShadowCast`). Likely the same in the other
renderers that draw trails segment by segment; worth a search.

*The search, 2026-12-03:* the Macro, the Kinetic, the Orbit, the Crossfader and the Note Ribbon
each draw a trail as elements a point, rewritten by index every frame. None is on a Showpiece, so
none was changed; each would take `trailRibbons` the same way.

### 4. WebKitGTK: a pattern moving under the whole panel

*Repaired, 2026-12-03, as far as stepping goes.* The Reactor's hull is a label the size of the panel
with a pattern that drifts (`pattern-move-y`, 12 px a second). In Chromium it is a composited layer
and costs nothing; in WebKitGTK it repaints the hull, and everything drawn over it, every frame.
Stopping it alone took the Reactor at rest from 18 to 36 frames a second, the largest single gain.
With the pattern, the field and the Scope all stopped, 45; with every animation paused as well, 52.

The native profile at rest says why: 82% of the main thread is painting, and of it the mask that
places the pattern (`paintMask` 22%), putting layers back together (`internalRestore` 29%) and
drawing the pattern's SVG tile (`drawPattern` 14%). It is the repaint the move sets off, not the
pattern's own drawing: a PNG tile in place of the SVG drew the same (22 and 22 frames a second, the SVG
20 and 22), so the canvas-drawn pattern the record proposed would not help. How often it moves does:
the pattern capped at 30 steps a second drew the Reactor at rest at 15 or 16, at 12 at 17 to 19, at 6
at 28 or 29, and with no pattern at 40.

**Repaired:** where every step repaints what lies over the pattern (WebKitGTK,
`utils/renderEngine.js` `repaintsWhatMoves`), a pattern slower than a device pixel a frame steps a
device pixel at a time and no oftener (`patternLayers.js` `patternLayout`, `{ pixelRatio }`): the
hull's 12 px a second is 12 steps, each a pixel, so it moves as smoothly as the screen can show it and
repaints a fifth as often. The Reactor at rest went from 14 or 15 frames a second to 17 to 22 in the
same session. Chromium is unchanged, and so is a pattern faster than a pixel a frame.
`patternLayers.test.js`.

**What is left:** a fast pattern under a large control still repaints it every frame, and the 17 to
22 is still well short of 60, the rest being the field, the Scope and the panel's loops (items 3 and
8). The Animation tab warning of a loop on a control as large as the panel in the Linux app, as the
Effects tab warns of filters, is not built.

### 5. WebKitGTK: the road repaints its whole half of the panel, filters and shadows on top

*Open.* Not taken with items 1 and 4: its repair is a new way of drawing a control (a bitmap a scene
moves), which wants designing for every type a scene can move, and the profile of item 1 says it would
serve that item as well. Item 4's repair does not reach it: the road's clips move faster than a pixel
a frame.

Pulling the Night Drive's road moves some forty clips (dashes, the grid's cross-lines, posts and
palms) over the sky. In WebKitGTK that ran at 17 to 19 frames a second. Taking every filter off
gave 20, every shadow 21, both 25 (dev build, one run): a third of the cost is filters and shadows
re-run under what moves, the rest is repainting what moved and what is under it. The coast after a
flick, which moves the same things without a hand, holds 37 to 39, so the hand's own path (the
pointer handlers, the scene clock's input) is part of it too, as in item 1.

**Repair:** the shadow casts and finishes that the components already draw into bitmaps
(`utils/materialRaster.js`, `components/ShadowCast.svelte`) do not cover the labels and pictures a
scene moves; a scene-moved control with a filter could be rasterised the same way, once, and moved
as a bitmap.

### 6. A state written more than five times in one flush

In the development build the Reactor's turn spent about 230 ms of 4.3 s in SES's `Error`
(`ses.js`, the tamed constructor, with `prepareStackTrace` under it), which no pause on exceptions
caught: nothing was thrown. It is Svelte's development build collecting a stack trace each time a
state is written more than five times in one flush inside an effect
(`svelte/src/internal/client/reactivity/sources.js`, `get_error('updated at')`, to explain an
infinite loop should one happen), and under SES lockdown every stack goes through SES's formatter.
The built app pays none of it: the turn went from 27 to 38 frames a second in production mode.

What remains is the cause: some state is written over and over within one flush while the core
turns, and each write invalidates whatever reads it. **Repair:** find it (in a dev build, a
breakpoint in `get_error` names the state and the writer) and write it once a flush. Measuring
against a production-mode server is now the rule for the record above.

### 7. WebKitGTK: the Night Drive's first paint takes four to five seconds

*Open, and the least of them:* it is the canvas, once, as the panel opens, with nothing moving; its
fifteen pictures are SVG drawn as label backgrounds (`Background.Fill.imageSrc`, data URIs).

Opened on the canvas, it drew at 9 to 23 frames a second for its first four or five seconds, then
at 62 with nothing playing. Chromium is at 60 throughout. It is the first paint of the sky's
gradients, the city's pictures and the star tiles in software; nothing moves. Not measured further.
**Repair**, if it matters: decode the pictures before the panel is shown, or draw the canvas in
pieces.

### 8. The Scope redraws, and marks itself, every frame

*Half repaired, 2026-12-03.* The four marks are written only when they change
(`LcdGraphicCanvas.svelte`): 304 writes in two seconds at rest, from 960. The redraw stays. The
signature it computes says which dots are lit, not their colours or how far each still glows, and
the Reactor's Scope shows a moving trace, so its picture changes every frame it is driven; skipping
an unchanged frame would save nothing there. A still screen already stops asking for frames.

The Reactor's Scope (a Pixel Display drawn by `LcdGraphicCanvas`) redraws its dots each frame and
writes `data-px-sig`, `data-px-fx` and `data-px-lit` on its canvas every frame (240 writes of each in
two seconds at rest). In WebKitGTK hiding it took the Reactor at rest from 18 to 20; in Chromium its
draw was 217 ms of the turn (item 2). **Repair:** skip the redraw when the signature it already
computes has not changed, and write the attributes only when they change.

### 9. Pictures a scene scales are rasterised again at every scale (both engines)

The Deep Zoom's worlds are pictures the size of the panel (SVG: hundreds of stars, a street grid, a
room's furniture), each scaled by its clip from a hundredth to ten times through its three decades of
the dive. At rest and on the knob, 60 in Chromium. Down the dive, 36 to 38 with frames of up to
267 ms. Chromium's trace over the ten-second dive (48 notches, 100 ms apart): 14.9 s of
`RasterTask` across the raster threads, `Layerize` 1.6 s, `Commit` 1.4 s, style 1.1 s; the app's
script about 1 s in all (Svelte's `set_style` 121 ms the largest, the scene's own
`mergeKeyframeOutputs` and `sceneControlOutput` 47 and 28). So it is the drawing: each new scale of
a vector picture is rasterised afresh, every frame the wheel's smooth follow moves it. WebKitGTK,
which does not composite, repaints the panel with the pictures at their scale each frame: 9 to 10.

**Repair**, to be measured in this order: `will-change: transform` on a control while a scene a
gesture drives is scaling it, which lets Chromium keep one raster through the move and sharpen it
when the move stops (blurred while it moves, which a zoom may well bear); drawing a vector picture
into a bitmap once at the size it is drawn largest, where that is bounded (it is not here: ten times
a panel is 10,000 pixels across, so a picture would need one bitmap per decade); and for WebKitGTK,
nothing short of drawing fewer pixels a frame, since it repaints what moves regardless. Whether
WebKit draws a picture scaled ten times only where it is visible was not measured.

*Measured, 2026-12-03: `will-change` is not the repair.* Chromium, production, the same dive (48
notches 100 ms apart, then 48 back up), two runs of each, alternated:

| Variant | Down the dive | Back up |
|---|---|---|
| As it is | 40 (183 to 200 ms) | 40 to 41 (167 to 183 ms) |
| `will-change: transform` on the six worlds throughout | **59** (33 to 50 ms) | 26 to 27 (817 to 850 ms) |
| The same, set while a world's scale moves, dropped for a frame each time it doubles or halves (87 rasters), and when it stops | 40 to 41 | 40 to 42 |
| The same, at each factor of four (39 rasters) | 40 | 41 |

Held throughout, Chromium keeps each world's raster at the scale it had when the hint was set (the
deeper worlds at a hundredth) and never draws it again: the dive is smooth and the Synth world at the
bottom is a smear of blocks, and stays one once the wheel stops; back up, the raster of a world grown
ten times is drawn at last, and the frames run to 850 ms. Raster at fewer scales, the ladder, buys
nothing: each raster of a world at ten times is dear enough that 39 of them cost what drawing it
afresh did (and the ladder reads each world's computed `scale` every frame). So nothing was changed.
What is left is the second and third repairs above: fewer pixels a frame, or a picture that is not
vector. The scene scales a control by the CSS `scale` property, not `transform`; a measurement
reading `transform` reads 1 throughout.

### 10. A value a script eases is written to the panel every frame

*Eased, 2026-12-03, by item 2's repair; the design is still open.* Each write now wakes the control
written and little else, so Storm rolling in went from 23 to 26 frames a second to 32 to 34 with no
drops, and from 7 or 8 to 9 with 300. Each frame of the ease is still a write to the document, and
pays what is left of item 2: the eased control resolved again, its drawing reworked.

`ce.anim.to` on a control's value writes the document on each frame it runs, and each write pays
item 2. Storm rolling in by itself (its fader eased to 0.6 over eight seconds) draws 27 frames a
second with no rain at all, where the same panel standing draws 60; the wind the script blows into
the WIND knob is the same. The Reactor's boot and SCRAM ease its core the same way. **Repair:** with
item 2; or draw a value a script eases from the preview's session while it moves, and write it to
the document once, where it lands.

### 11. Hundreds of moving layers, composited in software

Standing, Storm levels off at 21 to 24 frames a second from 150 drops up (11.5 before the lap fix,
under Fixed), with the main thread idle about half the time. What is left is drawing: three hundred
small layers, each moving, composited by Chromium headless on the CPU. WebView2 on Windows
composites on the GPU, where that is cheap, so this may not be the app's cost at all, and it was not
measured with a GPU. **Repair:** measure on Windows first. If it holds there, a sheet of rain drawn
as one element (one SVG, or a canvas, that the sheet's clip moves) instead of a Label a drop.

## Observed while measuring, not performance

- *Repaired, 2026-12-04.* **The panel moved 26 to 27 px down when its scripts were trusted.** A film
  had to measure the panel's place after the click. The bar asking to enable scripts was a row of the
  window's layout above the status bar, about 52 px high with its two lines; it showed as soon as a
  panel with untrusted code opened (not, as first written here, once Preview started), and the
  canvas centres the panel in what is left (`EditorCanvas.svelte`). Enabling the scripts took the row
  away, the canvas grew, and the panel moved half the row under the pointer that had pressed Enable.
  The row had replaced an overlay fixed over the bottom of the whole window, which hid the Behavior
  Designer's Save file. The owner chose an overlay again, belonging to the canvas: on the panel
  canvas, editing or in Preview, the notice is a card over its bottom-left corner (clear of the
  script toasts at the bottom right), and the window's row stays empty while it shows
  (`ScriptTrustBanner.svelte`, `placement="card"`). The designer is a tab of its own, so the canvas
  holding the card is not on screen with it; there, and in every other tab, the row still shows.
  The card's × folds it to a "Scripts paused" chip that opens it again, and it opens by itself for
  another panel or new code to trust. Measured in Deep Zoom at 1600 x 1000: the title's top at 459.5
  px with the card, folded, unfolded and once enabled. `showcases.mjs` holds it on Domino Run (the
  card inside the canvas, the row 0 px, the fold, the panel and canvas where they were), and
  `authoringScripts.mjs` the designer's Save file reachable with the row showing. The owner then had
  the other notices that moved what was under them changed the same way: Edit on Panel's banner,
  which shared the row, is a card stacked with it (`CanvasNotices.svelte`); HoSTage's error and its
  five-second "Saved…" float over the workspace's top right instead of pushing the keyboard and rack
  down; and the Stage's trouble row is kept, one height with trouble and without, rather than laid
  over the stage (`StageTrouble.svelte`). Then the last two: HoSTage's two questions (the earlier
  rig, the captured patches) joined its floating stack, the earlier-rig one folding to a chip since
  it waits a session for a restart once answered; and selecting a control no longer moves the panel.
  The context bar wraps with a control selected (33 to 113 px at 1366, by type and facet; 33 to 87
  at 1600, 33 to 61 at 1920) and the canvas centred the panel in what was left: half the growth with
  room round the panel, all of it for one filling the canvas, and the rail's buttons the whole
  growth. The canvas now gives the growth back out of the space above the panel, in CSS so it lands
  in the same frame, and scrolls by what that cannot cover (`editor/canvasStage.js`); the rail
  keeps to the one-row height. Measured on Domino Run and the GAIA panel at 1366, 1600 and 1920,
  through every control type and facet: no movement, in the first frame either. Left: a panel zoomed
  to fit by its height, under a bar of three rows or more, has neither room above nor anything to
  scroll and moves by what is short, 22 to 26 px where it moved 54 to 58. `showcases.mjs` holds a
  click in a 1366 window at 100% and at 300%; `hostWorkspace.mjs` the workspace through both
  questions, folded and answered.
- **A label wraps in WebKitGTK that fits in Chromium.** The Reactor's hint line ("turn CORE · hold
  IGNITE · press SCRAM", 330 px wide) breaks onto a second line and overlaps what is below it in WebKitGTK; font metrics
  differ, and a label sized to fit exactly in Chromium does not fit there.
- *Repaired, 2026-12-03.* **The editor's tab strip measures itself during a Preview drag.** `TabBar.svelte`
  `measureOverflow` (reading `scrollWidth`) ran during the road drag in Chromium: small (17 ms over
  30 moves) but it should not run at all. It was not the `ResizeObserver`: the effect that measures
  read the tab list's length, and the list is a new array at every write to an open panel (it is
  made from the panels, for each tab's name and modified flag), so the effect ran again at each of a
  drag's writes. It now reads the count, a number a write leaves as it was; the effect that scrolls
  the active tab into view reads the tab's key in the same way.
- *Repaired, 2026-12-03.* **Storm's status bar reads "333 loops · 10 is the budget".** Each clip of the looping `Rain`
  scene (a drop each, 300, and 24 splashes on the sea) counts one (`utils/loopBudget.js`), and
  rightly: the standing numbers above are what three hundred loops cost, and the warning is the editor
  saying so. What it offers to do about it is not built for a panel this far over: the tooltip lists
  333 lines, and a click (or the Export tab's "Go to them") goes to one loop at a time. Grouped by
  scene ("scene Rain › 324 clips"), it would be one line and one click. It now is: a scene with
  more than five loops is one line in the tooltip (`loopBudget.js` `loopLines`, `SCENE_LINES_MAX`),
  and "go to the next" stops at each scene once (`loopStops`). The count is unchanged: 333 loops
  still cost what 333 loops cost. `loopBudget.test.js`.
- **Synthetic input arrives slower than a hand.** Playwright's moves reach a page this heavy 100 to
  200 ms apart. Every number above under a hand is therefore pessimistic about how often a move
  arrives, not about what one costs.
