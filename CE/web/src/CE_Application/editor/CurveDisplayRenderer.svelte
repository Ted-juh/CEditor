<script>
  // Curve Display — a filter's frequency response, drawn: grid, the filled curve, the dot at the
  // cutoff and a readout. Visual only; following the linked controls and the drag of the dot are
  // the preview surface's, which shares curveLayout's geometry (pad = 10). The live position
  // arrives as Curve.__cutoff / __resonance and the linked selector's choice as Curve.__typeText.
  import {
    curveConfig, curveFilter, curveGeometry, curvePoints, curveDotPx, curveGridHz, curveGridDb,
    curveXForHz, curveYForDb, curveHz, formatCurveHz,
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
  let points = $derived(curvePoints(filter, geom, cfg));
  let line = $derived(points.map((p) => `${p.x.toFixed(1)},${p.y.toFixed(1)}`).join(' '));
  let baseY = $derived(geom.y0 + geom.h);
  let rightX = $derived(geom.x0 + geom.w);
  let area = $derived(`${geom.x0.toFixed(1)},${baseY.toFixed(1)} ${line} ${rightX.toFixed(1)},${baseY.toFixed(1)}`);
  let dot = $derived(curveDotPx(filter, geom, cfg));
  let gridV = $derived(cfg.showGrid === false ? [] : curveGridHz(cfg).map((g) => ({ ...g, x: curveXForHz(g.hz, geom, cfg) })));
  let gridH = $derived(cfg.showGrid === false ? [] : curveGridDb(cfg).map((db) => ({ db, y: curveYForDb(db, geom, cfg) })));

  let padCss = $derived(css(cfg.padColour, 'rgba(20,20,20,1)'));
  let gridCss = $derived(css(cfg.gridColour, 'rgba(255,255,255,0.09)'));
  let lineCss = $derived(css(cfg.lineColour, 'rgba(91,155,213,1)'));
  let fillCss = $derived(css(cfg.fillColour, 'rgba(91,155,213,0.2)'));
  let dotCss = $derived(css(cfg.dotColour, 'rgba(242,242,242,1)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));
  let dotR = $derived(Math.max(2, n(cfg.dotRadius, 6)));

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));
  let labelSize = $derived(Math.max(8, n(font?.size, 11)));
  let readout = $derived(formatCurveHz(curveHz(filter.cutoff, cfg)));
  let clipId = $derived(`curve-clip-${String(control?._children?.Core?.id ?? 'x')}`);
</script>

<svg class="curve" width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}
  data-filter-type={filter.filterType} data-slope={filter.slope}>
  <defs><clipPath id={clipId}><rect x={geom.x0} y={geom.y0} width={geom.w} height={geom.h} rx="3" /></clipPath></defs>
  <rect x={geom.x0} y={geom.y0} width={geom.w} height={geom.h} fill={padCss} stroke={gridCss} stroke-width="1" rx="3" />

  {#each gridV as g (g.hz)}
    <line x1={g.x} y1={geom.y0} x2={g.x} y2={baseY} stroke={gridCss} stroke-width="1" />
    {#if cfg.showLabels !== false}
      <text x={g.x + 3} y={baseY - 3} font-size={Math.max(7, labelSize - 2)} fill={labelCss} opacity="0.7">{g.label}</text>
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
    <circle class="curve-dot" cx={dot.px} cy={dot.py} r={dotR} fill={dotCss} stroke="rgba(0,0,0,0.55)" stroke-width="1.5" />
  {/if}
  {#if cfg.showReadout !== false}
    <text class="curve-readout" x={geom.x0 + 6} y={geom.y0 + 5} font-size={labelSize} fill={labelCss} dominant-baseline="hanging">{readout}</text>
  {/if}
</svg>

<style>
  .curve { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
</style>
