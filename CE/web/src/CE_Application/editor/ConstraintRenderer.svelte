<script>
  // Constraint Cell — a row of linked value bars with a rule badge. Dragging one
  // bar moves the others so the relationship holds (the preview surface runs the
  // solver). A chain glyph over the bars signals they're linked. Visual only;
  // live values arrive via Constraint.__values, a dragged index via __drag.
  //
  // Its motion (utils/constraintMotion.js; the Components showcase's Constraint), drawn here and never
  // sent: an arrow on each bar the rule pushed, a sum's members stacked to their total, light along the
  // chain from the bar that moved, the badge flashing as the rule acts; each bar's height before a move
  // left as a ghost, the driven bar glowing, each change written over its bar; and a Demo that drags the
  // bars drawn, a hand on a bar taking it over. Only in Preview and the player (`live`), in `ctm`.
  import { onDestroy, untrack } from 'svelte';
  import {
    PUSH_MS, GHOST_MS, FLASH_MS, CHAIN_MS, DELTA_MS, constraintMotionOf, dragDemoAt, cycleDemoAt, demoPlays, pushedBy, stackOf, flashAt,
    chainAt, ghostAt, deltaText, deltaAt,
  } from '../utils/constraintMotion.js';
  import {
    constraintConfig, constraintMembers, constraintMode, constraintModeLabel,
    constraintGeometry, barRect,
  } from '../utils/constraintLayout.js';

  let { control = null, width = 0, height = 0, series = null, tone = (colour) => colour, live = false } = $props();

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
  const MEMBER_PALETTE = ['rgba(57,217,138,1)', 'rgba(91,155,213,1)', 'rgba(155,138,255,1)', 'rgba(242,153,74,1)', 'rgba(242,201,76,1)', 'rgba(235,87,87,1)'];
  // The set's series of voices (series.one to series.alert, models/instrumentDesigns.js), in
  // this control's own order. Graphite's series is the palette above, so a panel that never
  // chose a set is unchanged.
  const SERIES_ORDER = [1, 3, 4, 5, 2, 6];
  let palette = $derived(Array.isArray(series) && series.length >= 6 ? SERIES_ORDER.map((n, i) => css(series[n - 1], MEMBER_PALETTE[i])) : MEMBER_PALETTE);

  let cfg = $derived(constraintConfig(control));
  let mode = $derived(constraintMode(control));
  let dragIndex = $derived(cfg.__drag !== undefined && cfg.__drag !== null ? n(cfg.__drag, -1) : -1);

  // --- Motion ------------------------------------------------------------------------------------------
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);
  let motion = $derived(constraintMotionOf(cfg));
  let shows = $derived(live);                                   // information: the stack
  let fxLive = $derived(live && !prefersReducedMotion());       // motion
  let demoOn = $derived(fxLive && motion.demo !== 'off' && cfg.__testSignals !== false);
  let held = $derived(dragIndex >= 0);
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
  const demoStart = untrack(() => constraintMembers(control).map((m) => m.value));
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
  let demo = $derived(!demoPlaying ? null : (motion.demo === 'cycle' ? cycleDemoAt : dragDemoAt)(now - demoSince, demoStart, mode, { minGap: n(cfg.minGap, 0) }));
  // The bars as drawn: where the Demo's hand has them, else where they are.
  let members = $derived(demo
    ? constraintMembers({ ...control, _children: { ...control._children, Constraint: { ...cfg, __values: demo.values } } })
    : constraintMembers(control));  // honors live __values
  // The bar a hand drives: the real hand's, or the Demo's while it holds one.
  let driver = $derived(dragIndex >= 0 ? dragIndex : demo?.holding ? demo.index : -1);

  let fieldCss = $derived(css(cfg.fieldColour, 'rgba(14,14,19,1)'));
  let trackCss = $derived(css(cfg.trackColour, 'rgba(255,255,255,0.09)'));
  let linkCss = $derived(css(cfg.linkColour, 'rgba(242,201,76,0.33)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));
  let labelSize = $derived(Math.max(7, Math.min(n(font?.size, 10), 12)));

  let geom = $derived(constraintGeometry(width, height, Math.max(1, members.length), PAD, 16));
  let bars = $derived.by(() => members.map((m, i) => ({
    m, i,
    r: barRect(geom, i, m.value),
    colour: m.colour ? css(m.colour) : palette[i % palette.length],
    isDrag: i === dragIndex,
  })));
  // The chain glyph runs across the bar tops (only when a rule links them).
  let linked = $derived(mode !== 'free' && bars.length > 1);
  let linkPts = $derived(bars.map((b) => `${b.r.cx.toFixed(1)},${(b.r.y).toFixed(1)}`).join(' '));

  // The bars as they move: which the rule pushed and which way, the chain's light, the badge; the heights
  // before this move, for the ghosts and the deltas.
  let pushAt = $state.raw({});            // bar → { at, dir }
  let chainFrom = $state.raw({ at: -1, i: -1 });
  let badgeAt = $state(-1);
  let restValues = $state.raw([]);
  let lastMoveAt = $state(-1);
  let lastValues = null;
  $effect(() => {
    const vals = members.map((m) => m.value);
    const drv = driver;
    untrack(() => {
      if (!fxLive) { lastValues = vals; return; }
      const t = nowMs();
      if (lastValues && vals.some((v, i) => Math.abs(v - (lastValues[i] ?? v)) > 0.0005)) {
        if (t - lastMoveAt > 300) restValues = lastValues;
        lastMoveAt = t;
        const pushed = pushedBy(lastValues, vals, drv);
        if (pushed.length) {
          const next = { ...pushAt };
          for (const p of pushed) next[p.i] = { at: t, dir: p.dir };
          pushAt = next;
          badgeAt = t;
          if (t - chainFrom.at > CHAIN_MS * 0.6) chainFrom = { at: t, i: drv };
        }
        kick(Math.max(PUSH_MS, GHOST_MS + 300, DELTA_MS + 300, FLASH_MS, CHAIN_MS));
      }
      lastValues = vals;
    });
  });
  let moving = $derived(lastMoveAt >= 0 && now - lastMoveAt < 300);
  let settledFor = $derived(lastMoveAt < 0 ? Infinity : now - lastMoveAt - 300);
  let stack = $derived(shows && motion.sumStack ? stackOf(members.map((m) => m.value)) : []);
</script>

<!-- data-ct-*: the Demo moving the bars, a hand on one, the bar driven, for the checks to read. -->
<svg class="constraint" data-ct-demo={demoPlaying ? motion.demo : ''} data-ct-held={held ? '1' : '0'} data-ct-driver={driver} width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}>
  <rect x={geom.x0 - 2} y={geom.y0 - 2} width={geom.w + 4} height={geom.h + 4} rx="5" fill={fieldCss} stroke="rgba(0,0,0,0.5)" stroke-width="1" />

  {#each bars as b (b.i)}
    <rect x={b.r.x} y={b.r.topY} width={b.r.w} height={b.r.fullH} rx="3" fill={trackCss} />
    <rect x={b.r.x} y={b.r.y} width={b.r.w} height={b.r.h} rx="3" fill={b.colour} opacity={b.isDrag ? 1 : 0.85} />
    {#if b.isDrag}
      <rect x={b.r.x} y={b.r.topY} width={b.r.w} height={b.r.fullH} rx="3" fill="none" stroke="rgba(255,255,255,0.9)" stroke-width="1.5" />
    {/if}
  {/each}

  <!-- link chain across the bar tops -->
  {#if linked}
    <polyline points={linkPts} fill="none" stroke={linkCss} stroke-width="1.5" stroke-dasharray="3 3" />
    {#each bars as b (b.i)}
      <circle cx={b.r.cx} cy={b.r.y} r="2.5" fill={linkCss} />
    {/each}
  {/if}

  {#if shows}
    <g class="ctm">
      {#if fxLive && motion.ghosts && restValues.length}
        {@const a = moving ? 0.7 : 0.7 * ghostAt(settledFor)}
        {#if a > 0}
          {#each bars as b (`g${b.i}`)}
            {@const gr = barRect(geom, b.i, restValues[b.i] ?? b.m.value)}
            {#if Math.abs(gr.y - b.r.y) > 1}
              <line class="ctm-ghost" x1={gr.x} y1={gr.y} x2={gr.x + gr.w} y2={gr.y} stroke={b.colour} stroke-width="2" stroke-dasharray="3 2" stroke-opacity={a.toFixed(3)} />
            {/if}
          {/each}
        {/if}
      {/if}
      {#if fxLive && motion.driverGlow && driver >= 0 && bars[driver]}
        {@const b = bars[driver]}
        <rect class="ctm-glow" x={b.r.x - 2} y={b.r.y - 2} width={b.r.w + 4} height={b.r.h + 4} rx="4" fill="none" stroke={b.colour} stroke-width="3" stroke-opacity="0.6" />
      {/if}
      {#if fxLive && motion.pushArrows}
        {#each bars as b (`p${b.i}`)}
          {@const p = pushAt[b.i]}
          {@const f = p ? flashAt(now - p.at, PUSH_MS) : 0}
          {#if f > 0}
            {@const cx = b.r.cx}
            {@const y = p.dir > 0 ? b.r.y - 8 : b.r.y + 8}
            <path class="ctm-push" d={p.dir > 0 ? `M ${cx - 5} ${y + 4} L ${cx} ${y - 2} L ${cx + 5} ${y + 4}` : `M ${cx - 5} ${y - 4} L ${cx} ${y + 2} L ${cx + 5} ${y - 4}`}
                  fill="none" stroke={tone('rgba(255,255,255,0.95)')} stroke-width="2" stroke-linecap="round" stroke-linejoin="round" stroke-opacity={f.toFixed(3)} />
          {/if}
        {/each}
      {/if}
      {#if fxLive && motion.chainPulse && linked && bars[chainFrom.i]}
        {@const k = chainAt(now - chainFrom.at)}
        {#if k >= 0}
          {@const from = bars[chainFrom.i]}
          {#each bars.filter((b) => b.i !== chainFrom.i) as b (`c${b.i}`)}
            <circle class="ctm-chain" cx={(from.r.cx + (b.r.cx - from.r.cx) * k).toFixed(2)} cy={(from.r.y + (b.r.y - from.r.y) * k).toFixed(2)} r="3" fill={css(cfg.linkColour, 'rgba(242,201,76,1)').replace(/,[^,]+\)$/, ',1)')} fill-opacity={(1 - k * 0.6).toFixed(3)} />
          {/each}
        {/if}
      {/if}
      {#if stack.length}
        {@const sy = geom.y0 + geom.h + 1}
        {#each stack as band (`s${band.i}`)}
          <rect class="ctm-stack" x={(geom.x0 + geom.w * band.from).toFixed(2)} y={sy} width={Math.max(0, geom.w * (band.to - band.from) - 1).toFixed(2)} height="3" fill={bars[band.i]?.colour ?? labelCss} />
        {/each}
      {/if}
      {#if fxLive && motion.deltas && restValues.length}
        {@const k = moving ? { dy: 0, a: 1 } : deltaAt(settledFor)}
        {#if k}
          {#each bars as b (`d${b.i}`)}
            {@const text = deltaText(b.m.value - (restValues[b.i] ?? b.m.value))}
            {#if text}
              <text class="ctm-delta" x={b.r.cx} y={(Math.max(geom.y0 + 20, b.r.y - 14) + k.dy).toFixed(2)} font-size={Math.max(7, labelSize - 1)} text-anchor="middle" fill={b.colour} opacity={k.a.toFixed(3)}
                    style="font-weight:800;paint-order:stroke" stroke={tone('rgba(8,8,12,0.85)')} stroke-width="2.5">{text}</text>
            {/if}
          {/each}
        {/if}
      {/if}
      {#if demo && demo.index >= 0 && bars[demo.index]}
        <!-- The Demo's hand, on the bar it drags (or reaching for it). -->
        {@const b = bars[demo.index]}
        <circle class="ctm-hand" cx={b.r.cx} cy={b.r.y} r={demo.holding ? 9 : 7} fill="none" stroke={tone('rgba(255,255,255,0.9)')} stroke-width="1.5" stroke-dasharray={demo.holding ? '' : '3 3'} />
      {/if}
    </g>
  {/if}

  <!-- per-member value + label -->
  {#each bars as b (b.i)}
    {#if cfg.showValues !== false}
      <text x={b.r.cx} y={Math.max(geom.y0 + 9, b.r.y - 3)} font-size={Math.max(7, labelSize - 1)} fill={tone('rgba(232,232,238,0.95)')} text-anchor="middle" style="font-variant-numeric:tabular-nums">{Math.round(b.m.value * 100)}</text>
    {/if}
    <text x={b.r.cx} y={geom.y0 + geom.h + 12} font-size={labelSize} fill={labelCss} text-anchor="middle" style="letter-spacing:.01em">{b.m.label}</text>
  {/each}

  <!-- rule badge -->
  {#if cfg.showBadge !== false}
    {#if fxLive && motion.badgeFlash}
      {@const f = flashAt(now - badgeAt)}
      {#if f > 0}
        <rect class="ctm-badge" x={geom.x0 - 1} y={geom.y0 + 0.5} width={Math.min(geom.w, 62)} height="11" rx="3" fill={css(cfg.linkColour, 'rgba(242,201,76,0.95)')} fill-opacity={(0.45 * f).toFixed(3)} />
      {/if}
    {/if}
    <text x={geom.x0 + 1} y={geom.y0 + 9} font-size={Math.max(7, labelSize - 1)} fill={css(cfg.linkColour, 'rgba(242,201,76,0.95)')} text-anchor="start" opacity="0.95" style="font-weight:600">{constraintModeLabel(mode)}</text>
  {/if}
</svg>

<style>
  .constraint { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
</style>
