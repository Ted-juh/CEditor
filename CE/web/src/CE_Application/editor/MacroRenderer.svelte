<script>
  // Macro — a "super-knob": a knob dial (value arc + pointer) plus assignment
  // lanes, each showing its destination, depth/curve chip and the live resolved
  // value. Visual only; the knob drag is driven by the preview surface, which
  // shares macroLayout geometry. Live value arrives via Macro.__value.
  //
  // Its motion (utils/macroMotion.js; the Components showcase's Macro), drawn here and never sent: a glow
  // along the ring, ticks round it lit as the turn passes, a trail behind the pointer, the value thrown
  // as a hand lets go; light running along each lane as it moves, the lanes following one another, each
  // lane's reach, the curve it follows with a dot riding it; a wire from the knob to each lane, a flash
  // as a lane reaches an end, chevrons running back along a lane that goes the other way; and a Demo
  // that turns the knob by itself in Preview (`__testSignals`: never in a plug-in), handed up to the
  // canvas (`demoValue`) so a set's knob turns with it, a hand taking it over. Only in Preview and the
  // player (`live`), and all of it in one group (`mcm`), so nothing the behaviour checks select as a
  // direct child of the svg (the pointer, the tracks) is joined by another.
  import { onDestroy, untrack } from 'svelte';
  import {
    macroMotionOf, demoValueAt, demoPlays, recallHandAt, pushHistory, valueAt, trailSegments, ringTicks, glowOf,
    activityAt, flowAt, reachOf, curvePoints, reachedEnd, flashAt, chevronShift, thrownAt, valueText, wirePoint,
    CASCADE_MS, TRAIL_MS, ACTIVE_MS, FLASH_MS, THROW_MS,
  } from '../utils/macroMotion.js';
  import { macroKnobBox } from '../utils/macroKnob.js';
  import {
    macroConfig, macroValue, macroSlots, macroSlotValue,
    macroGeometry, macroKnobAngle,
  } from '../utils/macroLayout.js';
  // Reuse the SAME major/minor tick generator the sliders use for value divisions.
  import { buildSliderTickStops } from '../utils/sliderGeometry.js';

  // ownKnob false: the canvas draws the set's knob under this (utils/macroKnob.js), and this draws
  // only the caption, the readout and the lanes.
  // `drawnValue`: what a value effect draws instead of the Macro's position, 0 to 1, or null
  // (utils/valueDrawn.js): its ring, its knob and the lanes it drives move with it; nothing is sent.
  let { control = null, width = 0, height = 0, dragging = false, idPrefix = '', series = null, tone = (colour) => colour, ownKnob = true, drawnValue = null, live = false, demoValue = $bindable(null) } = $props();
  let svgId = $derived(`macro-${idPrefix || String(control?._children?.Core?.id ?? 'x')}`);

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
  const LANE_PALETTE = ['rgba(57,217,138,1)', 'rgba(91,155,213,1)', 'rgba(242,201,76,1)', 'rgba(242,153,74,1)', 'rgba(155,138,255,1)', 'rgba(235,87,87,1)'];
  // The set's series of voices (series.one to series.alert, models/instrumentDesigns.js), in
  // this control's own order. Graphite's series is the palette above, so a panel that never
  // chose a set is unchanged.
  const SERIES_ORDER = [1, 3, 2, 5, 4, 6];
  let palette = $derived(Array.isArray(series) && series.length >= 6 ? SERIES_ORDER.map((n, i) => css(series[n - 1], LANE_PALETTE[i])) : LANE_PALETTE);

  let cfg = $derived(macroConfig(control));
  // The Macro's position, which its numbers always say; and where it is drawn, which a value effect
  // may move for a moment: the ring, the pointer and the lanes' bars, never what they read.
  let realValue = $derived(cfg.__value !== undefined ? Math.max(0, Math.min(1, n(cfg.__value, 0.5))) : macroValue(control));

  // --- Motion ------------------------------------------------------------------------------------------
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);
  let motion = $derived(macroMotionOf(cfg));
  let shows = $derived(live);                                   // information: the ring, the reach, the curves
  let fxLive = $derived(live && !prefersReducedMotion());       // motion
  let demoOn = $derived(fxLive && motion.demo !== 'off' && cfg.__testSignals !== false);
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

  // The Demo turns the knob while no hand holds it and for a while after one lets go: drawn, never sent.
  const demoSince = nowMs();
  const demoBase = untrack(() => realValue);
  let releasedAt = $state(-1);
  let thrown = $state.raw(null);            // { text, at }: the value a hand let go of
  let wasHeld = false;
  $effect(() => {
    const h = dragging === true;
    untrack(() => {
      if (wasHeld && !h) {
        releasedAt = nowMs();
        if (fxLive && motion.valueThrown) { thrown = { text: valueText(realValue), at: releasedAt }; kick(THROW_MS); }
        kick(16);
      }
      wasHeld = h;
    });
  });
  let demoPlaying = $derived(demoOn && demoPlays(now, releasedAt, dragging === true));
  let recall = $derived(demoPlaying && motion.demo === 'recall' ? recallHandAt(now - demoSince, demoBase) : null);
  let demoNow = $derived(demoPlaying ? (recall ? recall.value : demoValueAt(motion.demo, now - demoSince, demoBase)) : null);
  // Handed up to the canvas, which turns a set's knob with it.
  $effect(() => { const d = demoNow; untrack(() => { if (demoValue !== d) demoValue = d; }); });
  let value = $derived(Number.isFinite(drawnValue) ? Math.max(0, Math.min(1, drawnValue)) : Number.isFinite(demoNow) ? demoNow : realValue);
  // What the numbers say: the Macro's position, or the Demo's (a value effect never moves them).
  let readValue = $derived(Number.isFinite(demoNow) ? demoNow : realValue);
  let handOn = $derived(dragging === true || recall?.holding === true);

  // What was drawn a moment ago: the trail and the lanes following one another read it.
  let history = $state.raw([]);
  const follows = () => motion.turnTrail || motion.cascade || motion.laneFlow || motion.wires || motion.reverseMarks || motion.endFlash;
  $effect(() => {
    const v = value;
    untrack(() => {
      if (!fxLive) return;
      history = pushHistory(history, nowMs(), v);
      if (follows()) kick(Math.max(TRAIL_MS, CASCADE_MS * slots.length, ACTIVE_MS) + 40);
    });
  });
  let slots = $derived(macroSlots(control));
  let geom = $derived(macroGeometry(width, height, control));

  let arcCss = $derived(css(cfg.arcColour, 'rgba(91,155,213,1)'));
  let knobCss = $derived(css(cfg.knobColour, 'rgba(35,35,42,1)'));
  let trackCss = $derived(css(cfg.trackColour, 'rgba(14,14,18,1)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));

  // Knob arc geometry.
  function polar(cx, cy, r, deg) { const a = deg * Math.PI / 180; return [cx + r * Math.cos(a), cy + r * Math.sin(a)]; }
  function arcPath(r, from, to) {
    const [ax, ay] = polar(geom.knobCX, geom.knobCY, r, from);
    const [bx, by] = polar(geom.knobCX, geom.knobCY, r, to);
    const large = Math.abs(to - from) > 180 ? 1 : 0;
    return `M ${ax.toFixed(1)} ${ay.toFixed(1)} A ${r} ${r} 0 ${large} 1 ${bx.toFixed(1)} ${by.toFixed(1)}`;
  }
  let angle = $derived(macroKnobAngle(value));
  let pointer = $derived(polar(geom.knobCX, geom.knobCY, geom.knobR * 0.72, angle));
  let arcR = $derived(geom.knobR + 6);

  // Lane rows.
  let laneRows = $derived.by(() => {
    if (!geom.showLanes) return [];
    const rowH = Math.min(26, (geom.knobBox) / Math.max(1, slots.length));
    const totalH = rowH * slots.length;
    const y0 = geom.knobCY - totalH / 2;
    const valW = cfg.showValues !== false ? 32 : 0;
    const labelW = Math.round(Math.min(geom.lanesW * 0.46, Math.max(70, geom.lanesW - valW - 90)));
    return slots.map((s, i) => {
      // With Cascade on, each lane draws the turn as it was a moment before the one above it did.
      const drawn = fxLive && motion.cascade && i > 0 ? valueAt(history, now - i * CASCADE_MS, value) : value;
      const val = s.enabled ? macroSlotValue(drawn, s) : 0;
      const realVal = s.enabled ? macroSlotValue(readValue, s) : 0;
      const trackX = geom.lanesX0 + labelW + 8;
      const trackW = Math.max(8, geom.lanesX0 + geom.lanesW - valW - 6 - trackX);
      return {
        i, s, val, realVal,
        y: y0 + i * rowH, rowH, labelW,
        trackX, trackW, valW,
        colour: s.colour ? css(s.colour) : palette[i % palette.length],
      };
    });
  });
  let labelSize = $derived(Math.max(8, Math.min(n(font?.size, 11), 12)));

  // Value-scale divisions (vertical ticks along each lane track), from the shared
  // slider generator.
  let divs = $derived(cfg.showDivisions === true
    ? buildSliderTickStops({ majorTickCount: n(cfg.majorTickCount, 5), minorTickCount: n(cfg.minorTickCount, 0) })
    : { major: [], minor: [] });

  // Each lane's last move (when, which way) and when it last reached an end of its reach.
  let laneMoves = $state.raw([]);
  let laneEnds = $state.raw([]);
  let lastVals = [];
  $effect(() => {
    const vals = laneRows.map((row) => row.val);
    untrack(() => {
      if (!fxLive) { lastVals = vals; return; }
      // Stamped by the clock the drawing reads, not a moment after it, so a lane moving every frame
      // reads as moving rather than as a move still to come.
      const t = now;
      let moves = null;
      let ends = null;
      vals.forEach((v, i) => {
        const p = lastVals[i];
        if (p === undefined || Math.abs(v - p) < 1e-5) return;
        moves = moves ?? laneMoves.slice();
        moves[i] = { at: t, dir: v > p ? 1 : -1 };
        if (motion.endFlash && reachedEnd(p, v, reachOf(laneRows[i].s))) {
          ends = ends ?? laneEnds.slice();
          ends[i] = t;
        }
      });
      if (moves) { laneMoves = moves; kick(ACTIVE_MS); }
      if (ends) { laneEnds = ends; kick(FLASH_MS); }
      lastVals = vals;
    });
  });

  // The ring the knob's layers sit on: the Macro's own arc, or just outside a set's knob.
  let ring = $derived.by(() => {
    if (ownKnob) return { cx: geom.knobCX, cy: geom.knobCY, r: arcR };
    const box = macroKnobBox(geom, control);
    return { cx: box.x + box.width / 2, cy: box.y + box.height / 2, r: box.width / 2 + 3 };
  });
  function ringPath(r, from, to) {
    const [ax, ay] = polar(ring.cx, ring.cy, r, from);
    const [bx, by] = polar(ring.cx, ring.cy, r, to);
    const large = Math.abs(to - from) > 180 ? 1 : 0;
    return `M ${ax.toFixed(1)} ${ay.toFixed(1)} A ${r} ${r} 0 ${large} ${to >= from ? 1 : 0} ${bx.toFixed(1)} ${by.toFixed(1)}`;
  }
  // The ticks leave the ring's top to the caption over it: the half-angle the caption takes, or 0.
  let captionGap = $derived.by(() => {
    if (!cfg.label) return 0;
    const half = String(cfg.label).length * labelSize * 0.45 + 4;
    return (Math.asin(Math.min(1, half / (ring.r + 8))) * 180) / Math.PI;
  });
  // The value thrown: a hand's as it let go, or the Recall demo's hand's.
  let thrownNow = $derived.by(() => {
    if (!fxLive || !motion.valueThrown) return null;
    if (recall && recall.sinceLetGo >= 0) {
      const t = thrownAt(recall.sinceLetGo);
      return t ? { ...t, text: valueText(recall.to) } : null;
    }
    if (!thrown) return null;
    const t = thrownAt(now - thrown.at);
    return t ? { ...t, text: thrown.text } : null;
  });
</script>

<!-- data-mc-*: the Demo turning it, a hand holding it, for the checks to read. -->
<svg class="macro" data-drawn={value.toFixed(4)} data-mc-demo={demoPlaying ? motion.demo : ''} data-mc-held={dragging === true ? '1' : '0'} width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}>
  <defs>
    <radialGradient id={`${svgId}-face`} cx="50%" cy="36%" r="72%">
      <stop offset="0" stop-color="rgba(255,255,255,0.14)" />
      <stop offset="1" stop-color="rgba(0,0,0,0.22)" />
    </radialGradient>
  </defs>

  <!-- Knob -->
  {#if ownKnob}
    <circle cx={geom.knobCX} cy={geom.knobCY} r={arcR + 4} fill="rgba(0,0,0,0.35)" />
    <path d={arcPath(arcR, 135, 405)} fill="none" stroke="rgba(255,255,255,0.12)" stroke-width="5" stroke-linecap="round" />
    {#if value > 0}
      <path d={arcPath(arcR, 135, angle)} fill="none" stroke={arcCss} stroke-width="5" stroke-linecap="round" />
    {/if}
    <circle cx={geom.knobCX} cy={geom.knobCY} r={geom.knobR} fill={knobCss} stroke="rgba(0,0,0,0.6)" stroke-width="1" />
    <circle cx={geom.knobCX} cy={geom.knobCY} r={geom.knobR} fill={`url(#${svgId}-face)`} />
    <line x1={geom.knobCX} y1={geom.knobCY} x2={pointer[0]} y2={pointer[1]} stroke={handOn ? 'rgba(255,255,255,1)' : tone('rgba(240,240,245,0.92)')} stroke-width="3" stroke-linecap="round" />
  {/if}

  <!-- Knob readout / label -->
  {#if cfg.showValues !== false}
    <text x={geom.knobCX} y={geom.knobCY + geom.knobR + 15} font-size={Math.max(12, geom.knobR * 0.42)} fill={tone('rgba(240,240,245,0.95)')} text-anchor="middle" style="font-variant-numeric:tabular-nums;font-weight:700">{Math.round(readValue * 100)}</text>
  {/if}
  {#if cfg.label}
    <text x={geom.knobCX} y={geom.knobCY - geom.knobR - 7} font-size={labelSize} fill={labelCss} text-anchor="middle" style="letter-spacing:.12em;text-transform:uppercase" opacity="0.85">{cfg.label}</text>
  {/if}

  <!-- Lanes -->
  <defs>
    {#each laneRows as row (row.i)}
      <clipPath id={`${svgId}-label-${row.i}`}><rect x={geom.lanesX0} y={row.y} width={row.labelW} height={row.rowH} /></clipPath>
    {/each}
  </defs>
  {#each laneRows as row (row.i)}
    {@const cy = row.y + row.rowH / 2}
    <text x={geom.lanesX0} y={cy} font-size={labelSize} clip-path={`url(#${svgId}-label-${row.i})`}
          fill={row.s.enabled ? tone('rgba(220,220,228,1)') : tone('rgba(150,150,160,0.5)')} dominant-baseline="middle" style="letter-spacing:.01em">{row.s.label}</text>
    <rect x={row.trackX} y={cy - 4} width={row.trackW} height="8" rx="4" fill={trackCss} />
    <!-- value-scale divisions (vertical; same generator as the sliders' ticks) -->
    {#each divs.minor as dv (`mn${row.i}_${dv.key}`)}
      <line x1={row.trackX + dv.normalized * row.trackW} y1={cy - 5} x2={row.trackX + dv.normalized * row.trackW} y2={cy + 5} stroke="rgba(255,255,255,0.5)" stroke-width="1" opacity="0.14" />
    {/each}
    {#each divs.major as dv (`mj${row.i}_${dv.key}`)}
      <line x1={row.trackX + dv.normalized * row.trackW} y1={cy - 6} x2={row.trackX + dv.normalized * row.trackW} y2={cy + 6} stroke="rgba(255,255,255,0.5)" stroke-width="1" opacity="0.28" />
    {/each}
    <rect x={row.trackX} y={cy - 4} width={Math.max(0, row.val * row.trackW)} height="8" rx="4" fill={row.colour} opacity={row.s.enabled ? 1 : 0.4} />
    {#if row.valW > 0}
      <text x={geom.lanesX0 + geom.lanesW} y={cy} font-size={Math.max(8, labelSize - 1)} fill={tone('rgba(232,232,238,1)')} text-anchor="end" dominant-baseline="middle" style="font-variant-numeric:tabular-nums">{Math.round(row.realVal * 100)}%</text>
    {/if}
  {/each}

  {#if shows}
    <g class="mcm">
      {#if motion.ringGlow && value > 0.005}
        <!-- A glow along the ring, as bright as the turn is far. -->
        <path class="mcm-glow-wide" d={ringPath(ring.r, 135, macroKnobAngle(value))} fill="none" stroke={arcCss} stroke-width="16" stroke-linecap="round" opacity={(0.1 * glowOf(value)).toFixed(3)} />
        <path class="mcm-glow" d={ringPath(ring.r, 135, macroKnobAngle(value))} fill="none" stroke={arcCss} stroke-width="8" stroke-linecap="round" opacity={(0.3 * glowOf(value)).toFixed(3)} />
      {/if}
      {#if motion.ringTicks}
        {#each ringTicks(value) as tk, k (k)}
          {#if !captionGap || Math.abs(135 + tk.v * 270 - 270) > captionGap}
          {@const a = polar(ring.cx, ring.cy, ring.r + 5, 135 + tk.v * 270)}
          {@const b = polar(ring.cx, ring.cy, ring.r + (k % 5 === 0 ? 10 : 8), 135 + tk.v * 270)}
          <line class="mcm-tick" data-lit={tk.lit ? '1' : '0'} x1={a[0]} y1={a[1]} x2={b[0]} y2={b[1]} stroke={tk.lit ? arcCss : 'rgba(255,255,255,0.22)'} stroke-width="2" stroke-linecap="round" />
          {/if}
        {/each}
      {/if}
      {#if fxLive && motion.turnTrail}
        {#each trailSegments(history, now) as sg, k (k)}
          <path class="mcm-trail" d={ringPath(ring.r, macroKnobAngle(sg.a), macroKnobAngle(sg.b))} fill="none" stroke={tone('rgba(255,255,255,1)')} stroke-width="4" stroke-linecap="round" opacity={sg.alpha.toFixed(3)} />
        {/each}
      {/if}

      {#each laneRows as row (`m${row.i}`)}
        {@const cy = row.y + row.rowH / 2}
        {@const move = laneMoves[row.i]}
        {@const busy = fxLive && move ? activityAt(now - move.at) : 0}
        {#if motion.wires}
          {@const a = { x: ring.cx + ring.r + 3, y: ring.cy }}
          {@const b = { x: geom.lanesX0 - 3, y: cy }}
          {@const mx = (a.x + b.x) / 2}
          <path class="mcm-wire" d={`M ${a.x.toFixed(1)} ${a.y.toFixed(1)} C ${mx.toFixed(1)} ${a.y.toFixed(1)}, ${mx.toFixed(1)} ${b.y.toFixed(1)}, ${b.x.toFixed(1)} ${b.y.toFixed(1)}`}
                fill="none" stroke={row.colour} stroke-width={(1.2 + busy).toFixed(2)} opacity={(row.s.enabled ? 0.18 + 0.62 * busy : 0.08).toFixed(3)} />
          {#if busy > 0.02 && row.s.enabled}
            {@const p = wirePoint(a, b, (now / 600) % 1)}
            <circle class="mcm-wire-dot" cx={p.x} cy={p.y} r="2.5" fill={row.colour} opacity={busy.toFixed(3)} />
          {/if}
        {/if}
        {#if motion.reach && row.s.enabled}
          {@const rc = reachOf(row.s)}
          <!-- All the lane can reach as the knob goes from one end to the other. -->
          <rect class="mcm-reach" x={row.trackX + rc.lo * row.trackW} y={cy - 6} width={Math.max(1, (rc.hi - rc.lo) * row.trackW)} height="12" rx="6" fill="none" stroke={row.colour} stroke-width="1" stroke-dasharray="2 2" opacity="0.6" />
        {/if}
        {#if motion.curveDot && row.s.enabled}
          <!-- The curve the lane follows, the knob along it and the lane up it, and where it is. -->
          {@const pts = curvePoints(row.s)}
          {@const y0 = row.y + 2}
          {@const h = Math.max(2, row.rowH - 4)}
          <polyline class="mcm-curve" points={pts.map((p) => `${(row.trackX + p.x * row.trackW).toFixed(1)},${(y0 + (1 - p.y) * h).toFixed(1)}`).join(' ')} fill="none" stroke={row.colour} stroke-width="1.2" opacity="0.55" />
          <circle class="mcm-curve-dot" cx={row.trackX + value * row.trackW} cy={y0 + (1 - row.val) * h} r="3" fill={row.colour} stroke="rgba(0,0,0,0.5)" stroke-width="1" />
        {/if}
        {#if fxLive && motion.laneFlow && busy > 0.02 && row.val * row.trackW > 14}
          {@const fillW = row.val * row.trackW}
          <rect class="mcm-flow" x={row.trackX + flowAt(now, move.dir) * (fillW - 12)} y={cy - 3} width="12" height="6" rx="3" fill={tone('rgba(255,255,255,1)')} opacity={(0.6 * busy).toFixed(3)} />
        {/if}
        {#if motion.reverseMarks && row.s.depth < 0 && row.s.enabled}
          <!-- A lane that goes the other way: chevrons pointing back, running back as the knob turns. -->
          {@const shift = busy > 0.02 ? chevronShift(now) * 14 : 0}
          {#each Array.from({ length: Math.max(0, Math.floor((row.trackW - 8) / 14)) }) as _, k (k)}
            {@const x = row.trackX + 6 + k * 14 + shift}
            {#if x + 4 < row.trackX + row.trackW}
              <polyline class="mcm-chevron" points={`${(x + 3).toFixed(1)},${(cy - 3).toFixed(1)} ${x.toFixed(1)},${cy.toFixed(1)} ${(x + 3).toFixed(1)},${(cy + 3).toFixed(1)}`} fill="none" stroke={tone('rgba(255,255,255,1)')} stroke-width="1.2" opacity={(0.35 + 0.4 * busy).toFixed(3)} />
            {/if}
          {/each}
        {/if}
        {#if fxLive && motion.endFlash && Number.isFinite(laneEnds[row.i])}
          {@const f = flashAt(now - laneEnds[row.i])}
          {#if f > 0.01}
            <rect class="mcm-end" x={row.trackX - 2} y={cy - 6} width={row.trackW + 4} height="12" rx="6" fill={row.colour} opacity={(0.55 * f).toFixed(3)} />
          {/if}
        {/if}
      {/each}

      {#if thrownNow}
        <text class="mcm-thrown" x={ring.cx} y={(ring.cy - ring.r - 12 + thrownNow.dy).toFixed(2)} font-size={Math.max(12, labelSize + 3)} fill={tone('rgba(255,255,255,1)')} text-anchor="middle"
              opacity={thrownNow.a.toFixed(3)} style="font-weight:700;font-variant-numeric:tabular-nums;paint-order:stroke" stroke="rgba(0,0,0,0.55)" stroke-width="3">{thrownNow.text}</text>
      {/if}
    </g>
  {/if}
</svg>

<style>
  .macro { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
</style>
