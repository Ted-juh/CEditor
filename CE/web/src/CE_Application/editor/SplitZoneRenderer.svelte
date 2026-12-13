<script>
  // Zone Splitter — a keyboard graphic with the zone bands above it. Keys held
  // on the hardware input light up in the colour of the zone that claimed them,
  // so you can see the split working rather than infer it from what you hear.
  // Visual only; the routing and the note output live in the preview surface,
  // which shares splitZoneLayout geometry (pad = 8). Live held notes arrive as
  // SplitZone.__held, and the in-progress drag as __dragEdge.
  //
  // Its motion (utils/splitZoneMotion.js; the Components showcase's Split Zone), drawn here and never
  // sent: a line from each key played to the zone that took it, the band flashing, its channel thrown up,
  // the key a transposed note lands on; the split points marked, each zone's keys tinted, each band's
  // count; and a Demo that plays across the zones or drags the split, a key or a split point taken by a
  // hand taking it over. Only in Preview and the player (`live`), in one group (`szm`).
  import { onDestroy, untrack } from 'svelte';
  import {
    FLASH_MS, THROW_MS, splitMotionOf, playDemoAt, splitShiftAt, shiftedSplits, demoPlays, flashAt, thrownAt, routeText, landingNote,
    splitPoints,
  } from '../utils/splitZoneMotion.js';
  import {
    splitConfig, splitZones, splitRange, splitGeometry, keyRect, isBlackKey,
    zoneBandRect, zonesAt, unclaimedNotes, splitUnmatched, zoneSwitchesOnVelocity,
  } from '../utils/splitZoneLayout.js';
  import { midiNoteLabel } from '../utils/arpLayout.js';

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

  let realCfg = $derived(splitConfig(control));

  // --- Motion ------------------------------------------------------------------------------------------
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);
  let motion = $derived(splitMotionOf(realCfg));
  let shows = $derived(live);                                   // information: the tint, the counts, the edges
  let fxLive = $derived(live && !prefersReducedMotion());       // motion
  let demoOn = $derived(fxLive && motion.demo !== 'off' && realCfg.__testSignals !== false);
  let realHeld = $derived(Array.isArray(realCfg.__held) ? realCfg.__held.map((v) => Math.round(n(v, -1))) : []);
  // A key down (a hand's or a keyboard's) or a split point held takes the Demo over.
  let handOn = $derived(realHeld.length > 0 || !!realCfg.__dragEdge);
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
  let releasedAt = $state(-1);
  let wasHeld = false;
  $effect(() => {
    const h = handOn;
    untrack(() => {
      if (wasHeld && !h) { releasedAt = nowMs(); kick(16); }
      wasHeld = h;
    });
  });
  let demoPlaying = $derived(demoOn && demoPlays(now, releasedAt, handOn));
  let shifted = $derived(demoPlaying && motion.demo === 'split' ? shiftedSplits(splitZones(control), splitShiftAt(now - demoSince)) : null);
  let playing = $derived(demoPlaying && motion.demo === 'play' ? playDemoAt(now - demoSince, splitZones(control)) : null);
  // The splitter as drawn: its zones where the Demo has dragged them.
  let drawnControl = $derived(shifted ? { ...control, _children: { ...control._children, SplitZone: { ...realCfg, zones: shifted.zones } } } : control);
  let cfg = $derived(splitConfig(drawnControl));
  let zones = $derived(splitZones(drawnControl));
  let range = $derived(splitRange(control));
  let showHeader = $derived(cfg.showHeader !== false);
  let headerH = $derived(showHeader ? 20 : 0);
  // Bands stack into one lane per zone, so overlapping zones are visibly
  // stacked rather than hidden behind each other.
  let lanes = $derived(Math.max(1, zones.length));
  let geom = $derived(splitGeometry(width, height, PAD, headerH, Math.min(26, Math.max(10, lanes * 8))));

  let faceCss = $derived(css(cfg.faceColour, 'rgba(20,20,32,1)'));
  let whiteCss = $derived(css(cfg.whiteColour, 'rgba(232,232,238,1)'));
  let blackCss = $derived(css(cfg.blackColour, 'rgba(26,26,34,1)'));
  let litCss = $derived(css(cfg.litColour, 'rgba(242,201,76,1)'));
  let gapCss = $derived(css(cfg.gapColour, 'rgba(58,58,70,1)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));

  let held = $derived(playing ? (playing.note === null ? [] : [playing.note]) : realHeld);
  let gaps = $derived(cfg.showGaps !== false && splitUnmatched(drawnControl) === 'drop'
    ? new Set(unclaimedNotes(drawnControl, range.lowNote, range.highNote)) : new Set());

  // Every key in the drawn range, with the colour it should take. Whites first
  // then blacks, so the blacks paint on top the way a piano looks.
  let keys = $derived.by(() => {
    const out = [];
    for (let note = range.lowNote; note <= range.highNote; note += 1) {
      const claim = zonesAt(drawnControl, note);
      const zoneCss = claim.length ? css(claim[0].colour, null) : null;
      out.push({
        note,
        rect: keyRect(geom, note, range.lowNote, range.highNote),
        black: isBlackKey(note),
        lit: held.includes(note),
        gap: gaps.has(note),
        zoneCss,
      });
    }
    return out.sort((a, b) => Number(a.black) - Number(b.black));
  });

  let bands = $derived(zones.map((z, i) => ({
    zone: z,
    rect: zoneBandRect(geom, z, range.lowNote, range.highNote, i, lanes),
    fill: css(z.colour, 'rgba(91,155,213,1)'),
  })).filter((b) => b.rect));

  // The header says what the split actually does, since that is the question
  // you have when you look at it: which channel, transposed how far.
  // Terse markers for the things that are invisible on the keyboard: a velocity
  // window, a blocked pedal, a CC filter. Without these a zone that has stopped
  // answering looks identical to one that hasn't.
  function marks(z) {
    const m = [];
    if (zoneSwitchesOnVelocity(z)) m.push(`v${z.velSwitchLow}-${z.velSwitchHigh}`);
    if (z.sustain === false) m.push('no ped');
    if (z.ccMode === 'none') m.push('no cc');
    else if (z.ccMode === 'list') m.push(`cc ${(z.ccList ?? []).join('/') || '—'}`);
    if (z.bendMode === 'off') m.push('no bend');
    else if (z.bendMode === 'always') m.push('bend always');
    else if (z.bendMode === 'sounding') m.push('bend sounding');
    return m.length ? ` (${m.join(' ')})` : '';
  }
  let summary = $derived(zones.filter((z) => z.enabled)
    .map((z) => `${z.label} → ch${z.channel}${z.transpose ? (z.transpose > 0 ? ` +${z.transpose}` : ` ${z.transpose}`) : ''}${marks(z)}`)
    .join('   ·   '));
  let inLabel = $derived(cfg.inputChannel ? `in ch${cfg.inputChannel}` : 'in omni');
  let dragEdge = $derived(cfg.__dragEdge ?? null);

  // Notes as they start: which zones took each, when, for the flashes and the thrown channels.
  let routed = $state.raw([]);            // { note, zone (index), at }
  let lastHeld = [];
  $effect(() => {
    const h = held;
    untrack(() => {
      if (!fxLive) { lastHeld = h; return; }
      const t = nowMs();
      const started = h.filter((nn) => !lastHeld.includes(nn));
      if (started.length && (motion.bandFlash || motion.channelThrown)) {
        const next = [];
        for (const nn of started) for (const z of zonesAt(drawnControl, nn)) next.push({ note: nn, zone: zones.findIndex((q) => q.id === z.id), at: t });
        routed = [...routed.filter((r) => t - r.at < Math.max(FLASH_MS, THROW_MS)), ...next].slice(-12);
        kick(Math.max(FLASH_MS, THROW_MS));
      }
      lastHeld = h;
    });
  });
  let edgeNotes = $derived(shows && motion.edgeMarks ? splitPoints(zones) : []);
</script>

<!-- data-sz-*: the Demo playing, a hand on it, the note held as drawn, for the checks to read. -->
<svg class="split" data-sz-demo={demoPlaying ? motion.demo : ''} data-sz-held={handOn ? '1' : '0'} data-sz-note={held.join(' ')} data-sz-split={splitPoints(zones).join(' ')} width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}>
  <rect x={PAD - 4} y={PAD - 4} width={Math.max(8, width - PAD * 2 + 8)} height={Math.max(8, height - PAD * 2 + 8)}
        rx="6" fill={faceCss} stroke={tone('rgba(42,42,54,1)')} />

  {#if showHeader}
    <text x={PAD} y={PAD + 9} font-size="9.5" fill={labelCss} opacity="0.85">{summary || 'No zones'}</text>
    <text x={width - PAD} y={PAD + 9} font-size="9" fill={labelCss} text-anchor="end" opacity="0.6">{inLabel}</text>
  {/if}

  <!-- zone bands, one lane each so an overlap is visible as a stack -->
  {#each bands as b (b.zone.id)}
    <rect x={b.rect.x} y={b.rect.y} width={b.rect.w} height={b.rect.h} rx="2"
          fill={b.fill} opacity={b.zone.enabled ? 0.85 : 0.25} />
    {#if cfg.showLabels !== false && b.rect.w > 34}
      <text x={b.rect.x + 4} y={b.rect.y + b.rect.h - 2} font-size={Math.min(9, b.rect.h - 1)}
            fill={tone('rgba(11,11,16,0.95)')} style="font-weight:600">{b.zone.label}</text>
    {/if}
  {/each}

  <!-- keys -->
  {#each keys as k (k.note)}
    <rect x={k.rect.x} y={k.rect.y} width={Math.max(1, k.rect.w - (k.black ? 0 : 1))} height={k.rect.h}
          rx={k.black ? 1.5 : 2}
          fill={k.lit ? litCss : k.gap ? gapCss : k.black ? blackCss : whiteCss}
          stroke="rgba(0,0,0,0.55)" stroke-width={k.black ? 0.5 : 1} />
    <!-- a thin strip of the owning zone's colour along the bottom of each key -->
    {#if k.zoneCss && !k.black}
      <rect x={k.rect.x} y={k.rect.y + k.rect.h - 3} width={Math.max(1, k.rect.w - 1)} height="3" fill={k.zoneCss} opacity="0.9" />
    {/if}
  {/each}

  {#if shows}
    <g class="szm">
      {#if motion.zoneTint}
        {#each bands as b (`t${b.zone.id}`)}
          {#if b.zone.enabled}
            {@const kr = keyRect(geom, Math.max(b.zone.lowNote, range.lowNote), range.lowNote, range.highNote)}
            {@const kh = keyRect(geom, Math.min(b.zone.highNote, range.highNote), range.lowNote, range.highNote)}
            <rect class="szm-tint" x={kr.x} y={geom.keysY} width={Math.max(1, kh.x + kh.w - kr.x)} height={geom.keysH} fill={b.fill} fill-opacity="0.16" />
          {/if}
        {/each}
      {/if}
      {#if motion.routeLines}
        {#each held as nn (`l${nn}`)}
          {@const kr = keyRect(geom, nn, range.lowNote, range.highNote)}
          {#each bands.filter((b) => b.zone.enabled && nn >= b.zone.lowNote && nn <= b.zone.highNote) as b (`l${nn}:${b.zone.id}`)}
            <line class="szm-route" x1={kr.x + kr.w / 2} y1={geom.keysY + 2} x2={kr.x + kr.w / 2} y2={b.rect.y + b.rect.h / 2} stroke={b.fill} stroke-width="2" stroke-linecap="round" />
            <circle class="szm-route-dot" cx={kr.x + kr.w / 2} cy={b.rect.y + b.rect.h / 2} r="2.6" fill={tone('rgba(255,255,255,0.95)')} />
          {/each}
        {/each}
      {/if}
      {#if motion.landing}
        {#each held as nn (`d${nn}`)}
          {#each bands.filter((b) => b.zone.enabled && nn >= b.zone.lowNote && nn <= b.zone.highNote) as b (`d${nn}:${b.zone.id}`)}
            {@const to = landingNote(b.zone, nn, range.lowNote, range.highNote)}
            {#if to !== null}
              {@const tr = keyRect(geom, to, range.lowNote, range.highNote)}
              <circle class="szm-landing" cx={tr.x + tr.w / 2} cy={tr.y + tr.h - 8} r={Math.max(3, Math.min(6, tr.w * 0.4))} fill="none" stroke={b.fill} stroke-width="2" />
            {/if}
          {/each}
        {/each}
      {/if}
      {#if fxLive && motion.bandFlash}
        {#each routed as r (`f${r.at}:${r.note}:${r.zone}`)}
          {@const f = flashAt(now - r.at)}
          {@const b = bands.find((q) => q.zone.id === zones[r.zone]?.id)}
          {#if f > 0 && b}
            <rect class="szm-flash" x={b.rect.x - 1} y={b.rect.y - 1} width={b.rect.w + 2} height={b.rect.h + 2} rx="2.5" fill="#ffffff" fill-opacity={(0.7 * f).toFixed(3)} />
          {/if}
        {/each}
      {/if}
      {#if motion.edgeMarks}
        {#each edgeNotes as en (`e${en}`)}
          {@const kr = keyRect(geom, en, range.lowNote, range.highNote)}
          {@const x = kr.x + kr.w}
          <line class="szm-edge" x1={x} y1={geom.bandY - 3} x2={x} y2={geom.bandY + geom.bandH + 1} stroke={tone('rgba(255,255,255,0.95)')} stroke-width="2" stroke-linecap="round" />
          <circle class="szm-edge-grip" cx={x} cy={geom.bandY - 3} r="2.5" fill={litCss} />
        {/each}
      {/if}
      {#if motion.bandCounts}
        {#each bands as b (`c${b.zone.id}`)}
          {@const count = held.filter((nn) => b.zone.enabled && nn >= b.zone.lowNote && nn <= b.zone.highNote).length}
          {#if b.rect.w > 18}
            <text class="szm-count" x={b.rect.x + b.rect.w - 4} y={b.rect.y + b.rect.h - 2} font-size={Math.min(9, b.rect.h - 1)} text-anchor="end"
                  fill={tone('rgba(11,11,16,0.95)')} style="font-weight:800">{count}</text>
          {/if}
        {/each}
      {/if}
      {#if fxLive && motion.channelThrown}
        {#each routed as r (`c${r.at}:${r.note}:${r.zone}`)}
          {@const k = thrownAt(now - r.at)}
          {@const b = bands.find((q) => q.zone.id === zones[r.zone]?.id)}
          {#if k && b}
            {@const kr = keyRect(geom, r.note, range.lowNote, range.highNote)}
            <text class="szm-thrown" x={Math.max(PAD + 16, Math.min(width - PAD - 16, kr.x + kr.w / 2))} y={(b.rect.y - 2 + k.dy).toFixed(2)} font-size="10" text-anchor="middle" fill={b.fill} opacity={k.a.toFixed(3)}
                  style="font-weight:800;paint-order:stroke" stroke={tone('rgba(8,8,12,0.85)')} stroke-width="3">{routeText(b.zone)}</text>
          {/if}
        {/each}
      {/if}
      {#if playing && playing.note !== null}
        <!-- The Play demo's hand, on the key it plays. -->
        {@const kr = keyRect(geom, playing.note, range.lowNote, range.highNote)}
        <circle class="szm-hand" cx={kr.x + kr.w / 2} cy={kr.y + kr.h * 0.72} r={Math.max(6, kr.w * 0.8)} fill="none" stroke={tone('rgba(255,255,255,0.9)')} stroke-width="1.5" />
      {/if}
      {#if shifted}
        <!-- The Split demo's hand, on the split point it drags. -->
        {#each shifted.edges as en (`h${en}`)}
          {@const kr = keyRect(geom, en, range.lowNote, range.highNote)}
          <circle class="szm-hand" cx={kr.x + kr.w} cy={geom.bandY + geom.bandH / 2} r="8" fill="none" stroke={tone('rgba(255,255,255,0.9)')} stroke-width="1.5" />
        {/each}
      {/if}
    </g>
  {/if}

  <!-- the split point being dragged, called out with the note it has landed on -->
  {#if dragEdge}
    {@const r = keyRect(geom, dragEdge.note, range.lowNote, range.highNote)}
    <line x1={r.x + r.w / 2} y1={geom.bandY} x2={r.x + r.w / 2} y2={geom.keysY + geom.keysH}
          stroke={litCss} stroke-width="1.5" opacity="0.9" />
    <text x={r.x + r.w / 2} y={geom.bandY - 2} font-size="9" fill={litCss} text-anchor="middle" style="font-weight:700">
      {midiNoteLabel(dragEdge.note)}
    </text>
  {/if}
</svg>

<style>
  .split { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
</style>
