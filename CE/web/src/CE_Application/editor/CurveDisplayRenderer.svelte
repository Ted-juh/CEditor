<script>
  import { reducedMotionNow } from '../utils/motionPreference.js';
  // Curve Display — a frequency response, drawn: grid, the filled curve, a dot to take hold of and
  // a readout. One filter, with its dot at the cutoff; or an equaliser, with a dot per band and
  // the curve shaded from the 0 dB line. Visual only; following the linked controls and the drag
  // of a dot are the preview surface's, which shares curveLayout's geometry (pad = 10). The live
  // filter arrives as Curve.__cutoff / __resonance and the linked selector's choice as
  // Curve.__typeText; the live bands as Curve.__bands, and the one in hand as Curve.__activeBand.
  // Or an oscillator's waveform over a few cycles, shaded from its centre line, its live width
  // and level arriving as Curve.__waveWidth / __waveLevel and its selector's choice as
  // Curve.__shapeText.
  //
  // Its motion (utils/curveMotion.js; the Components showcase's Curve Display), drawn here and never
  // sent: the curve drawn on as the panel opens, a new shape eased into and the old one left as a
  // ghost, the line lit while it changes; the dot grown under the hand (`__hover`, `__held`), a ring
  // from a touch, guides and a readout while it is dragged; a filter's peak lit by its resonance, a
  // line down from its cutoff, its stop band shaded; an equaliser's band in hand drawn as its own
  // bell, its gain thrown up as it is let go, a tick as one crosses flat; a waveform scrolled, a dot
  // riding it, its shading swelling as its level changes; and a Demo that moves what is drawn in
  // Preview (`__testSignals`: never in a plug-in), a hand taking it over. A Demo moves the drawing
  // only: the display's values and any control it follows stay where they are. Only in Preview and
  // the player (`live`), never on the editor's canvas; under reduced motion nothing moves.
  // Nothing here is filtered: a glow is a wide stroke or a gradient (WebKitGTK reruns a filter under
  // anything that moves).
  import { onDestroy, untrack } from 'svelte';
  import {
    curveConfig, curveFilter, curveGeometry, curvePoints, curveDotPx, curveGridHz, curveGridDb,
    curveXForHz, curveYForDb, curveHz, formatCurveHz, curveMode, curveBands, curveEqPoints,
    curveBandPx, curveBandDb, formatCurveDb, curveWave, curveWavePoints, curveWaveDotPx, curveWaveY,
    formatCurveWave, curveRange,
  } from '../utils/curveLayout.js';
  import {
    curveMotionOf, curveDemoFor, demoRuns, demoSweep, demoTour, demoShape, drawnOn, curveYAt, sampleCurveYs,
    mixCurveYs, morphProgress, ghostOpacity, glowAt, curveShapeKey, growScale, rippleAt, thrownAt, tickAt,
    crossedFlat, stopBands, scrollPhase, scanPhase, breathAt,
    DRAW_ON_MS, GHOST_HOLD_MS, GHOST_FADE_MS, GLOW_MS, RIPPLE_MS, THROW_MS, TICK_MS, BREATH_MS,
  } from '../utils/curveMotion.js';

  let { control = null, width = 0, height = 0, live = false } = $props();

  const PAD = 10;
  function css(hex, fallback) {
    const s = String(hex ?? '').replace(/^#/, '').trim();
    if (/^[0-9a-fA-F]{8}$/.test(s)) {
      const a = parseInt(s.slice(0, 2), 16) / 255;
      return `rgba(${parseInt(s.slice(2, 4), 16)},${parseInt(s.slice(4, 6), 16)},${parseInt(s.slice(6, 8), 16)},${a})`;
    }
    if (/^[0-9a-fA-F]{6}$/.test(s)) return `rgba(${parseInt(s.slice(0, 2), 16)},${parseInt(s.slice(2, 4), 16)},${parseInt(s.slice(4, 6), 16)},1)`;
    return fallback;
  }
  function n(v, f = 0) { const x = Number(v); return Number.isFinite(x) ? x : f; }
  function prefersReducedMotion() { return reducedMotionNow(); }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);

  let cfg = $derived(curveConfig(control));
  let geom = $derived(curveGeometry(width, height, PAD));
  let mode = $derived(curveMode(cfg));
  let eq = $derived(mode === 'eq');
  let isWave = $derived(mode === 'wave');

  // --- Motion ----------------------------------------------------------------------------------------
  let motion = $derived(curveMotionOf(cfg));
  // What moves, moves only where motion is wanted. What only says something where the curve is (the stop
  // band, the cutoff's line, the peak's light, the band in hand's bell, a dot grown, the guides and the
  // readout under a hand) is drawn under reduced motion too: a still picture of it moves nothing.
  let fxLive = $derived(live && !prefersReducedMotion());
  let held = $derived(cfg.__held === true);
  let hover = $derived(Number.isInteger(cfg.__hover) ? cfg.__hover : -1);
  let demo = $derived(curveDemoFor(motion, cfg));
  let demoOn = $derived(fxLive && demo !== 'off' && cfg.__testSignals !== false);
  let scrolling = $derived(isWave && fxLive && motion.waveScroll);

  // A clock of its own, while a Demo runs, a waveform scrolls or something fades.
  let now = $state(nowMs());
  let frame = 0;
  let until = 0;
  const runsOn = () => demoOn || scrolling || (isWave && fxLive && motion.scanDot);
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

  // What is drawn: the display's own values and its links', or the Demo's while it runs.
  const demoSince = nowMs();
  let releasedAt = $state(-1);
  let demoing = $derived(demoOn && demoRuns(now, { held, releasedAt }));
  let filter = $derived.by(() => {
    const own = curveFilter(cfg, { cutoff: cfg.__cutoff, resonance: cfg.__resonance, typeText: cfg.__typeText });
    return demoing && demo === 'sweep' ? { ...own, ...demoSweep(now - demoSince) } : own;
  });
  let wave = $derived.by(() => {
    const own = curveWave(cfg, { waveWidth: cfg.__waveWidth, waveLevel: cfg.__waveLevel, shapeText: cfg.__shapeText });
    return demoing && demo === 'cycle' ? { ...own, shape: demoShape(now - demoSince) } : own;
  });
  let ownBands = $derived(eq ? curveBands(cfg, cfg.__bands) : []);
  let tour = $derived(demoing && demo === 'tour' ? demoTour(now - demoSince, ownBands.length) : null);
  let bands = $derived.by(() => {
    if (!tour || tour.band < 0) return ownBands;
    const gain = demoTour(now - demoSince, ownBands.length, ownBands[tour.band].gain).gain;
    return ownBands.map((band, index) => (index === tour.band ? { ...band, gain } : band));
  });
  let activeIndex = $derived(tour ? tour.band : (Number.isInteger(cfg.__activeBand) ? cfg.__activeBand : -1));
  let activeBand = $derived(bands[activeIndex] ?? null);

  let points = $derived(isWave ? curveWavePoints(wave, geom) : (eq ? curveEqPoints(bands, geom, cfg) : curvePoints(filter, geom, cfg)));
  let baseY = $derived(geom.y0 + geom.h);
  let rightX = $derived(geom.x0 + geom.w);
  // A filter is shaded down to the floor; an equaliser from the 0 dB line, so a cut reads as a cut.
  let shadeY = $derived(isWave ? curveWaveY(0, 1, geom) : (eq ? curveYForDb(0, geom, cfg) : baseY));
  let dot = $derived(isWave ? curveWaveDotPx(wave, geom) : curveDotPx(filter, geom, cfg));
  let bandDots = $derived(bands.map((band) => curveBandPx(band, geom, cfg)));
  // The dot a hand has, or would take: the one dot, or the equaliser's band in hand.
  let handDot = $derived(eq ? (bandDots[activeIndex] ?? null) : dot);
  let shapeKey = $derived(curveShapeKey(mode, { filter, bands, wave }));

  // What the curve and the hand did, remembered by when.
  let openedAt = $state(-1);
  let morph = $state.raw(null);           // { from, at }: the heights it is eased from
  let ghost = $state.raw(null);           // { line, at }: the shape it was
  let changedAt = $state(-1);
  let ripple = $state.raw(null);          // { px, py, at }
  let thrown = $state.raw(null);          // { text, px, py, at }
  let flat = $state.raw(null);            // { px, at }
  let levelAt = $state(-1);
  let lastKey = null;
  let lastPoints = null;
  let lastShown = null;
  let lastHeld = false;
  let lastActive = null;                  // the band in hand as it was last drawn: { text, px, py }
  let lastGains = [];
  let lastLevel = null;
  const lineOf = (list) => list.map((p) => `${p.x.toFixed(1)},${p.y.toFixed(1)}`).join(' ');
  let samples = $derived(Math.max(48, Math.ceil(geom.w / 2) + 1));
  $effect(() => {
    const f = fxLive;
    untrack(() => { openedAt = f ? nowMs() : -1; if (f && motion.drawOn) kick(DRAW_ON_MS + 50); });
  });
  $effect(() => {
    const key = shapeKey, pts = points, h = held, hand = handDot, act = activeBand, list = bands, level = wave.level;
    untrack(() => {
      const t = nowMs();
      if (fxLive) {
        if (lastKey !== null && key !== lastKey && lastPoints) {
          // A waveform that scrolls is not eased: its points are not where they are drawn.
          if (motion.morphMs > 0 && !scrolling) {
            morph = { from: sampleCurveYs(lastShown ?? lastPoints, geom.x0, geom.w, samples), at: t };
            kick(motion.morphMs + 50);
          }
          if (motion.ghost) { ghost = { line: lineOf(lastPoints), at: t }; kick(GHOST_HOLD_MS + GHOST_FADE_MS + 50); }
        }
        if (motion.lineGlow && lastPoints && pts !== lastPoints) { changedAt = t; kick(GLOW_MS + 50); }
        if (h !== lastHeld) {
          if (h && motion.touchRipple && hand) { ripple = { px: hand.px, py: hand.py, at: t }; kick(RIPPLE_MS + 50); }
          if (!h) releasedAt = t;
        }
        if (eq) {
          if (motion.gainThrown && lastActive && !act) { thrown = { ...lastActive, at: t }; kick(THROW_MS + 50); }
          if (motion.flatTick) {
            list.forEach((band, index) => {
              if (crossedFlat(lastGains[index], band.gain)) { flat = { px: curveBandPx(band, geom, cfg).px, at: t }; kick(TICK_MS + 50); }
            });
          }
        }
        if (isWave && motion.levelBreath && lastLevel !== null && level !== lastLevel) { levelAt = t; kick(BREATH_MS + 50); }
      }
      lastKey = key;
      lastPoints = pts;
      lastHeld = h;
      lastActive = act && hand ? { text: formatCurveDb(curveBandDb(act, cfg)), px: hand.px, py: hand.py } : null;
      lastGains = list.map((band) => band.gain);
      lastLevel = level;
    });
  });

  // The curve as it is drawn: eased from the shape it was, while a morph runs.
  let morphP = $derived(fxLive && morph && motion.morphMs > 0 ? morphProgress(now - morph.at, motion.morphMs) : 1);
  let shown = $derived(morphP < 1 && !scrolling
    ? mixCurveYs(morph.from, sampleCurveYs(points, geom.x0, geom.w, samples), morphP, geom.x0, geom.w)
    : points);
  $effect(() => { lastShown = shown; });
  // A scrolled waveform is drawn a cycle longer and moved left by how far through a cycle it is.
  let cycleW = $derived(geom.w / Math.max(1, wave.cycles));
  let scrollPoints = $derived(scrolling ? curveWavePoints({ ...wave, cycles: wave.cycles + 1 }, { ...geom, w: cycleW * (wave.cycles + 1) }) : null);
  let scrollOff = $derived(scrolling ? scrollPhase(now) * cycleW : 0);
  let drawn = $derived(scrollPoints ?? shown);
  let line = $derived(lineOf(drawn));
  let area = $derived(drawn.length
    ? `${drawn[0].x.toFixed(1)},${shadeY.toFixed(1)} ${line} ${drawn[drawn.length - 1].x.toFixed(1)},${shadeY.toFixed(1)}`
    : '');
  let drawP = $derived(fxLive && motion.drawOn && openedAt >= 0 ? drawnOn(now - openedAt) : 1);
  let ghostA = $derived(fxLive && ghost ? ghostOpacity(now - ghost.at) : 0);
  let glow = $derived(fxLive && motion.lineGlow && changedAt >= 0 ? glowAt(now - changedAt) : 0);
  let rippled = $derived(fxLive && ripple ? rippleAt(now - ripple.at, Math.max(2, n(cfg.dotRadius, 6))) : null);
  let throwing = $derived(fxLive && thrown ? thrownAt(now - thrown.at) : null);
  let ticked = $derived(fxLive && flat ? tickAt(now - flat.at) : 0);
  let breath = $derived(fxLive && isWave && motion.levelBreath && levelAt >= 0 ? breathAt(now - levelAt) : 0);
  let scan = $derived.by(() => {
    if (!(isWave && fxLive && motion.scanDot)) return null;
    const x = geom.x0 + scanPhase(now) * geom.w;
    return { px: x, py: curveYAt(drawn, x + scrollOff) };
  });
  // The hand's aids show while a hand has the dot, never while the Demo moves it.
  let inHand = $derived(live && held && !!handDot);
  let stops = $derived(mode === 'filter' && live && motion.stopBand
    ? stopBands(filter.filterType, dot.px, geom.x0, geom.w, geom.w / Math.log2(curveRange(cfg).high / curveRange(cfg).low))
    : []);
  let bandBell = $derived.by(() => {
    if (!(eq && live && motion.bandLit && activeBand)) return '';
    const bell = curveEqPoints([activeBand], geom, cfg);
    return `${geom.x0.toFixed(1)},${shadeY.toFixed(1)} ${lineOf(bell)} ${rightX.toFixed(1)},${shadeY.toFixed(1)}`;
  });

  // A response is ruled in decades and decibels; a waveform at each cycle and at its centre line.
  let gridV = $derived(cfg.showGrid === false ? []
    : isWave ? Array.from({ length: wave.cycles - 1 }, (_, i) => ({ hz: i + 1, label: '', x: geom.x0 + ((i + 1) * geom.w) / wave.cycles }))
      : curveGridHz(cfg).map((g) => ({ ...g, x: curveXForHz(g.hz, geom, cfg) })));
  let gridH = $derived(cfg.showGrid === false ? []
    : isWave ? [{ db: 0, y: curveWaveY(0, 1, geom) }]
      : curveGridDb(cfg).map((db) => ({ db, y: curveYForDb(db, geom, cfg) })));

  let padCss = $derived(css(cfg.padColour, 'rgba(20,20,20,1)'));
  let gridCss = $derived(css(cfg.gridColour, 'rgba(255,255,255,0.09)'));
  let lineCss = $derived(css(cfg.lineColour, 'rgba(91,155,213,1)'));
  let fillCss = $derived(css(cfg.fillColour, 'rgba(91,155,213,0.2)'));
  let dotCss = $derived(css(cfg.dotColour, 'rgba(242,242,242,1)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));
  let lineW = $derived(Math.max(0.5, n(cfg.lineWidth, 2)));
  let dotR = $derived(Math.max(2, n(cfg.dotRadius, 6)));
  // A band's dot carries its number, so it is never too small to read one.
  let bandR = $derived(cfg.showLabels !== false ? Math.max(dotR, 7) : dotR);
  // Grown under the hand: the dot the pointer is over, and more the one it holds.
  const grown = (index) => (live && motion.growHand
    ? growScale(hover === index, held && (eq ? activeIndex === index : true))
    : 1);

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));
  let labelSize = $derived(Math.max(8, n(font?.size, 11)));
  // An equaliser has no one frequency to state: its readout is the band in hand, while it is.
  let readout = $derived(isWave ? formatCurveWave(wave) : eq
    ? (activeBand ? `${formatCurveHz(curveHz(activeBand.freq, cfg))}  ${formatCurveDb(curveBandDb(activeBand, cfg))}` : '')
    : formatCurveHz(curveHz(filter.cutoff, cfg)));
  // Beside the dot in hand: where it is and how much, in the plot's own terms.
  let dragWords = $derived(!inHand || !motion.dragReadout ? ''
    : isWave ? `${formatCurveWave(wave)}  ${Math.round(wave.level * 100)}%`
      : eq ? (activeBand ? `${formatCurveHz(curveHz(activeBand.freq, cfg))}  ${formatCurveDb(curveBandDb(activeBand, cfg))}` : '')
        : `${formatCurveHz(curveHz(filter.cutoff, cfg))}  ${Math.round(filter.resonance * 100)}%`);
  let uid = $derived(String(control?._children?.Core?.id ?? 'x'));
  let clipId = $derived(`curve-clip-${uid}`);
</script>

<svg class="curve" width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}
  data-mode={mode} data-filter-type={mode === 'filter' ? filter.filterType : undefined} data-slope={mode === 'filter' ? filter.slope : undefined}
  data-wave={isWave ? wave.shape : undefined}>
  <defs>
    <!-- Drawn on: the curve and its fill are let out from the left as the panel opens. -->
    <clipPath id={clipId}><rect x={geom.x0} y={geom.y0} width={geom.w * drawP} height={geom.h} rx="3" /></clipPath>
    {#if mode === 'filter' && live && motion.peakGlow}
      <radialGradient id={`curve-peak-${uid}`}>
        <stop offset="0" stop-color={lineCss} stop-opacity="0.9" />
        <stop offset="1" stop-color={lineCss} stop-opacity="0" />
      </radialGradient>
    {/if}
  </defs>
  <rect x={geom.x0} y={geom.y0} width={geom.w} height={geom.h} fill={padCss} stroke={gridCss} stroke-width="1" rx="3" />

  {#each gridV as g (g.hz)}
    <line x1={g.x} y1={geom.y0} x2={g.x} y2={baseY} stroke={gridCss} stroke-width="1" />
    {#if cfg.showLabels !== false && g.label}
      <!-- A label with no room left before the plot's edge goes on the other side of its line. -->
      {@const tight = g.x + 3 + String(g.label).length * Math.max(7, labelSize - 2) * 0.62 > geom.x0 + geom.w}
      <text x={tight ? g.x - 3 : g.x + 3} y={baseY - 3} text-anchor={tight ? 'end' : 'start'} font-size={Math.max(7, labelSize - 2)} fill={labelCss} opacity="0.7">{g.label}</text>
    {/if}
  {/each}
  {#each gridH as g (g.db)}
    <line x1={geom.x0} y1={g.y} x2={rightX} y2={g.y} stroke={gridCss} stroke-width={g.db === 0 ? 1.5 : 1} />
  {/each}

  <g clip-path={`url(#${clipId})`}>
    {#each stops as band, index (index)}
      <rect class="curve-stop" x={band.x} y={geom.y0} width={band.w} height={geom.h} fill={labelCss} opacity="0.13" />
    {/each}
    {#if bandBell}<polygon class="curve-band-lit" points={bandBell} fill={lineCss} opacity="0.32" />{/if}
    {#if ghostA > 0}
      <polyline class="curve-ghost" points={ghost.line} fill="none" stroke={lineCss} stroke-width={lineW} stroke-linejoin="round" stroke-dasharray="4 3" opacity={ghostA} />
    {/if}
    <g transform={scrollOff ? `translate(${(-scrollOff).toFixed(2)} 0)` : undefined}>
      {#if cfg.filled !== false}<polygon class="curve-fill" points={area} fill={fillCss} />{/if}
      {#if breath > 0}<polygon class="curve-breath" points={area} fill={lineCss} opacity={0.3 * breath} />{/if}
      {#if glow > 0}
        <polyline class="curve-glow" points={line} fill="none" stroke={lineCss} stroke-width={lineW + 6} stroke-linejoin="round" stroke-linecap="round" opacity={0.4 * glow} />
      {/if}
      <polyline class="curve-line" points={line} fill="none" stroke={lineCss} stroke-width={lineW} stroke-linejoin="round" stroke-linecap="round" />
    </g>
    {#if ticked > 0}
      <line class="curve-flat-tick" x1={flat.px} y1={shadeY - 9} x2={flat.px} y2={shadeY + 9} stroke={dotCss} stroke-width="2.5" stroke-linecap="round" opacity={ticked} />
    {/if}
  </g>

  {#if mode === 'filter' && live && motion.cutoffLine}
    <line class="curve-cutoff" x1={dot.px} y1={dot.py} x2={dot.px} y2={baseY} stroke={dotCss} stroke-width="1" stroke-dasharray="3 3" opacity="0.75" />
    <text class="curve-cutoff-hz" x={Math.max(geom.x0 + 18, Math.min(rightX - 18, dot.px))} y={baseY - 14} font-size={Math.max(7, labelSize - 1)} fill={dotCss} text-anchor="middle"
      stroke={padCss} stroke-width="3" stroke-linejoin="round" paint-order="stroke">{formatCurveHz(curveHz(filter.cutoff, cfg))}</text>
  {/if}
  {#if mode === 'filter' && live && motion.peakGlow}
    <circle class="curve-peak" cx={dot.px} cy={dot.py} r={dotR * 4.5} fill={`url(#curve-peak-${uid})`} opacity={filter.resonance} />
  {/if}
  {#if inHand && motion.dragGuides}
    <line class="curve-guide" x1={geom.x0} y1={handDot.py} x2={handDot.px} y2={handDot.py} stroke={dotCss} stroke-width="1" stroke-dasharray="2 3" opacity="0.7" />
    <line class="curve-guide" x1={handDot.px} y1={handDot.py} x2={handDot.px} y2={baseY} stroke={dotCss} stroke-width="1" stroke-dasharray="2 3" opacity="0.7" />
  {/if}
  {#if rippled}
    <circle class="curve-ripple" cx={ripple.px} cy={ripple.py} r={rippled.r} fill="none" stroke={dotCss} stroke-width="1.5" opacity={rippled.alpha} />
  {/if}
  {#if scan}
    <circle class="curve-scan" cx={scan.px} cy={scan.py} r={Math.max(2.5, dotR * 0.6)} fill={lineCss} stroke={padCss} stroke-width="1" />
  {/if}

  {#if cfg.showDot !== false}
    {#if eq}
      {#each bandDots as at, index (index)}
        {@const r = bandR * grown(index)}
        <circle class="curve-band" data-band={index + 1} cx={at.px} cy={at.py} {r} fill={dotCss} stroke="rgba(0,0,0,0.55)" stroke-width="1.5"
          opacity={activeBand && bands[index] !== activeBand ? 0.55 : 1} />
        {#if cfg.showLabels !== false}
          <text x={at.px} y={at.py} font-size={r * 1.4} font-weight="700" fill="rgba(0,0,0,0.85)" text-anchor="middle" dominant-baseline="central">{index + 1}</text>
        {/if}
      {/each}
    {:else}
      <circle class="curve-dot" cx={dot.px} cy={dot.py} r={dotR * grown(0)} fill={dotCss} stroke="rgba(0,0,0,0.55)" stroke-width="1.5" />
    {/if}
  {/if}
  {#if throwing}
    <text class="curve-thrown" x={thrown.px} y={thrown.py - bandR - 4 + throwing.dy} font-size={labelSize} font-weight="700" fill={dotCss} text-anchor="middle" opacity={throwing.alpha}
      stroke={padCss} stroke-width="3" stroke-linejoin="round" paint-order="stroke">{thrown.text}</text>
  {/if}
  {#if dragWords}
    <!-- Beside the dot, on whichever side has the room. -->
    {@const left = handDot.px > geom.x0 + geom.w * 0.6}
    <text class="curve-drag-readout" x={left ? handDot.px - dotR * 2 - 4 : handDot.px + dotR * 2 + 4} y={Math.max(geom.y0 + labelSize, handDot.py - dotR - 4)}
      font-size={labelSize} fill={dotCss} text-anchor={left ? 'end' : 'start'}
      stroke={padCss} stroke-width="3" stroke-linejoin="round" paint-order="stroke">{dragWords}</text>
  {/if}
  {#if cfg.showReadout !== false && readout}
    <!-- Outlined in the plot's own colour: a square wave at full level runs straight through it. -->
    <text class="curve-readout" x={geom.x0 + 6} y={geom.y0 + 5} font-size={labelSize} fill={labelCss} dominant-baseline="hanging"
      stroke={padCss} stroke-width="4" stroke-linejoin="round" paint-order="stroke">{readout}</text>
  {/if}
</svg>

<style>
  .curve { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
</style>
