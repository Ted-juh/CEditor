<script>
  // Vector Joystick — an XY pad: grid, crosshair, corner markers/labels, an
  // optional motion trail and the draggable puck. Visual only; the drag +
  // spring-return is driven by the preview surface, which shares joystickLayout
  // geometry (pad = 10). Live position arrives via Joystick.__x/__y, the trail
  // via Joystick.__trail.
  //
  // Its motion (utils/joystickMotion.js; the Components showcase's XY pad), drawn here and never
  // sent: the puck under the hand (it grows, a ring spreads from a touch, it glows while held, it
  // stretches along a fast move and settles as it comes to rest), a trail by time (a comet, a
  // ribbon, dots, echoes, ink), the field (grid lines lit near the puck, a ripple across the grid,
  // the quadrant tinted, the pad drawn in as the panel opens), the corners (marks grown by their
  // share of the blend, the nearest lit and its name thrown, the shares in per cent), readouts (X and
  // Y beside the puck, on rulers, thrown as the hand lets go, the axes named) and a demo that moves
  // the drawn puck by itself in Preview (`__testSignals`; never in a plug-in) until a hand takes it.
  // What the preview surface tells it of the hand: `__held`, `__hover`. Only in Preview and the
  // player (`live`), never on the editor's canvas; under reduced motion nothing moves, and what is
  // information (readouts, the corners' shares, the tint, the lit grid) still shows.
  import { onDestroy, untrack } from 'svelte';
  import {
    joystickConfig, joystickPos, joystickGeometry, joyToPx, joystickCornerLabels,
  } from '../utils/joystickLayout.js';
  import {
    joystickMotionOf, demoShown, trailWith, trailShown, trailAlpha, echoesOf, spacedBy, velocityOf, stretchOf, settleScale,
    rippleAt, glowPulse, gridGlow, quadrantOf, drawOnAt, popScale, cornerWeights, blendText, axisText,
    valuesText, thrownAt, axisNames, TRAIL_MS, RIPPLE_MS, GRID_RIPPLE_MS, SETTLE_MS, THROW_MS, DRAW_ON_MS,
    REST_MS, trailRibbons, trailSegmentLook,
  } from '../utils/joystickMotion.js';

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
  const withAlpha = (rgba, a) => rgba.replace(/[\d.]+\)$/, `${Math.max(0, Math.min(1, a)).toFixed(3)})`);
  const alphaOf = (rgba) => n(/([\d.]+)\)$/.exec(rgba)?.[1], 1);
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }

  let cfg = $derived(joystickConfig(control));
  let geom = $derived(joystickGeometry(width, height, PAD));
  let motion = $derived(joystickMotionOf(cfg));
  let shows = $derived(live);                         // information: readouts, shares, the tint
  let fxLive = $derived(live && !prefersReducedMotion());   // motion
  let uid = $derived(String(control?._children?.Core?.id ?? 'joy').replace(/[^A-Za-z0-9_-]/g, ''));
  let held = $derived(cfg.__held === true);
  let hover = $derived(cfg.__hover === true);
  let bipolar = $derived(cfg.bipolar !== false);
  let demoOn = $derived(fxLive && motion.demo !== 'off' && cfg.__testSignals !== false);

  // --- A clock of its own, while something fades, spreads or the demo runs ------------------------
  let now = $state(typeof performance !== 'undefined' ? performance.now() : 0);
  let frame = 0;
  let until = 0;
  const runsOn = () => demoOn || (fxLive && motion.heldGlow && held);
  function kick(ms) {
    until = Math.max(until, performance.now() + ms);
    if (frame || typeof requestAnimationFrame !== 'function') return;
    frame = requestAnimationFrame(tick);
  }
  function tick() {
    frame = 0;
    now = performance.now();
    if (now < until || untrack(runsOn)) frame = requestAnimationFrame(tick);
  }
  onDestroy(() => { if (frame && typeof cancelAnimationFrame === 'function') cancelAnimationFrame(frame); });
  $effect(() => { if (runsOn()) untrack(() => kick(16)); });

  // --- Where the puck is drawn: the hand's, or the demo's ------------------------------------------
  let pos = $derived({
    x: cfg.__x !== undefined ? n(cfg.__x, 0.5) : joystickPos(control).x,
    y: cfg.__y !== undefined ? n(cfg.__y, 0.5) : joystickPos(control).y,
  });
  const demoSince = typeof performance !== 'undefined' ? performance.now() : 0;
  let releasedAt = $state(-1);
  let shownPos = $derived.by(() => {
    if (!demoOn) return pos;
    return demoShown(motion.demo, now, demoSince, { held, releasedAt, from: pos }) ?? pos;
  });
  let puckPx = $derived(joyToPx(shownPos, geom));
  let labels = $derived(joystickCornerLabels(control));
  let names = $derived(axisNames(control));

  // --- What the hand does: a press, a let-go -------------------------------------------------------
  let pressedAt = $state(-1);         // a touch: its ring and its ripple
  let pressPx = $state({ px: 0, py: 0 });
  let heldSince = $state(-1);
  let thrown = $state(null);          // { text, px, py, at }
  let settleAt = $state(-1);
  let pendingSettle = false;
  let wasHeld = false;
  $effect(() => {
    const h = held;
    untrack(() => {
      if (h === wasHeld) return;
      wasHeld = h;
      const t = performance.now();
      if (h) {
        heldSince = t;
        pressedAt = t;
        pressPx = joyToPx(pos, geom);
        if (fxLive) kick(Math.max(RIPPLE_MS, GRID_RIPPLE_MS));
      } else {
        releasedAt = t;
        pendingSettle = motion.settle;
        if (motion.throwValues && fxLive) {
          const at = joyToPx(pos, geom);
          thrown = { text: valuesText(pos, bipolar, names), px: at.px, py: at.py, at: t };
          kick(THROW_MS);
        }
        if (demoOn) kick(4000);
      }
    });
  });

  // --- The drawn puck's samples: its trail, its speed, when it came to rest ------------------------
  let trail = $state.raw([]);
  let samples = [];
  let lastMoveAt = -1;
  let lastQuadrant = '';
  let cornerThrow = $state(null);     // { corner, at }
  $effect(() => {
    const p = shownPos;
    const f = fxLive;
    const m = motion;
    untrack(() => {
      const t = performance.now();
      const last = samples[samples.length - 1];
      if (!last || last.x !== p.x || last.y !== p.y) {
        samples = [...samples.filter((s) => t - s.t <= 90), { x: p.x, y: p.y, t }];
        lastMoveAt = t;
        if (f && cfg.showTrail === true && m.trailStyle !== 'line') {
          trail = trailWith(trail, { x: p.x, y: p.y, t }, m.trailStyle);
          kick(TRAIL_MS[m.trailStyle] ?? 600);
        }
        if (f && (m.stretch || m.settle)) kick(REST_MS + 40);
      }
      const q = quadrantOf(p);
      if (lastQuadrant && q !== lastQuadrant && f && m.nearestCorner) {
        cornerThrow = { corner: q, at: t };
        kick(THROW_MS);
      }
      lastQuadrant = q;
    });
  });
  let atRest = $derived.by(() => { void now; return lastMoveAt < 0 || performance.now() - lastMoveAt >= REST_MS; });
  $effect(() => {
    if (!atRest || held || !pendingSettle) return;
    untrack(() => {
      pendingSettle = false;
      if (!fxLive) return;
      settleAt = performance.now();
      kick(SETTLE_MS + 20);
    });
  });
  let stretch = $derived.by(() => {
    if (!fxLive || !motion.stretch || atRest) return { along: 1, across: 1, angle: 0 };
    void now;
    const v = velocityOf(samples);
    return stretchOf(v.vx, v.vy);
  });

  // --- The pad drawn in as the panel opens, from the first painted frame ---------------------------
  let drawStart = $state(-1);
  $effect(() => {
    if (!(fxLive && motion.drawOn)) return;
    untrack(() => {
      if (drawStart >= 0 || typeof requestAnimationFrame !== 'function') return;
      requestAnimationFrame(() => { drawStart = performance.now(); kick(DRAW_ON_MS + 40); });
    });
  });

  // --- The grow under the hand, eased over 140 ms ---------------------------------------------------
  let growFrom = 1;
  let growTo = $state(1);
  let growAt = $state(-1);
  $effect(() => {
    const target = fxLive && motion.growHand && (hover || held) ? 1.3 : 1;
    untrack(() => {
      if (target === growTo) return;
      growFrom = growNow();
      growTo = target;
      growAt = performance.now();
      kick(160);
    });
  });
  function growNow() {
    if (growAt < 0) return growTo;
    const p = Math.min(1, (performance.now() - growAt) / 140);
    return growFrom + (growTo - growFrom) * (1 - (1 - p) ** 3);
  }
  let grow = $derived.by(() => { void now; return growNow(); });

  // --- Colours and sizes -------------------------------------------------------------------------
  let padCss = $derived(css(cfg.padColour, 'rgba(20,20,20,1)'));
  let gridCss = $derived(css(cfg.gridColour, 'rgba(255,255,255,0.09)'));
  let crossCss = $derived(css(cfg.crosshairColour, 'rgba(255,255,255,0.25)'));
  let puckCss = $derived(css(cfg.puckColour, 'rgba(91,155,213,1)'));
  let trailCss = $derived(css(cfg.trailColour, 'rgba(91,155,213,0.4)'));
  let cornerCss = $derived(css(cfg.cornerColour, 'rgba(242,201,76,1)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));
  let puckR = $derived(Math.max(3, n(cfg.puckRadius, 9)));

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));
  let labelSize = $derived(Math.max(8, n(font?.size, 11)));

  let baseY = $derived(geom.y0 + geom.h);
  let rightX = $derived(geom.x0 + geom.w);
  let divisions = $derived(Math.max(1, Math.round(n(cfg.gridDiv, 4))));
  let grid = $derived.by(() => {
    if (cfg.showGrid === false) return { v: [], h: [] };
    const v = []; const h = [];
    for (let i = 1; i < divisions; i += 1) { v.push(geom.x0 + (geom.w * i) / divisions); h.push(geom.y0 + (geom.h * i) / divisions); }
    return { v, h };
  });
  // Each as a line (what the pad has always drawn, and what componentBehavior.mjs counts) and as
  // path data for the overlays drawn along it.
  let gridLines = $derived([
    ...grid.v.map((x) => ({ d: `M ${x} ${geom.y0} V ${baseY}`, x1: x, y1: geom.y0, x2: x, y2: baseY, at: x, vertical: true })),
    ...grid.h.map((y) => ({ d: `M ${geom.x0} ${y} H ${rightX}`, x1: geom.x0, y1: y, x2: rightX, y2: y, at: y, vertical: false })),
  ]);

  // The pad drawn in: how far each part is, or all of it when it is not being drawn.
  let drawn = $derived.by(() => {
    if (!(fxLive && motion.drawOn)) return null;
    void now;
    return drawOnAt(drawStart < 0 ? 0 : performance.now() - drawStart, gridLines.length);
  });
  const dash = (p) => (p == null || p >= 1 ? {} : { 'stroke-dasharray': '1 1', 'stroke-dashoffset': String(1 - p), pathLength: '1' });
  let framePath = $derived(`M ${geom.x0 + 3} ${geom.y0} H ${rightX - 3} Q ${rightX} ${geom.y0} ${rightX} ${geom.y0 + 3} V ${baseY - 3} Q ${rightX} ${baseY} ${rightX - 3} ${baseY} H ${geom.x0 + 3} Q ${geom.x0} ${baseY} ${geom.x0} ${baseY - 3} V ${geom.y0 + 3} Q ${geom.x0} ${geom.y0} ${geom.x0 + 3} ${geom.y0} Z`);

  // --- The corners: where each mark and letter sits, and what its share is -------------------------
  // Marks 5 px in from the corner, letters 3 px clear of the largest mark the corner can draw: 11 px
  // in for a plain one. The letter used to start 3 px in, on its mark.
  let weights = $derived(cornerWeights(shownPos));
  let nearest = $derived(quadrantOf(shownPos));
  let markMax = $derived(2.5 + (shows && motion.cornerWeights ? 4.5 : 0) + (shows && motion.nearestCorner ? 1.5 : 0));
  let inset = $derived(Math.round(5 + markMax + 3.5));
  let corners = $derived([
    { key: 'tl', dx: geom.x0 + 5, dy: geom.y0 + 5, lx: geom.x0 + inset, ly: geom.y0 + 3, ax: 'start', ay: 'hanging', label: labels[0], top: true, left: true },
    { key: 'tr', dx: rightX - 5, dy: geom.y0 + 5, lx: rightX - inset, ly: geom.y0 + 3, ax: 'end', ay: 'hanging', label: labels[1], top: true, left: false },
    { key: 'bl', dx: geom.x0 + 5, dy: baseY - 5, lx: geom.x0 + inset, ly: baseY - 3, ax: 'start', ay: 'auto', label: labels[2], top: false, left: true },
    { key: 'br', dx: rightX - 5, dy: baseY - 5, lx: rightX - inset, ly: baseY - 3, ax: 'end', ay: 'auto', label: labels[3], top: false, left: false },
  ]);
  function cornerLook(c) {
    const w = shows && motion.cornerWeights ? weights[c.key] : 0;
    const lit = shows && motion.nearestCorner && nearest === c.key;
    return {
      r: (motion.cornerWeights && shows ? 2.5 + 4.5 * w : 2.5) + (lit ? 1.5 : 0),
      size: labelSize * (motion.cornerWeights && shows ? 0.9 + 0.5 * w : 1),
      opacity: motion.cornerWeights && shows ? 0.55 + 0.45 * w : 0.85,
      fill: lit ? cornerCss : labelCss,
      weight: lit ? 700 : 400,
    };
  }

  // --- The trail ----------------------------------------------------------------------------------
  let shownTrail = $derived.by(() => {
    if (!fxLive || cfg.showTrail !== true || motion.trailStyle === 'line') return [];
    void now;
    return trailShown(trail, motion.trailStyle, performance.now()).map((p) => ({ ...joyToPx(p, geom), a: p.a }));
  });
  let trailRuns = $derived(shownTrail.length > 1 ? trailRibbons(shownTrail, motion.trailStyle, puckR) : []);
  let trailWidths = $derived(new Set(shownTrail.slice(1).map((p) => trailSegmentLook(motion.trailStyle, p.a, puckR).w.toFixed(2))).size);
  let echoes = $derived.by(() => {
    if (!fxLive || cfg.showTrail !== true || motion.trailStyle !== 'echo') return [];
    void now;
    const t = performance.now();
    return echoesOf(trail, t).map((p) => ({ ...joyToPx(p, geom), a: (1 - (t - p.t) / TRAIL_MS.echo) }));
  });
  // Dots 9 px apart on the pad, so they read as dots whatever the puck's speed, not as a line.
  let dotted = $derived.by(() => {
    if (!fxLive || cfg.showTrail !== true || motion.trailStyle !== 'dots') return [];
    void now;
    const t = performance.now();
    return spacedBy(trail.map((p) => ({ ...joyToPx(p, geom), t: p.t })), 9)
      .map((p) => ({ ...p, a: trailAlpha('dots', t - p.t) }))
      .filter((p) => p.a > 0.01);
  });
  let lineTrail = $derived(Array.isArray(cfg.__trail) ? cfg.__trail.map((p) => joyToPx(p, geom)) : []);

  // --- Under the hand -----------------------------------------------------------------------------
  let ripple = $derived.by(() => {
    if (!fxLive || !motion.touchRipple || pressedAt < 0) return null;
    void now;
    return rippleAt(performance.now() - pressedAt, puckR * 5);
  });
  let gridWave = $derived.by(() => {
    if (!fxLive || !motion.gridRipple || pressedAt < 0 || cfg.showGrid === false) return null;
    void now;
    return rippleAt(performance.now() - pressedAt, Math.hypot(geom.w, geom.h), GRID_RIPPLE_MS);
  });
  let glow = $derived.by(() => {
    if (!shows || !motion.heldGlow || !held) return 0;
    if (!fxLive) return 0.7;
    void now;
    return 0.7 * glowPulse(performance.now() - heldSince);
  });
  let puckScale = $derived.by(() => {
    void now;
    const settled = settleAt >= 0 && fxLive ? settleScale(performance.now() - settleAt) : 1;
    const popped = drawn ? popScale(drawn.puck) : 1;
    return settled * popped * grow;
  });
  let puckTransform = $derived.by(() => {
    const { px, py } = puckPx;
    const s = puckScale;
    const { along, across, angle } = stretch;
    if (s === 1 && along === 1) return undefined;
    return `translate(${px.toFixed(2)} ${py.toFixed(2)}) rotate(${angle.toFixed(1)}) scale(${(along * s).toFixed(3)} ${(across * s).toFixed(3)}) rotate(${(-angle).toFixed(1)}) translate(${(-px).toFixed(2)} ${(-py).toFixed(2)})`;
  });

  // --- Readouts -----------------------------------------------------------------------------------
  let coordText = $derived(`${names[0]} ${axisText(shownPos.x, bipolar)}   ${names[1]} ${axisText(shownPos.y, bipolar)}`);
  // Beside the puck where there is room, else on its other side, and never off the pad.
  let coordAt = $derived.by(() => {
    const w = coordText.length * labelSize * 0.56;
    const right = puckPx.px + puckR + 6 + w <= rightX - 2;
    const above = puckPx.py - puckR - 6 - labelSize >= geom.y0 + 2;
    const left = right ? puckPx.px + puckR + 6 : puckPx.px - puckR - 6 - w;
    const x = Math.max(geom.x0 + 4, Math.min(rightX - 4 - w, left));
    return {
      x,
      y: above ? puckPx.py - puckR - 6 : puckPx.py + puckR + 6 + labelSize,
      anchor: 'start',
      w,
    };
  });
  let throwShown = $derived.by(() => {
    if (!thrown) return null;
    void now;
    const at = thrownAt(performance.now() - thrown.at);
    return at ? { ...thrown, ...at } : null;
  });
  let cornerThrown = $derived.by(() => {
    if (!cornerThrow) return null;
    void now;
    const at = thrownAt(performance.now() - cornerThrow.at, 26);
    if (!at) return null;
    const c = corners.find((corner) => corner.key === cornerThrow.corner);
    if (!c) return null;
    // From beside its letter toward the middle of the pad: away from the letter it names.
    const travel = -at.dy;
    return {
      a: at.a, label: c.label, anchor: c.ax,
      x: c.lx + (c.left ? 1 : -1) * travel,
      y: (c.top ? c.ly + labelSize * 2.4 : c.ly - labelSize * 1.6) + (c.top ? 1 : -1) * travel,
    };
  });
  const tagW = (text, size) => text.length * size * 0.58 + 8;
  let rulerSize = $derived(Math.max(8, labelSize * 0.85));
</script>

<!-- data-joy-*: where the puck is drawn and whether a hand holds it, for the checks to read. -->
<svg class="joystick" width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}
  data-joy-x={shownPos.x.toFixed(3)} data-joy-y={shownPos.y.toFixed(3)} data-joy-held={held ? '1' : '0'}>
  {#if drawn}
    <path d={framePath} fill={withAlpha(padCss, alphaOf(padCss) * drawn.frame)} stroke={gridCss} stroke-width="1" {...dash(drawn.frame)} />
  {:else}
    <rect x={geom.x0} y={geom.y0} width={geom.w} height={geom.h} fill={padCss} stroke={gridCss} stroke-width="1" rx="3" />
  {/if}

  {#if shows && motion.quadrantTint}
    {@const half = { w: geom.w / 2, h: geom.h / 2 }}
    <rect class="quadrant" x={nearest.endsWith('l') ? geom.x0 : geom.x0 + half.w} y={nearest.startsWith('t') ? geom.y0 : geom.y0 + half.h}
      width={half.w} height={half.h} fill={withAlpha(crossCss, 0.16)} rx="2" />
  {/if}

  {#each gridLines as line, i (line.d)}
    <line x1={line.x1} y1={line.y1} x2={line.x2} y2={line.y2} stroke={gridCss} stroke-width="1" {...dash(drawn ? drawn.lines[i] : null)} />
  {/each}

  {#if shows && motion.litGrid && gridLines.length}
    {@const reach = Math.max(geom.w, geom.h) / divisions}
    {#each gridLines as line (`lit${line.d}`)}
      {@const glowAt = gridGlow(Math.abs(line.at - (line.vertical ? puckPx.px : puckPx.py)), reach)}
      {#if glowAt > 0.03}<path d={line.d} stroke={withAlpha(crossCss, Math.max(alphaOf(crossCss), 0.6) * glowAt)} stroke-width="1.5" fill="none" />{/if}
    {/each}
  {/if}

  {#if gridWave}
    {@const outer = Math.hypot(geom.w, geom.h)}
    {@const band = 16}
    <defs>
      <radialGradient id={`${uid}-wave`} gradientUnits="userSpaceOnUse" cx={pressPx.px} cy={pressPx.py} r={outer}>
        <stop offset={Math.max(0, (gridWave.r - band) / outer)} stop-color="#fff" stop-opacity="0" />
        <stop offset={Math.min(1, gridWave.r / outer)} stop-color="#fff" stop-opacity={gridWave.a} />
        <stop offset={Math.min(1, (gridWave.r + band) / outer)} stop-color="#fff" stop-opacity="0" />
      </radialGradient>
      <mask id={`${uid}-wavemask`} maskUnits="userSpaceOnUse" x={geom.x0} y={geom.y0} width={geom.w} height={geom.h}>
        <rect x={geom.x0} y={geom.y0} width={geom.w} height={geom.h} fill={`url(#${uid}-wave)`} />
      </mask>
    </defs>
    <g mask={`url(#${uid}-wavemask)`}>
      {#each gridLines as line (`wave${line.d}`)}<path d={line.d} stroke={withAlpha(crossCss, 1)} stroke-width="2" fill="none" />{/each}
    </g>
  {/if}

  {#if cfg.showCorners !== false}
    {#each corners as c (c.key)}
      {@const look = cornerLook(c)}
      <circle class="corner-mark" cx={c.dx} cy={c.dy} r={look.r} fill={cornerCss} opacity={drawn ? drawn.puck : 1} />
      <text class="corner-label" x={c.lx} y={c.ly} font-size={look.size} font-weight={look.weight} fill={look.fill} text-anchor={c.ax} dominant-baseline={c.ay} opacity={look.opacity * (drawn ? drawn.puck : 1)}>{c.label}</text>
      {#if shows && motion.blendReadout}
        <text class="corner-share" x={c.lx} y={c.top ? c.ly + look.size + 2 : c.ly - look.size - 2} font-size={labelSize * 0.85} fill={labelCss} text-anchor={c.ax} dominant-baseline={c.ay} opacity="0.8">{blendText(weights[c.key])}</text>
      {/if}
    {/each}
  {/if}

  {#if shows && motion.axisNames}
    <!-- X along the top and Y down the right edge: the rulers have the bottom and the left. -->
    <text class="axis-name" x={geom.x0 + geom.w / 2} y={geom.y0 + 3} font-size={labelSize * 0.85} fill={labelCss} text-anchor="middle" dominant-baseline="hanging" letter-spacing="1.5" opacity="0.75">{names[0].toUpperCase()}</text>
    <text class="axis-name" x={rightX - 4} y={geom.y0 + geom.h / 2} font-size={labelSize * 0.85} fill={labelCss} text-anchor="middle" dominant-baseline="hanging" letter-spacing="1.5" opacity="0.75"
      transform={`rotate(90 ${rightX - 4} ${geom.y0 + geom.h / 2})`}>{names[1].toUpperCase()}</text>
  {/if}

  {#if cfg.showTrail === true && motion.trailStyle === 'line' && lineTrail.length > 1}
    <polyline points={lineTrail.map((p) => `${p.px.toFixed(1)},${p.py.toFixed(1)}`).join(' ')} fill="none" stroke={trailCss} stroke-width="2" stroke-linejoin="round" stroke-linecap="round" />
  {/if}
  {#if shownTrail.length > 1 && (motion.trailStyle === 'comet' || motion.trailStyle === 'ribbon' || motion.trailStyle === 'ink')}
    <!-- An outline a level of opacity, not a line a segment (joystickMotion.js trailRibbons): one
         `d` a level each frame. The segments and widths it spans are said for the browser checks. -->
    <g class={`trail trail-${motion.trailStyle}`} data-segments={shownTrail.length - 1} data-widths={trailWidths}>
      {#each trailRuns as run (run.level)}
        <path d={run.d} fill={withAlpha(trailCss, Math.max(alphaOf(trailCss), 0.7) * run.opacity)} />
      {/each}
    </g>
  {/if}
  {#if dotted.length}
    <g class="trail trail-dots">
      {#each dotted as p, i (i)}<circle cx={p.px.toFixed(1)} cy={p.py.toFixed(1)} r={(1.5 + 2 * p.a).toFixed(2)} fill={withAlpha(trailCss, Math.max(alphaOf(trailCss), 0.8) * p.a)} />{/each}
    </g>
  {/if}
  {#if echoes.length}
    <g class="trail trail-echo">
      {#each echoes as p, i (i)}<circle cx={p.px.toFixed(1)} cy={p.py.toFixed(1)} r={puckR} fill={withAlpha(puckCss, 0.45 * p.a)} />{/each}
    </g>
  {/if}

  {#if cfg.showCrosshair !== false}
    <line x1={geom.x0} y1={puckPx.py} x2={rightX} y2={puckPx.py} stroke={crossCss} stroke-width="1" {...dash(drawn ? drawn.cross : null)} />
    <line x1={puckPx.px} y1={geom.y0} x2={puckPx.px} y2={baseY} stroke={crossCss} stroke-width="1" {...dash(drawn ? drawn.cross : null)} />
  {/if}

  {#if shows && motion.rulers}
    {@const xs = axisText(shownPos.x, bipolar)}
    {@const ys = axisText(shownPos.y, bipolar)}
    <g class="rulers">
      <rect x={puckPx.px - tagW(xs, rulerSize) / 2} y={baseY - rulerSize - 6} width={tagW(xs, rulerSize)} height={rulerSize + 4} rx="2" fill={withAlpha(padCss, 0.85)} stroke={crossCss} stroke-width="0.75" />
      <text x={puckPx.px} y={baseY - 4} font-size={rulerSize} fill={labelCss} text-anchor="middle">{xs}</text>
      <rect x={geom.x0 + 2} y={puckPx.py - rulerSize / 2 - 2} width={tagW(ys, rulerSize)} height={rulerSize + 4} rx="2" fill={withAlpha(padCss, 0.85)} stroke={crossCss} stroke-width="0.75" />
      <text x={geom.x0 + 2 + tagW(ys, rulerSize) / 2} y={puckPx.py + rulerSize / 2 - 1} font-size={rulerSize} fill={labelCss} text-anchor="middle">{ys}</text>
    </g>
  {/if}

  {#if ripple}
    <circle class="touch-ripple" cx={pressPx.px} cy={pressPx.py} r={ripple.r.toFixed(2)} fill="none" stroke={puckCss} stroke-width="2" opacity={ripple.a.toFixed(3)} />
  {/if}

  {#if glow > 0}
    <defs>
      <radialGradient id={`${uid}-glow`}>
        <stop offset="0" stop-color={withAlpha(puckCss, 1)} stop-opacity="0.9" />
        <stop offset="1" stop-color={withAlpha(puckCss, 1)} stop-opacity="0" />
      </radialGradient>
    </defs>
    <circle class="held-glow" cx={puckPx.px} cy={puckPx.py} r={puckR * 2.8} fill={`url(#${uid}-glow)`} opacity={glow.toFixed(3)} />
  {/if}

  <g class="puck" transform={puckTransform} opacity={drawn ? Math.min(1, drawn.puck * 3) : 1}>
    <circle cx={puckPx.px} cy={puckPx.py} r={puckR} fill={puckCss} stroke="rgba(0,0,0,0.55)" stroke-width="1.5" />
    <circle cx={puckPx.px} cy={puckPx.py} r={Math.max(1, puckR * 0.35)} fill="rgba(255,255,255,0.85)" />
  </g>

  {#if shows && motion.coordinates}
    <g class="coordinates">
      <rect x={coordAt.x - 4} y={coordAt.y - labelSize} width={coordAt.w + 8} height={labelSize + 5} rx="3" fill={withAlpha(padCss, 0.85)} />
      <text x={coordAt.x} y={coordAt.y} font-size={labelSize} fill={labelCss} text-anchor={coordAt.anchor}>{coordText}</text>
    </g>
  {/if}

  {#if throwShown}
    <text class="thrown-values" x={throwShown.px} y={throwShown.py - puckR - 6 + throwShown.dy} font-size={labelSize} font-weight="600" fill={labelCss} text-anchor="middle" opacity={throwShown.a.toFixed(3)}>{throwShown.text}</text>
  {/if}
  {#if cornerThrown}
    <text class="thrown-corner" x={cornerThrown.x} y={cornerThrown.y} font-size={labelSize * 1.3} font-weight="700" fill={cornerCss} text-anchor={cornerThrown.anchor} opacity={cornerThrown.a.toFixed(3)}>{cornerThrown.label}</text>
  {/if}
</svg>

<style>
  .joystick { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
</style>
