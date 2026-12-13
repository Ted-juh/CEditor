<script>
  // Gesture Looper — a stack of lanes, each showing its recorded value-over-loop
  // gesture as a filled curve, with a shared playhead sweeping the loop. Visual
  // only; recording + the clock are driven by the preview surface, which shares
  // looperLayout geometry (pad = 8). Live clock arrives via Looper.__phase, the
  // in-progress recording via Looper.__recLane / __recPoints.
  //
  // Its motion (utils/looperMotion.js; the Components showcase's Looper), drawn here and never sent: the
  // lanes flashing as the loop comes round, a wash behind the playhead, the part of each curve played
  // this lap lit, lamps counting the laps; the bead glowing by its value, each lane's value as a number,
  // a spark where a curve turns, a level at each lane's end; the lane being recorded rimmed in red, the
  // pen and its last stroke, the old take fading as a new one settles; and a Demo that draws takes by a
  // hand drawn as one, or turns each curve into the next shape, in Preview only (`__testSignals`: never
  // in a plug-in), a hand that records taking it over. Only in Preview and the player (`live`). Every
  // layer is drawn after what the behaviour checks read (the first lane-coloured path, the first line
  // 1.5 wide), and none of it is a line 1.5 wide.
  import { onDestroy, untrack } from 'svelte';
  import {
    looperMotionOf, drawDemoAt, shapesDemoAt, demoPlays, lapped, flashAt, lampOf, trailSlices, turningPoints, passed,
    sparkAt, readoutText, recPulseAt, penStroke, swapAt, takesDiffer, LAP_LAMPS, FLASH_MS, SPARK_MS, SWAP_MS,
  } from '../utils/looperMotion.js';
  import {
    looperConfig, looperPhase, looperLanes, looperGeometry, laneRect, laneToPx,
    looperGridLines,
    normalizeGesture, laneValueAt,
  } from '../utils/looperLayout.js';
  // Reuse the SAME major/minor tick generator the sliders use for value divisions.
  import { buildSliderTickStops } from '../utils/sliderGeometry.js';

  let { control = null, width = 0, height = 0, tone = (colour) => colour, live = false } = $props();

  const PAD = 8;
  const SAMPLES = 48; // curve resolution per lane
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
  const LANE_PALETTE = ['rgba(57,217,138,1)', 'rgba(91,155,213,1)', 'rgba(242,153,74,1)', 'rgba(155,138,255,1)', 'rgba(242,201,76,1)', 'rgba(235,87,87,1)'];

  let cfg = $derived(looperConfig(control));
  // Synced, the grid marks bars and beats rather than plain quarters. The meter
  // arrives as __beatsPerBar from the preview surface (the transport owns it).
  let gridLines = $derived(looperGridLines(control, cfg.__beatsPerBar ?? 4));
  let phase = $derived(looperPhase(control));
  let lanes = $derived(looperLanes(control));
  let geom = $derived(looperGeometry(width, height, Math.max(1, lanes.length), PAD));

  let laneCss = $derived(css(cfg.laneColour, 'rgba(14,14,19,1)'));
  let gridCss = $derived(css(cfg.gridColour, 'rgba(255,255,255,0.13)'));
  let playCss = $derived(css(cfg.playheadColour, 'rgba(255,255,255,1)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));
  let labelSize = $derived(Math.max(8, Math.min(n(font?.size, 10), 12)));

  let recLane = $derived(cfg.__recLane !== undefined && cfg.__recLane !== null ? n(cfg.__recLane, -1) : -1);

  // --- Motion ------------------------------------------------------------------------------------------
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);
  let motion = $derived(looperMotionOf(cfg));
  let shows = $derived(live);                                   // information: what was played, the values, the laps
  let fxLive = $derived(live && !prefersReducedMotion());       // motion
  let demoOn = $derived(fxLive && motion.demo !== 'off' && cfg.__testSignals !== false);
  let now = $state(nowMs());
  let frame = 0;
  let until = 0;
  const runsOn = () => demoOn || (fxLive && motion.recGlow && recLane >= 0);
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

  // The Demo: takes drawn by a hand drawn as one, or curves turning into the next shape, while no hand
  // records and for a while after one lets go. Drawn only: the lanes sent are the real ones.
  const demoSince = nowMs();
  let releasedAt = $state(-1);
  let wasRec = false;
  $effect(() => {
    const r = recLane >= 0;
    untrack(() => {
      if (wasRec && !r) { releasedAt = nowMs(); kick(16); }
      wasRec = r;
    });
  });
  let demoPlaying = $derived(demoOn && demoPlays(now, releasedAt, recLane >= 0));
  let draw = $derived(demoPlaying && motion.demo === 'draw' ? drawDemoAt(now - demoSince, lanes.length, lanes.map((l) => l.points)) : null);
  let morph = $derived(demoPlaying && motion.demo === 'shapes' ? shapesDemoAt(now - demoSince, lanes.length) : null);
  let shown = $derived(draw ? lanes.map((l, i) => ({ ...l, points: draw.takes[i] }))
    : morph ? lanes.map((l, i) => ({ ...l, points: morph[i] })) : lanes);
  // The lane being recorded and its take so far: a hand's, or the Demo's.
  let recShown = $derived(recLane >= 0 ? recLane : draw?.drawing ? draw.lane : -1);
  let recPoints = $derived(recLane >= 0 ? (Array.isArray(cfg.__recPoints) ? cfg.__recPoints : []) : draw?.drawing ? draw.partial : []);

  // Laps: the loop coming round.
  let laps = $state(0);
  let lapAt = $state(-1);
  let lastPhase = untrack(() => phase);
  // Sparks where a curve turns, as the playhead passes.
  let sparks = $state.raw([]);              // { lane, t, v, at }
  let turns = $derived(fxLive && motion.peakSpark ? shown.map((l) => turningPoints(l.points, l.rest)) : []);
  $effect(() => {
    const p = phase;
    untrack(() => {
      if (!live) { lastPhase = p; return; }
      const t = nowMs();
      if (lapped(lastPhase, p)) {
        laps += 1;
        lapAt = t;
        if (fxLive && motion.lapFlash) kick(FLASH_MS);
      }
      if (fxLive && motion.peakSpark && p !== lastPhase) {
        const fresh = [];
        turns.forEach((list, lane) => { for (const tp of list) if (passed(lastPhase, p, tp.t)) fresh.push({ lane, t: tp.t, v: tp.v, at: t }); });
        if (fresh.length) {
          sparks = [...sparks.filter((s) => t - s.at < SPARK_MS), ...fresh].slice(-16);
          kick(SPARK_MS);
        }
      }
      lastPhase = p;
    });
  });

  // A take swapped: a new one recorded, or the Demo's hand letting one go. The old one fades out.
  let swaps = $state.raw(new Map());        // lane -> { old, at }
  let lastTakes = null;
  let lastSource = '';
  $effect(() => {
    const takes = shown.map((l) => l.points);
    const source = draw ? 'draw' : morph ? 'shapes' : 'real';
    untrack(() => {
      if (fxLive && motion.takeSwap && lastTakes && source === lastSource && source !== 'shapes') {
        const t = nowMs();
        let next = null;
        takes.forEach((take, i) => {
          if (recShown === i || !takesDiffer(lastTakes[i] ?? [], take)) return;
          next = next ?? new Map(swaps);
          next.set(i, { old: lastTakes[i] ?? [], at: t });
        });
        if (next) { swaps = next; kick(SWAP_MS); }
      }
      lastTakes = takes;
      lastSource = source;
    });
  });

  /** A take as an SVG path across a lane, from `t0` to `t1` of the loop. */
  function curve(rect, pts, rest, t0 = 0, t1 = 1) {
    if (!Array.isArray(pts) || pts.length < 2 || t1 <= t0) return '';
    const steps = Math.max(2, Math.ceil(SAMPLES * (t1 - t0)));
    const out = [];
    for (let k = 0; k <= steps; k += 1) {
      const t = t0 + ((t1 - t0) * k) / steps;
      const q = laneToPx(rect, t, laneValueAt(pts, t, rest));
      out.push(`${q.px.toFixed(1)},${q.py.toFixed(1)}`);
    }
    return `M ${out.join(' L ')}`;
  }

  // Value-scale divisions (horizontal lines per lane), from the shared generator.
  let divs = $derived(cfg.showDivisions === true
    ? buildSliderTickStops({ majorTickCount: n(cfg.majorTickCount, 5), minorTickCount: n(cfg.minorTickCount, 0) })
    : { major: [], minor: [] });

  // Per-lane render model: rect, colour, gesture path, live dot, playhead value.
  let rows = $derived.by(() => shown.map((l, i) => {
    const rect = laneRect(geom, i);
    const colour = l.colour ? css(l.colour) : LANE_PALETTE[i % LANE_PALETTE.length];
    // In-progress recording overrides the stored points for this lane.
    const pts = recShown === i ? normalizeGesture(recPoints) : l.points;
    let d = '';
    let fill = '';
    if (pts.length >= 2) {
      const step = [];
      for (let k = 0; k <= SAMPLES; k += 1) {
        const t = k / SAMPLES;
        const q = laneToPx(rect, t, laneValueAt(pts, t, l.rest));
        step.push(`${q.px.toFixed(1)},${q.py.toFixed(1)}`);
      }
      d = `M ${step.join(' L ')}`;
      const base = rect.y + rect.h;
      fill = `${d} L ${(rect.x + rect.w).toFixed(1)} ${base.toFixed(1)} L ${rect.x.toFixed(1)} ${base.toFixed(1)} Z`;
    }
    const headV = pts.length ? laneValueAt(pts, phase, l.rest) : l.rest;
    const head = laneToPx(rect, phase, headV);
    return { i, l, rect, colour, d, fill, head, headV, pts, hasGesture: pts.length >= 2, recording: recShown === i };
  }));
</script>

<!-- data-lp-*: the Demo drawing, a hand recording, the laps counted, for the checks to read. -->
<svg class="looper" data-lp-demo={demoPlaying ? motion.demo : ''} data-lp-rec={recLane >= 0 ? '1' : '0'} data-lp-laps={laps} width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}>
  {#each rows as row (row.i)}
    <rect x={row.rect.x} y={row.rect.y} width={row.rect.w} height={row.rect.h} rx="6" fill={laneCss} stroke="rgba(0,0,0,0.5)" stroke-width="1" />
    {#if cfg.showGrid !== false}
      {#each gridLines as g (g.t)}
        <line x1={row.rect.x + row.rect.w * g.t} y1={row.rect.y} x2={row.rect.x + row.rect.w * g.t} y2={row.rect.y + row.rect.h}
              stroke={gridCss} stroke-width={g.major ? 1.5 : 1} opacity={g.major ? 1 : 0.55} />
      {/each}
      <line x1={row.rect.x} y1={row.rect.y + row.rect.h / 2} x2={row.rect.x + row.rect.w} y2={row.rect.y + row.rect.h / 2} stroke={gridCss} stroke-width="1" opacity="0.6" />
    {/if}
    <!-- value-scale divisions (horizontal; same generator as the sliders' ticks) -->
    {#each divs.minor as dv (`mn${row.i}_${dv.key}`)}
      {@const dy = row.rect.y + (1 - dv.normalized) * row.rect.h}
      <line x1={row.rect.x} y1={dy} x2={row.rect.x + row.rect.w} y2={dy} stroke={labelCss} stroke-width="1" opacity="0.1" />
    {/each}
    {#each divs.major as dv (`mj${row.i}_${dv.key}`)}
      {@const dy = row.rect.y + (1 - dv.normalized) * row.rect.h}
      <line x1={row.rect.x} y1={dy} x2={row.rect.x + row.rect.w} y2={dy} stroke={labelCss} stroke-width="1" opacity="0.2" />
    {/each}

    {#if fxLive && motion.playheadTrail && cfg.showPlayhead !== false}
      {#each trailSlices(phase) as sl, k (k)}
        <rect class="lp-trail" x={row.rect.x + row.rect.w * sl.t0} y={row.rect.y} width={Math.max(0, row.rect.w * (sl.t1 - sl.t0))} height={row.rect.h} fill={playCss} opacity={sl.a.toFixed(3)} />
      {/each}
    {/if}

    {#if row.hasGesture}
      <path d={row.fill} fill={row.colour} opacity="0.16" />
      <path d={row.d} fill="none" stroke={row.colour} stroke-width="2" stroke-linecap="round" stroke-linejoin="round" opacity={row.l.enabled ? 1 : 0.4} />
    {:else}
      <text x={row.rect.x + row.rect.w / 2} y={row.rect.y + row.rect.h / 2 + 3} font-size={labelSize} fill={tone('rgba(140,140,150,0.7)')} text-anchor="middle">
        {row.recording ? 'recording…' : 'press & move to record'}
      </text>
    {/if}

    <!-- lane label + REC dot -->
    <text x={row.rect.x + 6} y={row.rect.y + 12} font-size={labelSize} fill={row.l.enabled ? labelCss : tone('rgba(150,150,160,0.5)')} style="letter-spacing:.02em">{row.l.label}</text>
    {#if row.recording}
      <circle cx={row.rect.x + row.rect.w - 10} cy={row.rect.y + 10} r="4" fill="rgba(235,87,87,1)" />
    {/if}

    <!-- playhead dot on the lane -->
    {#if row.hasGesture && fxLive && motion.beadGlow}
      <circle class="lp-bead-glow" cx={row.head.px} cy={row.head.py} r={(5 + 8 * row.headV).toFixed(2)} fill={row.colour} opacity={(0.2 + 0.4 * row.headV).toFixed(3)} />
    {/if}
    {#if row.hasGesture}
      <circle cx={row.head.px} cy={row.head.py} r="3.5" fill={playCss} stroke="rgba(0,0,0,0.5)" stroke-width="1" />
    {/if}
  {/each}

  <!-- shared playhead -->
  {#if cfg.showPlayhead !== false}
    {@const hx = geom.x0 + phase * geom.w}
    <line x1={hx} y1={geom.y0} x2={hx} y2={geom.y0 + geom.h} stroke={playCss} stroke-width="1.5" opacity="0.55" />
  {/if}

  {#each rows as row (`m${row.i}`)}
    {#if shows && motion.playedLit && row.hasGesture && !row.recording}
      <!-- The part of the take played this lap, lit. -->
      <path class="lp-played-glow" d={curve(row.rect, row.pts, row.l.rest, 0, phase)} fill="none" stroke={row.colour} stroke-width="7" stroke-linecap="round" opacity="0.18" />
      <path class="lp-played" d={curve(row.rect, row.pts, row.l.rest, 0, phase)} fill="none" stroke={row.colour} stroke-width="3.2" stroke-linecap="round" stroke-linejoin="round" />
    {/if}
    {#if fxLive && motion.takeSwap && swaps.get(row.i)}
      {@const sw = swaps.get(row.i)}
      {@const f = swapAt(now - sw.at)}
      {#if f}
        <path class="lp-ghost" d={curve(row.rect, sw.old, row.l.rest)} fill="none" stroke={row.colour} stroke-width="2" stroke-dasharray="3 3" opacity={(0.7 * f.ghost).toFixed(3)} />
        <path class="lp-take" d={row.d} fill="none" stroke={playCss} stroke-width="3" stroke-linecap="round" opacity={(0.65 * f.flash).toFixed(3)} />
      {/if}
    {/if}
    {#if fxLive && motion.lapFlash && lapAt >= 0}
      {@const f = flashAt(now - lapAt)}
      {#if f > 0.01}
        <rect class="lp-flash" x={row.rect.x} y={row.rect.y} width={row.rect.w} height={row.rect.h} rx="6" fill={playCss} opacity={(0.24 * f).toFixed(3)} />
      {/if}
    {/if}
    {#if fxLive && motion.peakSpark}
      {#each sparks.filter((sp) => sp.lane === row.i) as sp (`${sp.t}_${sp.at}`)}
        {@const k = sparkAt(now - sp.at)}
        {#if k}
          {@const q = laneToPx(row.rect, sp.t, sp.v)}
          <circle class="lp-spark" cx={q.px} cy={q.py} r={k.r.toFixed(2)} fill="none" stroke={row.colour} stroke-width="2" opacity={k.a.toFixed(3)} />
        {/if}
      {/each}
    {/if}
    {#if shows && motion.level}
      <!-- What the lane sends, as a level at its end. -->
      <rect class="lp-level-track" x={row.rect.x + row.rect.w - 6} y={row.rect.y + 4} width="3" height={Math.max(0, row.rect.h - 8)} rx="1.5" fill={gridCss} />
      <rect class="lp-level" x={row.rect.x + row.rect.w - 6} y={row.rect.y + 4 + (row.rect.h - 8) * (1 - row.headV)} width="3" height={Math.max(0, (row.rect.h - 8) * row.headV)} rx="1.5" fill={row.colour} opacity={row.l.enabled ? 1 : 0.4} />
    {/if}
    {#if shows && motion.readout && !row.recording}
      <text class="lp-readout" x={row.rect.x + row.rect.w - (motion.level ? 12 : 6)} y={row.rect.y + 12} font-size={labelSize} fill={row.colour} text-anchor="end" style="font-variant-numeric:tabular-nums">{readoutText(row.headV)}</text>
    {/if}
    {#if row.recording && fxLive && motion.recGlow}
      {@const pulse = recPulseAt(now)}
      <rect class="lp-rec-rim" x={row.rect.x - 1} y={row.rect.y - 1} width={row.rect.w + 2} height={row.rect.h + 2} rx="7" fill="none" stroke="rgba(235,87,87,1)" stroke-width="2" opacity={(0.45 + 0.55 * pulse).toFixed(3)} />
      <circle class="lp-rec-ring" cx={row.rect.x + row.rect.w - 10} cy={row.rect.y + 10} r={(4 + 4 * pulse).toFixed(2)} fill="none" stroke="rgba(235,87,87,1)" stroke-width="1.2" opacity={(0.8 * (1 - pulse)).toFixed(3)} />
    {/if}
    {#if row.recording && fxLive && motion.penTrail && recPoints.length}
      <!-- The pen's last stroke, the newest brightest, and its tip. -->
      {@const stroke = penStroke(recPoints, 12)}
      {#each stroke.slice(1) as p, k (k)}
        {@const a = laneToPx(row.rect, stroke[k].t, stroke[k].v)}
        {@const b = laneToPx(row.rect, p.t, p.v)}
        <line class="lp-pen-stroke" x1={a.px} y1={a.py} x2={b.px} y2={b.py} stroke={playCss} stroke-width="2.5" stroke-linecap="round" opacity={(0.15 + (0.75 * (k + 1)) / stroke.length).toFixed(3)} />
      {/each}
      {@const tip = laneToPx(row.rect, stroke[stroke.length - 1].t, stroke[stroke.length - 1].v)}
      <circle class="lp-pen-halo" cx={tip.px} cy={tip.py} r="8" fill={row.colour} opacity="0.3" />
      <circle class="lp-pen" cx={tip.px} cy={tip.py} r="3.5" fill={playCss} />
    {/if}
  {/each}

  {#if shows && motion.lapLamps}
    <!-- The laps, counted on lamps along the foot. -->
    {#each Array.from({ length: LAP_LAMPS }) as _, k (k)}
      {@const lit = lampOf(laps) === k}
      <circle class="lp-lamp" data-lit={lit ? '1' : '0'} cx={geom.x0 + geom.w - 4 - (LAP_LAMPS - 1 - k) * 10} cy={Math.min(height - 3, geom.y0 + geom.h + 4)} r="2.5"
              fill={lit ? playCss : gridCss} opacity={lit ? 1 : 0.8} />
    {/each}
  {/if}
</svg>

<style>
  .looper { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
</style>
