<script>
  // Crossfader — a 1-D A/B blend fader: a groove with an A-side and B-side fill,
  // a centre detent tick, the draggable handle and optional per-side gain bars.
  // Visual only; the drag is driven by the preview surface,
  // which shares crossfaderLayout geometry (pad = 10). Live mix arrives via
  // Crossfader.__mix, and whether a hand holds it via __held.
  //
  // With any of its own parts on (models/crossfaderDeviceParts.js) those draw it instead of the
  // handle style and the colour fields below: editor/CrossfaderDeviceParts.svelte.
  //
  // It draws no words of its own. Its A and B words (Crossfader.labelA and labelB) are shown by Labels
  // attached to it (utils/labelText.js), and those are what its Side glow lights (shownLight there).
  // What its motion says is the motion's, not a caption: the blend's readout, and a side's name thrown
  // up at its end, both lettered as its Text tab says.
  //
  // Its motion (utils/crossfaderMotion.js; the Components showcase's Crossfader), drawn here and never
  // sent: the handle rising under the hand, a tick of light as it snaps into the centre, a shudder as
  // its spring brings it to rest, ghosts of where it just was; each end lit by its gain, a wash in the
  // two sides' colours, a flash at an end as the handle reaches it; the blend in percent or decibels,
  // a side's name thrown up at its end; and a Demo that moves the handle by itself in Preview
  // (`__testSignals`: never in a plug-in), a hand taking it over. Only in Preview and the player
  // (`live`), never on the editor's canvas; under reduced motion nothing moves, and the readout still
  // says the blend. Drawn with parts it all plays the same: the lift and the shudder on the parts that
  // ride the handle, the ghosts as those parts, the lights and the flash under them, the wash under all.
  // While the Demo moves it, it says so (stores/demoShown.js), so its Labels show what is drawn.
  import { onDestroy, untrack } from 'svelte';
  import {
    crossfaderConfig, crossfaderMix, crossfaderVertical, crossfaderGains,
    crossfaderGeometry, crossfaderHandlePos,
  } from '../utils/crossfaderLayout.js';
  import {
    crossfaderMotionOf, crossfaderMoves, crossfaderRest, demoShown, liftScale, snappedIn, snapAt, settleOffset, trailOf,
    reachedEnd, cutAt, thrownAt, readoutText, LIFT_MS, SNAP_MS, SETTLE_MS, TRAIL_MS, CUT_MS, THROW_MS,
  } from '../utils/crossfaderMotion.js';
  import CrossfaderDeviceParts from './CrossfaderDeviceParts.svelte';
  import { crossfaderDeviceDrawn } from '../models/crossfaderDeviceParts.js';
  import { crossfaderEndWord } from '../utils/labelText.js';
  import { setDemoShown } from '../stores/demoShown.js';

  let { control = null, width = 0, height = 0, live = false } = $props();

  const PAD = 10;
  function css(hex, fallback = 'rgba(255,255,255,0.9)') {
    const s = String(hex ?? '').replace(/^#/, '').trim();
    if (/^[0-9a-fA-F]{8}$/.test(s)) {
      const a = parseInt(s.slice(0, 2), 16) / 255;
      return `rgba(${parseInt(s.slice(2, 4), 16)},${parseInt(s.slice(4, 6), 16)},${parseInt(s.slice(6, 8), 16)},${a})`;
    }
    if (/^[0-9a-fA-F]{6}$/.test(s)) return `rgba(${parseInt(s.slice(0, 2), 16)},${parseInt(s.slice(2, 4), 16)},${parseInt(s.slice(4, 6), 16)},1)`;
    return fallback;
  }
  function n(v, f = 0) { const x = Number(v); return Number.isFinite(x) ? x : f; }
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);

  let cfg = $derived(crossfaderConfig(control));
  let vertical = $derived(crossfaderVertical(control));
  let realMix = $derived(cfg.__mix !== undefined ? Math.max(0, Math.min(1, n(cfg.__mix, 0.5))) : crossfaderMix(control));
  let held = $derived(cfg.__held === true);

  // --- Motion ----------------------------------------------------------------------------------------
  let motion = $derived(crossfaderMotionOf(cfg));
  let shows = $derived(live);                                   // what says the blend
  let fxLive = $derived(live && !prefersReducedMotion());       // what moves
  let rest = $derived(crossfaderRest(cfg));
  let demoOn = $derived(fxLive && motion.demo !== 'off' && cfg.__testSignals !== false);

  // A clock of its own, while the Demo runs or something fades.
  let now = $state(nowMs());
  let frame = 0;
  let until = 0;
  const runsOn = () => demoOn;
  function kick(ms) {
    until = Math.max(until, nowMs() + ms);
    if (frame || typeof requestAnimationFrame !== 'function') return;
    frame = requestAnimationFrame(tick);
  }
  function tick() {
    frame = 0;
    now = nowMs();
    if (now < until || untrack(runsOn)) frame = requestAnimationFrame(tick);
  }
  onDestroy(() => { if (frame && typeof cancelAnimationFrame === 'function') cancelAnimationFrame(frame); });
  $effect(() => { if (runsOn()) untrack(() => kick(16)); });

  // Where the handle is drawn: the hand's (or its spring's), or the Demo's.
  const demoSince = nowMs();
  let releasedAt = $state(-1);
  let mix = $derived.by(() => {
    if (!demoOn) return realMix;
    return demoShown(motion.demo, now, demoSince, { held, releasedAt, from: realMix }) ?? realMix;
  });

  // What the hand and the handle did, remembered by when.
  let liftAt = $state(-1);
  let snapFlashAt = $state(-1);
  let settleAt = $state(-1);
  let cut = $state.raw(null);             // { side, at }
  let thrown = $state.raw(null);          // { side, text, at }
  let samples = $state.raw([]);           // { v, t }: where it was, for its trail
  let lastV = null;
  let lastHeld = false;
  let pendingSettle = false;
  $effect(() => {
    const v = mix;
    const h = held;
    untrack(() => {
      const t = nowMs();
      if (!fxLive) { lastV = v; lastHeld = h; return; }
      if (motion.scratchTrail && v !== lastV) {
        samples = [...samples.filter((s) => t - s.t < TRAIL_MS + 100), { v, t }];
        kick(TRAIL_MS);
      }
      if (motion.detentSnap && snappedIn(lastV, v)) { snapFlashAt = t; kick(SNAP_MS); }
      const end = reachedEnd(lastV, v);
      if (end) {
        if (motion.cutFlash) { cut = { side: end, at: t }; kick(CUT_MS); }
        if (motion.sideThrown) { thrown = { side: end, text: crossfaderEndWord(cfg, end), at: t }; kick(THROW_MS); }
      }
      if (h !== lastHeld) {
        liftAt = t;
        kick(LIFT_MS);
        if (h) pendingSettle = false;
        else {
          releasedAt = t;
          pendingSettle = motion.settle && rest !== null;
        }
      }
      if (pendingSettle && !h && rest !== null && Math.abs(v - rest) < 0.004) {
        pendingSettle = false;
        settleAt = t;
        kick(SETTLE_MS);
      }
      lastV = v;
      lastHeld = h;
    });
  });

  let geom = $derived(crossfaderGeometry(width, height, control, PAD));
  let settleOff = $derived(fxLive && settleAt >= 0 ? (settleOffset(now - settleAt) ?? 0) : 0);
  let handle = $derived.by(() => {
    const h = crossfaderHandlePos(mix, geom);
    return vertical ? { px: h.px, py: h.py - settleOff } : { px: h.px + settleOff, py: h.py };
  });
  let gains = $derived(crossfaderGains(mix, cfg.law));

  let trackCss = $derived(css(cfg.trackColour, 'rgba(27,27,27,1)'));
  let fillACss = $derived(css(cfg.fillAColour, 'rgba(91,155,213,1)'));
  let fillBCss = $derived(css(cfg.fillBColour, 'rgba(242,153,74,1)'));
  let handleCss = $derived(css(cfg.handleColour, 'rgba(242,242,242,1)'));
  let detentCss = $derived(css(cfg.detentColour, 'rgba(255,255,255,0.33)'));
  // What the motion letters (the readout): in the colour of the crossfader's own Text tab.
  let wordsCss = $derived(css(control?._children?.Text?._children?.Fill?.colour, 'rgba(185,185,185,1)'));
  let handleSize = $derived(Math.max(6, n(cfg.handleSize, 14)));

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));
  let labelSize = $derived(Math.max(8, n(font?.size, 11)));

  // Groove is a slim bar centred in the track; the handle rides along it.
  let groove = $derived.by(() => {
    const thin = Math.max(2, Math.min(vertical ? geom.w : geom.h, n(cfg.trackSize, 10)));
    if (vertical) return { x: geom.x0 + (geom.w - thin) / 2, y: geom.y0, w: thin, h: geom.h };
    return { x: geom.x0, y: geom.y0 + (geom.h - thin) / 2, w: geom.w, h: thin };
  });
  let centerPx = $derived(vertical ? geom.y0 + geom.h / 2 : geom.x0 + geom.w / 2);
  // The two ends of the groove, A's and B's, where the light and the words go.
  let ends = $derived(vertical
    ? { a: { x: groove.x + groove.w / 2, y: geom.y0 + geom.h }, b: { x: groove.x + groove.w / 2, y: geom.y0 } }
    : { a: { x: geom.x0, y: groove.y + groove.h / 2 }, b: { x: geom.x0 + geom.w, y: groove.y + groove.h / 2 } });

  let lift = $derived(fxLive && motion.lift && liftAt >= 0 ? liftScale(now - liftAt, held) : 1);
  let snapGlow = $derived(fxLive && motion.detentSnap && snapFlashAt >= 0 ? snapAt(now - snapFlashAt) : 0);
  let trail = $derived(fxLive && motion.scratchTrail ? trailOf(samples, now) : []);
  let cutGlow = $derived(fxLive && cut ? cutAt(now - cut.at) : 0);
  let throwShown = $derived(fxLive && thrown ? thrownAt(now - thrown.at) : null);
  let readout = $derived(shows ? readoutText(motion.readout, mix, { law: cfg.law, labelA: crossfaderEndWord(cfg, 'a'), labelB: crossfaderEndWord(cfg, 'b') }) : '');
  let glowA = $derived(shows && motion.sideGlow ? gains.a : 0);
  let glowB = $derived(shows && motion.sideGlow ? gains.b : 0);
  const uid = $props.id();
  const about = (x, y, k) => (k === 1 ? undefined : `translate(${x.toFixed(2)} ${y.toFixed(2)}) scale(${k.toFixed(4)}) translate(${(-x).toFixed(2)} ${(-y).toFixed(2)})`);

  // Drawn with its own parts: the parts that ride the handle take its lift, and its shudder as a mix.
  let partsDrawn = $derived(crossfaderDeviceDrawn(control));
  let partsMix = $derived(Math.max(0, Math.min(1, mix + settleOff / Math.max(1, vertical ? geom.h : geom.w))));
  let handleLift = $derived(about(handle.px, handle.py, lift));

  // What the Demo is drawing, for the Labels that show something of this fader.
  let controlId = $derived(String(control?._children?.Core?.id ?? ''));
  let demoMix = $derived(demoOn && mix !== realMix ? Math.round(mix * 1000) / 1000 : null);
  $effect(() => {
    const id = controlId;
    setDemoShown(id, demoMix);
    return () => setDemoShown(id, null);
  });
</script>

<!-- The handle at (px, py), as its style draws it; `ghost` draws it as a faint outline of itself.
     Its parts are the svg's own children, the body last but for the blade's grip, as they always were:
     the component behaviour harness finds the handle as the last rect of the svg. So the lift's
     `transform` goes on each part, not on a group round them; the body carries `xfade-handle`. -->
{#snippet handleShape(px, py, ghost, transform = undefined)}
  {@const body = ghost ? undefined : 'xfade-handle'}
  {#if cfg.handleStyle === 'round' || cfg.handleStyle === 'ring'}
    <circle class={body} cx={px} cy={py} r={handleSize / 2} fill={ghost ? handleCss : (cfg.handleStyle === 'ring' ? trackCss : handleCss)} stroke={handleCss} stroke-width={cfg.handleStyle === 'ring' ? 3 : 1} {transform} />
    {#if cfg.handleStyle === 'round' && !ghost}<circle cx={px} cy={py} r="2" fill={fillACss} {transform} />{/if}
  {:else if cfg.handleStyle === 'blade' || cfg.handleStyle === 'block'}
    {@const blade = cfg.handleStyle === 'blade'}
    {@const hw = vertical ? handleSize : (blade ? 12 : 22)}
    {@const hh = vertical ? (blade ? 12 : 22) : handleSize}
    {#if !ghost}<rect x={px - hw / 2 + 2} y={py - hh / 2 + 3} width={hw} height={hh} rx="2" fill="black" opacity="0.4" {transform} />{/if}
    <rect class={body} x={px - hw / 2} y={py - hh / 2} width={hw} height={hh} rx="2" fill={handleCss} stroke={trackCss} {transform} />
    {#if !ghost}
      <rect x={px - hw / 2 + 2} y={py - hh / 2 + 2} width={Math.max(1, hw - 4)} height={Math.max(1, hh / 3)} rx="1" fill="white" opacity="0.3" {transform} />
      <line x1={px - hw / 2 + 3} x2={px + hw / 2 - 3} y1={py} y2={py} stroke={fillACss} stroke-width="2" {transform} />
    {/if}
  {:else if vertical}
    <rect class={body} x={px - handleSize / 2} y={py - handleSize * 0.34} width={handleSize} height={handleSize * 0.68} rx="3" fill={handleCss} stroke="rgba(0,0,0,0.5)" stroke-width="1" {transform} />
  {:else}
    <rect class={body} x={px - handleSize * 0.34} y={py - handleSize / 2} width={handleSize * 0.68} height={handleSize} rx="3" fill={handleCss} stroke="rgba(0,0,0,0.5)" stroke-width="1" {transform} />
  {/if}
{/snippet}

<!-- Under the handle: each end lit by its side's gain, the tick as it snaps into the centre, the flash
     at an end as the handle reaches it. -->
{#snippet lights()}
  {#if glowA > 0.01 || glowB > 0.01}
    {@const r = Math.max(vertical ? groove.w : groove.h, 8) * 0.9}
    <circle class="xfade-glow-a" cx={ends.a.x} cy={ends.a.y} {r} fill={fillACss} opacity={(0.7 * glowA).toFixed(3)} />
    <circle class="xfade-glow-b" cx={ends.b.x} cy={ends.b.y} {r} fill={fillBCss} opacity={(0.7 * glowB).toFixed(3)} />
  {/if}
  {#if snapGlow > 0.01}
    {#if vertical}
      <line class="xfade-snap" x1={groove.x - 7} y1={centerPx} x2={groove.x + groove.w + 7} y2={centerPx} stroke="#ffffff" stroke-width="3" stroke-linecap="round" opacity={snapGlow.toFixed(3)} />
    {:else}
      <line class="xfade-snap" x1={centerPx} y1={groove.y - 7} x2={centerPx} y2={groove.y + groove.h + 7} stroke="#ffffff" stroke-width="3" stroke-linecap="round" opacity={snapGlow.toFixed(3)} />
    {/if}
  {/if}
  {#if cutGlow > 0.01}
    {@const end = ends[cut.side]}
    <circle class="xfade-cut" cx={end.x} cy={end.y} r={(handleSize * 0.5 + 12 * (1 - cutGlow)).toFixed(2)} fill={cut.side === 'a' ? fillACss : fillBCss} opacity={(0.85 * cutGlow).toFixed(3)} />
  {/if}
{/snippet}

<!-- Under the handle of a crossfader drawn with parts: the lights, then where it just was, as the parts
     that ride the handle (CrossfaderDeviceParts renders this before the first of them). -->
{#snippet underHandle()}
  {@render lights()}
  {#each trail as ghost, i (i)}
    <g class="xfade-trail" opacity={ghost.a.toFixed(3)}>
      <CrossfaderDeviceParts parts={control?._children?.Parts?._children ?? {}} {width} {height} {vertical} mix={ghost.v} law={cfg.law} uid={`${uid}-t${i}`} only="handle" />
    </g>
  {/each}
{/snippet}

<!-- data-xfade-*: where the handle is drawn, whether a hand holds it and whether the Demo moves it, for the checks to read. -->
<svg class="xfader" width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}
  data-xfade-mix={mix.toFixed(4)} data-xfade-held={held ? '1' : '0'} data-xfade-demo={demoOn && !held ? '1' : '0'}>
  {#if shows && motion.blendWash}
    <!-- The two sides' colours across the fader, each as strong as its gain. -->
    <defs>
      <linearGradient id={`${uid}-wash`} x1="0" y1={vertical ? 1 : 0} x2={vertical ? 0 : 1} y2="0">
        <stop offset="0" stop-color={fillACss} stop-opacity={(0.42 * gains.a).toFixed(3)} />
        <stop offset={mix.toFixed(3)} stop-color={fillACss} stop-opacity={(0.2 * gains.a).toFixed(3)} />
        <stop offset={mix.toFixed(3)} stop-color={fillBCss} stop-opacity={(0.2 * gains.b).toFixed(3)} />
        <stop offset="1" stop-color={fillBCss} stop-opacity={(0.42 * gains.b).toFixed(3)} />
      </linearGradient>
    </defs>
    <rect class="xfade-wash" x={geom.x0 - PAD / 2} y={geom.y0 - PAD / 2} width={geom.w + PAD} height={geom.h + PAD} rx="6" fill={`url(#${uid}-wash)`} />
  {/if}

  {#if partsDrawn}
  <CrossfaderDeviceParts parts={control?._children?.Parts?._children ?? {}} {width} {height} {vertical} mix={partsMix} law={cfg.law} {uid} handleTransform={handleLift} {underHandle} />
  {:else}
  <rect x={groove.x} y={groove.y} width={groove.w} height={groove.h} rx={Math.min(groove.w, groove.h) / 2} fill={trackCss} />

  {#if vertical}
    <!-- A fill (bottom → handle), B fill (handle → top) -->
    <rect x={groove.x} y={handle.py} width={groove.w} height={Math.max(0, geom.y0 + geom.h - handle.py)} rx={groove.w / 2} fill={fillACss} opacity="0.85" />
    <rect x={groove.x} y={geom.y0} width={groove.w} height={Math.max(0, handle.py - geom.y0)} rx={groove.w / 2} fill={fillBCss} opacity="0.85" />
    <line x1={groove.x - 2} y1={centerPx} x2={groove.x + groove.w + 2} y2={centerPx} stroke={detentCss} stroke-width="1.5" />
  {:else}
    <rect x={geom.x0} y={groove.y} width={Math.max(0, handle.px - geom.x0)} height={groove.h} rx={groove.h / 2} fill={fillACss} opacity="0.85" />
    <rect x={handle.px} y={groove.y} width={Math.max(0, geom.x0 + geom.w - handle.px)} height={groove.h} rx={groove.h / 2} fill={fillBCss} opacity="0.85" />
    <line x1={centerPx} y1={groove.y - 2} x2={centerPx} y2={groove.y + groove.h + 2} stroke={detentCss} stroke-width="1.5" />
  {/if}

  {@render lights()}

  {#if cfg.showGains === true}
    {#if vertical}
      <rect x={geom.x0} y={geom.y0 + geom.h - gains.a * geom.h} width="3" height={gains.a * geom.h} fill={fillACss} />
      <rect x={geom.x0 + geom.w - 3} y={geom.y0 + geom.h - gains.b * geom.h} width="3" height={gains.b * geom.h} fill={fillBCss} />
    {:else}
      <rect x={geom.x0} y={geom.y0 + geom.h - 3} width={gains.a * (geom.w / 2 - 4)} height="3" fill={fillACss} />
      <rect x={geom.x0 + geom.w - gains.b * (geom.w / 2 - 4)} y={geom.y0 + geom.h - 3} width={gains.b * (geom.w / 2 - 4)} height="3" fill={fillBCss} />
    {/if}
  {/if}

  {#each trail as ghost, i (i)}
    {@const at = crossfaderHandlePos(ghost.v, geom)}
    <g class="xfade-trail" opacity={ghost.a.toFixed(3)}>{@render handleShape(at.px, at.py, true)}</g>
  {/each}

  <!-- Handle -->
  {@render handleShape(handle.px, handle.py, false, handleLift)}
  {/if}

  {#if readout}
    <!-- What the motion says of the blend: over the middle of the fader, or beside an upright one. -->
    <text class="xfade-readout" x={vertical ? geom.x0 + geom.w + 4 : geom.x0 + geom.w / 2} y={vertical ? geom.y0 + geom.h / 2 : geom.y0 - 1}
      font-size={Math.max(8, labelSize - 1)} fill={wordsCss} text-anchor={vertical ? 'start' : 'middle'} dominant-baseline={vertical ? 'middle' : 'auto'}
      style="font-weight:600;font-variant-numeric:tabular-nums">{readout}</text>
  {/if}

  {#if throwShown}
    {@const end = ends[thrown.side]}
    <text class="xfade-thrown" x={end.x} y={(vertical ? end.y : geom.y0 - 1) + throwShown.dy} font-size={labelSize + 2} fill={thrown.side === 'a' ? fillACss : fillBCss}
      text-anchor={vertical ? 'middle' : (thrown.side === 'a' ? 'start' : 'end')} style="font-weight:700" stroke="rgba(0,0,0,0.5)" stroke-width="3" paint-order="stroke"
      opacity={throwShown.a.toFixed(3)}>{thrown.text}</text>
  {/if}
</svg>

<style>
  .xfader { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
</style>
