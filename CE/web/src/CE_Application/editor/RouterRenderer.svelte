<script>
  // Expression Router — a source chip + live input bar, a drawable transfer curve
  // (dead-zone shaded, editable nodes, live input→output crosshair) and the
  // destination lanes it fans to. Visual only; the curve-node drag + the live
  // input are driven by the preview surface, which shares routerLayout geometry.
  // Live input arrives via Router.__input, a dragged node index via Router.__drag.
  //
  // Its motion (utils/routerMotion.js; the Components showcase's Router), drawn here and never sent: the
  // input's last two seconds across its bar, the source's lamp flaring, its value as a controller sends
  // it; the output's path along the curve, the curve lit up to the input, a node flashing as the input
  // passes it; wires from the output to the lanes, each lane's peak held, each lane glowing; and a Demo
  // that moves the input drawn by itself, a hand on a node or a real controller taking it over. Only in
  // Preview and the player (`live`), in one group (`rtm`) and in the curve's (`rtm-curve`).
  import { onDestroy, untrack } from 'svelte';
  import {
    HISTORY_MS, TRACE_MS, FLASH_MS, LAMP_MS, PEAK_HOLD_MS, routerMotionOf, sweepAt, breathAt, demoPlays, pushHistory, midiValue,
    flashAt, pushTrace, nodesCrossed, nextPeak, peakShown, wireLightAt,
  } from '../utils/routerMotion.js';
  import { envValueAt } from '../utils/envelopeLayout.js';
  import {
    routerConfig, routerInput, routerCurvePoints, routerCurveValue, routerDests,
    routerSourceDisplay,
    routerDestValue, routerGeometry, routerNodeToPx, routerCrosshairPx,
    shapeInput,
  } from '../utils/routerLayout.js';
  import { envPath } from '../utils/envelopeLayout.js';
  // Reuse the SAME major/minor tick generator the sliders use for value divisions.
  import { buildSliderTickStops } from '../utils/sliderGeometry.js';

  let { control = null, width = 0, height = 0, tone = (colour) => colour, live = false } = $props();

  const PAD = 8;
  const HEADER = 26;   // source chip / input bar row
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
  const DEST_PALETTE = ['rgba(57,217,138,1)', 'rgba(91,155,213,1)', 'rgba(155,138,255,1)', 'rgba(242,153,74,1)', 'rgba(242,201,76,1)', 'rgba(235,87,87,1)'];

  let cfg = $derived(routerConfig(control));

  // --- Motion ------------------------------------------------------------------------------------------
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);
  let motion = $derived(routerMotionOf(cfg));
  let shows = $derived(live);                                   // information: the value, the glow, the peaks
  let fxLive = $derived(live && !prefersReducedMotion());       // motion
  let demoOn = $derived(fxLive && motion.demo !== 'off' && cfg.__testSignals !== false);
  // A hand on a curve node, or a real controller driving it, takes the Demo over.
  let held = $derived((cfg.__drag !== undefined && cfg.__drag !== null && n(cfg.__drag, -1) >= 0) || cfg.__live === true);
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
  const demoStart = untrack(() => routerInput(control));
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
  let demoInput = $derived(!demoPlaying ? null : motion.demo === 'sweep' ? sweepAt(now - demoSince, demoStart) : breathAt(now - demoSince));
  // The router as drawn: its input where the Demo has it.
  let drawnControl = $derived(demoInput === null ? control : { ...control, _children: { ...control._children, Router: { ...cfg, __input: demoInput } } });

  let input = $derived(routerInput(drawnControl));
  // Is a real controller driving this, or is the bar showing the design-time
  // test value? A silent mod wheel and a working one parked at 50% look
  // identical without saying so.
  let isLive = $derived(cfg.__live === true);
  let points = $derived(routerCurvePoints(control));
  let dests = $derived(routerDests(control));
  let curveOut = $derived(routerCurveValue(drawnControl));
  let dragIndex = $derived(cfg.__drag !== undefined && cfg.__drag !== null ? n(cfg.__drag, -1) : -1);

  let curveCss = $derived(css(cfg.curveColour, 'rgba(57,217,138,1)'));
  let inputCss = $derived(css(cfg.inputColour, 'rgba(242,201,76,1)'));
  let fieldCss = $derived(css(cfg.fieldColour, 'rgba(10,10,15,1)'));
  let gridCss = $derived(css(cfg.gridColour, 'rgba(255,255,255,0.09)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));
  let labelSize = $derived(Math.max(8, Math.min(n(font?.size, 11), 12)));

  // Value-scale divisions (vertical ticks on each destination meter), shared gen.
  let divs = $derived(cfg.showDivisions === true
    ? buildSliderTickStops({ majorTickCount: n(cfg.majorTickCount, 5), minorTickCount: n(cfg.minorTickCount, 0) })
    : { major: [], minor: [] });

  // Split the body: transfer curve on the left, destination lanes on the right.
  let bodyY = $derived(PAD + HEADER);
  let bodyH = $derived(Math.max(20, height - bodyY - PAD));
  let curveW = $derived(Math.round((width - PAD * 2) * 0.52));
  let curveGeom = $derived(routerGeometry(curveW + PAD * 2, bodyH + PAD * 2, PAD));
  // Shift the curve geometry into place (it's computed from 0; offset by bodyY-PAD).
  let gy = $derived(bodyY - PAD);

  let cross = $derived(routerCrosshairPx(drawnControl, curveGeom));
  let curveD = $derived(points.length >= 2 ? envPath(points, curveGeom) : '');
  let dzX = $derived(routerNodeToPx({ x: n(cfg.deadzone, 0), y: 0 }, curveGeom).px);

  // Destination lane rows on the right.
  let lanesX = $derived(PAD + curveW + 14);
  let lanesW = $derived(Math.max(30, width - PAD - lanesX));
  let laneRows = $derived.by(() => {
    const rowH = Math.min(28, bodyH / Math.max(1, dests.length));
    const totalH = rowH * dests.length;
    const y0 = bodyY + (bodyH - totalH) / 2;
    return dests.map((d, i) => ({
      i, d,
      y: y0 + i * rowH, rowH,
      val: d.enabled ? routerDestValue(curveOut, d) : d.min,
      colour: d.colour ? css(d.colour) : DEST_PALETTE[i % DEST_PALETTE.length],
    }));
  });
  let inBarW = $derived(Math.max(24, (width - PAD * 2) * 0.42));
  let inBarX = $derived(width - PAD - inBarW);

  // The input as it goes: its history, the lamp; the output's path and the nodes it passes; the peaks.
  let history = $state.raw([]);
  let trace = $state.raw([]);
  let lampAt = $state(-1);
  let nodeAt = $state.raw({});            // node index → when the input passed it
  let peaks = $state.raw([]);
  let lastIn = null;
  let lastShaped = null;
  $effect(() => {
    const v = input;
    const c = cross;
    const rows = laneRows;
    untrack(() => {
      if (!fxLive) { lastIn = v; lastShaped = c.shaped; return; }
      const t = nowMs();
      const moved = lastIn !== null && Math.abs(v - lastIn) > 0.002;
      if (motion.inputHistory) { history = pushHistory(history, t, v); kick(HISTORY_MS); }
      if ((motion.sourceLamp || motion.laneWires) && moved) { lampAt = t; kick(LAMP_MS); }
      if (motion.curveTrace) { trace = pushTrace(trace, t, c.shaped, c.out); kick(TRACE_MS); }
      if (motion.nodeFlash && lastShaped !== null) {
        const crossed = nodesCrossed(points, lastShaped, c.shaped);
        if (crossed.length) { const next = { ...nodeAt }; for (const i of crossed) next[i] = t; nodeAt = next; kick(FLASH_MS); }
      }
      if (motion.peakHold) { peaks = rows.map((row, i) => nextPeak(peaks[i], row.val, t)); kick(PEAK_HOLD_MS + 2000); }
      lastIn = v;
      lastShaped = c.shaped;
    });
  });
  // The curve up to where the input is, sampled, for its light.
  let glowD = $derived.by(() => {
    if (!(shows && motion.curveGlow) || points.length < 2 || cross.shaped <= 0) return '';
    const k = 32;
    let d = '';
    for (let j = 0; j <= k; j += 1) {
      const x = (cross.shaped * j) / k;
      const q = routerNodeToPx({ x, y: envValueAt(points, x) }, curveGeom);
      d += `${j ? 'L' : 'M'} ${q.px.toFixed(2)} ${q.py.toFixed(2)} `;
    }
    return d.trim();
  });
  let historyD = $derived.by(() => {
    if (!(fxLive && motion.inputHistory) || history.length < 2) return '';
    return history.map((h, j) => `${j ? 'L' : 'M'} ${(inBarX + inBarW * (1 - (now - h.t) / HISTORY_MS)).toFixed(2)} ${(PAD + 16 - 12 * h.v).toFixed(2)}`).join(' ');
  });
</script>

<!-- data-rt-*: the Demo moving the input, a hand or a controller on it, for the checks to read. -->
<svg class="router" data-rt-demo={demoPlaying ? motion.demo : ''} data-rt-held={held ? '1' : '0'} width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}>
  <!-- Header: source chip + live input bar -->
  <rect x={PAD} y={PAD} width={Math.min(140, (width - PAD * 2) * 0.5)} height="20" rx="10" fill={tone('rgba(23,23,32,1)')} stroke={tone('rgba(58,58,72,1)')} />
  <circle cx={PAD + 12} cy={PAD + 10} r="4" fill={inputCss} opacity={isLive ? 1 : 0.45} />
  <text x={PAD + 21} y={PAD + 14} font-size={labelSize} fill={labelCss}>{routerSourceDisplay(control)}</text>
  <rect x={inBarX} y={PAD + 2} width={inBarW} height="16" rx="8" fill={tone('rgba(10,10,15,1)')} stroke={tone('rgba(32,32,42,1)')} />
  <rect x={inBarX} y={PAD + 2} width={Math.max(0, input * inBarW)} height="16" rx="8" fill={inputCss} opacity={isLive ? 0.75 : 0.4} />
  <!-- LIVE when hardware is driving it; TEST when the bar is the design value -->
  {#if inBarW >= 54}
    <!-- A dark halo keeps the badge legible where the input bar has filled
         underneath it, which it does whenever the controller is near the top. -->
    <text x={inBarX + inBarW - 6} y={PAD + 14} font-size="8" text-anchor="end"
          fill={isLive ? inputCss : labelCss} opacity={isLive ? 1 : 0.7} style="font-weight:700"
          stroke={tone('rgba(8,8,12,0.9)')} stroke-width="2.5" paint-order="stroke">
      {isLive ? 'LIVE' : 'TEST'}
    </text>
  {/if}

  <!-- Transfer curve -->
  <g transform={`translate(0 ${gy})`}>
    <rect x={curveGeom.x0} y={curveGeom.y0} width={curveGeom.w} height={curveGeom.h} rx="6" fill={fieldCss} stroke={tone('rgba(32,32,42,1)')} />
    {#if cfg.showGrid !== false}
      {#each [0.25, 0.5, 0.75] as g (g)}
        <line x1={curveGeom.x0 + curveGeom.w * g} y1={curveGeom.y0} x2={curveGeom.x0 + curveGeom.w * g} y2={curveGeom.y0 + curveGeom.h} stroke={gridCss} />
        <line x1={curveGeom.x0} y1={curveGeom.y0 + curveGeom.h * g} x2={curveGeom.x0 + curveGeom.w} y2={curveGeom.y0 + curveGeom.h * g} stroke={gridCss} />
      {/each}
    {/if}
    <!-- dead-zone shading -->
    {#if n(cfg.deadzone, 0) > 0}
      <rect x={curveGeom.x0} y={curveGeom.y0} width={Math.max(0, dzX - curveGeom.x0)} height={curveGeom.h} fill="rgba(235,87,87,0.09)" />
    {/if}
    <!-- live input → output crosshair -->
    <line x1={cross.ix} y1={curveGeom.y0} x2={cross.ix} y2={curveGeom.y0 + curveGeom.h} stroke={inputCss} stroke-width="1" opacity="0.5" />
    <line x1={curveGeom.x0} y1={cross.oy} x2={curveGeom.x0 + curveGeom.w} y2={cross.oy} stroke={curveCss} stroke-width="1" opacity="0.4" />
    <!-- curve -->
    {#if curveD}
      <path d={curveD} fill="none" stroke={curveCss} stroke-width="2.5" stroke-linecap="round" stroke-linejoin="round" />
    {/if}
    <!-- editable nodes -->
    {#each points as p, i (p.id ?? i)}
      {@const q = routerNodeToPx(p, curveGeom)}
      <circle cx={q.px} cy={q.py} r={dragIndex === i ? 5.5 : 4} fill={dragIndex === i ? 'rgba(255,255,255,1)' : tone('rgba(240,240,245,0.9)')} stroke="rgba(0,0,0,0.5)" stroke-width="1" />
    {/each}
    {#if shows}
      <g class="rtm-curve">
        {#if glowD}
          <path class="rtm-glow" d={glowD} fill="none" stroke={curveCss} stroke-width="7" stroke-opacity="0.3" stroke-linecap="round" stroke-linejoin="round" />
        {/if}
        {#if fxLive && motion.curveTrace && trace.length > 1}
          {#each trace.slice(1) as h, k (h.t)}
            {@const a = routerNodeToPx(trace[k], curveGeom)}
            {@const b = routerNodeToPx(h, curveGeom)}
            <line class="rtm-trace" x1={a.px} y1={a.py} x2={b.px} y2={b.py} stroke={inputCss} stroke-width="3" stroke-linecap="round" stroke-opacity={(0.6 * Math.max(0, 1 - (now - h.t) / TRACE_MS)).toFixed(3)} />
          {/each}
        {/if}
        {#if fxLive && motion.nodeFlash}
          {#each points as p, i (p.id ?? i)}
            {@const f = flashAt(now - (nodeAt[i] ?? -1e9))}
            {#if f > 0}
              {@const q = routerNodeToPx(p, curveGeom)}
              <circle class="rtm-node-flash" cx={q.px} cy={q.py} r={(5 + 9 * (1 - f)).toFixed(2)} fill="none" stroke={curveCss} stroke-width="2" stroke-opacity={f.toFixed(3)} />
            {/if}
          {/each}
        {/if}
      </g>
    {/if}
    <!-- live output dot -->
    <circle class="rt-dot" cx={cross.ix} cy={cross.oy} r="4.5" fill={inputCss} stroke={tone('rgba(10,10,15,1)')} stroke-width="1.5" />
  </g>

  <!-- Destination lanes -->
  {#each laneRows as row (row.i)}
    {@const cy = row.y + row.rowH / 2}
    {@const trackX = lanesX + 4}
    {@const trackW = Math.max(8, lanesW - 8 - 34)}
    <text x={lanesX + 4} y={cy - 5} font-size={labelSize} fill={row.d.enabled ? tone('rgba(220,220,228,1)') : tone('rgba(150,150,160,0.5)')}>{row.d.label}</text>
    <rect x={trackX} y={cy + 1} width={trackW} height="7" rx="3.5" fill={tone('rgba(14,14,18,1)')} />
    <!-- value-scale divisions (vertical; same generator as the sliders' ticks) -->
    {#each divs.minor as dv (`mn${row.i}_${dv.key}`)}
      <line x1={trackX + dv.normalized * trackW} y1={cy - 0.5} x2={trackX + dv.normalized * trackW} y2={cy + 9.5} stroke="rgba(255,255,255,0.5)" stroke-width="1" opacity="0.14" />
    {/each}
    {#each divs.major as dv (`mj${row.i}_${dv.key}`)}
      <line x1={trackX + dv.normalized * trackW} y1={cy - 1.5} x2={trackX + dv.normalized * trackW} y2={cy + 10.5} stroke="rgba(255,255,255,0.5)" stroke-width="1" opacity="0.28" />
    {/each}
    <rect x={trackX} y={cy + 1} width={Math.max(0, row.val * trackW)} height="7" rx="3.5" fill={row.colour} opacity={row.d.enabled ? 1 : 0.4} />
    <text x={lanesX + lanesW} y={cy + 8} font-size={Math.max(8, labelSize - 1)} fill={tone('rgba(232,232,238,1)')} text-anchor="end" style="font-variant-numeric:tabular-nums">{Math.round(row.val * 100)}</text>
  {/each}

  {#if shows}
    <g class="rtm">
      {#if historyD}
        <path class="rtm-history" d={historyD} fill="none" stroke={tone('rgba(255,255,255,0.85)')} stroke-width="1.5" stroke-linejoin="round" />
      {/if}
      {#if fxLive && motion.sourceLamp}
        {@const f = flashAt(now - lampAt, LAMP_MS)}
        {#if f > 0}
          <circle class="rtm-lamp" cx={PAD + 12} cy={PAD + 10} r={(5 + 5 * f).toFixed(2)} fill={inputCss} fill-opacity={(0.55 * f).toFixed(3)} />
        {/if}
      {/if}
      {#if motion.inputValue}
        <text class="rtm-value" x={inBarX + 7} y={PAD + 14} font-size="9" fill={tone('rgba(245,245,248,1)')} style="font-weight:700;font-variant-numeric:tabular-nums"
              stroke={tone('rgba(8,8,12,0.9)')} stroke-width="2.5" paint-order="stroke">{midiValue(input)}</text>
      {/if}
      {#each laneRows as row (`l${row.i}`)}
        {@const cy = row.y + row.rowH / 2}
        {@const trackX = lanesX + 4}
        {@const trackW = Math.max(8, lanesW - 8 - 34)}
        {#if motion.laneGlow && row.d.enabled}
          <rect class="rtm-lane-glow" x={trackX - 2} y={cy - 2} width={Math.max(0, row.val * trackW + 4)} height="13" rx="6.5" fill={row.colour} fill-opacity={(0.12 + 0.3 * row.val).toFixed(3)} />
        {/if}
        {#if motion.laneWires && row.d.enabled}
          {@const x1 = cross.ix}
          {@const y1 = cross.oy + gy}
          {@const x2 = trackX - 2}
          {@const y2 = cy + 4.5}
          <line class="rtm-wire" {x1} {y1} {x2} {y2} stroke={row.colour} stroke-width="1" stroke-opacity="0.35" />
          {#if fxLive}
            {@const f = flashAt(now - lampAt, LAMP_MS)}
            {#if f > 0}
              {@const w = wireLightAt(now, row.i)}
              <circle class="rtm-wire-light" cx={x1 + (x2 - x1) * w} cy={y1 + (y2 - y1) * w} r="2.4" fill={row.colour} fill-opacity={f.toFixed(3)} />
            {/if}
          {/if}
        {/if}
        {#if fxLive && motion.peakHold && peaks[row.i]}
          {@const pv = peakShown(peaks[row.i], now)}
          <rect class="rtm-peak" x={(trackX + Math.max(row.val, pv) * trackW - 1).toFixed(2)} y={cy - 1} width="2" height="11" fill={tone('rgba(255,255,255,0.9)')} />
        {/if}
      {/each}
      {#if demoPlaying && motion.demo === 'sweep'}
        <!-- The Sweep demo's hand, rolling the wheel: at the input bar's edge. -->
        <circle class="rtm-hand" cx={inBarX + Math.max(8, input * inBarW)} cy={PAD + 10} r="9" fill="none" stroke={tone('rgba(255,255,255,0.9)')} stroke-width="1.5" />
      {/if}
    </g>
  {/if}
</svg>

<style>
  .router { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
</style>
