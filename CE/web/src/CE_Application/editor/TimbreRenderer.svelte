<script>
  // Timbre Space — a 2D "sound map". Each anchor paints a soft colour region;
  // the puck blends the anchors (inverse-distance) and its glow tints toward the
  // nearest patches. Axis labels name the perceptual directions; a corner readout
  // reports how many targets are actually MIDI-addressable. Visual only — the
  // puck / anchor drag is driven by the preview surface (shared timbreLayout
  // geometry, pad = 10). Live puck arrives via Timbre.__x/__y, a drag via __drag.
  //
  // Its motion (utils/timbreMotion.js; the Components showcase's Timbre), drawn here and never sent: the
  // puck's path left behind, ripples as it travels, its glow tinted by the blend, lines to the axes; a
  // line to each anchor as heavy as it weighs, each anchor swelling with its share, the leading anchor's
  // name thrown up; a bar per target, a ring round the puck divided between the anchors; and a Demo that
  // moves the puck drawn by itself, a hand on the puck or an anchor taking it over. Only in Preview and the
  // player (`live`); under the puck in one group (`tsm`), over it in another (`tsm-top`).
  import { onDestroy, untrack } from 'svelte';
  import {
    TRAIL_MS, RIPPLE_MS, THROW_MS, timbreMotionOf, wanderAt, visitAt, demoPlays, pushTrail, rippleDue, ringAt, blendColour,
    leaderOf, thrownAt, ringSegments,
  } from '../utils/timbreMotion.js';
  import {
    timbreConfig, timbreTargets, timbreAnchors, timbrePuck, anchorWeights,
    timbreGeometry, timbreToPx, timbreAddressableCount, targetValue,
  } from '../utils/timbreLayout.js';
  import { safeSvgId } from '../utils/primitives.js';

  let { control = null, width = 0, height = 0, idSeed = '', series = null, tone = (colour) => colour, live = false } = $props();

  /**
   * The heat gradients need ids that are unique in the DOCUMENT, not in this component.
   *
   * SVG ids are document-global and `url(#…)` resolves to the FIRST match, so two Timbres on one
   * panel both defining `tsHeat-0` meant the second one painted with the first one's gradient —
   * wrong centre, wrong radius, wrong colours, and worse the bigger the size difference. Measured
   * with two instances: ids came back ["tsHeat-0","tsHeat-1","tsHeat-0","tsHeat-1"], the first
   * defined at cx=78,cy=282,r=204 and the second at cx=38,cy=122,r=84.
   *
   * The control's own id is already unique per control, so it is the seed. `idSeed` is accepted as
   * an override for the case the control id cannot cover — the same control rendered twice, in the
   * canvas and in a dock preview at once — so a caller that knows its render namespace can pass it.
   */
  let gradientSeed = $derived(safeSvgId(idSeed || control?._children?.Core?.id || 'timbre'));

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
  const ANCHOR_PALETTE = ['rgba(91,155,213,1)', 'rgba(242,153,74,1)', 'rgba(57,217,138,1)', 'rgba(155,138,255,1)', 'rgba(242,201,76,1)', 'rgba(235,87,87,1)'];
  // The set's series of voices (series.one to series.alert, models/instrumentDesigns.js), in
  // this control's own order. Graphite's series is the palette above, so a panel that never
  // chose a set is unchanged.
  const SERIES_ORDER = [3, 5, 1, 4, 2, 6];
  let palette = $derived(Array.isArray(series) && series.length >= 6 ? SERIES_ORDER.map((n, i) => css(series[n - 1], ANCHOR_PALETTE[i])) : ANCHOR_PALETTE);

  let cfg = $derived(timbreConfig(control));
  let geom = $derived(timbreGeometry(width, height, PAD));
  let targets = $derived(timbreTargets(control));
  let anchors = $derived(timbreAnchors(control));
  let realPuck = $derived({
    x: cfg.__x !== undefined ? n(cfg.__x, 0.5) : n(cfg.x, 0.5),
    y: cfg.__y !== undefined ? n(cfg.__y, 0.5) : n(cfg.y, 0.5),
  });
  let dragKind = $derived(String(cfg.__drag ?? ''));  // 'puck' | 'anchor:N'

  // --- Motion ------------------------------------------------------------------------------------------
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);
  let motion = $derived(timbreMotionOf(cfg));
  let shows = $derived(live);                                   // information: weights, swell, tint, ring, bars
  let fxLive = $derived(live && !prefersReducedMotion());       // motion
  let demoOn = $derived(fxLive && motion.demo !== 'off' && cfg.__testSignals !== false);
  let held = $derived(dragKind !== '');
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
  const demoStart = untrack(() => ({ ...realPuck }));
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
  let visit = $derived(demoPlaying && motion.demo === 'visit' ? visitAt(now - demoSince, timbreAnchors(control), demoStart) : null);
  // The puck as drawn: where the Demo has it, else where it is.
  let puck = $derived(visit ? { x: visit.x, y: visit.y } : demoPlaying && motion.demo === 'wander' ? wanderAt(now - demoSince, demoStart) : realPuck);

  let fieldCss = $derived(css(cfg.fieldColour, 'rgba(12,12,18,1)'));
  let puckCss = $derived(css(cfg.puckColour, 'rgba(242,201,76,1)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));
  let labelSize = $derived(Math.max(8, Math.min(n(font?.size, 11), 13)));

  let anchorPx = $derived(anchors.map((a, i) => ({
    a, i,
    q: timbreToPx(a, geom),
    colour: a.colour ? css(a.colour) : palette[i % palette.length],
  })));
  let puckPx = $derived(timbreToPx(puck, geom));
  let weights = $derived(anchorWeights(anchors, puck.x, puck.y, n(cfg.power, 2)));
  let readout = $derived(timbreAddressableCount(control));
  let lead = $derived(leaderOf(weights));
  // The puck's glow tinted by the blend of the anchors' colours (the leading patch wins).
  const rgbOf = (c) => (String(c).match(/rgba?\(([^)]+)\)/)?.[1] ?? '255,255,255').split(',').slice(0, 3).map(Number);
  let tint = $derived(shows && motion.puckTint ? `rgb(${blendColour(anchorPx.map((ap) => rgbOf(ap.colour)), weights).join(',')})` : '');
  // What it sends, as drawn: each target blended at the puck.
  let outputs = $derived(shows && motion.targetBars ? targets.map((t) => targetValue(anchors, weights, t.id)) : []);
  let ring = $derived(shows && motion.blendRing ? ringSegments(weights) : []);

  // The puck as it goes: its path, its ripples; the lead as it changes.
  let trail = $state.raw([]);
  let ripples = $state.raw([]);             // { x, y, at }
  let rippleFrom = null;
  let leadAt = $state(-1);
  let lastLead = -1;
  $effect(() => {
    const p = puck;
    const l = lead;
    untrack(() => {
      if (!fxLive) { lastLead = l; return; }
      const t = nowMs();
      if (motion.puckTrail) { trail = pushTrail(trail, t, p); kick(TRAIL_MS); }
      if (motion.puckRipple && rippleDue(rippleFrom, p)) {
        if (rippleFrom) { ripples = [...ripples.filter((r) => t - r.at < RIPPLE_MS), { x: p.x, y: p.y, at: t }].slice(-8); kick(RIPPLE_MS); }
        rippleFrom = { x: p.x, y: p.y };
      }
      if (l !== lastLead && lastLead >= 0 && motion.nameThrown) { leadAt = t; kick(THROW_MS); }
      lastLead = l;
    });
  });
  /** An arc of the blend ring, `from` to `to` degrees clockwise from the top, about the puck. */
  function arcPath(from, to, r) {
    const pt = (deg) => [puckPx.px + r * Math.sin((deg * Math.PI) / 180), puckPx.py - r * Math.cos((deg * Math.PI) / 180)];
    const [ax, ay] = pt(from);
    // A whole ring (one anchor holding all of it): an arc that ends where it starts draws nothing, so two
    // halves.
    if (to - from >= 359.5) {
      const [hx, hy] = pt(from + 180);
      return `M ${ax.toFixed(2)} ${ay.toFixed(2)} A ${r} ${r} 0 0 1 ${hx.toFixed(2)} ${hy.toFixed(2)} A ${r} ${r} 0 0 1 ${ax.toFixed(2)} ${ay.toFixed(2)}`;
    }
    const [bx, by] = pt(to);
    return `M ${ax.toFixed(2)} ${ay.toFixed(2)} A ${r} ${r} 0 ${to - from > 180 ? 1 : 0} 1 ${bx.toFixed(2)} ${by.toFixed(2)}`;
  }

  // Label anchoring so text stays inside the pad.
  function anchorText(q) {
    const right = q.px > geom.x0 + geom.w * 0.6;
    return { x: right ? q.px - 10 : q.px + 10, anchor: right ? 'end' : 'start' };
  }
</script>

<!-- data-ts-*: the Demo moving the puck, a hand on it, the anchor leading, for the checks to read. -->
<svg class="timbre" data-ts-demo={demoPlaying ? motion.demo : ''} data-ts-held={held ? '1' : '0'} data-ts-lead={lead} width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}>
  <defs>
    {#each anchorPx as ap (ap.i)}
      <radialGradient id={`tsHeat-${gradientSeed}-${ap.i}`} gradientUnits="userSpaceOnUse" cx={ap.q.px} cy={ap.q.py} r={Math.max(20, Math.min(geom.w, geom.h) * 0.6)}>
        <stop offset="0" stop-color={ap.colour} stop-opacity="0.34" />
        <stop offset="1" stop-color={ap.colour} stop-opacity="0" />
      </radialGradient>
    {/each}
  </defs>

  <rect x={geom.x0} y={geom.y0} width={geom.w} height={geom.h} rx="8" fill={fieldCss} stroke={tone('rgba(36,36,48,1)')} />
  {#if cfg.showField !== false}
    {#each anchorPx as ap (ap.i)}
      <rect x={geom.x0} y={geom.y0} width={geom.w} height={geom.h} rx="8" fill={`url(#tsHeat-${gradientSeed}-${ap.i})`} />
    {/each}
  {/if}

  <!-- anchors -->
  {#if cfg.showAnchors !== false}
    {#each anchorPx as ap (ap.i)}
      {@const at = anchorText(ap.q)}
      {@const dragging = dragKind === `anchor:${ap.i}`}
      <circle cx={ap.q.px} cy={ap.q.py} r={dragging ? 9 : 7} fill={ap.colour} stroke={dragging ? 'rgba(255,255,255,1)' : 'rgba(0,0,0,0.5)'} stroke-width={dragging ? 2 : 1} />
      <text x={at.x} y={ap.q.py + 4} font-size={labelSize} fill={labelCss} text-anchor={at.anchor} style="font-weight:600" opacity="0.92">{ap.a.label}</text>
    {/each}
  {/if}

  {#if shows}
    <g class="tsm">
      {#if motion.weightLines}
        {#each anchorPx as ap (`w${ap.i}`)}
          {@const w = weights[ap.i] ?? 0}
          <line class="tsm-weight" x1={puckPx.px} y1={puckPx.py} x2={ap.q.px} y2={ap.q.py} stroke={ap.colour} stroke-width={(0.5 + 6 * w).toFixed(2)} stroke-opacity={(0.15 + 0.7 * w).toFixed(3)} stroke-linecap="round" />
        {/each}
      {/if}
      {#if motion.anchorSwell}
        {#each anchorPx as ap (`s${ap.i}`)}
          {@const w = weights[ap.i] ?? 0}
          <circle class="tsm-swell" cx={ap.q.px} cy={ap.q.py} r={(8 + 16 * w).toFixed(2)} fill={ap.colour} fill-opacity={(0.12 + 0.3 * w).toFixed(3)} />
        {/each}
      {/if}
      {#if motion.crosshair}
        <!-- Where the puck's two directions are read: to the left edge and the foot, with its values. -->
        <line class="tsm-cross" x1={geom.x0} y1={puckPx.py} x2={puckPx.px} y2={puckPx.py} stroke={labelCss} stroke-width="1" stroke-opacity="0.5" stroke-dasharray="3 3" />
        <line class="tsm-cross" x1={puckPx.px} y1={puckPx.py} x2={puckPx.px} y2={geom.y0 + geom.h} stroke={labelCss} stroke-width="1" stroke-opacity="0.5" stroke-dasharray="3 3" />
        <text class="tsm-cross-value" x={geom.x0 + 14} y={(puckPx.py - 4).toFixed(2)} font-size={Math.max(8, labelSize - 2)} fill={labelCss}>{Math.round(puck.y * 100)}</text>
        <text class="tsm-cross-value" x={(puckPx.px + 4).toFixed(2)} y={geom.y0 + geom.h - 18} font-size={Math.max(8, labelSize - 2)} fill={labelCss}>{Math.round(puck.x * 100)}</text>
      {/if}
      {#if fxLive && motion.puckTrail && trail.length > 1}
        {#each trail.slice(1) as h, k (h.t)}
          {@const a = timbreToPx(trail[k], geom)}
          {@const b = timbreToPx(h, geom)}
          <line class="tsm-trail" x1={a.px} y1={a.py} x2={b.px} y2={b.py} stroke={puckCss} stroke-width="3" stroke-linecap="round" stroke-opacity={(0.55 * Math.max(0, 1 - (now - h.t) / TRAIL_MS)).toFixed(3)} />
        {/each}
      {/if}
      {#if fxLive && motion.puckRipple}
        {#each ripples as r (r.at)}
          {@const k = ringAt(now - r.at)}
          {#if k}
            {@const q = timbreToPx(r, geom)}
            <circle class="tsm-ripple" cx={q.px} cy={q.py} r={k.r.toFixed(2)} fill="none" stroke={puckCss} stroke-width="1.4" stroke-opacity={k.a.toFixed(3)} />
          {/if}
        {/each}
      {/if}
      {#if tint}
        <circle class="tsm-tint" cx={puckPx.px} cy={puckPx.py} r="18" fill={tint} fill-opacity="0.55" />
      {/if}
      {#each ring as seg (seg.i)}
        <path class="tsm-ring" d={arcPath(seg.from, seg.to, 21)} fill="none" stroke={anchorPx[seg.i]?.colour ?? puckCss} stroke-width="3" stroke-linecap="round" />
      {/each}
    </g>
  {/if}

  <!-- puck -->
  <circle cx={puckPx.px} cy={puckPx.py} r="16" fill={puckCss} opacity="0.18" />
  <circle class="ts-puck" cx={puckPx.px} cy={puckPx.py} r="9" fill={puckCss} stroke={dragKind === 'puck' ? 'rgba(255,255,255,1)' : 'rgba(0,0,0,0.5)'} stroke-width={dragKind === 'puck' ? 2 : 1} />
  <circle cx={puckPx.px - 3} cy={puckPx.py - 3} r="3" fill="rgba(255,255,255,0.85)" />

  <!-- axis labels -->
  <text x={geom.x0 + geom.w / 2} y={geom.y0 + geom.h - 5} font-size={labelSize} fill={labelCss} text-anchor="middle" opacity="0.75" style="letter-spacing:.04em">{cfg.axisX ?? ''}</text>
  <text x={geom.x0 + 4} y={geom.y0 + geom.h / 2} font-size={labelSize} fill={labelCss} text-anchor="middle" opacity="0.75" style="letter-spacing:.04em" transform={`rotate(-90 ${geom.x0 + 4} ${geom.y0 + geom.h / 2})`}>{cfg.axisY ?? ''}</text>

  <!-- honesty readout -->
  {#if cfg.showReadout !== false && readout.total > 0}
    <text x={geom.x0 + geom.w - 6} y={geom.y0 + 14} font-size={Math.max(8, labelSize - 2)} fill={readout.addressable < readout.total ? 'rgba(242,153,74,0.9)' : tone('rgba(140,140,150,0.8)')} text-anchor="end">
      {readout.addressable}/{readout.total} MIDI
    </text>
  {/if}

  {#if shows}
    <g class="tsm-top">
      {#if motion.targetBars && targets.length}
        <!-- What it sends, a bar for each target along the top. -->
        {@const bw = Math.max(6, (geom.w * 0.55 - 8) / targets.length - 4)}
        {#each targets as tgt, k (tgt.id)}
          {@const bx = geom.x0 + 8 + k * (bw + 4)}
          <rect class="tsm-bar-track" x={bx} y={geom.y0 + 6} width={bw} height="4" rx="2" fill="rgba(255,255,255,0.12)" />
          <rect class="tsm-bar" x={bx} y={geom.y0 + 6} width={(bw * (outputs[k] ?? 0)).toFixed(2)} height="4" rx="2" fill={tgt.colour ? css(tgt.colour) : labelCss} />
        {/each}
      {/if}
      {#if fxLive && motion.nameThrown && anchorPx[lead]}
        {@const k = thrownAt(now - leadAt)}
        {#if k}
          <text class="tsm-thrown" x={anchorPx[lead].q.px} y={(anchorPx[lead].q.py - 14 + k.dy).toFixed(2)} font-size={labelSize + 2} fill={anchorPx[lead].colour} text-anchor="middle" opacity={k.a.toFixed(3)}
                style="font-weight:700;paint-order:stroke" stroke="rgba(0,0,0,0.6)" stroke-width="3">{anchorPx[lead].a.label}</text>
        {/if}
      {/if}
      {#if visit?.carrying}
        <!-- The Visit demo's hand, carrying the puck to its next anchor. -->
        <circle class="tsm-hand" cx={puckPx.px} cy={puckPx.py} r="14" fill="none" stroke={tone('rgba(255,255,255,0.9)')} stroke-width="1.5" />
      {/if}
    </g>
  {/if}
</svg>

<style>
  .timbre { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
</style>
