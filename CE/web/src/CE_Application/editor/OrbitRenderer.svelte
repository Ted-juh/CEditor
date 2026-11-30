<script>
  // Orbit Modulator — a spatial poly-LFO. Satellites orbit a centre; each emits a
  // live 0..1 value from its position (fan-out, one port each). Renders faint
  // orbit rings, spokes, comet trails and the glowing satellites. Visual only —
  // the animation clock and satellite drag are driven by the preview surface,
  // which shares orbitLayout geometry (pad = 10). Live clock arrives via
  // Orbit.__phase; a dragged satellite index via Orbit.__drag.
  //
  // Its motion (utils/orbitMotion.js; the Components showcase's Orbit), drawn here and never sent: each
  // satellite's ring lit behind it, the ring flashing as it comes round, the hub pulsing once a cycle,
  // ticks round the edge lit as satellites pass; a meter for each satellite (what it sends), a spark at
  // the top of its swing, its shadow on the axis its output is read from, a scope of the outputs; lines
  // between satellites by how close they are, a flash where two line up; and a Demo that moves a
  // satellite to a new orbit at a time by a hand drawn as one, or speeds the whole orbit up and down, in
  // Preview only (`__testSignals`: never in a plug-in), a hand dragging a satellite taking it over. Only in
  // Preview and the player (`live`), all of it in one group (`obm`).
  import { onDestroy, untrack } from 'svelte';
  import {
    orbitMotionOf, dragDemoAt, speedPhaseAt, demoPlays, lapped, flashAt, hubPulseAt, arcOf, ticksUnder, isPeak, sparkAt,
    outputOf, pushScope, linkOf, lineUps, LAP_MS, SPARK_MS, LINEUP_MS, TICK_MS, EDGE_TICKS, SCOPE_MS,
  } from '../utils/orbitMotion.js';
  import {
    orbitConfig, orbitPhase, orbitNodes, orbitGeometry, nodeToPx, nodeOutput, nodePos,
  } from '../utils/orbitLayout.js';

  let { control = null, width = 0, height = 0, series = null, live = false } = $props();

  const PAD = 10;
  const TRAIL_STEPS = 14;      // comet-trail samples
  const TRAIL_SPAN = 0.16;     // fraction of a cycle the trail spans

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
  const NODE_PALETTE = ['rgba(57,217,138,1)', 'rgba(91,155,213,1)', 'rgba(242,153,74,1)', 'rgba(155,138,255,1)', 'rgba(242,201,76,1)', 'rgba(235,87,87,1)'];
  // The set's series of voices (series.one to series.alert, models/instrumentDesigns.js), in
  // this control's own order. Graphite's series is the palette above, so a panel that never
  // chose a set is unchanged.
  const SERIES_ORDER = [1, 3, 5, 4, 2, 6];
  let palette = $derived(Array.isArray(series) && series.length >= 6 ? SERIES_ORDER.map((n, i) => css(series[n - 1], NODE_PALETTE[i])) : NODE_PALETTE);

  let cfg = $derived(orbitConfig(control));
  let realPhase = $derived(orbitPhase(control));
  let geom = $derived(orbitGeometry(width, height, PAD));
  let realNodes = $derived(orbitNodes(control));
  let dragIndex = $derived(cfg.__drag !== undefined && cfg.__drag !== null ? n(cfg.__drag, -1) : -1);

  // --- Motion ------------------------------------------------------------------------------------------
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);
  let motion = $derived(orbitMotionOf(cfg));
  let shows = $derived(live);                                   // information: the meters, the shadows, the links
  let fxLive = $derived(live && !prefersReducedMotion());       // motion
  let demoOn = $derived(fxLive && motion.demo !== 'off' && cfg.__testSignals !== false);
  // A hand on a satellite, or on the orbit while its Demo plays (the surface's `__held`).
  let held = $derived(dragIndex >= 0 || cfg.__held === true);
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

  const demoSince = nowMs();
  let releasedAt = $state(-1);
  let wasHeld = false;
  $effect(() => {
    const h = held;
    untrack(() => {
      if (wasHeld && !h) { releasedAt = nowMs(); kick(16); }
      wasHeld = h;
    });
  });
  let demoPlaying = $derived(demoOn && demoPlays(now, releasedAt, held));
  let drag = $derived(demoPlaying && motion.demo === 'drag' ? dragDemoAt(now - demoSince, realNodes) : null);
  let phase = $derived(demoPlaying && motion.demo === 'speed' ? speedPhaseAt(now - demoSince, n(cfg.rate, 0.25)) : realPhase);
  let nodes = $derived(drag ? drag.nodes : realNodes);
  let handIndex = $derived(drag ? drag.holding : dragIndex);

  // The orbit as it goes: laps, peaks, line-ups, the ticks under the satellites, the scope.
  let lapAt = $state.raw([]);               // per satellite, when it last came round
  let sparks = $state.raw([]);              // { i, x, y, at }
  let lineAt = $state.raw(new Map());       // 'i:j' -> when they lined up
  let tickAt = $state.raw([]);              // per edge tick, when a satellite last passed it
  let scope = $state.raw([]);
  let lastPhase = untrack(() => phase);
  let lastOuts = [];
  let lastLines = new Set();
  $effect(() => {
    const p = phase;
    const list = nodes;
    untrack(() => {
      if (!live) { lastPhase = p; return; }
      // Stamped by the time now, not the drawing's clock: that runs only while something asks it to, and
      // a lap or a peak may come long after it last did. (Never written here: in a Demo the phase and the
      // satellites are worked out from it, so writing it would run this again, and again.)
      const t = nowMs();
      const outs = list.map((node) => outputOf(node, p));
      if (fxLive && motion.lapFlash) {
        let next = null;
        list.forEach((node, i) => { if (node.enabled && lapped(lastPhase, p, node.ratio)) { next = next ?? lapAt.slice(); next[i] = t; } });
        if (next) { lapAt = next; kick(LAP_MS); }
      }
      if (fxLive && motion.peakSpark) {
        const fresh = [];
        list.forEach((node, i) => {
          const h = lastOuts[i];
          if (h && isPeak(h[0], h[1], outs[i])) { const q = nodeToPx(node, lastPhase, geom); fresh.push({ i, x: q.px, y: q.py, at: t }); }
        });
        if (fresh.length) { sparks = [...sparks.filter((sp) => t - sp.at < SPARK_MS), ...fresh].slice(-12); kick(SPARK_MS); }
      }
      lastOuts = outs.map((v, i) => [lastOuts[i]?.[1] ?? v, v]);
      if (fxLive && motion.lineUp) {
        const lined = new Set(lineUps(list, p));
        let next = null;
        for (const key of lined) if (!lastLines.has(key)) { next = next ?? new Map(lineAt); next.set(key, t); }
        if (next) { lineAt = next; kick(LINEUP_MS); }
        lastLines = lined;
      }
      if (fxLive && motion.edgeTicks) {
        const next = tickAt.slice();
        for (const k of ticksUnder(list, p)) next[k] = t;
        tickAt = next;
        kick(TICK_MS);
      }
      if (motion.scope) scope = pushScope(scope, t, outs);
      lastPhase = p;
    });
  });
  // The lit stretch of a satellite's ring, as an SVG arc.
  function arcPath(r, fromDeg, toDeg) {
    const pt = (deg) => [geom.cx + r * Math.cos((deg * Math.PI) / 180), geom.cy - r * Math.sin((deg * Math.PI) / 180)];
    const [ax, ay] = pt(fromDeg);
    const [bx, by] = pt(toDeg);
    const sweep = toDeg > fromDeg ? 0 : 1;
    return `M ${ax.toFixed(1)} ${ay.toFixed(1)} A ${r.toFixed(1)} ${r.toFixed(1)} 0 0 ${sweep} ${bx.toFixed(1)} ${by.toFixed(1)}`;
  }
  // Moving: the preview's ticker is driving it (it injects __phase; the editor's canvas does not).
  // While it moves it is a compositing layer of its own, so each frame re-rasters this drawing alone
  // rather than the patch of panel beneath it as well.
  let moving = $derived(cfg.running !== false && cfg.__phase !== undefined);

  let ringCss = $derived(css(cfg.ringColour, 'rgba(42,107,168,0.2)'));
  let centreCss = $derived(css(cfg.centreColour, 'rgba(58,58,68,1)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));
  let labelSize = $derived(Math.max(7, Math.min(n(font?.size, 10), 12)));

  // Per-satellite geometry: live px, colour, output value, spoke, comet trail.
  let sats = $derived.by(() => nodes.map((s, i) => {
    const colour = s.colour ? css(s.colour) : palette[i % palette.length];
    const here = nodeToPx(s, phase, geom);
    const out = s.enabled ? nodeOutput(s, phase) : 0;
    const r = 4 + out * 6;                        // radius grows with output
    let trail = [];
    if (cfg.showTrails !== false && s.enabled) {
      for (let k = 1; k <= TRAIL_STEPS; k += 1) {
        const p = nodeToPx(s, phase - (TRAIL_SPAN * k) / TRAIL_STEPS, geom);
        trail.push({ px: p.px, py: p.py, o: (1 - k / TRAIL_STEPS) * 0.5 });
      }
    }
    return { i, s, colour, here, out, r, trail, ringR: s.radius * geom.maxR };
  }));
</script>

<!-- data-ob-*: the Demo moving it, a hand on a satellite, for the checks to read. -->
<svg class="orbit" class:moving data-ob-demo={demoPlaying ? motion.demo : ''} data-ob-held={held ? '1' : '0'} width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}>
  <!-- Orbit rings -->
  {#if cfg.showRings !== false}
    {#each sats as sat (sat.i)}
      {#if sat.s.enabled}
        <circle cx={geom.cx} cy={geom.cy} r={sat.ringR} fill="none" stroke={ringCss} stroke-width="1" stroke-dasharray="2 4" />
      {/if}
    {/each}
  {/if}

  <!-- Centre hub -->
  <circle cx={geom.cx} cy={geom.cy} r="3.5" fill={centreCss} />
  <circle cx={geom.cx} cy={geom.cy} r="7" fill="none" stroke={centreCss} stroke-width="1" stroke-opacity="0.5" />

  {#each sats as sat (sat.i)}
    <!-- Spoke -->
    {#if cfg.showSpokes !== false && sat.s.enabled}
      <line x1={geom.cx} y1={geom.cy} x2={sat.here.px} y2={sat.here.py} stroke={sat.colour} stroke-width="1" stroke-opacity="0.28" />
    {/if}
    <!-- Comet trail -->
    {#each sat.trail as t, k (k)}
      <circle cx={t.px} cy={t.py} r={Math.max(1, sat.r * (0.35 + 0.4 * t.o))} fill={sat.colour} fill-opacity={t.o} />
    {/each}
  {/each}

  {#each sats as sat (sat.i)}
    <!-- Satellite: glow halo + body + specular -->
    {#if sat.s.enabled}
      <circle cx={sat.here.px} cy={sat.here.py} r={sat.r + 5} fill={sat.colour} fill-opacity={0.16 + sat.out * 0.22} />
      <circle cx={sat.here.px} cy={sat.here.py} r={sat.r} fill={sat.colour}
              stroke={handIndex === sat.i ? 'rgba(255,255,255,1)' : 'rgba(0,0,0,0.5)'} stroke-width={handIndex === sat.i ? 2 : 1} />
      <circle cx={sat.here.px - sat.r * 0.3} cy={sat.here.py - sat.r * 0.3} r={Math.max(1, sat.r * 0.3)} fill="rgba(255,255,255,0.85)" />
    {:else}
      <circle cx={sat.here.px} cy={sat.here.py} r="4" fill="none" stroke={sat.colour} stroke-width="1" stroke-opacity="0.4" stroke-dasharray="2 2" />
    {/if}
    <!-- Optional value readout -->
    {#if cfg.showValues === true && sat.s.enabled}
      <text x={sat.here.px} y={sat.here.py - sat.r - 4} font-size={labelSize} fill={labelCss} text-anchor="middle"
            style="font-variant-numeric:tabular-nums" fill-opacity="0.9">{Math.round(sat.out * 100)}</text>
    {/if}
  {/each}
  {#if shows}
    <g class="obm">
      {#if fxLive && motion.pathArc}
        {#each sats as sat (`a${sat.i}`)}
          {#if sat.s.enabled}
            {@const arc = arcOf(sat.s, phase)}
            <path class="obm-arc" d={arcPath(sat.ringR, arc.from, arc.to)} fill="none" stroke={sat.colour} stroke-width="3" stroke-linecap="round" opacity="0.55" />
          {/if}
        {/each}
      {/if}
      {#if fxLive && motion.lapFlash}
        {#each sats as sat (`l${sat.i}`)}
          {@const f = flashAt(now - (lapAt[sat.i] ?? -1e9))}
          {#if f > 0.01}
            <circle class="obm-lap" cx={geom.cx} cy={geom.cy} r={sat.ringR} fill="none" stroke={sat.colour} stroke-width={(1 + 3 * f).toFixed(2)} opacity={f.toFixed(3)} />
          {/if}
        {/each}
      {/if}
      {#if fxLive && motion.hubPulse}
        {@const k = hubPulseAt(phase)}
        <circle class="obm-hub" cx={geom.cx} cy={geom.cy} r={(7 + 10 * k).toFixed(2)} fill={centreCss} opacity={(0.15 + 0.6 * k).toFixed(3)} />
      {/if}
      {#if motion.edgeTicks}
        {#each Array.from({ length: EDGE_TICKS }) as _, k (k)}
          {@const deg = (k * 360) / EDGE_TICKS}
          {@const f = fxLive ? flashAt(now - (tickAt[k] ?? -1e9), TICK_MS) : 0}
          {@const r0 = geom.maxR + 2}
          <line class="obm-tick" data-lit={f > 0.2 ? '1' : '0'} x1={geom.cx + r0 * Math.cos((deg * Math.PI) / 180)} y1={geom.cy - r0 * Math.sin((deg * Math.PI) / 180)}
                x2={geom.cx + (r0 + 5) * Math.cos((deg * Math.PI) / 180)} y2={geom.cy - (r0 + 5) * Math.sin((deg * Math.PI) / 180)}
                stroke={f > 0.02 ? labelCss : ringCss} stroke-width="1.6" opacity={(0.35 + 0.65 * f).toFixed(3)} />
        {/each}
      {/if}
      {#if motion.links}
        {#each sats as a (`k${a.i}`)}
          {#each sats.filter((b) => b.i > a.i && a.s.enabled && b.s.enabled) as b (`k${a.i}_${b.i}`)}
            {@const w = linkOf(nodePos(a.s, phase), nodePos(b.s, phase))}
            <line class="obm-link" x1={a.here.px} y1={a.here.py} x2={b.here.px} y2={b.here.py} stroke={labelCss} stroke-width={(0.6 + 1.6 * w).toFixed(2)} opacity={(0.08 + 0.6 * w * w).toFixed(3)} />
          {/each}
        {/each}
      {/if}
      {#if fxLive && motion.lineUp}
        {#each [...lineAt] as [key, at] (key)}
          {@const f = flashAt(now - at, LINEUP_MS)}
          {#if f > 0.01}
            {@const pair = key.split(':').map(Number)}
            {@const far = sats[pair[0]] && sats[pair[1]] ? (sats[pair[0]].ringR > sats[pair[1]].ringR ? sats[pair[0]] : sats[pair[1]]) : null}
            {#if far}
              <line class="obm-lineup" x1={geom.cx} y1={geom.cy} x2={far.here.px} y2={far.here.py} stroke="#ffffff" stroke-width="2" opacity={f.toFixed(3)} />
            {/if}
          {/if}
        {/each}
      {/if}
      {#if motion.shadow}
        <!-- Each satellite's shadow on the axis its output is read from: to the foot for x, to the side for y. -->
        {#each sats as sat (`h${sat.i}`)}
          {#if sat.s.enabled && sat.s.output !== 'radius'}
            {#if sat.s.output === 'x'}
              <line class="obm-shadow" x1={sat.here.px} y1={sat.here.py} x2={sat.here.px} y2={geom.cy + geom.maxR + 1} stroke={sat.colour} stroke-width="1" stroke-dasharray="2 3" opacity="0.6" />
              <circle class="obm-shadow-dot" cx={sat.here.px} cy={geom.cy + geom.maxR + 1} r="2.5" fill={sat.colour} />
            {:else}
              <line class="obm-shadow" x1={sat.here.px} y1={sat.here.py} x2={geom.cx + geom.maxR + 1} y2={sat.here.py} stroke={sat.colour} stroke-width="1" stroke-dasharray="2 3" opacity="0.6" />
              <circle class="obm-shadow-dot" cx={geom.cx + geom.maxR + 1} cy={sat.here.py} r="2.5" fill={sat.colour} />
            {/if}
          {/if}
        {/each}
      {/if}
      {#if motion.meters}
        <!-- What each satellite sends, as a meter along the left edge. -->
        {#each sats as sat, k (`m${sat.i}`)}
          {@const mh = Math.max(10, height - 16)}
          <rect class="obm-meter-track" x={4 + k * 6} y={8} width="4" height={mh} rx="2" fill="rgba(255,255,255,0.08)" />
          <rect class="obm-meter" x={4 + k * 6} y={8 + mh * (1 - sat.out)} width="4" height={mh * sat.out} rx="2" fill={sat.colour} opacity={sat.s.enabled ? 1 : 0.35} />
        {/each}
      {/if}
      {#if motion.scope && scope.length > 1}
        <!-- Each output over the last while, a trace along the foot, the newest at the right. -->
        {@const sx = width - 8}
        {@const latest = scope[scope.length - 1].t}
        {@const sw = Math.min(90, width * 0.36)}
        {@const sy = height - 6}
        {@const sh = Math.min(26, height * 0.18)}
        {#each sats as sat (`s${sat.i}`)}
          {#if sat.s.enabled}
            <polyline class="obm-scope" points={scope.map((h) => `${(sx - ((latest - h.t) / SCOPE_MS) * sw).toFixed(1)},${(sy - (h.v[sat.i] ?? 0) * sh).toFixed(1)}`).join(' ')}
                      fill="none" stroke={sat.colour} stroke-width="1.2" opacity="0.85" />
          {/if}
        {/each}
      {/if}
      {#if fxLive && motion.peakSpark}
        {#each sparks as sp (`${sp.i}_${sp.at}`)}
          {@const k = sparkAt(now - sp.at)}
          {#if k}
            <circle class="obm-spark" cx={sp.x} cy={sp.y} r={k.r.toFixed(2)} fill="none" stroke={sats[sp.i]?.colour ?? labelCss} stroke-width="2" opacity={k.a.toFixed(3)} />
          {/if}
        {/each}
      {/if}
    </g>
  {/if}
</svg>

<style>
  .orbit { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
  .orbit.moving { will-change: transform; }
</style>
