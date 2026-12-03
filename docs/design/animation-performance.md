# Animation performance: what held the Showpieces below standard

*Record, 2026-12-03; measured in Chromium and WebKitGTK, two causes fixed, the rest open as repair
items.* The Showpieces (`CE/panels/Showpieces`, [the Animation Designer's
record](animation-designer.md#as-built-the-showpieces-2026-12-02), and [the Deep
Zoom's](animation-designer.md#as-built-deep-zoom-2026-12-03)) were built to use most of the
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
road 19, its coast 44, the sky 60).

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
longest frame. From the repository root, with Xvfb on `:97`:

```bash
DISPLAY=:97 WEBKIT_DISABLE_COMPOSITING_MODE=1 WEBKIT_DISABLE_DMABUF_RENDERER=1 LIBGL_ALWAYS_SOFTWARE=1 \
  /usr/bin/python3.12 CE/web/browser-checks/webkitgtk/meterButtonParts.py http://127.0.0.1:5181/ /tmp/shots showpiecePerf.js
```

Each command the scenario sends is numbered. The runner hears a command as the window's title
changing, and two wheel notches in a row were the same title twice, which WebKit does not report: the
first run waited at the top of the dive until it timed out, its notes lost.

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

## Fixed

- **A driven scene was read again from scratch on every frame it moved, and each move was
  published twice.** Dragging the Night Drive's road ran at 13 frames a second in Chromium, at 70%;
  reading each clip once by its object, sorting a scene's clips onto their controls once, and
  publishing a move only from the frame it wakes took it to 30 to 35 (dev build; 51 in production).
  The details are in [the Showpieces' record](animation-designer.md#as-built-the-showpieces-2026-12-02).
  Held by `sceneModel.test.js` and `sceneClock.test.js`.

## Open, as repair items

In the order I would take them: the first is the largest gap and still unexplained, the next three
are known causes with a known shape of fix, the rest are smaller. Item 9, found on the Deep Zoom
after the rest were written, belongs with 4 and 5: a known cause, its fixes still to be measured.

### 1. WebKitGTK: a move of the core costs 150 to 200 ms of main thread, unexplained

The Reactor's core drives the panel's scene by its value, so each move re-poses most of the panel.
What it is not, each measured in WebKitGTK during the same turn:

- **Not painting.** With every control but the core hidden (`visibility: hidden`), the turn still
  ran at 10 to 12 frames a second, against 51 at rest.
- **Not layout.** Every geometry read the turn makes (`getBoundingClientRect`, `offset*`,
  `client*`, `getBBox`, `getCTM` and the rest, wrapped and timed): 149 calls, 6 ms in all.
  Forcing style and layout right after each move's handlers took 0.1 ms; inside the frame, 1 ms.
- **Not DOM writes.** 4,757 mutations over the seven-second turn, most of them the XY pad's trail
  (item 3), which runs at rest too.
- **Not the JavaScript engine as such.** JavaScriptCore's JIT is on: plain loops, allocation and
  JSON ran about as fast as V8 in Node (`Map` lookups up to half as slow again), and the app's own `deepClone` and `resolveInteractiveControl`
  over the Reactor's 37 controls ran 1.7 times slower than in Chromium, not five.

Each xdotool move waits for the page, so a move's cost is its share of the turn: about 200 ms as
drawn and 150 with the rest hidden. Chromium spends about 45 ms of script a move on the same turn
(1.8 s of the 3.2 s sampled over 40 moves, what plays at rest included; item 2), and 1.7 times
that is about 80. The other seventy or more is unattributed. **Next step:** profile the turn with WebKit's own inspector
(`WEBKIT_INSPECTOR_SERVER=127.0.0.1:9222` and its timeline, or the GTK inspector in a non-headless
run), which sees what a page's own timing cannot. Until it is found, a Showpiece's main gesture is
unusable in the Linux app.

### 2. Every control is resolved and cloned again on every move (both engines)

Chromium's profile of the Reactor's turn, production build, 40 moves (3.2 s sampled; 1.3 s of it
native: style, paint and the browser's own work):

| Where | ms |
|---|---|
| `PanelPreviewSurface` `previewPropsFor` → `resolvedPreviewFor` → `resolveInteractiveControl` (`interactionRuntime.js`), of which `deepClone` 207 and `reshareUnchanged` 111 | 275 |
| `LcdGraphicCanvas` `draw` (the Scope redrawing its dots) | 217 |
| `controlSetFamilies.js` `resolveControlForSet` → `patchFamily` → `applyPatchWhereDefault`, `resolveNode` | 141 |
| `SliderFamilyRenderer` (505, 510) → `sliderEntityFactory.js` `resolveSliderSemanticParts` → `deepClone` | 103 |
| `sceneRuntime.js` `frame` → `sceneStage.js` `publish` | 45 |

Only the core's value changed, but every control on the panel is resolved again: its preview props
deep-cloned and then compared back to the old ones key by key (`reshareUnchanged`) to keep the
unchanged parts shared, and its control-set family patched again. **Repair:** keep the resolved
result per control object and session slice, and return it untouched when neither changed, so the
clone and the comparison happen only for the control that moved; the same for the set's family
resolution, which depends on the control and the set alone. The slider renderer's semantic parts
likewise. On the Night Drive's road the same functions are a smaller share (about 70 ms of 1.7 s), because
fewer controls are sliders and the scene does more of the work.

### 3. The XY pad's comet trail rewrites every segment every frame

The Reactor's containment field is an XY pad (Vector Joystick) whose puck orbits by itself, trailing
a comet. At rest it made 40,000 attribute writes in two seconds: about 48 line segments a frame,
each with its `x1`, `y1`, `x2`, `y2`, `stroke` and `stroke-width`, and the trail's group rebuilt.
Chromium shrugs (60 at rest). In WebKitGTK, hiding the field alone took the Reactor at rest from 18
to 25 frames a second. **Repair:** draw the trail as one path whose `d` changes (one write a frame),
or into a canvas; the pad's shadow is already a bitmap (`ShadowCast`). Likely the same in the other
renderers that draw trails segment by segment; worth a search.

### 4. WebKitGTK: a pattern moving under the whole panel

The Reactor's hull is a label the size of the panel with a pattern that drifts (`pattern-move-y`).
In Chromium it is a composited layer and costs nothing; in WebKitGTK it repaints the hull, and
everything drawn over it, every frame. Stopping it alone took the Reactor at rest from 18 to 36
frames a second, the largest single gain. With the pattern, the field and the Scope all stopped, 45;
with every animation paused as well, 52.

**Repair**, to be chosen: let a moving pattern step at a lower rate in WebKitGTK; draw it into a
canvas once and move that (WebKitGTK still repaints what is over it, so this helps only if the
pattern's own drawing is the cost, which is untested); or have the Animation tab warn that a loop on
a control as large as the panel costs every frame in the Linux app, as the Effects tab warns of
filters. Measuring a canvas-drawn pattern against the CSS one is the cheap first step.

### 5. WebKitGTK: the road repaints its whole half of the panel, filters and shadows on top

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

Opened on the canvas, it drew at 9 to 23 frames a second for its first four or five seconds, then
at 62 with nothing playing. Chromium is at 60 throughout. It is the first paint of the sky's
gradients, the city's pictures and the star tiles in software; nothing moves. Not measured further.
**Repair**, if it matters: decode the pictures before the panel is shown, or draw the canvas in
pieces.

### 8. The Scope redraws, and marks itself, every frame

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

## Observed while measuring, not performance

- **The panel moves 27 px down when its scripts are trusted.** The bar asking to enable scripts
  appears above the surface after Preview starts, so the panel shifts under the pointer. A film had
  to measure the panel's place after the click.
- **A label wraps in WebKitGTK that fits in Chromium.** The Reactor's hint line ("turn CORE · hold
  IGNITE · press SCRAM", 330 px wide) breaks onto a second line and overlaps what is below it in WebKitGTK; font metrics
  differ, and a label sized to fit exactly in Chromium does not fit there.
- **The editor's tab strip measures itself during a Preview drag.** `TabBar.svelte`
  `measureOverflow` (reading `scrollWidth`) ran during the road drag in Chromium: small (17 ms over
  30 moves) but it should not run at all; its `ResizeObserver` or scroll fired while only a value
  changed. Not traced.
- **Synthetic input arrives slower than a hand.** Playwright's moves reach a page this heavy 100 to
  200 ms apart. Every number above under a hand is therefore pessimistic about how often a move
  arrives, not about what one costs.
