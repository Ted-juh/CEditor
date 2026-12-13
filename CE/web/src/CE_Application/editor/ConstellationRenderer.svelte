<script module>
  // The field's glow per colour and size, painted once (see the field layer below).
  const FIELD_IMAGES = new Map();
  function fieldImage(colour, soft) {
    if (typeof document === 'undefined') return '';
    const r = Math.max(1, Math.round(soft.r));
    const key = `${colour}|${r}|${soft.inner.toFixed(3)}|${soft.mid.toFixed(3)}`;
    if (FIELD_IMAGES.has(key)) return FIELD_IMAGES.get(key);
    const canvas = document.createElement('canvas');
    canvas.width = canvas.height = 2 * r;
    const ctx = canvas.getContext('2d');
    if (!ctx) return '';
    const fade = (a) => String(colour).replace(/rgba\(([^,]+),([^,]+),([^,]+),[^)]+\)/, `rgba($1,$2,$3,${a})`);
    const g = ctx.createRadialGradient(r, r, 0, r, r, r);
    g.addColorStop(0, fade(0.14));
    g.addColorStop(soft.inner, fade(0.13));
    g.addColorStop(soft.mid, fade(0.07));
    g.addColorStop(1, fade(0));
    ctx.fillStyle = g;
    ctx.fillRect(0, 0, 2 * r, 2 * r);
    const url = canvas.toDataURL('image/png');
    if (FIELD_IMAGES.size > 256) FIELD_IMAGES.clear();
    FIELD_IMAGES.set(key, url);
    return url;
  }
</script>

<script>
  // Preset Constellation — a field of preset "stars", faint links between sonic
  // neighbours, and a probe that recalls (snap) or morphs (blend) the nearest
  // stars. The selected star is haloed and named. Visual only; the probe / star
  // drag + wander are driven by the preview surface, which shares constellation
  // geometry (pad = 10). Live probe arrives via Constellation.__probeX/__probeY,
  // a drag via __drag.
  //
  // Its motion (utils/constellationMotion.js; the Components showcase's Constellation), drawn here and
  // never sent: the probe's path left behind, ripples as it travels, lines to every star as heavy as each
  // weighs in the blend, the recalled star flashing as the recall changes; the stars twinkling, each with a
  // halo as big as its share, the recalled star's name thrown up; a bar for each target along the foot,
  // light travelling the links; and a Demo that moves the probe drawn (drifting, or carried star to star by
  // a hand drawn as one), in Preview only (`__testSignals`: never in a plug-in), a hand on the probe or a
  // star taking it over. Only in Preview and the player (`live`), all of it in one group (`csm`).
  import { onDestroy, untrack } from 'svelte';
  import {
    constellationMotionOf, driftAt, tourAt, demoPlays, pushTrail, rippleDue, ringAt, flashAt, twinkleAt, thrownAt, linkPulseAt,
    RIPPLE_MS, FLASH_MS, THROW_MS, TRAIL_MS,
  } from '../utils/constellationMotion.js';
  import { blendWeights, constellationOutputs } from '../utils/constellationLayout.js';
  import {
    constellationConfig, constellationTargets, constellationPresets, constellationProbe,
    constellationGeometry, constellationToPx, constellationLinks, selectedPreset,
  } from '../utils/constellationLayout.js';

  let { control = null, width = 0, height = 0, tone = (colour) => colour, live = false } = $props();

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
  const STAR_PALETTE = ['rgba(91,155,213,1)', 'rgba(155,138,255,1)', 'rgba(57,217,138,1)', 'rgba(242,201,76,1)', 'rgba(242,153,74,1)', 'rgba(235,87,87,1)'];

  let cfg = $derived(constellationConfig(control));
  let geom = $derived(constellationGeometry(width, height, PAD));
  let targets = $derived(constellationTargets(control));
  let presets = $derived(constellationPresets(control));
  let realProbe = $derived({
    x: cfg.__probeX !== undefined ? n(cfg.__probeX, 0.5) : n(cfg.probeX, 0.5),
    y: cfg.__probeY !== undefined ? n(cfg.__probeY, 0.5) : n(cfg.probeY, 0.5),
  });
  let dragKind = $derived(String(cfg.__drag ?? ''));

  // --- Motion ------------------------------------------------------------------------------------------
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);
  let motion = $derived(constellationMotionOf(cfg));
  let shows = $derived(live);                                   // information: the weights, the halos, the bars
  let fxLive = $derived(live && !prefersReducedMotion());       // motion
  let demoOn = $derived(fxLive && motion.demo !== 'off' && cfg.__testSignals !== false);
  let held = $derived(dragKind !== '');
  let now = $state(nowMs());
  let frame = 0;
  let until = 0;
  const runsOn = () => demoOn || (fxLive && (motion.twinkle || motion.linkPulse));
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
  const demoStart = untrack(() => ({ ...realProbe }));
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
  let tour = $derived(demoPlaying && motion.demo === 'tour' ? tourAt(now - demoSince, constellationPresets(control), demoStart) : null);
  let probe = $derived(tour ? { x: tour.x, y: tour.y } : demoPlaying && motion.demo === 'drift' ? driftAt(now - demoSince) : realProbe);
  // The control as drawn: its probe where the Demo has it, for the recall and what it would send.
  let drawnControl = $derived(demoPlaying ? { ...control, _children: { ...control._children, Constellation: { ...cfg, __probeX: probe.x, __probeY: probe.y } } } : control);
  let weights = $derived(shows && (motion.blendLines || motion.weightHalo) ? blendWeights(constellationPresets(control), probe.x, probe.y, n(cfg.blendPower, 2)) : []);
  let outputs = $derived(shows && motion.targetBars ? constellationOutputs(drawnControl) : {});

  // The probe as it goes: its path, its ripples; the recall as it changes.
  let trail = $state.raw([]);
  let ripples = $state.raw([]);             // { x, y, at }
  let rippleFrom = null;
  let recallAt = $state(-1);
  let lastSel = -1;
  $effect(() => {
    const p = probe;
    const s2 = selectedPreset(drawnControl);
    untrack(() => {
      if (!fxLive) { lastSel = s2; return; }
      const t = nowMs();
      if (motion.probeTrail) { trail = pushTrail(trail, t, p); kick(TRAIL_MS); }
      if (motion.probeRipple && rippleDue(rippleFrom, p)) {
        if (rippleFrom) { ripples = [...ripples.filter((r) => t - r.at < RIPPLE_MS), { x: p.x, y: p.y, at: t }].slice(-8); kick(RIPPLE_MS); }
        rippleFrom = { x: p.x, y: p.y };
      }
      if (s2 !== lastSel && lastSel >= 0 && (motion.recallFlash || motion.nameThrown)) { recallAt = t; kick(Math.max(FLASH_MS, THROW_MS)); }
      lastSel = s2;
    });
  });

  let fieldCss = $derived(css(cfg.fieldColour, 'rgba(12,12,18,1)'));
  let probeCss = $derived(css(cfg.probeColour, 'rgba(242,201,76,1)'));
  let linkCss = $derived(css(cfg.linkColour, 'rgba(42,107,168,0.2)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));
  let labelSize = $derived(Math.max(7, Math.min(n(font?.size, 10), 12)));

  let starPx = $derived(presets.map((p, i) => ({
    p, i, q: constellationToPx(p, geom),
    colour: p.colour ? css(p.colour) : STAR_PALETTE[i % STAR_PALETTE.length],
  })));
  let probePx = $derived(constellationToPx(probe, geom));
  // The field's glow: a disc of radius R blurred by s, drawn as the gradient that profile makes (flat to
  // R - 2s, half at R, gone by R + 2s).
  let fieldSoft = $derived.by(() => {
    const R = Math.max(20, Math.min(geom.w, geom.h) * 0.28);
    const sd = Math.max(6, Math.min(geom.w, geom.h) * 0.035);
    const r = R + 2 * sd;
    return { r, inner: Math.max(0, (R - 2 * sd) / r), mid: R / r };
  });
  let sel = $derived(selectedPreset(drawnControl));
  let links = $derived(cfg.showLinks !== false ? constellationLinks(control, n(cfg.linkCount, 2)) : []);
  let modeSnap = $derived(String(cfg.mode ?? 'blend') === 'snap');

  function anchorText(q) {
    const right = q.px > geom.x0 + geom.w * 0.7;
    return { x: right ? q.px - 9 : q.px + 9, anchor: right ? 'end' : 'start' };
  }
</script>

<!-- data-cs-*: the Demo moving the probe, a hand on it, for the checks to read. -->
<svg class="constellation" data-cs-demo={demoPlaying ? motion.demo : ''} data-cs-held={held ? '1' : '0'} data-cs-sel={sel} width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}>
  <rect x={geom.x0} y={geom.y0} width={geom.w} height={geom.h} rx="8" fill={fieldCss} stroke={tone('rgba(36,36,48,1)')} />
  {#if cfg.showField !== false}
    <svg class="constellation-field-layer" x={geom.x0} y={geom.y0} width={geom.w} height={geom.h}
         viewBox={`${geom.x0} ${geom.y0} ${geom.w} ${geom.h}`} overflow="hidden" preserveAspectRatio="none">
      <!-- Each star's glow a soft disc, painted once into a bitmap per colour and size
           (fieldImage) rather than blurred live: WebKitGTK repaints the field under the probe every
           frame it moves, and ran a blur filter (or six large gradients) again each time: a wandering
           map drew 36 frames a second there (CLAUDE.md, "a filter is slow there under anything that
           moves"). -->
      {#each starPx as s (s.i)}
        {@const href = fieldImage(s.colour, fieldSoft)}
        {#if href}
          <image class="constellation-field" x={(s.q.px - fieldSoft.r).toFixed(2)} y={(s.q.py - fieldSoft.r).toFixed(2)} width={(2 * fieldSoft.r).toFixed(2)} height={(2 * fieldSoft.r).toFixed(2)} {href} preserveAspectRatio="none" />
        {:else}
          <circle class="constellation-field" cx={s.q.px} cy={s.q.py} r={fieldSoft.r.toFixed(2)} fill={s.colour} fill-opacity="0.1" />
        {/if}
      {/each}
    </svg>
  {/if}

  <!-- constellation links (sonic neighbours) -->
  {#each links as l (`${l.a}_${l.b}`)}
    {@const qa = starPx[l.a]?.q}
    {@const qb = starPx[l.b]?.q}
    {#if qa && qb}
      <line x1={qa.px} y1={qa.py} x2={qb.px} y2={qb.py} stroke={linkCss} stroke-width="1" />
    {/if}
  {/each}

  <!-- probe → selected/blended lines -->
  {#if modeSnap}
    {#if starPx[sel]}
      <line x1={probePx.px} y1={probePx.py} x2={starPx[sel].q.px} y2={starPx[sel].q.py} stroke={probeCss} stroke-width="1" opacity="0.4" stroke-dasharray="2 3" />
    {/if}
  {/if}

  <!-- preset stars -->
  {#each starPx as s (s.i)}
    {@const at = anchorText(s.q)}
    {@const isSel = s.i === sel}
    {@const dragging = dragKind === `star:${s.i}`}
    {#if isSel}
      <circle cx={s.q.px} cy={s.q.py} r="12" fill={s.colour} opacity="0.2" />
    {/if}
    <circle cx={s.q.px} cy={s.q.py} r={isSel ? 6.5 : 5} fill={s.colour} stroke={dragging || isSel ? 'rgba(255,255,255,0.95)' : 'rgba(0,0,0,0.5)'} stroke-width={dragging || isSel ? 1.5 : 1} />
    {#if cfg.showLabels !== false && (isSel || presets.length <= 8)}
      <text x={at.x} y={s.q.py + 3.5} font-size={labelSize} fill={labelCss} text-anchor={at.anchor} opacity={isSel ? 1 : 0.75} style={isSel ? 'font-weight:600' : ''}>{s.p.label}</text>
    {/if}
  {/each}

  <!-- probe -->
  <circle cx={probePx.px} cy={probePx.py} r="14" fill={probeCss} opacity="0.14" />
  <circle class="cs-probe" cx={probePx.px} cy={probePx.py} r="7" fill="none" stroke={probeCss} stroke-width="2" />
  <circle cx={probePx.px} cy={probePx.py} r="2" fill={probeCss} />

  {#if shows}
    <g class="csm">
      {#if fxLive && motion.linkPulse}
        {#each links as l, k (`p${l.a}_${l.b}`)}
          {@const qa = starPx[l.a]?.q}
          {@const qb = starPx[l.b]?.q}
          {#if qa && qb}
            {@const f = linkPulseAt(now, k)}
            <circle class="csm-link-pulse" cx={qa.px + (qb.px - qa.px) * f} cy={qa.py + (qb.py - qa.py) * f} r="2.2" fill={labelCss} fill-opacity="0.8" />
          {/if}
        {/each}
      {/if}
      {#if motion.blendLines}
        {#each starPx as s (`w${s.i}`)}
          {@const w = weights[s.i] ?? 0}
          <line class="csm-weight" x1={probePx.px} y1={probePx.py} x2={s.q.px} y2={s.q.py} stroke={s.colour} stroke-width={(0.5 + 5 * w).toFixed(2)} stroke-opacity={(0.12 + 0.7 * w).toFixed(3)} />
        {/each}
      {/if}
      {#if motion.weightHalo}
        {#each starPx as s (`h${s.i}`)}
          {@const w = weights[s.i] ?? 0}
          <circle class="csm-halo" cx={s.q.px} cy={s.q.py} r={(6 + 24 * w).toFixed(2)} fill={s.colour} fill-opacity={(0.08 + 0.3 * w).toFixed(3)} />
        {/each}
      {/if}
      {#if fxLive && motion.twinkle}
        {#each starPx as s (`t${s.i}`)}
          {@const k = twinkleAt(now, s.i)}
          <circle class="csm-twinkle" cx={s.q.px} cy={s.q.py} r={(7 * k.scale).toFixed(2)} fill={s.colour} fill-opacity={(0.35 * k.glow).toFixed(3)} />
          <line class="csm-sparkle" x1={s.q.px - 9 * k.scale} y1={s.q.py} x2={s.q.px + 9 * k.scale} y2={s.q.py} stroke={s.colour} stroke-width="1" stroke-opacity={(0.6 * k.glow).toFixed(3)} />
          <line class="csm-sparkle" x1={s.q.px} y1={s.q.py - 9 * k.scale} x2={s.q.px} y2={s.q.py + 9 * k.scale} stroke={s.colour} stroke-width="1" stroke-opacity={(0.6 * k.glow).toFixed(3)} />
        {/each}
      {/if}
      {#if fxLive && motion.probeTrail && trail.length > 1}
        {#each trail.slice(1) as h, k (h.t)}
          {@const a = constellationToPx(trail[k], geom)}
          {@const b = constellationToPx(h, geom)}
          <line class="csm-trail" x1={a.px} y1={a.py} x2={b.px} y2={b.py} stroke={probeCss} stroke-width="2" stroke-linecap="round" stroke-opacity={(0.6 * Math.max(0, 1 - (now - h.t) / TRAIL_MS)).toFixed(3)} />
        {/each}
      {/if}
      {#if fxLive && motion.probeRipple}
        {#each ripples as r (r.at)}
          {@const k = ringAt(now - r.at)}
          {#if k}
            {@const q = constellationToPx(r, geom)}
            <circle class="csm-ripple" cx={q.px} cy={q.py} r={k.r.toFixed(2)} fill="none" stroke={probeCss} stroke-width="1.2" stroke-opacity={k.a.toFixed(3)} />
          {/if}
        {/each}
      {/if}
      {#if fxLive && motion.recallFlash && starPx[sel]}
        {@const k = ringAt(now - recallAt, FLASH_MS, 16)}
        {#if k}
          <circle class="csm-recall" cx={starPx[sel].q.px} cy={starPx[sel].q.py} r={k.r.toFixed(2)} fill="none" stroke="#ffffff" stroke-width="2" stroke-opacity={k.a.toFixed(3)} />
        {/if}
      {/if}
      {#if fxLive && motion.nameThrown && starPx[sel]}
        {@const k = thrownAt(now - recallAt)}
        {#if k}
          <text class="csm-thrown" x={starPx[sel].q.px} y={(starPx[sel].q.py - 12 + k.dy).toFixed(2)} font-size={labelSize + 2} fill={probeCss} text-anchor="middle" opacity={k.a.toFixed(3)}
                style="font-weight:700;paint-order:stroke" stroke="rgba(0,0,0,0.6)" stroke-width="3">{starPx[sel].p.label}</text>
        {/if}
      {/if}
      {#if motion.targetBars && targets.length}
        <!-- What it sends, a bar for each target along the foot. -->
        {@const bw = Math.max(6, (geom.w - 16) / targets.length - 4)}
        {#each targets as tgt, k (tgt.id)}
          {@const v = Math.max(0, Math.min(1, Number(outputs[tgt.id]) || 0))}
          {@const bx = geom.x0 + 8 + k * (bw + 4)}
          <rect class="csm-bar-track" x={bx} y={geom.y0 + geom.h - 8} width={bw} height="4" rx="2" fill="rgba(255,255,255,0.1)" />
          <rect class="csm-bar" x={bx} y={geom.y0 + geom.h - 8} width={(bw * v).toFixed(2)} height="4" rx="2" fill={tgt.colour ? `#${String(tgt.colour).slice(2)}` : labelCss} />
        {/each}
      {/if}
      {#if tour?.carrying}
        <!-- The Tour demo's hand, carrying the probe to its next star. -->
        <circle class="csm-hand" cx={probePx.px} cy={probePx.py} r="11" fill="none" stroke={tone('rgba(255,255,255,0.9)')} stroke-width="1.5" />
      {/if}
    </g>
  {/if}

  <!-- mode + selected readout -->
  <text x={geom.x0 + 6} y={geom.y0 + 13} font-size={Math.max(8, labelSize - 1)} fill={labelCss} opacity="0.7" style="letter-spacing:.06em;text-transform:uppercase">{modeSnap ? 'recall' : 'morph'}</text>
  {#if starPx[sel]}
    <text x={geom.x0 + geom.w - 6} y={geom.y0 + 13} font-size={labelSize} fill={probeCss} text-anchor="end" opacity="0.9">{starPx[sel].p.label}</text>
  {/if}
</svg>

<style>
  .constellation { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
</style>
