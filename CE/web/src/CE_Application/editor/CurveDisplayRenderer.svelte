<script>
  // Curve Display — a frequency response, drawn: grid, the filled curve, a dot to take hold of and
  // a readout. One filter, with its dot at the cutoff; or an equaliser, with a dot per band and
  // the curve shaded from the 0 dB line. Visual only; following the linked controls and the drag
  // of a dot are the preview surface's, which shares curveLayout's geometry (pad = 10). The live
  // filter arrives as Curve.__cutoff / __resonance and the linked selector's choice as
  // Curve.__typeText; the live bands as Curve.__bands, and the one in hand as Curve.__activeBand.
  // Or an oscillator's waveform over a few cycles, shaded from its centre line, its live width
  // and level arriving as Curve.__waveWidth / __waveLevel and its selector's choice as
  // Curve.__shapeText.
  import {
    curveConfig, curveFilter, curveGeometry, curvePoints, curveDotPx, curveGridHz, curveGridDb,
    curveXForHz, curveYForDb, curveHz, formatCurveHz, curveMode, curveBands, curveEqPoints,
    curveBandPx, curveBandDb, formatCurveDb, curveWave, curveWavePoints, curveWaveDotPx, curveWaveY,
    formatCurveWave,
  } from '../utils/curveLayout.js';

  let { control = null, width = 0, height = 0 } = $props();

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

  let cfg = $derived(curveConfig(control));
  let geom = $derived(curveGeometry(width, height, PAD));
  let filter = $derived(curveFilter(cfg, { cutoff: cfg.__cutoff, resonance: cfg.__resonance, typeText: cfg.__typeText }));
  let mode = $derived(curveMode(cfg));
  let eq = $derived(mode === 'eq');
  let isWave = $derived(mode === 'wave');
  let wave = $derived(curveWave(cfg, { waveWidth: cfg.__waveWidth, waveLevel: cfg.__waveLevel, shapeText: cfg.__shapeText }));
  let bands = $derived(eq ? curveBands(cfg, cfg.__bands) : []);
  let points = $derived(isWave ? curveWavePoints(wave, geom) : (eq ? curveEqPoints(bands, geom, cfg) : curvePoints(filter, geom, cfg)));
  let line = $derived(points.map((p) => `${p.x.toFixed(1)},${p.y.toFixed(1)}`).join(' '));
  let baseY = $derived(geom.y0 + geom.h);
  let rightX = $derived(geom.x0 + geom.w);
  // A filter is shaded down to the floor; an equaliser from the 0 dB line, so a cut reads as a cut.
  let shadeY = $derived(isWave ? curveWaveY(0, 1, geom) : (eq ? curveYForDb(0, geom, cfg) : baseY));
  let area = $derived(`${geom.x0.toFixed(1)},${shadeY.toFixed(1)} ${line} ${rightX.toFixed(1)},${shadeY.toFixed(1)}`);
  let dot = $derived(isWave ? curveWaveDotPx(wave, geom) : curveDotPx(filter, geom, cfg));
  let bandDots = $derived(bands.map((band) => curveBandPx(band, geom, cfg)));
  let activeBand = $derived(bands[Number.isInteger(cfg.__activeBand) ? cfg.__activeBand : -1] ?? null);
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
  let dotR = $derived(Math.max(2, n(cfg.dotRadius, 6)));
  // A band's dot carries its number, so it is never too small to read one.
  let bandR = $derived(cfg.showLabels !== false ? Math.max(dotR, 7) : dotR);

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));
  let labelSize = $derived(Math.max(8, n(font?.size, 11)));
  // An equaliser has no one frequency to state: its readout is the band in hand, while it is.
  let readout = $derived(isWave ? formatCurveWave(wave) : eq
    ? (activeBand ? `${formatCurveHz(curveHz(activeBand.freq, cfg))}  ${formatCurveDb(curveBandDb(activeBand, cfg))}` : '')
    : formatCurveHz(curveHz(filter.cutoff, cfg)));
  let clipId = $derived(`curve-clip-${String(control?._children?.Core?.id ?? 'x')}`);
</script>

<svg class="curve" width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}
  data-mode={mode} data-filter-type={mode === 'filter' ? filter.filterType : undefined} data-slope={mode === 'filter' ? filter.slope : undefined}
  data-wave={isWave ? wave.shape : undefined}>
  <defs><clipPath id={clipId}><rect x={geom.x0} y={geom.y0} width={geom.w} height={geom.h} rx="3" /></clipPath></defs>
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
    {#if cfg.filled !== false}<polygon class="curve-fill" points={area} fill={fillCss} />{/if}
    <polyline class="curve-line" points={line} fill="none" stroke={lineCss} stroke-width={Math.max(0.5, n(cfg.lineWidth, 2))} stroke-linejoin="round" stroke-linecap="round" />
  </g>

  {#if cfg.showDot !== false}
    {#if eq}
      {#each bandDots as at, index (index)}
        <circle class="curve-band" data-band={index + 1} cx={at.px} cy={at.py} r={bandR} fill={dotCss} stroke="rgba(0,0,0,0.55)" stroke-width="1.5"
          opacity={activeBand && bands[index] !== activeBand ? 0.55 : 1} />
        {#if cfg.showLabels !== false}
          <text x={at.px} y={at.py} font-size={bandR * 1.4} font-weight="700" fill="rgba(0,0,0,0.85)" text-anchor="middle" dominant-baseline="central">{index + 1}</text>
        {/if}
      {/each}
    {:else}
      <circle class="curve-dot" cx={dot.px} cy={dot.py} r={dotR} fill={dotCss} stroke="rgba(0,0,0,0.55)" stroke-width="1.5" />
    {/if}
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
