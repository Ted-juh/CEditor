<script>
  // Kinetic Modulator — a box with a bouncing ball, a fading comet trail and a
  // gravity hint. Visual only; the physics integration + fling are driven by the
  // preview surface, which shares kineticLayout geometry (pad = 8). Live state
  // arrives via Kinetic.__state, the trail via Kinetic.__trail, drag via __drag.
  //
  // Its motion (utils/kineticMotion.js; the Components showcase's Kinetic), drawn here and never sent: the
  // ball squashed against the wall it hits and stretched along its flight, hotter the faster, ghosts of it
  // left behind, an arrow for its velocity; the wall it hits flashing, a ring from the impact, the bounces
  // counted; lines to the edges where x and y are read, a meter of its speed, a lamp for the bounce gate;
  // and a Demo with a ball of its own, flung by a hand drawn as one or falling as the box tips, in Preview
  // only (`__testSignals`: never in a plug-in), a hand flinging the real ball taking it over. Only in
  // Preview and the player (`live`), the layers over the ball in one group (`knm`).
  import { onDestroy, untrack } from 'svelte';
  import {
    kineticMotionOf, flingHandAt, carriedTo, tiltAt, demoStep, demoPlays, wallOf, squashOf, flashAt, ringAt, heatOf, pushGhost,
    FLASH_MS, RING_MS, GATE_MS, GHOST_EVERY_MS, GHOSTS,
  } from '../utils/kineticMotion.js';
  import {
    kineticConfig, kineticInitial, kineticParams, kineticSpeed,
    kineticGeometry, kineticToPx,
  } from '../utils/kineticLayout.js';

  let { control = null, width = 0, height = 0, tone = (colour) => colour, live = false } = $props();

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

  let cfg = $derived(kineticConfig(control));
  let geom = $derived(kineticGeometry(width, height, PAD));
  let realSt = $derived(kineticInitial(control));
  let params = $derived(kineticParams(control));

  // --- Motion ------------------------------------------------------------------------------------------
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);
  let motion = $derived(kineticMotionOf(cfg));
  let shows = $derived(live);                                   // information: the crosshair, the meter, the count
  let fxLive = $derived(live && !prefersReducedMotion());       // motion
  let demoOn = $derived(fxLive && motion.demo !== 'off' && cfg.__testSignals !== false);
  let held = $derived(cfg.__drag === true);
  let now = $state(nowMs());
  let frame = 0;
  let until = 0;
  let lastTick = 0;
  const runsOn = () => demoOn;
  function kick(ms) {
    until = Math.max(until, nowMs() + ms);
    if (frame || typeof requestAnimationFrame !== 'function') return;
    lastTick = nowMs();
    frame = requestAnimationFrame(tick);
  }
  // The Demo's own ball, stepped here a frame at a time: never the real one, never sent.
  let demoBall = $state.raw(null);
  let demoTrail = $state.raw([]);
  let hand = $state.raw(null);              // the Fling demo's hand: { x, y, holding }
  let grabFrom = null;
  let lastSlot = -1;
  function stepDemo(t, dt) {
    if (!untrack(() => demoPlaying)) { if (demoBall) { demoBall = null; demoTrail = []; hand = null; } return; }
    let ball = demoBall ?? { ...untrack(() => realSt), bounced: false };
    const kind = untrack(() => motion.demo);
    const p = untrack(() => params);
    if (kind === 'fling') {
      const h = flingHandAt(t - demoSince);
      if (h.slot !== lastSlot) { lastSlot = h.slot; grabFrom = null; }
      if (h.phase === 'reach') {
        ball = demoStep(ball, dt, p);
        hand = { x: ball.x + (1 - h.reach) * 0.25, y: ball.y - (1 - h.reach) * 0.25, holding: false };
      } else if (h.phase === 'carry') {
        grabFrom = grabFrom ?? { x: ball.x, y: ball.y };
        const at = carriedTo(grabFrom, h.throwV, h.carry);
        ball = { ...at, vx: 0, vy: 0, bounced: false };
        hand = { ...at, holding: true };
      } else {
        if (grabFrom) { ball = { ...ball, vx: h.throwV.vx, vy: h.throwV.vy }; grabFrom = null; }
        ball = demoStep(ball, dt, p);
        hand = null;
      }
    } else if (kind === 'tilt') {
      const g = tiltAt(t - demoSince);
      ball = demoStep(ball, dt, { ...p, gravity: g.gy }, g.gx);
      hand = null;
    }
    demoBall = ball;
    demoTrail = [...demoTrail, { x: ball.x, y: ball.y }].slice(-14);
  }
  function tick() {
    frame = 0;
    const t = nowMs();
    stepDemo(t, Math.min(0.05, (t - lastTick) / 1000));
    lastTick = t;
    now = t;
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
  let st = $derived(demoPlaying && demoBall ? demoBall : realSt);
  let bouncedNow = $derived(demoPlaying && demoBall ? demoBall.bounced === true : cfg.__state?.bounced === true);

  // Each bounce: the wall and where, when; the rings; the count.
  let impact = $state.raw(null);            // { wall, x, y, at }
  let rings = $state.raw([]);
  let bounces = $state(0);
  let ghosts = $state.raw([]);
  $effect(() => {
    const b = bouncedNow;
    const ball = st;
    untrack(() => {
      if (!live) return;
      const t = nowMs();
      if (b) {
        const wall = wallOf(ball, 0.06) || 'bottom';
        impact = { wall, x: ball.x, y: ball.y, at: t };
        bounces += 1;
        if (fxLive && motion.impactRing) { rings = [...rings.filter((r) => t - r.at < RING_MS), { x: ball.x, y: ball.y, at: t }].slice(-6); }
        kick(Math.max(FLASH_MS, RING_MS));
      }
      if (fxLive && motion.ghosts) ghosts = pushGhost(ghosts, t, ball);
    });
  });
  let speed = $derived(kineticSpeed(st, params.maxSpeed));
  let dragging = $derived(cfg.__drag === true);
  // Moving: the preview's ticker is driving it (it injects __state; the editor's canvas does not),
  // or a fling is being dragged. A compositing layer of its own meanwhile, as OrbitRenderer.
  let moving = $derived((cfg.running !== false && cfg.__state !== undefined) || dragging);

  let fieldCss = $derived(css(cfg.fieldColour, 'rgba(13,13,18,1)'));
  let ballCss = $derived(css(cfg.ballColour, 'rgba(57,217,138,1)'));
  let trailCss = $derived(css(cfg.trailColour, 'rgba(57,217,138,0.4)'));
  let wallCss = $derived(css(cfg.wallColour, 'rgba(42,107,168,0.2)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));

  let ball = $derived(kineticToPx(st, geom));
  let ballR = $derived(5 + speed * 5);
  let trail = $derived(demoPlaying && demoBall ? demoTrail.map((p) => kineticToPx(p, geom)) : Array.isArray(cfg.__trail) ? cfg.__trail.map((p) => kineticToPx(p, geom)) : []);
  let heat = $derived(heatOf(speed));
  let squash = $derived(fxLive && motion.squash ? squashOf(st, speed, impact?.wall ?? '', impact ? now - impact.at : Infinity) : null);
  // Gravity hint: a short arrow pointing down when gravity is on.
  let showGrav = $derived(params.gravity > 0.01);
</script>

<!-- data-kn-*: the Demo moving its ball, a hand on the real one, the bounces counted, for the checks. -->
<svg class="kinetic" class:moving data-kn-demo={demoPlaying ? motion.demo : ''} data-kn-held={held ? '1' : '0'} data-kn-bounces={bounces} width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}>
  <rect x={geom.x0} y={geom.y0} width={geom.w} height={geom.h} rx="6" fill={fieldCss} stroke={tone('rgba(36,36,48,1)')} />
  {#if cfg.showWalls !== false}
    <rect x={geom.x0 + 1} y={geom.y0 + 1} width={geom.w - 2} height={geom.h - 2} rx="5" fill="none" stroke={wallCss} stroke-width="2" />
  {/if}

  <!-- gravity hint -->
  {#if showGrav}
    <line x1={geom.x0 + geom.w - 12} y1={geom.y0 + 8} x2={geom.x0 + geom.w - 12} y2={geom.y0 + 8 + Math.min(18, params.gravity * 8)} stroke={labelCss} stroke-width="1.5" stroke-opacity="0.4" />
    <path d={`M ${geom.x0 + geom.w - 15} ${geom.y0 + 4 + Math.min(18, params.gravity * 8)} L ${geom.x0 + geom.w - 12} ${geom.y0 + 8 + Math.min(18, params.gravity * 8)} L ${geom.x0 + geom.w - 9} ${geom.y0 + 4 + Math.min(18, params.gravity * 8)}`} fill="none" stroke={labelCss} stroke-width="1.5" stroke-opacity="0.4" />
  {/if}

  <!-- comet trail -->
  {#if cfg.showTrail !== false && trail.length > 1}
    {#each trail as p, i (i)}
      <circle cx={p.px} cy={p.py} r={Math.max(1, ballR * (0.3 + 0.5 * (i / trail.length)))} fill={trailCss} fill-opacity={(i / trail.length) * 0.6} />
    {/each}
  {/if}

  {#if fxLive && motion.ghosts}
    {#each ghosts as g, k (g.t)}
      {@const q = kineticToPx(g, geom)}
      <circle class="knm-ghost" cx={q.px} cy={q.py} r={ballR} fill="none" stroke={ballCss} stroke-width="1.5" opacity={(0.15 + 0.5 * (k / Math.max(1, ghosts.length))).toFixed(3)} />
    {/each}
  {/if}
  {#if fxLive && motion.speedGlow}
    <circle class="knm-heat" cx={ball.px} cy={ball.py} r={(ballR + heat.glow).toFixed(2)} fill={ballCss} opacity={(0.1 + 0.25 * speed).toFixed(3)} />
  {/if}

  <!-- ball: glow halo + body + specular -->
  {#if squash}
    <g class="knm-squash" transform={`rotate(${(-squash.angle).toFixed(1)} ${ball.px.toFixed(1)} ${ball.py.toFixed(1)}) translate(${ball.px.toFixed(1)} ${ball.py.toFixed(1)}) scale(${squash.sx.toFixed(3)} ${squash.sy.toFixed(3)}) translate(${(-ball.px).toFixed(1)} ${(-ball.py).toFixed(1)})`}>
      <circle cx={ball.px} cy={ball.py} r={ballR + 6} fill={ballCss} fill-opacity={0.14 + speed * 0.2} />
      <circle class="kn-ball" cx={ball.px} cy={ball.py} r={ballR} fill={ballCss} stroke={dragging || hand?.holding ? 'rgba(255,255,255,1)' : 'rgba(0,0,0,0.5)'} stroke-width={dragging || hand?.holding ? 2 : 1} />
      <circle cx={ball.px - ballR * 0.3} cy={ball.py - ballR * 0.3} r={Math.max(1, ballR * 0.3)} fill="rgba(255,255,255,0.85)" />
    </g>
  {:else}
    <circle cx={ball.px} cy={ball.py} r={ballR + 6} fill={ballCss} fill-opacity={0.14 + speed * 0.2} />
    <circle class="kn-ball" cx={ball.px} cy={ball.py} r={ballR} fill={ballCss} stroke={dragging || hand?.holding ? 'rgba(255,255,255,1)' : 'rgba(0,0,0,0.5)'} stroke-width={dragging || hand?.holding ? 2 : 1} />
    <circle cx={ball.px - ballR * 0.3} cy={ball.py - ballR * 0.3} r={Math.max(1, ballR * 0.3)} fill="rgba(255,255,255,0.85)" />
  {/if}

  {#if shows}
    <g class="knm">
      {#if fxLive && motion.speedGlow && heat.white > 0.05}
        <circle class="knm-core" cx={ball.px} cy={ball.py} r={(ballR * 0.55).toFixed(2)} fill="#ffffff" opacity={(0.8 * heat.white).toFixed(3)} />
      {/if}
      {#if fxLive && motion.velocityArrow && speed > 0.03}
        {@const len = 10 + 34 * speed}
        {@const vlen = Math.hypot(st.vx, st.vy) || 1}
        {@const ex = ball.px + (st.vx / vlen) * (ballR + len)}
        {@const ey = ball.py - (st.vy / vlen) * (ballR + len)}
        {@const ang = Math.atan2(-(st.vy / vlen), st.vx / vlen)}
        <line class="knm-arrow" x1={ball.px + (st.vx / vlen) * ballR} y1={ball.py - (st.vy / vlen) * ballR} x2={ex} y2={ey} stroke={labelCss} stroke-width="1.6" stroke-linecap="round" opacity="0.85" />
        <path class="knm-arrow-head" d={`M ${ex.toFixed(1)} ${ey.toFixed(1)} L ${(ex - 6 * Math.cos(ang - 0.45)).toFixed(1)} ${(ey - 6 * Math.sin(ang - 0.45)).toFixed(1)} M ${ex.toFixed(1)} ${ey.toFixed(1)} L ${(ex - 6 * Math.cos(ang + 0.45)).toFixed(1)} ${(ey - 6 * Math.sin(ang + 0.45)).toFixed(1)}`} fill="none" stroke={labelCss} stroke-width="1.6" stroke-linecap="round" opacity="0.85" />
      {/if}
      {#if fxLive && motion.wallFlash && impact}
        {@const f = flashAt(now - impact.at)}
        {#if f > 0.01}
          {@const q = kineticToPx(impact, geom)}
          {@const vertical = impact.wall === 'left' || impact.wall === 'right'}
          {@const wx = impact.wall === 'left' ? geom.x0 + 1 : impact.wall === 'right' ? geom.x0 + geom.w - 1 : q.px}
          {@const wy = impact.wall === 'top' ? geom.y0 + 1 : impact.wall === 'bottom' ? geom.y0 + geom.h - 1 : q.py}
          <line class="knm-wall" x1={vertical ? wx : Math.max(geom.x0, wx - 24)} y1={vertical ? Math.max(geom.y0, wy - 24) : wy} x2={vertical ? wx : Math.min(geom.x0 + geom.w, wx + 24)} y2={vertical ? Math.min(geom.y0 + geom.h, wy + 24) : wy}
                stroke={ballCss} stroke-width="3" stroke-linecap="round" opacity={f.toFixed(3)} />
        {/if}
      {/if}
      {#if fxLive && motion.impactRing}
        {#each rings as r (r.at)}
          {@const k = ringAt(now - r.at)}
          {#if k}
            {@const q = kineticToPx(r, geom)}
            <circle class="knm-ring" cx={q.px} cy={q.py} r={k.r.toFixed(2)} fill="none" stroke={ballCss} stroke-width="1.5" opacity={k.a.toFixed(3)} />
          {/if}
        {/each}
      {/if}
      {#if motion.bounceCount}
        <text class="knm-count" x={geom.x0 + 8} y={geom.y0 + 16} font-size="12" fill={labelCss} style="font-weight:700;font-variant-numeric:tabular-nums" opacity="0.85">{bounces}</text>
      {/if}
      {#if motion.crosshair}
        <!-- Where x and y are read: a line from the ball to each edge, a mark on the edge. -->
        <line class="knm-cross" x1={ball.px} y1={ball.py} x2={geom.x0 + 2} y2={ball.py} stroke={ballCss} stroke-width="1" stroke-dasharray="2 3" opacity="0.6" />
        <line class="knm-cross" x1={ball.px} y1={ball.py} x2={ball.px} y2={geom.y0 + geom.h - 2} stroke={ballCss} stroke-width="1" stroke-dasharray="2 3" opacity="0.6" />
        <rect class="knm-cross-mark" x={geom.x0 + 1} y={ball.py - 3} width="4" height="6" rx="1" fill={ballCss} />
        <rect class="knm-cross-mark" x={ball.px - 3} y={geom.y0 + geom.h - 5} width="6" height="4" rx="1" fill={ballCss} />
      {/if}
      {#if motion.speedMeter}
        {@const mh = Math.max(10, geom.h - 16)}
        <rect class="knm-speed-track" x={geom.x0 + geom.w - 9} y={geom.y0 + 8} width="4" height={mh} rx="2" fill="rgba(255,255,255,0.08)" />
        <rect class="knm-speed" x={geom.x0 + geom.w - 9} y={geom.y0 + 8 + mh * (1 - speed)} width="4" height={mh * speed} rx="2" fill={ballCss} />
      {/if}
      {#if motion.gateLamp}
        {@const lit = fxLive && impact ? now - impact.at < GATE_MS : bouncedNow}
        <circle class="knm-gate" data-lit={lit ? '1' : '0'} cx={geom.x0 + geom.w - 12} cy={geom.y0 + 12} r="4" fill={lit ? ballCss : 'rgba(255,255,255,0.12)'} stroke={labelCss} stroke-width="0.8" stroke-opacity="0.4" />
      {/if}
      {#if hand}
        <!-- The Fling demo's hand: reaching for the ball, then carrying it. -->
        {@const q = kineticToPx(hand, geom)}
        <circle class="knm-hand" cx={q.px} cy={q.py} r={hand.holding ? 11 : 9} fill="none" stroke={tone('rgba(255,255,255,0.9)')} stroke-width="1.5" stroke-dasharray={hand.holding ? '' : '3 3'} />
      {/if}
    </g>
  {/if}
</svg>

<style>
  .kinetic { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
  .kinetic.moving { will-change: transform; }
</style>
