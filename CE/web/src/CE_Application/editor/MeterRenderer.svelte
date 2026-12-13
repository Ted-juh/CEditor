<script>
  // Meter — a read-only, value-driven level meter. Draws a horizontal / vertical
  // bar or an arc, as a continuous fill or discrete LED segments, coloured by
  // threshold zones, with an optional peak-hold marker and scale ticks. Its reading and its caption
  // are Labels of their own beside it (utils/labelShows.js), as a knob's are: it draws neither.
  // Visual only; the live value + peak are injected by the preview surface onto the Meter section
  // (Meter.__value / Meter.__peak).
  //
  // Every lamp (models/meterDeviceParts.js METER_CELL_PART) plays here too, on a meter drawn in LED
  // segments: while an animation or a colour frame is put on it, each segment is drawn as a lamp of
  // its own that says where it stands along the row, from the top and out from the level
  // (utils/optionStagger.js), so one animation reaches them one after another, as on a meter drawn
  // with parts (editor/MeterDeviceParts.svelte). Nothing playing, a segment is drawn as it always was.
  import { METER_CELL_PART } from '../models/meterDeviceParts.js';
  import { untrack } from 'svelte';
  import { progressMotionOf, progressMoves, doneFlashAt, milestonesAt, percentText, DONE_FLASH_MS } from '../utils/progressMotion.js';
  import { animationDeclaration, colourVariables } from '../utils/keyframeAnimation.js';
  import { optionRankVars } from '../utils/optionStagger.js';
  import {
    meterConfig, meterDrawnPosition, meterZones, meterFillColourAt,
    meterSegmentsLit, meterSegmentCenter, meterTicks, meterTickLabel,
    meterArcPath, meterArcAngle, meterPolar,
  } from '../utils/meterLayout.js';

  // `drawnValue`: where a value effect puts the needle or the bar instead, 0 to 1 of the scale, or
  // null (utils/valueDrawn.js) — a power-up sweep; the reading and the peak stay the meter's own.
  // `partAnimations`, `partColours`: what plays on the meter's parts, of which this look has one,
  // every lamp.
  let { control = null, width = 0, height = 0, drawnValue = null, partAnimations = null, partColours = null, live = false } = $props();

  function css(hex, fallback = 'rgba(255,255,255,0.9)') {
    const s = String(hex ?? '').replace(/^#/, '').trim();
    if (/^[0-9a-fA-F]{8}$/.test(s)) {
      const a = parseInt(s.slice(0, 2), 16) / 255;
      return `rgba(${parseInt(s.slice(2, 4), 16)},${parseInt(s.slice(4, 6), 16)},${parseInt(s.slice(6, 8), 16)},${a})`;
    }
    if (/^[0-9a-fA-F]{6}$/.test(s)) {
      return `rgba(${parseInt(s.slice(0, 2), 16)},${parseInt(s.slice(2, 4), 16)},${parseInt(s.slice(4, 6), 16)},1)`;
    }
    return fallback;
  }
  function num(v, f = 0) { const n = Number(v); return Number.isFinite(n) ? n : f; }

  let cfg = $derived(meterConfig(control));
  let pos = $derived(Number.isFinite(drawnValue) ? Math.max(0, Math.min(1, drawnValue)) : meterDrawnPosition(cfg));

  // --- The Progress bar's motion (utils/progressMotion.js; the Components showcase's Progress bar) -------
  // In Preview and the plug-in only, on a bar laid across. Stripes and a light inside the fill's clip, so
  // they go only as far as the fill; marks, the percentage and a flash on the track. Its Demo is a test
  // signal's level the surface gives the bar (utils/progressMotion.js progressLevel). Under reduced motion
  // nothing runs or flashes; the marks and the percentage still say how far it is.
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  let progress = $derived(String(control?._children?.Core?.controlType ?? '') === 'ProgressBar' && control?._children?.Progress
    ? progressMotionOf(control._children.Progress) : null);
  let progressLive = $derived(live && !!progress && progressMoves(progress));
  let progressFx = $derived(progressLive && !prefersReducedMotion());
  let doneAt = $state(-1);
  let doneNow = $state(0);
  let lastPos = null;
  $effect(() => {
    const p = pos;
    untrack(() => {
      if (progressFx && progress.doneFlash && lastPos !== null && lastPos < 0.999 && p >= 0.999) {
        doneAt = performance.now();
        const step = () => { doneNow = performance.now(); if (doneNow - doneAt < DONE_FLASH_MS + 40) requestAnimationFrame(step); };
        requestAnimationFrame(step);
      }
      lastPos = p;
    });
  });
  let doneFlash = $derived(progressFx ? doneFlashAt(doneNow - doneAt) : 0);
  let peak = $derived(cfg.__peak); // normalized 0..1, or undefined in static editor view
  let orientation = $derived(String(cfg.orientation ?? 'horizontal'));
  let vertical = $derived(orientation === 'vertical');
  let arc = $derived(orientation === 'arc');
  let barThickness = $derived(Math.max(0, num(cfg.thickness, 0)));
  let barStyle = $derived(barThickness > 0
    ? (vertical ? `width:${barThickness}px; max-width:100%; flex:none; height:100%; align-self:center; margin:auto;`
      : `height:${barThickness}px; max-height:100%; align-self:center;`)
    : '');
  let segments = $derived(Math.max(0, Math.round(num(cfg.segments, 0))));
  let trackCss = $derived(css(cfg.trackColour, 'rgba(20,20,20,1)'));
  let peakCss = $derived(css(cfg.peakColour, 'rgba(242,242,242,1)'));
  let zones = $derived(meterZones(cfg));

  // What plays on every lamp, or null: its moves, a lamp's own (a box's for a bar's segment, a
  // shape's for an arc's), and its colour frames, which a bar's segment paints as its background and
  // an arc's as its stroke.
  let lampsPlay = $derived.by(() => {
    if (!(segments > 0)) return null;
    const list = partAnimations?.get?.(METER_CELL_PART) ?? null;
    const channels = partColours?.get?.(METER_CELL_PART) ?? null;
    if (!list?.length && !channels) return null;
    return { box: animationDeclaration(list), shape: animationDeclaration(list, { svg: true }), colours: colourVariables(channels) };
  });
  const lampVars = (index, lit) => `${optionRankVars(index, segments, lit - 1)}${lampsPlay.colours}`;

  // A CSS gradient across the FULL track (colours are absolute positions), so a
  // clipped window 0..pos reveals the right hues. Hard steps unless `gradient`.
  let gradientCss = $derived.by(() => {
    const dir = vertical ? 'to top' : 'to right';
    if (zones.length === 1) return css(zones[0].colour);
    const stops = [];
    for (let i = 0; i < zones.length; i += 1) {
      const c = css(zones[i].colour);
      const at = Math.round(zones[i].from * 100);
      if (cfg.gradient === false && i > 0) stops.push(`${css(zones[i - 1].colour)} ${at}%`);
      stops.push(`${c} ${at}%`);
    }
    return `linear-gradient(${dir}, ${stops.join(', ')})`;
  });

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let textCss = $derived(css(control?._children?.Text?._children?.Fill?.colour, 'rgba(220,220,220,0.9)'));
  let fontFamily = $derived(String(font?.family ?? 'Arial'));
  let fontSize = $derived(Math.max(7, num(font?.size, 11)));

  let ticks = $derived(cfg.showTicks === true || cfg.showScaleLabels === true
    ? meterTicks(cfg, cfg.tickCount) : []);

  // Arc geometry (viewBox-local).
  let arcGeo = $derived.by(() => {
    if (!arc) return null;
    const w = Math.max(1, width), h = Math.max(1, height);
    const cx = w / 2;
    const stroke = Math.min(Math.min(w, h) / 2, num(cfg.thickness, 0) > 0 ? num(cfg.thickness, 0) : Math.max(6, Math.min(w, h) * 0.16));
    const r = Math.max(0, Math.min(w, h) / 2 - stroke / 2 - 2);
    const cy = h / 2;
    return { cx, cy, r, stroke };
  });
  let arcFill = $derived.by(() => {
    if (!arc || pos <= 0) return [];
    // Constant-colour zone spans need one path; smooth colour blends use small
    // spans around the arc, since SVG linear gradients do not follow a curve.
    const stops = cfg.gradient === false ? zones.map(z => z.from) : Array.from({ length: 128 }, (_, i) => i / 128);
    // Each span runs half a span into the next, which is drawn over it: butt ends that only meet
    // anti-alias into a thin seam at every join, 128 of them round a blended arc. The last stops
    // at the reading.
    const overlap = cfg.gradient === false ? 0 : 0.5 / 128;
    return stops.filter(from => from < pos).map((from, i) => ({
      from, to: Math.min(pos, (stops[i + 1] ?? 1) + overlap),
      colour: css(meterFillColourAt((from + Math.min(pos, stops[i + 1] ?? 1)) / 2, cfg)),
    }));
  });
</script>

<div class="meter" data-drawn={pos.toFixed(4)} class:vertical style={`width:${width}px; height:${height}px; color:${textCss}; font-family:${fontFamily}; font-size:${fontSize}px;`}>
  <!-- The Progress bar's motion over its row, at `at` (0..1) along it: the fill as far as it goes, or the
       segments lit. Stripes and the light in a layer as long as that; the marks, the percentage and the
       flash along the row. -->
  {#snippet progressMarks(at)}
    {#if !vertical && (progress.stripes || (progressFx && progress.shimmer))}
      <div class="mp-lit" style={`width:${(at * 100).toFixed(2)}%;`}>
        {#if progress.stripes}<div class="mp-stripes" class:mp-runs={progressFx}></div>{/if}
        {#if progressFx && progress.shimmer}<div class="mp-shimmer"></div>{/if}
      </div>
    {/if}
    {#if progress.milestones}
      {#each milestonesAt(at) as m (m.at)}
        <div class="mp-mark" class:lit={m.lit} style={vertical ? `bottom:calc(${m.at * 100}% - 1px);` : `left:calc(${m.at * 100}% - 1px);`}></div>
      {/each}
    {/if}
    {#if progress.percent && !vertical}
      <div class="mp-percent" class:inside={at > 0.78} style={`left:${(at * 100).toFixed(2)}%;`}>{percentText(at)}</div>
    {/if}
    {#if progress.doneFlash && doneFlash > 0}<div class="mp-done" style={`opacity:${(doneFlash * 0.7).toFixed(3)};`}></div>{/if}
  {/snippet}
  <div class="meter-body">
    {#if arc}
      <svg class="meter-arc" viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} preserveAspectRatio="xMidYMid meet">
        {#if segments > 0}
          {@const lit = meterSegmentsLit(pos, segments)}
          {@const gap = Math.min(0.8 / segments, Math.max(0, num(cfg.segmentGap, 2)) / Math.max(1, arcGeo.r * Math.abs(num(cfg.arcSweep, 270)) * Math.PI / 180))}
          {#each Array(segments) as _, i (i)}
            {#if lampsPlay}
              <g style={lampVars(i, lit)}><g data-lamp={i} data-lamp-lit={i < lit ? '' : undefined} data-part-moves={lampsPlay.shape ? '' : undefined} style={lampsPlay.shape || undefined}>
                <path class="meter-arc-segment" class:lit={i < lit}
                  d={meterArcPath(arcGeo.cx, arcGeo.cy, arcGeo.r, i / segments + gap / 2, (i + 1) / segments - gap / 2, cfg.arcStart, cfg.arcSweep)}
                  fill="none" stroke={i < lit ? css(meterFillColourAt(meterSegmentCenter(i, segments), cfg)) : trackCss} stroke-width={arcGeo.stroke}
                  style="animation:var(--ce-kf-stroke, none);" />
              </g></g>
            {:else}
            <path class="meter-arc-segment" class:lit={i < lit}
              d={meterArcPath(arcGeo.cx, arcGeo.cy, arcGeo.r, i / segments + gap / 2, (i + 1) / segments - gap / 2, cfg.arcStart, cfg.arcSweep)}
              fill="none" stroke={i < lit ? css(meterFillColourAt(meterSegmentCenter(i, segments), cfg)) : trackCss} stroke-width={arcGeo.stroke} />
            {/if}
          {/each}
        {:else}
          <path d={meterArcPath(arcGeo.cx, arcGeo.cy, arcGeo.r, 0, 1, cfg.arcStart, cfg.arcSweep)}
                fill="none" stroke={trackCss} stroke-width={arcGeo.stroke} stroke-linecap={num(cfg.rounded, 3) > 0 ? 'round' : 'butt'} />
          {#each arcFill as span (span.from)}
            <path class="meter-arc-fill" d={meterArcPath(arcGeo.cx, arcGeo.cy, arcGeo.r, span.from, span.to, cfg.arcStart, cfg.arcSweep)}
                  fill="none" stroke={span.colour} stroke-width={arcGeo.stroke} />
          {/each}
        {/if}
        {#if cfg.peakHold === true && peak !== undefined && peak > 0}
          {@const pa = meterArcAngle(peak, cfg.arcStart, cfg.arcSweep)}
          {@const p1 = meterPolar(arcGeo.cx, arcGeo.cy, arcGeo.r - arcGeo.stroke / 2, pa)}
          {@const p2 = meterPolar(arcGeo.cx, arcGeo.cy, arcGeo.r + arcGeo.stroke / 2, pa)}
          <line x1={p1.x} y1={p1.y} x2={p2.x} y2={p2.y} stroke={peakCss} stroke-width="2" />
        {/if}
        {#if cfg.showTicks === true}
          {#each ticks as t (t.pos)}
            {@const angle = meterArcAngle(t.pos, cfg.arcStart, cfg.arcSweep)}
            {@const p1 = meterPolar(arcGeo.cx, arcGeo.cy, arcGeo.r - arcGeo.stroke / 2, angle)}
            {@const p2 = meterPolar(arcGeo.cx, arcGeo.cy, arcGeo.r + arcGeo.stroke / 2, angle)}
            <line class="meter-tick" x1={p1.x} y1={p1.y} x2={p2.x} y2={p2.y} stroke="rgba(255,255,255,0.4)" stroke-width="1" />
          {/each}
        {/if}
        {#if cfg.showScaleLabels === true}
          {#each ticks as t (t.pos)}
            {@const angle = meterArcAngle(t.pos, cfg.arcStart, cfg.arcSweep)}
            {@const p = meterPolar(arcGeo.cx, arcGeo.cy, Math.max(0, arcGeo.r - arcGeo.stroke / 2 - fontSize), angle)}
            <text class="meter-scale-label arc-scale-label" x={p.x} y={p.y} fill={textCss}
                  font-size={Math.max(7, fontSize * 0.72)} text-anchor="middle" dominant-baseline="middle">{meterTickLabel(t, cfg)}</text>
          {/each}
        {/if}
      </svg>
    {:else if segments > 0}
      {@const lit = meterSegmentsLit(pos, segments)}
      {@const peakSeg = cfg.peakHold === true && peak !== undefined ? meterSegmentsLit(peak, segments) : -1}
      <div class="meter-segments" style={`${barStyle} gap:${num(cfg.segmentGap, 2)}px;`}>
        {#each Array(segments) as _, i (i)}
          {@const idx = vertical ? segments - 1 - i : i}
          {#if lampsPlay}
            <!-- A lamp of its own (lampsPlay): its place along the row, its moves, and inside them
                 its paint, whose colour frames run on the background it lights with. -->
            <div class="seg-lamp" data-lamp={idx} data-lamp-lit={idx < lit ? '' : undefined} data-part-moves={lampsPlay.box ? '' : undefined}
                 style={`${lampVars(idx, lit)}${lampsPlay.box}`}>
              <div class="seg"
                   class:lit={idx < lit}
                   class:peak={idx === peakSeg - 1 && idx >= lit}
                   style={`background:${idx < lit ? css(meterFillColourAt(meterSegmentCenter(idx, segments), cfg)) : trackCss}; border-radius:${num(cfg.rounded, 3)}px; --peak-colour:${peakCss}; animation:var(--ce-kf-paint, none);`}></div>
            </div>
          {:else}
          <div class="seg"
               class:lit={idx < lit}
               class:peak={idx === peakSeg - 1 && idx >= lit}
               style={`background:${idx < lit ? css(meterFillColourAt(meterSegmentCenter(idx, segments), cfg)) : trackCss}; border-radius:${num(cfg.rounded, 3)}px; --peak-colour:${peakCss};`}></div>
          {/if}
        {/each}
        {#if cfg.showTicks === true}
          {#each ticks as t (t.pos)}
            <div class="meter-tick" style={vertical ? `bottom:${t.pos * 100}%;` : `left:${t.pos * 100}%;`}></div>
          {/each}
        {/if}
        {#if progressLive}{@render progressMarks(segments > 0 ? lit / segments : pos)}{/if}
      </div>
    {:else}
      <div class="meter-track" style={`${barStyle} background:${trackCss}; border-radius:${num(cfg.rounded, 3)}px;`}>
        <div class="meter-clip" style={vertical ? `height:${pos * 100}%;` : `width:${pos * 100}%;`}>
          <div class="meter-fill" style={`${vertical ? `height:${pos > 0 ? 100 / pos : 100}%; width:100%` : `width:${pos > 0 ? 100 / pos : 100}%; height:100%`}; background:${gradientCss}; border-radius:${num(cfg.rounded, 3)}px;`}></div>
        </div>
        {#if progressLive}{@render progressMarks(pos)}{/if}
        {#if cfg.peakHold === true && peak !== undefined && peak > 0}
          <div class="meter-peak" style={vertical ? `bottom:${peak * 100}%; background:${peakCss};` : `left:${peak * 100}%; background:${peakCss};`}></div>
        {/if}
        {#if cfg.showTicks === true}
          {#each ticks as t (t.pos)}
            <div class="meter-tick" style={vertical ? `bottom:${t.pos * 100}%;` : `left:${t.pos * 100}%;`}></div>
          {/each}
        {/if}
      </div>
    {/if}
    {#if !arc && cfg.showScaleLabels === true}
      <div class="meter-scale-labels" class:vert={vertical}>
        {#each ticks as t (t.pos)}
          <span class="meter-scale-label" style={vertical ? `bottom:${t.pos * 100}%;` : `left:${t.pos * 100}%;`}>{meterTickLabel(t, cfg)}</span>
        {/each}
      </div>
    {/if}
  </div>
</div>

<style>
  .meter {
    position: absolute; inset: 0; box-sizing: border-box;
    display: flex; flex-direction: column; gap: 3px; padding: 4px;
    pointer-events: none; overflow: hidden;
  }
  .meter-body { position: relative; flex: 1 1 auto; min-height: 0; display: flex; }

  .meter-track { position: relative; flex: 1 1 auto; align-self: stretch; overflow: hidden; }
  .meter-clip { position: absolute; left: 0; bottom: 0; top: 0; overflow: hidden; }
  /* The Progress bar's motion (utils/progressMotion.js). */
  .mp-lit { position: absolute; left: 0; top: 0; bottom: 0; overflow: hidden; pointer-events: none; }
  .mp-stripes {
    position: absolute;
    inset: 0;
    background-image: repeating-linear-gradient(-45deg, rgba(255,255,255,0.22) 0 6px, rgba(255,255,255,0) 6px 12px);
    background-size: 17px 17px;
  }
  .mp-stripes.mp-runs { animation: mp-stripes 0.8s linear infinite; }
  @keyframes mp-stripes { from { background-position: 0 0; } to { background-position: 17px 0; } }
  .mp-shimmer {
    position: absolute;
    top: 0;
    bottom: 0;
    width: 40%;
    background: linear-gradient(90deg, rgba(255,255,255,0), rgba(255,255,255,0.45), rgba(255,255,255,0));
    animation: mp-shimmer 2.2s ease-in-out infinite;
  }
  @keyframes mp-shimmer { 0% { left: -45%; } 60%, 100% { left: 105%; } }
  .mp-mark { position: absolute; background: rgba(255,255,255,0.28); }
  .meter:not(.vertical) .mp-mark { top: 0; bottom: 0; width: 2px; }
  .meter.vertical .mp-mark { left: 0; right: 0; height: 2px; }
  .mp-mark.lit { background: rgba(255,255,255,0.9); }
  /* On a chip of its own, so it reads on any fill and any row, thick or thin: just past the fill's end,
     inside it near the end, where there is no room past it. */
  .mp-percent {
    position: absolute;
    top: 50%;
    transform: translate(4px, -50%);
    padding: 1px 3px;
    border-radius: 3px;
    background: rgba(0,0,0,0.62);
    font: 700 9px/1 'JetBrains Mono', ui-monospace, monospace;
    color: rgba(255,255,255,0.95);
    white-space: nowrap;
  }
  .mp-percent.inside { transform: translate(calc(-100% - 4px), -50%); }
  .mp-done { position: absolute; inset: 0; background: #FFFFFF; pointer-events: none; }
  .meter.vertical .meter-clip { top: auto; right: 0; width: 100%; }
  .meter-fill { position: absolute; left: 0; bottom: 0; }
  .meter-peak { position: absolute; }
  .meter:not(.vertical) .meter-peak { top: 0; bottom: 0; width: 2px; transform: translateX(-1px); }
  .meter.vertical .meter-peak { left: 0; right: 0; height: 2px; transform: translateY(1px); }
  .meter-tick { position: absolute; background: rgba(255,255,255,0.18); }
  .meter:not(.vertical) .meter-tick { top: 0; bottom: 0; width: 1px; }
  .meter.vertical .meter-tick { left: 0; right: 0; height: 1px; }
  .meter-scale-labels { position: absolute; inset: 0; pointer-events: none; }
  .meter-scale-labels .meter-scale-label {
    position: absolute; font-size: 0.7em; line-height: 1; opacity: 0.78;
    white-space: nowrap; text-shadow: 0 1px 2px rgba(0,0,0,0.8);
  }
  .meter-scale-labels:not(.vert) .meter-scale-label { bottom: 2px; transform: translateX(-50%); }
  .meter-scale-labels:not(.vert) .meter-scale-label:first-child { transform: none; }
  .meter-scale-labels:not(.vert) .meter-scale-label:last-child { transform: translateX(-100%); }
  .meter-scale-labels.vert .meter-scale-label { left: 2px; transform: translateY(50%); }
  .meter-scale-labels.vert .meter-scale-label:first-child { transform: none; }
  .meter-scale-labels.vert .meter-scale-label:last-child { transform: translateY(100%); }
  .arc-scale-label { opacity: 0.78; paint-order: stroke; stroke: rgba(0,0,0,0.75); stroke-width: 2px; }

  .meter-segments { position: relative; flex: 1 1 auto; align-self: stretch; display: flex; }
  .meter:not(.vertical) .meter-segments { flex-direction: row; }
  .meter.vertical .meter-segments { flex-direction: column; }
  .seg { flex: 1 1 0; min-width: 0; min-height: 0; transition: background 60ms linear; }
  .seg.peak { box-shadow: inset 0 0 0 1px var(--peak-colour); }
  .seg-lamp { flex: 1 1 0; min-width: 0; min-height: 0; display: flex; }
  .seg-lamp > .seg { flex: 1 1 auto; }

  .meter-arc { width: 100%; height: 100%; display: block; }
</style>
