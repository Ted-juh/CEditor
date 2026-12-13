<script>
  // Ribbon — a 1-D absolute-touch strip (flat groove + fill + indicator, touch
  // glow) or a 3-D wheel (gradient body + ridges + a notch at the value). Visual
  // only; the touch drag + return is driven by the preview surface, which shares
  // ribbonLayout geometry (pad = 8). Live value/touch arrive via
  // Ribbon.__value / Ribbon.__touch.
  //
  // With any of its own parts on (models/ribbonDeviceParts.js) those draw it instead of the style and
  // the colour fields: editor/RibbonDeviceParts.svelte. It draws no text of its own: its caption and
  // its value are Labels attached to it (utils/labelText.js), the value in the unit its Readout names.
  // What its motion letters is the motion's: the value thrown up as a hand lets go, as its Text tab says.
  //
  // Its motion (utils/wheelMotion.js; the Components showcase's pitch and mod wheels), drawn here and
  // never sent: the surface rolling with the value, a shudder as a sprung wheel arrives at rest, a lift
  // under the hand, a tick of light passing rest; a light by how far it is bent, a rail filled to the
  // value, a lamp at rest, a ladder of LEDs; the readout in semitones or as MIDI says it, and thrown up
  // as a hand lets go; an arc from rest to the value, echoes where it was, ticks along the slot; and a
  // Demo that moves the drawn wheel in Preview (`__testSignals`: never in a plug-in) until a hand takes
  // it. The rail, the lamp, the LEDs, the arc and the ticks are drawn in the 8 px either side of the
  // wheel. Only in Preview and the player (`live`), but for the readout's unit, which a Label showing
  // its value carries wherever it shows; under reduced motion what shows the value still does, and
  // nothing moves. Drawn with parts it all plays the same: the lift on the whole wheel, the shudder on
  // what follows the value, the echoes as its indicator part; the parts' own grip lines roll already.
  // While the Demo moves it, it says so (stores/demoShown.js), so its Labels show what is drawn.
  import { onDestroy, untrack } from 'svelte';
  import {
    ribbonConfig, ribbonValue, ribbonVertical, ribbonGeometry, ribbonIndicator, wheelRidges,
  } from '../utils/ribbonLayout.js';
  import {
    wheelMotionOf, wheelMoves, wheelRest, demoShown, settleOffset, crossedRest, detentAt, liftScale,
    bendLightAt, ticksFor, nearestTick, ledCount, ledLit, echoesOf, thrownAt, bendOf,
    SETTLE_MS, DETENT_MS, THROW_MS, ECHO_MS, LIFT_MS,
    tapTouching, touchRingAt, pushTrail, TOUCH_RING_MS, TRAIL_MS,
  } from '../utils/wheelMotion.js';
  import RibbonDeviceParts from './RibbonDeviceParts.svelte';
  import { ribbonDeviceDrawn } from '../models/ribbonDeviceParts.js';
  import { ribbonValueText } from '../utils/labelText.js';
  import { setDemoShown } from '../stores/demoShown.js';

  let { control = null, width = 0, height = 0, live = false } = $props();

  const PAD = 8;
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
  const withAlpha = (rgba, a) => rgba.replace(/,\s*[\d.]+\)$/, `,${Math.max(0, Math.min(1, a)).toFixed(3)})`);

  let cfg = $derived(ribbonConfig(control));
  let vertical = $derived(ribbonVertical(control));
  let wheel = $derived(String(cfg.style) === 'wheel' || String(cfg.style) === 'wheel3d');
  let realistic = $derived(String(cfg.style) === 'wheel3d');
  let realValue = $derived(cfg.__value !== undefined ? Math.max(0, Math.min(1, n(cfg.__value, 0.5))) : ribbonValue(control));
  let touched = $derived(cfg.__touch === true);

  // --- Motion -----------------------------------------------------------------------------------------
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);
  let motion = $derived(wheelMotionOf(cfg));
  let shows = $derived(live);                                   // what shows the value
  let fxLive = $derived(live && !prefersReducedMotion());       // what moves
  let rest = $derived(wheelRest(cfg));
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

  // Where the wheel is drawn: the hand's (or its spring's), or the Demo's.
  const demoSince = nowMs();
  let releasedAt = $state(-1);
  let value = $derived.by(() => {
    if (!demoOn) return realValue;
    return demoShown(motion.demo, now, demoSince, { held: touched, releasedAt, from: realValue }) ?? realValue;
  });

  // A finger on a strip (the Touch strip's): the real one, or the Tap demo's while it is down.
  let tapping = $derived(demoOn && motion.demo === 'tap' && !touched && demoShown('tap', now, demoSince, { held: touched, releasedAt, from: realValue }) !== null && tapTouching(now - demoSince));
  // On a strip the Sweep demo is a finger sliding (its trail follows it); on a wheel it is a hand turning.
  let sliding = $derived(demoOn && motion.demo === 'sweep' && !wheel && !touched && demoShown('sweep', now, demoSince, { held: touched, releasedAt, from: realValue }) !== null);
  let fingerDown = $derived(touched || tapping || sliding);
  let landings = $state.raw([]);          // { v, at }: where a finger landed
  let trail = $state.raw([]);             // { v, t }: where it slid
  let wasDown = false;
  let lastTapPlace = null;
  $effect(() => {
    const down = fingerDown;
    const v = value;
    untrack(() => {
      if (!fxLive) { wasDown = down; return; }
      const t = nowMs();
      // A tap lands anew at each place, even when the finger never lifted between two frames.
      const landed = down && (!wasDown || (tapping && lastTapPlace !== null && Math.abs(v - lastTapPlace) > 0.02));
      if (landed && motion.touchRings) { landings = [...landings.filter((l) => t - l.at < TOUCH_RING_MS), { v, at: t }]; kick(TOUCH_RING_MS); }
      if (down && motion.fingerTrail) { trail = pushTrail(trail, t, v); kick(TRAIL_MS); }
      if (!down && trail.length && motion.fingerTrail) kick(TRAIL_MS);
      if (landed) trail = [{ t, v }];
      // A tap lifted is a finger let go: its value thrown up, as a real finger's is.
      if (wasDown && !down && !touched && motion.throwValues) { thrown = { text: ribbonValueText(cfg, v), v, at: t }; kick(THROW_MS); }
      wasDown = down;
      lastTapPlace = tapping ? v : null;
    });
  });

  // What the hand and the wheel did, remembered by when.
  let liftAt = $state(-1);
  let detentFlashAt = $state(-1);
  let settleAt = $state(-1);
  let thrown = $state(null);              // { text, axis, at }
  let samples = $state.raw([]);           // { v, t }: where it was, for its echoes
  let lastV = null;
  let lastHeld = false;
  let pendingSettle = false;
  $effect(() => {
    const v = value;
    const held = touched;
    untrack(() => {
      const t = nowMs();
      if (!fxLive) { lastV = v; lastHeld = held; return; }
      if (motion.echo && v !== lastV) {
        samples = [...samples.filter((s) => t - s.t < ECHO_MS + 100), { v, t }];
        kick(ECHO_MS);
      }
      if (motion.detentTick && crossedRest(lastV, v, rest)) { detentFlashAt = t; kick(DETENT_MS); }
      if (held !== lastHeld) {
        if (held) { liftAt = t; kick(LIFT_MS); pendingSettle = false; }
        else {
          releasedAt = t;
          liftAt = t;
          kick(Math.max(LIFT_MS, THROW_MS));
          pendingSettle = motion.settle && rest !== null;
          if (motion.throwValues) thrown = { text: ribbonValueText(cfg, v), v, at: t };
        }
      }
      if (pendingSettle && !held && rest !== null && Math.abs(v - rest) < 0.004) {
        pendingSettle = false;
        settleAt = t;
        kick(SETTLE_MS);
      }
      lastV = v;
      lastHeld = held;
    });
  });

  let bipolar = $derived(cfg.bipolar === true);
  let geom = $derived(ribbonGeometry(width, height, PAD, control));
  let ind = $derived(ribbonIndicator(value, geom, vertical));

  let trackCss = $derived(css(cfg.trackColour, 'rgba(24,24,24,1)'));
  let fillCss = $derived(css(cfg.fillColour, 'rgba(91,155,213,1)'));
  let indCss = $derived(css(cfg.indicatorColour, 'rgba(255,255,255,1)'));
  let glowCss = $derived(css(cfg.glowColour, 'rgba(91,155,213,0.55)'));
  let wheelCss = $derived(css(cfg.wheelColour, 'rgba(42,42,42,1)'));
  // What the motion letters and marks (the thrown value, the ticks): in the colour of its own Text tab.
  let wordsCss = $derived(css(control?._children?.Text?._children?.Fill?.colour, 'rgba(185,185,185,1)'));
  let indSize = $derived(Math.max(1, n(cfg.indicatorSize, 3)));

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));
  let labelSize = $derived(Math.max(8, n(font?.size, 11)));

  let centerAxis = $derived(vertical ? geom.y0 + geom.h / 2 : geom.x0 + geom.w / 2);
  let originAxis = $derived(bipolar ? centerAxis : (vertical ? geom.y0 + geom.h : geom.x0)); // fill origin

  // Along the travel and across it: the rail, the lamp, the LEDs, the arc and the ticks sit in the
  // pads either side of the wheel (`after`: right of a vertical one, below a horizontal one).
  const axisAt = (v) => ribbonIndicator(v, geom, vertical).axis;
  let before = $derived(vertical ? geom.x0 : geom.y0);
  let after = $derived(vertical ? geom.x0 + geom.w : geom.y0 + geom.h);
  const at = (along, across) => (vertical ? { x: across, y: along } : { x: along, y: across });
  let length = $derived(vertical ? geom.h : geom.w);
  let origin = $derived(bipolar ? 0.5 : 0);
  let settleOff = $derived(fxLive && settleAt >= 0 ? (settleOffset(now - settleAt) ?? 0) : 0);
  let notchAxis = $derived(ribbonIndicator(value, geom, vertical).axis + settleOff);
  let lift = $derived(fxLive && motion.lift && liftAt >= 0 ? liftScale(now - liftAt, touched) : 1);
  let liftTransform = $derived.by(() => {
    if (lift === 1) return undefined;
    const cx = geom.x0 + geom.w / 2;
    const cy = geom.y0 + geom.h / 2;
    return `translate(${cx.toFixed(2)} ${cy.toFixed(2)}) scale(${lift.toFixed(4)}) translate(${(-cx).toFixed(2)} ${(-cy).toFixed(2)})`;
  });
  let detentGlow = $derived(fxLive && motion.detentTick && detentFlashAt >= 0 ? detentAt(now - detentFlashAt) : 0);
  let echoes = $derived(fxLive && motion.echo ? echoesOf(samples, now) : []);
  let tickList = $derived(shows && motion.ticks ? ticksFor(bipolar, motion.bendRange) : []);
  let tickLit = $derived(tickList.length ? nearestTick(tickList, value) : -1);
  let leds = $derived(shows && motion.ledLadder ? ledCount(length) : 0);
  let throwShown = $derived(fxLive && thrown ? thrownAt(now - thrown.at) : null);
  let partsDrawn = $derived(ribbonDeviceDrawn(control));
  // A wheel drawn with parts rolls its own grip lines where it has them (its `ridges` part).
  let ownRidges = $derived(partsDrawn && control?._children?.Parts?._children?.ridges?.visible === true);
  let rollRidges = $derived(shows && motion.rollRidges && wheel && !realistic && !ownRidges
    ? wheelRidges(value, Math.max(6, Math.round(length / 7))) : []);
  const instanceId = $props.id();
  let gid = $derived(`rib-${instanceId}-${String(control?._children?.Core?.id ?? 'x')}`);
  let wheelRx = $derived(Math.min(geom.w, geom.h) * 0.28);
  let ridges = $derived(realistic ? wheelRidges(value, Math.max(6, Math.round((vertical ? geom.h : geom.w) / 6))) : []);

  // Drawn with its own parts: what follows the value takes the shudder too, as a value.
  let partsValue = $derived(Math.max(0, Math.min(1, value + (vertical ? -settleOff : settleOff) / Math.max(1, length))));

  // What the Demo is drawing, for the Labels that show something of this wheel.
  let controlId = $derived(String(control?._children?.Core?.id ?? ''));
  let demoValue = $derived(demoOn && value !== realValue ? Math.round(value * 1000) / 1000 : null);
  $effect(() => {
    const id = controlId;
    setDemoShown(id, demoValue);
    return () => setDemoShown(id, null);
  });
</script>

<!-- The wheel's surface turning with the value (the Ridges motion): on the flat wheel, and on a wheel
     drawn with parts that has no grip lines of its own. -->
{#snippet rolling()}
  {#if rollRidges.length}
    <g class="wheel-ridges" clip-path={`url(#${gid}-clip)`}>
      {#each rollRidges as ridge (ridge.pos)}
        {#if ridge.pos > 0.03 && ridge.pos < 0.97}
          {@const p = (vertical ? geom.y0 : geom.x0) + ridge.pos * length}
          {@const a = at(p, before)}
          {@const b = at(p, after)}
          <line x1={a.x} y1={a.y} x2={b.x} y2={b.y} stroke={`rgba(0,0,0,${(0.12 + 0.35 * ridge.shade).toFixed(3)})`} stroke-width="1" />
          <line x1={a.x + (vertical ? 0 : 0.9)} y1={a.y + (vertical ? 0.9 : 0)} x2={b.x + (vertical ? 0 : 0.9)} y2={b.y + (vertical ? 0.9 : 0)}
            stroke={`rgba(255,255,255,${(0.03 + 0.16 * ridge.shade).toFixed(3)})`} stroke-width="1" />
        {/if}
      {/each}
    </g>
  {/if}
{/snippet}

<svg class="ribbon" width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}>
  <defs>
    <linearGradient id={`${gid}-wheel`} x1="0" y1="0" x2={vertical ? '1' : '0'} y2={vertical ? '0' : '1'}>
      <stop offset="0" stop-color="rgba(0,0,0,0.55)" />
      <stop offset="0.5" stop-color="rgba(255,255,255,0.14)" />
      <stop offset="1" stop-color="rgba(0,0,0,0.55)" />
    </linearGradient>
    <!-- Glossy cylinder cross-section (perpendicular to the axis). -->
    <linearGradient id={`${gid}-body`} x1="0" y1="0" x2={vertical ? '1' : '0'} y2={vertical ? '0' : '1'}>
      <stop offset="0" stop-color="rgba(0,0,0,0.62)" />
      <stop offset="0.13" stop-color="rgba(255,255,255,0.05)" />
      <stop offset="0.40" stop-color="rgba(255,255,255,0.38)" />
      <stop offset="0.52" stop-color="rgba(255,255,255,0.06)" />
      <stop offset="0.72" stop-color="rgba(255,255,255,0.03)" />
      <stop offset="1" stop-color="rgba(0,0,0,0.66)" />
    </linearGradient>
    <!-- Axial darkening: the cylinder curves away at the ends. -->
    <linearGradient id={`${gid}-axial`} x1="0" y1="0" x2={vertical ? '0' : '1'} y2={vertical ? '1' : '0'}>
      <stop offset="0" stop-color="rgba(0,0,0,0.6)" />
      <stop offset="0.18" stop-color="rgba(0,0,0,0)" />
      <stop offset="0.82" stop-color="rgba(0,0,0,0)" />
      <stop offset="1" stop-color="rgba(0,0,0,0.6)" />
    </linearGradient>
    <clipPath id={`${gid}-clip`}>
      <rect x={geom.x0} y={geom.y0} width={geom.w} height={geom.h} rx={wheelRx} />
    </clipPath>
  </defs>

  <!-- data-wheel-*: the value drawn and whether a hand holds it, for the checks to read. -->
  <g class="wheel-body" transform={liftTransform} data-wheel-value={value.toFixed(3)} data-wheel-held={touched ? '1' : '0'} data-wheel-finger={fingerDown ? '1' : '0'}>
  {#if partsDrawn}
    <RibbonDeviceParts parts={control?._children?.Parts?._children ?? {}} {control} {width} {height} {vertical} value={partsValue} {bipolar} {touched}
      glow={cfg.showGlow !== false} uid={gid} underIndicator={rolling} />
  {:else if realistic}
    <!-- Recessed slot bezel -->
    <rect x={geom.x0 - 2} y={geom.y0 - 2} width={geom.w + 4} height={geom.h + 4} rx={wheelRx + 2} fill="rgba(0,0,0,0.55)" />
    <!-- Wheel body + gloss -->
    <rect x={geom.x0} y={geom.y0} width={geom.w} height={geom.h} rx={wheelRx} fill={wheelCss} />
    <rect x={geom.x0} y={geom.y0} width={geom.w} height={geom.h} rx={wheelRx} fill={`url(#${gid}-body)`} />
    <g clip-path={`url(#${gid}-clip)`}>
      {#each ridges as ridge (ridge.pos)}
        {#if ridge.pos > 0.02 && ridge.pos < 0.98}
          {#if vertical}
            {@const y = geom.y0 + ridge.pos * geom.h}
            <line x1={geom.x0} y1={y} x2={geom.x0 + geom.w} y2={y} stroke={`rgba(0,0,0,${(0.16 + 0.42 * ridge.shade).toFixed(3)})`} stroke-width="1" />
            <line x1={geom.x0} y1={y + 0.9} x2={geom.x0 + geom.w} y2={y + 0.9} stroke={`rgba(255,255,255,${(0.04 + 0.22 * ridge.shade).toFixed(3)})`} stroke-width="1" />
          {:else}
            {@const xr = geom.x0 + ridge.pos * geom.w}
            <line x1={xr} y1={geom.y0} x2={xr} y2={geom.y0 + geom.h} stroke={`rgba(0,0,0,${(0.16 + 0.42 * ridge.shade).toFixed(3)})`} stroke-width="1" />
            <line x1={xr + 0.9} y1={geom.y0} x2={xr + 0.9} y2={geom.y0 + geom.h} stroke={`rgba(255,255,255,${(0.04 + 0.22 * ridge.shade).toFixed(3)})`} stroke-width="1" />
          {/if}
        {/if}
      {/each}
    </g>
    <rect x={geom.x0} y={geom.y0} width={geom.w} height={geom.h} rx={wheelRx} fill={`url(#${gid}-axial)`} />
    {#if bipolar}
      {#if vertical}
        <line x1={geom.x0 - 1} y1={centerAxis} x2={geom.x0 + geom.w + 1} y2={centerAxis} stroke="rgba(255,255,255,0.45)" stroke-width="1.25" />
      {:else}
        <line x1={centerAxis} y1={geom.y0 - 1} x2={centerAxis} y2={geom.y0 + geom.h + 1} stroke="rgba(255,255,255,0.45)" stroke-width="1.25" />
      {/if}
    {/if}
    <!-- Position notch, shared with the flat wheel. -->
    {#if vertical}
      <rect class="wheel-notch" x={geom.x0 + 1} y={notchAxis - indSize} width={geom.w - 2} height={indSize * 2} rx={indSize} fill={indCss} opacity={touched ? 1 : 0.85} />
    {:else}
      <rect class="wheel-notch" x={notchAxis - indSize} y={geom.y0 + 1} width={indSize * 2} height={geom.h - 2} rx={indSize} fill={indCss} opacity={touched ? 1 : 0.85} />
    {/if}
    <!-- Rim highlight -->
    <rect x={geom.x0 + 0.5} y={geom.y0 + 0.5} width={geom.w - 1} height={geom.h - 1} rx={wheelRx} fill="none" stroke={touched && cfg.showGlow !== false ? glowCss : 'rgba(255,255,255,0.08)'} stroke-width={touched && cfg.showGlow !== false ? 2 : 1} />
  {:else if wheel}
    <rect x={geom.x0} y={geom.y0} width={geom.w} height={geom.h} rx={Math.min(geom.w, geom.h) * 0.28} fill={wheelCss} />
    <rect x={geom.x0} y={geom.y0} width={geom.w} height={geom.h} rx={Math.min(geom.w, geom.h) * 0.28} fill={`url(#${gid}-wheel)`} />
    {@render rolling()}
    {#if bipolar}
      <line x1={vertical ? geom.x0 : centerAxis} y1={vertical ? centerAxis : geom.y0} x2={vertical ? geom.x0 + geom.w : centerAxis} y2={vertical ? centerAxis : geom.y0 + geom.h} stroke="rgba(255,255,255,0.2)" stroke-width="1" />
    {/if}
    <!-- value notch -->
    {#if vertical}
      <rect class="wheel-notch" x={geom.x0 + 1} y={notchAxis - indSize} width={geom.w - 2} height={indSize * 2} rx={indSize} fill={indCss} opacity={touched ? 1 : 0.85} />
    {:else}
      <rect class="wheel-notch" x={notchAxis - indSize} y={geom.y0 + 1} width={indSize * 2} height={geom.h - 2} rx={indSize} fill={indCss} opacity={touched ? 1 : 0.85} />
    {/if}
    {#if touched && cfg.showGlow !== false}
      <rect x={geom.x0} y={geom.y0} width={geom.w} height={geom.h} rx={Math.min(geom.w, geom.h) * 0.28} fill="none" stroke={glowCss} stroke-width="2" />
    {/if}
  {:else}
    <!-- flat strip -->
    <rect x={geom.x0} y={geom.y0} width={geom.w} height={geom.h} rx={Math.min(geom.w, geom.h) * 0.18} fill={trackCss} />
    {#if vertical}
      <rect x={geom.x0} y={Math.min(originAxis, ind.axis)} width={geom.w} height={Math.abs(ind.axis - originAxis)} fill={fillCss} opacity="0.8" />
      {#if touched && cfg.showGlow !== false}
        <rect x={geom.x0 - 1} y={ind.axis - 10} width={geom.w + 2} height="20" fill={glowCss} opacity="0.5" />
      {/if}
      <rect x={geom.x0} y={ind.axis - indSize / 2} width={geom.w} height={indSize} fill={indCss} />
    {:else}
      <rect x={Math.min(originAxis, ind.axis)} y={geom.y0} width={Math.abs(ind.axis - originAxis)} height={geom.h} fill={fillCss} opacity="0.8" />
      {#if touched && cfg.showGlow !== false}
        <rect x={ind.axis - 10} y={geom.y0 - 1} width="20" height={geom.h + 2} fill={glowCss} opacity="0.5" />
      {/if}
      <rect x={ind.axis - indSize / 2} y={geom.y0} width={indSize} height={geom.h} fill={indCss} />
    {/if}
  {/if}

  {#if shows && motion.bendLight}
    {@const lit = bendLightAt(value, bipolar)}
    {#if lit > 0.01}
      <rect class="wheel-bend-light" x={geom.x0} y={geom.y0} width={geom.w} height={geom.h} rx={wheel ? Math.min(geom.w, geom.h) * 0.28 : Math.min(geom.w, geom.h) * 0.18}
        fill={glowCss} opacity={(0.15 + 0.6 * lit).toFixed(3)} />
    {/if}
  {/if}
  {#if detentGlow > 0.01}
    {@const restAxis = axisAt(rest ?? 0.5)}
    {@const a = at(restAxis, before - 2)}
    {@const b = at(restAxis, after + 2)}
    <line class="wheel-detent" x1={a.x} y1={a.y} x2={b.x} y2={b.y} stroke={indCss} stroke-width={(1 + 2.5 * detentGlow).toFixed(2)} opacity={detentGlow.toFixed(3)} stroke-linecap="round" />
  {/if}
  {#each echoes as echo, i (i)}
    {@const e = axisAt(echo.v)}
    {#if partsDrawn}
      <!-- Where it just was, as the part that marks the value. -->
      <g class="wheel-echo" opacity={(0.45 * echo.a).toFixed(3)}>
        <RibbonDeviceParts parts={control?._children?.Parts?._children ?? {}} {control} {width} {height} {vertical} value={echo.v} {bipolar} touched={false}
          glow={false} uid={`${gid}-e${i}`} only={['indicator']} />
      </g>
    {:else if vertical}
      <rect class="wheel-echo" x={geom.x0 + 1} y={e - indSize} width={geom.w - 2} height={indSize * 2} rx={indSize} fill={indCss} opacity={(0.45 * echo.a).toFixed(3)} />
    {:else}
      <rect class="wheel-echo" x={e - indSize} y={geom.y0 + 1} width={indSize * 2} height={geom.h - 2} rx={indSize} fill={indCss} opacity={(0.45 * echo.a).toFixed(3)} />
    {/if}
  {/each}
  </g>

  <!-- In the pad after the wheel: the rail, the arc. In the pad before it: the lamp, the LEDs, the ticks. -->
  {#if shows && motion.fillRail}
    {@const from = axisAt(origin)}
    {@const to = axisAt(value)}
    {@const t0 = at(vertical ? geom.y0 : geom.x0, after + 3)}
    <rect class="wheel-rail-track" x={vertical ? t0.x : geom.x0} y={vertical ? geom.y0 : t0.y} width={vertical ? 3 : geom.w} height={vertical ? geom.h : 3} rx="1.5" fill="rgba(0,0,0,0.45)" />
    <rect class="wheel-rail" x={vertical ? t0.x : Math.min(from, to)} y={vertical ? Math.min(from, to) : t0.y}
      width={vertical ? 3 : Math.abs(to - from)} height={vertical ? Math.abs(to - from) : 3} rx="1.5" fill={fillCss} />
  {/if}
  {#if shows && motion.bendArc && Math.abs(bendOf(value, bipolar)) > 0.01}
    {@const from = axisAt(origin)}
    {@const to = axisAt(value)}
    {@const a = at(from, after + 1)}
    {@const c = at((from + to) / 2, after + 7)}
    {@const b = at(to, after + 1)}
    <path class="wheel-arc" d={`M ${a.x} ${a.y} Q ${c.x} ${c.y} ${b.x} ${b.y}`} fill="none" stroke={fillCss} stroke-width="1.5" stroke-linecap="round" />
  {/if}
  {#if shows && motion.centreLamp && rest !== null}
    {@const p = at(axisAt(rest), before - 4)}
    {@const resting = Math.abs(value - rest) < 0.01}
    <circle class="wheel-lamp" cx={p.x} cy={p.y} r="2.4" fill={resting ? withAlpha(glowCss, 1) : 'rgba(0,0,0,0.5)'} stroke={resting ? indCss : 'rgba(255,255,255,0.15)'} stroke-width="0.75" data-lit={resting ? '1' : '0'} />
  {/if}
  {#if leds}
    {#each Array.from({ length: leds }, (_, i) => i) as i (i)}
      {@const v = (i + 0.5) / leds}
      {@const p = at(axisAt(v), before - 4)}
      <circle class="wheel-led" cx={p.x} cy={p.y} r="1.7" fill={ledLit(i, leds, value, bipolar) ? fillCss : 'rgba(255,255,255,0.12)'} data-lit={ledLit(i, leds, value, bipolar) ? '1' : '0'} />
    {/each}
  {/if}
  {#each tickList as tick, i (i)}
    {@const lit = i === tickLit}
    {@const a = at(axisAt(tick), before - (lit ? 6 : 4))}
    {@const b = at(axisAt(tick), before - 1)}
    <line class="wheel-tick" x1={a.x} y1={a.y} x2={b.x} y2={b.y} stroke={lit ? indCss : wordsCss} stroke-width={lit ? 1.5 : 1} opacity={lit ? 1 : 0.45} data-lit={lit ? '1' : '0'} />
  {/each}
  {#if throwShown}
    {@const p = at(axisAt(thrown.v), (before + after) / 2)}
    <text class="wheel-thrown" x={p.x} y={p.y - indSize - 4 + throwShown.dy} font-size={labelSize} font-weight="700" fill={wordsCss} text-anchor="middle" opacity={throwShown.a.toFixed(3)}>{thrown.text}</text>
  {/if}

  <!-- A finger on a strip (the Touch strip's motion): its glow, its trail, rings where it lands, the Tap
       demo's finger. Never on a wheel, which is turned, not touched at a place. -->
  {#if shows && !wheel}
    <g class="wheel-strip">
      {#if fxLive && motion.touchGlow && fingerDown}
        {@const p = ribbonIndicator(value, geom, vertical)}
        <circle class="wheel-touch-glow" cx={p.px} cy={p.py} r={(Math.min(geom.w, geom.h) * 0.6 + 6).toFixed(2)} fill={glowCss} fill-opacity="0.6" />
      {/if}
      {#if fxLive && motion.fingerTrail && trail.length > 1}
        {#each trail.slice(1) as h, k (h.t)}
          {@const a = ribbonIndicator(trail[k].v, geom, vertical)}
          {@const b = ribbonIndicator(h.v, geom, vertical)}
          <line class="wheel-trail" x1={a.px} y1={a.py} x2={b.px} y2={b.py} stroke={indCss} stroke-width={Math.max(2, Math.min(geom.w, geom.h) * 0.35).toFixed(2)} stroke-linecap="round" stroke-opacity={(0.5 * Math.max(0, 1 - (now - h.t) / TRAIL_MS)).toFixed(3)} />
        {/each}
      {/if}
      {#if fxLive && motion.touchRings}
        {#each landings as l (l.at)}
          {@const k = touchRingAt(now - l.at)}
          {#if k}
            {@const p = ribbonIndicator(l.v, geom, vertical)}
            <circle class="wheel-touch-ring" cx={p.px} cy={p.py} r={(4 + Math.min(geom.w, geom.h) * 1.1 * k.r).toFixed(2)} fill="none" stroke={indCss} stroke-width="1.5" stroke-opacity={k.a.toFixed(3)} />
          {/if}
        {/each}
      {/if}
      {#if tapping}
        <!-- The Tap demo's finger, down at its place. -->
        {@const p = ribbonIndicator(value, geom, vertical)}
        <circle class="wheel-finger" cx={p.px} cy={p.py} r={Math.max(7, Math.min(geom.w, geom.h) * 0.45).toFixed(2)} fill="none" stroke="rgba(255,255,255,0.9)" stroke-width="1.5" />
      {/if}
    </g>
  {/if}
</svg>

<style>
  .ribbon { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
</style>
