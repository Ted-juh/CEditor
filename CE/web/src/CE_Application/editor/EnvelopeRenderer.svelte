<script>
  // Envelope — a breakpoint / curve editor drawn as an SVG: grid, filled area
  // under the curve, the per-segment curve line, draggable nodes, a sustain
  // marker, optional loop markers and a moving playhead dot. Visual only; the
  // node dragging / add / remove is driven by the preview surface, which shares
  // the same envelopeLayout geometry (pad = 10) so hit-tests line up.
  //
  // Its motion (utils/envelopeMotion.js; the Components showcase's Envelope), drawn here and never
  // sent: where its own run has the playhead (`__run`, from the preview surface) and how it looks (a
  // comet's tail, a glow, lines to the axes, the fill swept up to it); the stage playing lit, a point
  // pulsing as it is passed, the sustain line breathing while held, a stage's name thrown; a new
  // shape eased into, the old one fading; the curve drawn on and its points popping in as the panel
  // opens; and under the hand, a point that grows, its time and level beside it, guides to the axes.
  // Only in Preview and the plug-in (`live`), never on the editor's canvas; under reduced motion,
  // nothing moves but the playhead, which is information.
  import { onDestroy, untrack } from 'svelte';
  import {
    envelopeConfig, envelopePoints, envelopeGeometry, envToPx,
    envPath, envFillPath, envValueAt, envSegmentSample, normalizePoints, envelopeAxisLabels,
  } from '../utils/envelopeLayout.js';
  import { linkedEnvelopeConfig } from '../utils/linkedEnvelope.js';
  import { envelopeLabelPosition } from '../utils/envelopeLabels.js';
  import {
    envelopeMotionOf, sampleCurve, mixSamples, mixPoints, morphProgress, ghostOpacity, trailOf, TRAIL_MS,
    GHOST_HOLD_MS, GHOST_FADE_MS,
  } from '../utils/envelopeMotion.js';

  let { control = null, width = 0, height = 0, activeIndex = -1, live = false } = $props();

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
  const withAlpha = (rgba, a) => rgba.replace(/[\d.]+\)$/, `${a})`);
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }

  let cfg = $derived(envelopeConfig(control));
  let linked = $derived(linkedEnvelopeConfig(control));
  let points = $derived(envelopePoints(control));
  let geom = $derived(envelopeGeometry(width, height, PAD));
  let motion = $derived(envelopeMotionOf(cfg));
  let fxLive = $derived(live && !prefersReducedMotion());
  let uid = $derived(String(control?._children?.Core?.id ?? 'env').replace(/[^A-Za-z0-9_-]/g, ''));
  let run = $derived(cfg.__run ?? null);
  let dragging = $derived(Math.round(n(cfg.__dragging, -1)));
  let hover = $derived(Math.round(n(cfg.__hover, -1)));

  // --- A clock of its own, while a tail fades, a shape morphs or a ghost goes ---------------------
  let now = $state(0);
  let frame = 0;
  let until = 0;
  function kick(ms) {
    until = Math.max(until, performance.now() + ms);
    if (frame || typeof requestAnimationFrame !== 'function') return;
    frame = requestAnimationFrame(tick);
  }
  function tick() {
    frame = 0;
    now = performance.now();
    if (now < until) frame = requestAnimationFrame(tick);
  }
  const timers = new Set();
  function later(fn, ms) { const t = setTimeout(() => { timers.delete(t); fn(); }, ms); timers.add(t); }
  onDestroy(() => {
    if (frame && typeof cancelAnimationFrame === 'function') cancelAnimationFrame(frame);
    for (const t of timers) clearTimeout(t);
  });

  // --- Shape changes: a morph from what was drawn to the new shape, a ghost of the old one ---------
  const SAMPLES = 96;
  let morph = $state(null);      // { fromSamples, fromPoints, start, ms }
  let ghost = $state(null);      // { path, last }
  let lastKey = '';
  // What was drawn last: a morph starts from it, and a ghost is it.
  let lastDrawn = { line: '', samples: null, points: null };
  function linePathFromSamples(samples) {
    if (!samples?.length) return '';
    return samples.map((y, i) => {
      const px = geom.x0 + (i / (samples.length - 1)) * geom.w;
      const py = geom.y0 + (1 - Math.max(0, Math.min(1, y))) * geom.h;
      return `${i ? 'L' : 'M'} ${px.toFixed(2)} ${py.toFixed(2)}`;
    }).join(' ');
  }
  let morphP = $derived.by(() => {
    if (!morph) return 1;
    void now;
    return morphProgress(performance.now() - morph.start, morph.ms);
  });
  let shownPoints = $derived(morph && morphP < 1 ? mixPoints(morph.fromPoints, points, morphP) : points);
  let shownSamples = $derived(morph && morphP < 1 ? mixSamples(morph.fromSamples, sampleCurve(points, SAMPLES), morphP) : null);
  $effect(() => {
    const key = JSON.stringify(points.map((p) => [p.x, p.y, p.curve]));
    const f = fxLive;
    const m = motion;
    const own = dragging >= 0;
    untrack(() => {
      if (key === lastKey) return;
      const first = lastKey === '';
      lastKey = key;
      if (!first && f) {
        const t = performance.now();
        if (m.morphMs > 0 && !own && lastDrawn.points) {
          morph = { fromSamples: lastDrawn.samples ?? sampleCurve(lastDrawn.points, SAMPLES), fromPoints: lastDrawn.points, start: t, ms: m.morphMs };
          kick(m.morphMs + 30);
        }
        if (m.ghost && lastDrawn.line) {
          // While changes keep coming, the ghost stays the shape from before the first of them.
          if (!ghost || ghostOpacity(t - ghost.last) <= 0) ghost = { path: lastDrawn.line, last: t };
          else ghost = { ...ghost, last: t };
          kick(GHOST_HOLD_MS + GHOST_FADE_MS + 30);
        }
      }
    });
  });

  let line = $derived(shownSamples ? linePathFromSamples(shownSamples) : envPath(shownPoints, geom, 24));
  let fill = $derived.by(() => {
    if (cfg.fillUnder === false) return '';
    if (!shownSamples) return envFillPath(shownPoints, geom, 24);
    const base = geom.y0 + geom.h;
    return `${line} L ${(geom.x0 + geom.w).toFixed(2)} ${base.toFixed(2)} L ${geom.x0.toFixed(2)} ${base.toFixed(2)} Z`;
  });
  $effect(() => {
    const drawn = { line, samples: shownSamples, points: shownPoints };
    untrack(() => { lastDrawn = drawn; });
  });
  let ghostAlpha = $derived.by(() => { if (!ghost) return 0; void now; return ghostOpacity(performance.now() - ghost.last); });

  let nodesPx = $derived(shownPoints.map((p, i) => ({ ...envToPx(p, geom), i })));
  let sustainIndex = $derived(Math.round(n(cfg.sustainIndex, -1)));
  let sustainX = $derived(sustainIndex >= 0 && sustainIndex < shownPoints.length ? envToPx(shownPoints[sustainIndex], geom).px : null);
  let loopXs = $derived.by(() => {
    if (cfg.loopEnabled !== true) return null;
    const s = Math.max(0, Math.min(shownPoints.length - 1, Math.round(n(cfg.loopStart, 0))));
    const e = Math.max(0, Math.min(shownPoints.length - 1, Math.round(n(cfg.loopEnd, 0))));
    return { start: envToPx(shownPoints[s], geom).px, end: envToPx(shownPoints[e], geom).px };
  });
  // The playhead: its own run's while it runs (and only then), else the phase it is given.
  let playhead = $derived.by(() => {
    if (run) {
      if (!run.active) return null;
    } else if (cfg.showPlayhead !== true) return null;
    const ph = Math.max(0, Math.min(1, n(cfg.__phase ?? cfg.phase, 0)));
    return { ...envToPx({ x: ph, y: envValueAt(shownPoints, ph) }, geom), phase: ph, level: envValueAt(shownPoints, ph) };
  });

  // --- The playhead's look: a comet's tail ---------------------------------------------------------
  let history = [];
  let historyVersion = $state(0);
  $effect(() => {
    const p = playhead;
    const comet = fxLive && motion.trace === 'comet';
    untrack(() => {
      if (!comet) { history = []; return; }
      const t = performance.now();
      if (p) history.push({ px: p.px, py: p.py, at: t });
      history = history.filter((h) => t - h.at < TRAIL_MS);
      historyVersion += 1;
      kick(TRAIL_MS + 30);
    });
  });
  let trail = $derived.by(() => { void historyVersion; void now; return trailOf(history, performance.now()); });

  // --- The stages: the one playing lit; a point pulsing as it is passed; a stage's name thrown ------
  let segmentPath = $derived.by(() => {
    if (!run?.active || !motion.lightStage || run.holding) return '';
    const i = Math.round(n(run.segment, 0));
    const pts = normalizePoints(shownPoints);
    if (!pts[i - 1] || !pts[i]) return '';
    const start = envToPx(pts[i - 1], geom);
    return [`M ${start.px.toFixed(2)} ${start.py.toFixed(2)}`, ...envSegmentSample(pts[i - 1], pts[i], 24).map((s) => {
      const q = envToPx(s, geom);
      return `L ${q.px.toFixed(2)} ${q.py.toFixed(2)}`;
    })].join(' ');
  });
  let pulses = $state([]);
  let words = $state([]);
  let seq = 0;
  let lastSegment = -1;
  let lastStage = '';
  $effect(() => {
    const segment = run?.active ? Math.round(n(run.segment, 0)) : -1;
    const stage = run?.active ? String(run.stage ?? '') : '';
    const f = fxLive;
    const m = motion;
    untrack(() => {
      if (f && m.pointPulse && segment > 0 && segment !== lastSegment && lastSegment >= 0) {
        // The point the playhead has just passed: where the new segment begins.
        const at = nodesPx[segment - 1];
        if (at) {
          const key = ++seq;
          pulses = [...pulses.slice(-3), { key, px: at.px, py: at.py }];
          later(() => { pulses = pulses.filter((p) => p.key !== key); }, 700);
        }
      }
      if (f && m.stageNames && stage && stage !== lastStage && stage !== 'end') {
        const index = stage === 'sustain' || stage === 'release' ? sustainIndex : Math.max(0, segment - 1);
        const at = nodesPx[index] ?? nodesPx[Math.max(0, segment - 1)];
        if (at) {
          const key = ++seq;
          const text = stage.toUpperCase();
          // Half a word's width at 10px, spaced: so it fits, and so it can be kept off another.
          const half = (t) => t.length * 3.7 + 3;
          const x = Math.max(geom.x0 + half(text), Math.min(geom.x0 + geom.w - half(text), at.px));
          const base = Math.max(geom.y0 + 10, at.py - 10);
          // A short stage (a delay, a hold) throws its word a moment after the last, from the point
          // beside it: the two were drawn on each other. So it goes clear of the words still showing.
          // Every word rises RISE px over its life, fastest at first (ease-out, env-rise below), so
          // one placed below an older word only falls further behind it, while one placed above can
          // be caught: the older word has the head start and rises into it. A slower machine throws
          // the second word later and the older one is further on: on CI, DELAY rose through ATTACK
          // 13 px above it. Above another word, then, a word keeps a whole rise clear; below, a line.
          // Failing a slot on its own column, it goes beside the words in the way.
          const RISE = 18;
          const clear = (px, py) => !words.some((w) => Math.abs(w.px - px) < half(w.text) + half(text)
            && (py >= w.py ? py - w.py < 12 : w.py - py < 12 + RISE));
          const ys = [0, 13, 26, 39, -13, -26, -39, -52].map((dy) => Math.max(geom.y0 + 10, Math.min(geom.y0 + geom.h - 2, base + dy)));
          const xs = [x, ...words.flatMap((w) => [w.px + half(w.text) + half(text) + 2, w.px - half(w.text) - half(text) - 2])]
            .filter((px) => px >= geom.x0 + half(text) && px <= geom.x0 + geom.w - half(text));
          const spot = xs.flatMap((px) => ys.map((py) => ({ px, py }))).find((s) => clear(s.px, s.py)) ?? { px: x, py: base };
          words = [...words.slice(-2), { key, text, px: spot.px, py: spot.py }];
          later(() => { words = words.filter((w) => w.key !== key); }, 1100);
        }
      }
      lastSegment = segment;
      lastStage = stage;
    });
  });

  // --- Opening: the curve drawn on, the points popping in, from the first painted frame ------------
  let opened = $state(false);
  let openAsked = false;
  $effect(() => {
    const f = fxLive;
    const wants = motion.drawOn || motion.pointsIn;
    untrack(() => {
      if (!f) { opened = false; openAsked = false; return; }
      if (!wants || openAsked) return;
      openAsked = true;
      if (typeof requestAnimationFrame !== 'function') { opened = true; return; }
      requestAnimationFrame(() => requestAnimationFrame(() => { opened = true; }));
    });
  });
  let drawOn = $derived(fxLive && motion.drawOn);
  let pointsIn = $derived(fxLive && motion.pointsIn);

  let gridLines = $derived.by(() => {
    if (cfg.showGrid === false) return { v: [], h: [] };
    const gx = Math.max(0, Math.round(n(cfg.gridX, 4)));
    const gy = Math.max(0, Math.round(n(cfg.gridY, 4)));
    const v = []; const h = [];
    for (let i = 1; i < gx; i += 1) v.push(geom.x0 + (geom.w * i) / gx);
    for (let i = 1; i < gy; i += 1) h.push(geom.y0 + (geom.h * i) / gy);
    return { v, h };
  });

  let lineCss = $derived(css(cfg.lineColour, 'rgba(91,155,213,1)'));
  let fillCss = $derived(css(cfg.fillColour, 'rgba(91,155,213,0.2)'));
  let nodeCss = $derived(css(cfg.nodeColour, 'rgba(242,242,242,1)'));
  let gridCss = $derived(css(cfg.gridColour, 'rgba(255,255,255,0.09)'));
  let sustainCss = $derived(css(cfg.sustainColour, 'rgba(242,201,76,1)'));
  let playheadCss = $derived(css(cfg.playheadColour, 'rgba(255,255,255,1)'));
  let nodeR = $derived(Math.max(2, n(cfg.nodeRadius, 4)));
  let lineW = $derived(Math.max(1, n(cfg.lineWidth, 2)));
  let baseY = $derived(geom.y0 + geom.h);
  let axis = $derived(envelopeAxisLabels(cfg));
  // Where each stage letter goes: the side of its node furthest from the line (utils/envelopeLabels.js).
  let labelAt = $derived.by(() => {
    if (!linked) return [];
    const bounds = { x0: 2, y0: 2, x1: Math.max(4, width - 2), y1: Math.max(4, height - 2) };
    const at = (i) => ({ x: nodesPx[i].px, y: nodesPx[i].py });
    return nodesPx.map((_, i) => {
      const segments = [];
      if (i > 0) segments.push([at(i - 1), at(i)]);
      if (i < nodesPx.length - 1) segments.push([at(i), at(i + 1)]);
      return envelopeLabelPosition(at(i), segments, bounds);
    });
  });

  // --- Under the hand: a point that grows; its time and level; guides to the axes ------------------
  let held = $derived(dragging >= 0 ? dragging : -1);
  let heldPx = $derived(held >= 0 ? nodesPx[held] ?? null : null);
  let readout = $derived.by(() => {
    if (!motion.dragReadout || !heldPx) return null;
    const p = shownPoints[held];
    if (!p) return null;
    const text = linked
      ? `${String(p.id ?? '').slice(0, 1).toUpperCase()} ${cfg.__stageValues?.[p.id] ?? linked[p.id]?.defaultValue ?? ''}`
      : `${Math.round(p.x * n(cfg.timeMax, 1000))} ${String(cfg.timeUnit ?? 'ms')} · ${Math.round(p.y * 100)}%`;
    const right = heldPx.px < geom.x0 + geom.w * 0.6;
    return { text, x: heldPx.px + (right ? 10 : -10), y: Math.max(geom.y0 + 10, heldPx.py - 10), anchor: right ? 'start' : 'end' };
  });
  function radiusOf(i) {
    if (motion.growHand && i === held) return nodeR + 4;
    if (motion.growHand && i === hover) return nodeR + 2.5;
    return i === activeIndex ? nodeR + 2 : nodeR;
  }
</script>

  <svg class="envelope" width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`}
    data-env-active={run ? (run.active ? '1' : '0') : undefined} data-env-stage={run?.active ? run.stage : undefined}
    data-env-phase={playhead ? playhead.phase.toFixed(4) : undefined} data-env-holding={run?.holding ? '1' : undefined}
    data-env-morph={morph && morphP < 1 ? morphP.toFixed(3) : undefined}>
  <defs>
    {#if playhead && motion.sweepFill && fill}
      <clipPath id={`env-sweep-${uid}`}><rect x={geom.x0 - 1} y={geom.y0 - 1} width={Math.max(0, playhead.px - geom.x0 + 1)} height={geom.h + 2} /></clipPath>
    {/if}
    {#if motion.trace === 'glow'}
      <radialGradient id={`env-glow-${uid}`}>
        <stop offset="0%" stop-color={playheadCss} stop-opacity="0.75" />
        <stop offset="100%" stop-color={playheadCss} stop-opacity="0" />
      </radialGradient>
    {/if}
  </defs>
  {#each gridLines.v as x (`v${x}`)}<line x1={x} y1={geom.y0} x2={x} y2={baseY} stroke={gridCss} stroke-width="1" />{/each}
  {#each gridLines.h as y (`h${y}`)}<line x1={geom.x0} y1={y} x2={geom.x0 + geom.w} y2={y} stroke={gridCss} stroke-width="1" />{/each}

  {#if loopXs}
    <rect x={Math.min(loopXs.start, loopXs.end)} y={geom.y0} width={Math.abs(loopXs.end - loopXs.start)} height={geom.h} fill={css(cfg.sustainColour, 'rgba(242,201,76,1)').replace(/[\d.]+\)$/, '0.08)')} />
    <line x1={loopXs.start} y1={geom.y0} x2={loopXs.start} y2={baseY} stroke={sustainCss} stroke-width="1" stroke-dasharray="2 2" />
    <line x1={loopXs.end} y1={geom.y0} x2={loopXs.end} y2={baseY} stroke={sustainCss} stroke-width="1" stroke-dasharray="2 2" />
  {/if}

  {#if ghost && ghostAlpha > 0 && ghost.path}
    <path class="env-ghost" d={ghost.path} fill="none" stroke={lineCss} stroke-width={Math.max(1, lineW - 0.5)} stroke-dasharray="3 3" opacity={ghostAlpha} />
  {/if}

  {#if fill}<path class="env-fill" class:env-fill-in={drawOn && opened} class:env-hidden={drawOn && !opened} d={fill} fill={fillCss} stroke="none" />{/if}
  {#if playhead && motion.sweepFill && fill}
    <!-- The fill swept up to the playhead, in the line's colour. -->
    <path class="env-sweep" d={fill} fill={withAlpha(lineCss, 0.32)} stroke="none" clip-path={`url(#env-sweep-${uid})`} />
  {/if}
  {#if line}
    <path class="env-line" class:env-draw={drawOn && opened} class:env-undrawn={drawOn && !opened} d={line} fill="none" stroke={lineCss} stroke-width={lineW}
      stroke-linejoin="round" stroke-linecap="round" pathLength={drawOn ? 1 : undefined} />
  {/if}
  {#if segmentPath}
    <!-- The stage playing, lit: a soft wide stroke under a bright one. -->
    <path class="env-stage-light" d={segmentPath} fill="none" stroke={withAlpha(playheadCss, 0.35)} stroke-width={lineW + 6} stroke-linecap="round" stroke-linejoin="round" />
    <path d={segmentPath} fill="none" stroke={playheadCss} stroke-width={lineW + 0.5} stroke-linecap="round" stroke-linejoin="round" />
  {/if}

  <!-- The axes' names, in the plot's corners: the level's where it is highest, the time's where it ends. -->
  {#if axis.y}
    <text class="axis-label" data-envelope-axis="y" x={geom.x0 + 4} y={geom.y0 + 3} dominant-baseline="hanging" fill={nodeCss} font-size="9" font-family="sans-serif">{axis.y}</text>
  {/if}
  {#if axis.x}
    <text class="axis-label" data-envelope-axis="x" x={geom.x0 + geom.w - 4} y={baseY - 4} text-anchor="end" fill={nodeCss} font-size="9" font-family="sans-serif">{axis.x}</text>
  {/if}

  {#if sustainX !== null}
    <line class="env-sustain" class:env-breathe={fxLive && motion.sustainBreath && run?.holding} x1={sustainX} y1={geom.y0} x2={sustainX} y2={baseY}
      stroke={sustainCss} stroke-width={fxLive && motion.sustainBreath && run?.holding ? 2 : 1.25} stroke-dasharray="3 3" />
  {/if}

  {#if playhead}
    {#if motion.levelLines}
      <g class="env-level">
        <line x1={geom.x0} y1={playhead.py} x2={playhead.px} y2={playhead.py} stroke={playheadCss} stroke-width="1" stroke-dasharray="2 3" opacity="0.7" />
        <text x={geom.x0 + 3} y={playhead.py - 4} fill={playheadCss} font-size="9" font-weight="700" font-family="monospace" class="stage-letter">{Math.round(playhead.level * 100)}%</text>
      </g>
    {/if}
    <line x1={playhead.px} y1={geom.y0} x2={playhead.px} y2={baseY} stroke={playheadCss} stroke-width="1" opacity={motion.levelLines ? 0.7 : 0.5} stroke-dasharray={motion.levelLines ? '2 3' : undefined} />
    {#each trail as t (t.at)}
      <circle class="env-trail" cx={t.px} cy={t.py} r={Math.max(0.8, (nodeR - 0.5) * (0.35 + 0.65 * t.alpha))} fill={playheadCss} opacity={(0.7 * t.alpha).toFixed(3)} />
    {/each}
    {#if motion.trace === 'glow'}
      <circle class="env-glow" class:env-glow-live={fxLive} cx={playhead.px} cy={playhead.py} r={nodeR * 3.4} fill={`url(#env-glow-${uid})`} />
    {/if}
    {#if !run}<circle class="env-playhead" cx={playhead.px} cy={playhead.py} r={nodeR - 0.5} fill={playheadCss} />{/if}
  {/if}

  {#if heldPx && motion.dragGuides}
    <g class="env-guides">
      <line x1={geom.x0} y1={heldPx.py} x2={heldPx.px} y2={heldPx.py} stroke={nodeCss} stroke-width="1" stroke-dasharray="3 3" opacity="0.75" />
      <line x1={heldPx.px} y1={heldPx.py} x2={heldPx.px} y2={baseY} stroke={nodeCss} stroke-width="1" stroke-dasharray="3 3" opacity="0.75" />
      <rect x={heldPx.px - 1.5} y={baseY - 4} width="3" height="4" fill={nodeCss} />
      <rect x={geom.x0} y={heldPx.py - 1.5} width="4" height="3" fill={nodeCss} />
    </g>
  {/if}

  {#each pulses as p (p.key)}
    <circle class="env-pulse" cx={p.px} cy={p.py} r={nodeR + 2} fill="none" stroke={playheadCss} stroke-width="2" />
  {/each}

  {#each nodesPx as node (node.i)}
    {#if !linked || node.i > 0}
    {#if motion.growHand && (node.i === hover || node.i === held)}
      <circle class="env-hover-ring" cx={node.px} cy={node.py} r={radiusOf(node.i) + 3} fill="none" stroke={lineCss} stroke-width="1.5" opacity="0.7" />
    {/if}
    {#if fxLive && motion.sustainBreath && run?.holding && node.i === sustainIndex}
      <circle class="env-breathe" cx={node.px} cy={node.py} r={nodeR + 4} fill={withAlpha(sustainCss, 0.35)} />
    {/if}
    <circle class="env-node" cx={node.px} cy={node.py} r={radiusOf(node.i)} data-env-node={node.i}
            data-envelope-stage={linked ? points[node.i]?.id : undefined}
            fill={node.i === sustainIndex ? sustainCss : nodeCss}
            stroke="rgba(0,0,0,0.5)" stroke-width="1"
            class:active={node.i === activeIndex}
            class:env-pop={pointsIn && opened} class:env-unpopped={pointsIn && !opened}
            style={pointsIn ? `animation-delay:${node.i * 90}ms;` : undefined} />
    {#if linked}
      {@const stage = points[node.i]?.id ?? ''}
      <!-- A dark edge under the letter, so where it does meet the line it is still a letter. -->
      <text class="stage-letter" x={labelAt[node.i]?.x ?? node.px} y={labelAt[node.i]?.y ?? node.py - 8}
        fill={node.i === activeIndex ? sustainCss : nodeCss} text-anchor="middle" dominant-baseline="central"
        font-size="9" font-weight="700" font-family="sans-serif"
      >{stage.slice(0,1).toUpperCase()}</text>
    {/if}
    {/if}
  {/each}

  {#if playhead && run}
    <!-- Its own run's playhead, over the points: it waits on the sustain point, and has to be seen there. -->
    <circle class="env-playhead" cx={playhead.px} cy={playhead.py} r={nodeR + 1.5} fill={playheadCss} stroke="rgba(0,0,0,0.6)" stroke-width="1.25" />
  {/if}

  {#each words as w (w.key)}
    <g class="env-word-rise"><text class="stage-letter env-word" x={w.px} y={w.py} text-anchor="middle" fill={playheadCss} font-size="10" font-weight="800" font-family="sans-serif" letter-spacing="1">{w.text}</text></g>
  {/each}

  {#if readout}
    <text class="stage-letter env-readout" x={readout.x} y={readout.y} text-anchor={readout.anchor} fill={nodeCss} font-size="10" font-weight="700" font-family="monospace">{readout.text}</text>
  {/if}
  {#if linked && activeIndex > 0 && points[activeIndex]}
    {@const stage = points[activeIndex].id}
    <!-- The value being dragged. It was 8px, small enough that the stage letter in it was a guess. -->
    <text class="stage-letter" x={width - 7} y={13} text-anchor="end" fill={nodeCss} font-size="11" font-weight="700" font-family="monospace"
    >{stage === 'sustain' ? 'HOLD (view only)' : stage === 'decay' && linked.sustain
      ? `D ${cfg.__stageValues?.decay ?? linked.decay.defaultValue} / S ${cfg.__stageValues?.sustain ?? linked.sustain.defaultValue}`
      : `${stage.slice(0,1).toUpperCase()} ${cfg.__stageValues?.[stage] ?? linked[stage]?.defaultValue}`}</text>
  {/if}
</svg>

<style>
  .envelope { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
  circle.active { filter: drop-shadow(0 0 3px rgba(255,255,255,0.6)); }
  .axis-label { paint-order: stroke; stroke: rgba(0, 0, 0, 0.7); stroke-width: 2.5px; stroke-linejoin: round; opacity: 0.8; }
  .stage-letter { paint-order: stroke; stroke: rgba(0, 0, 0, 0.85); stroke-width: 3px; stroke-linejoin: round; }
  /* Opening: the line drawn on (its length normalised to 1), the fill coming up under it, the
     points popping in one after another. Held at the start until the first painted frame. */
  .env-undrawn { stroke-dasharray: 1; stroke-dashoffset: 1; }
  .env-draw { stroke-dasharray: 1; animation: env-draw 900ms ease-out both; }
  .env-hidden { opacity: 0; }
  .env-fill-in { animation: env-fill-in 700ms ease-out 350ms both; }
  .env-unpopped { transform: scale(0); transform-box: fill-box; transform-origin: center; }
  .env-pop { transform-box: fill-box; transform-origin: center; animation: env-pop 380ms cubic-bezier(.3, 1.6, .5, 1) both; }
  .env-pulse { transform-box: fill-box; transform-origin: center; animation: env-pulse 650ms ease-out both; }
  .env-breathe { animation: env-breathe 1.6s ease-in-out infinite; }
  .env-glow-live { animation: env-breathe 1.2s ease-in-out infinite; }
  .env-word-rise { animation: env-rise 1050ms ease-out both; }
  @keyframes env-draw { from { stroke-dashoffset: 1; } to { stroke-dashoffset: 0; } }
  @keyframes env-fill-in { from { opacity: 0; } to { opacity: 1; } }
  @keyframes env-pop { from { transform: scale(0); } to { transform: scale(1); } }
  @keyframes env-pulse { from { transform: scale(1); opacity: 0.95; } to { transform: scale(2.6); opacity: 0; } }
  @keyframes env-breathe { 0%, 100% { opacity: 1; } 50% { opacity: 0.35; } }
  @keyframes env-rise { 0% { transform: translateY(4px); opacity: 0; } 15% { opacity: 1; } 70% { opacity: 1; } 100% { transform: translateY(-14px); opacity: 0; } }
</style>
