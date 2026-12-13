<script>
  // Ribbon Keyboard — a strip of pitch. Scale-snap draws one wide zone per in-key
  // note; chromatic draws every semitone with the out-of-key ones sunk like black
  // keys; glide draws the same landmarks but plays continuously between them.
  // Visual only; the playing (note-on/off, pitch bend, the expression CC) lives
  // in the preview surface, which shares noteRibbonLayout geometry (pad = 8).
  // The live touch arrives via NoteRibbon.__touch.
  //
  // Its motion (utils/noteRibbonMotion.js; the Components showcase's Note Ribbon), drawn here and never
  // sent: the zone under the touch lit, a trail of where it slid, a ring where it landed, the bubble
  // rising while held; each note's name thrown up, the scale's degrees under its zones, the interval
  // from the note before, the zones just played glowing as they fade; a bubble with the note riding on
  // the touch, and in snap mode the touch pulling to its zone's centre; and a Demo finger that plays by
  // itself in Preview (`__testSignals`: never in a plug-in), a hand taking it over. Only in Preview and
  // the player (`live`), never on the editor's canvas; under reduced motion nothing plays by itself, and
  // the degrees still show. The checks read this drawing: behaviourNotes.mjs finds the zones as its
  // rect[rx="3"] (so no overlay here has rx 3), and behaviourColours.mjs counts the touch-coloured lines
  // (so none is drawn until a finger lands).
  import { onDestroy, untrack } from 'svelte';
  import {
    ribbonConfig, ribbonMode, ribbonKey, ribbonScaleName, ribbonZones, ribbonHorizontal,
    ribbonGeometry, zoneRect, touchLabel, ribbonRange, RIBBON_MODE_LABELS,
  } from '../utils/noteRibbonLayout.js';
  import { noteName, useFlats, SCALE_LABELS, SCALES } from '../utils/chordPadLayout.js';
  import {
    ribbonMotionOf, ribbonMoves, demoTouchAt, demoPlays, glowFadeAt, trailOf, rippleAt, liftScale, thrownAt, intervalAt,
    afterglowAt, pullAt, intervalText, scaleDegreeOf, GLOW_FADE_MS, TRAIL_MS, RIPPLE_MS, LIFT_MS, THROW_MS, INTERVAL_MS,
    AFTERGLOW_MS, PULL_MS,
  } from '../utils/noteRibbonMotion.js';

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

  let cfg = $derived(ribbonConfig(control));
  let mode = $derived(ribbonMode(control));
  let keyPc = $derived(ribbonKey(control));
  let scaleName = $derived(ribbonScaleName(control));
  let flats = $derived(useFlats(keyPc, scaleName));
  let horizontal = $derived(ribbonHorizontal(control));
  let zones = $derived(ribbonZones(control));
  let realTouch = $derived(cfg.__touch ?? null);

  // --- Motion ------------------------------------------------------------------------------------------
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);
  let motion = $derived(ribbonMotionOf(cfg));
  let shows = $derived(live);                                   // information: the scale's degrees
  let fxLive = $derived(live && !prefersReducedMotion());       // motion
  let demoOn = $derived(fxLive && motion.demo !== 'off' && cfg.__testSignals !== false);

  // A clock of its own, while the Demo plays or something fades.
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

  // The touch drawn: a hand's, or the Demo's finger, which a hand takes over and gives back after a pause.
  const demoSince = nowMs();
  let releasedAt = $state(-1);
  let hadRealTouch = false;
  $effect(() => {
    const t = !!realTouch;
    untrack(() => { if (hadRealTouch && !t) { releasedAt = nowMs(); kick(16); } hadRealTouch = t; });
  });
  let demoPlaying = $derived(demoOn && demoPlays(now, releasedAt, !!realTouch));
  let demoTouch = $derived(demoPlaying
    ? demoTouchAt(motion.demo, now - demoSince, zones, { glide: mode === 'glide', range: ribbonRange(control) }) : null);
  let touch = $derived(realTouch ?? demoTouch);
  // Notes arriving on the MIDI input (note input echo) — drawn as an outline on
  // the matching zone, so external play never looks like your own touch.
  let echoSet = $derived(new Set(Array.isArray(cfg.__echo) ? cfg.__echo : []));

  let fieldCss = $derived(css(cfg.fieldColour, 'rgba(16,16,23,1)'));
  let zoneCss = $derived(css(cfg.zoneColour, 'rgba(23,23,32,1)'));
  let inKeyCss = $derived(css(cfg.inKeyColour, 'rgba(91,155,213,1)'));
  let rootCss = $derived(css(cfg.rootColour, 'rgba(242,201,76,1)'));
  let touchCss = $derived(css(cfg.touchColour, 'rgba(242,201,76,1)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));
  let echoCss = $derived(css(cfg.echoColour, 'rgba(57,217,138,1)'));
  // Echo intensity: how hard each incoming note is being played (poly pressure
  // while a finger leans on the key, else its struck velocity). Undefined when
  // the sender gives us nothing to go on, in which case the echo just draws
  // full — never dimmer than it would have been before this existed.
  let echoLevels = $derived(cfg.__echoLevels ?? null);
  function echoAlpha(note, floor = 0.4) {
    const l = echoLevels?.[note];
    return l === undefined ? 1 : floor + (1 - floor) * Math.max(0, Math.min(1, l));
  }


  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));

  let showHeader = $derived(cfg.showHeader !== false);
  let headerH = $derived(showHeader ? 22 : 0);
  let geom = $derived(ribbonGeometry(width, height, PAD, headerH, horizontal ? 'horizontal' : 'vertical'));

  let cells = $derived(zones.map((z) => ({ z, r: zoneRect(geom, z.index, zones.length), echo: echoSet.has(z.note) })));
  // What the touch did, remembered by when.
  let landedAt = $state(-1);
  let liftAt = $state(-1);
  let isDown = $state(false);
  let ripples = $state.raw([]);             // { t, at }
  let thrown = $state.raw([]);              // { key, text, t, at }
  let interval = $state.raw(null);          // { text, at }
  let played = $state.raw(new Map());       // note -> when the touch left its zone
  let samples = $state.raw([]);             // { t, at }: where it slid, for its trail
  let zoneSince = $state(-1);
  let lastNote = null;
  let lastHeldNote = null;
  let lastT = null;
  $effect(() => {
    const tch = touch;
    untrack(() => {
      const t = nowMs();
      const note = tch ? Math.round(Number(tch.note)) : null;
      if (!fxLive) { lastHeldNote = note; lastT = tch?.t ?? null; isDown = !!tch; return; }
      const landed = !!tch && !isDown;
      if (!!tch !== isDown) { liftAt = t; isDown = !!tch; kick(LIFT_MS); }
      if (landed && motion.ripple) { ripples = [...ripples.filter((r) => t - r.at < RIPPLE_MS), { t: tch.t, at: t }].slice(-6); kick(RIPPLE_MS); }
      if (lastHeldNote !== null && note !== lastHeldNote) {
        played = new Map(played).set(lastHeldNote, t);
        kick(Math.max(AFTERGLOW_MS, GLOW_FADE_MS));
      }
      if (note !== null && note !== lastHeldNote) {
        zoneSince = t;
        if (motion.noteThrown) {
          const zone = zones.find((z) => z.note === note);
          thrown = [...thrown.filter((w) => t - w.at < THROW_MS), { key: `${note}:${t}`, text: zone ? zone.name : `${note}`, t: tch.t, at: t }].slice(-6);
        }
        if (motion.interval && lastNote !== null && lastNote !== note) interval = { text: intervalText(lastNote, note), at: t };
        lastNote = note;
        kick(Math.max(THROW_MS, INTERVAL_MS, PULL_MS));
      }
      if (motion.trail && tch && tch.t !== lastT) {
        samples = [...samples.filter((s) => t - s.at < TRAIL_MS + 100), { t: tch.t, at: t }];
        kick(TRAIL_MS);
      }
      lastHeldNote = note;
      lastT = tch?.t ?? null;
    });
  });

  // Names only fit when the zone is wide (or tall) enough for them.
  let nameFits = $derived.by(() => {
    if (cfg.showNames === false || !cells.length) return false;
    const r = cells[0].r;
    return horizontal ? r.w >= 15 : r.h >= 12;
  });

  // The touch marker runs across the strip at the played position.
  let markPos = $derived.by(() => {
    if (!touch || !Number.isFinite(Number(touch.t))) return null;
    const t = Math.max(0, Math.min(1, Number(touch.t)));
    return horizontal ? geom.x0 + t * geom.w : geom.y0 + (1 - t) * geom.h;
  });
  // …and the expression axis puts a bead along the short axis.
  let acrossPos = $derived.by(() => {
    if (!touch || !Number.isFinite(Number(touch.across)) || String(cfg.modAxis ?? 'none') !== 'cc') return null;
    const a = Math.max(0, Math.min(1, Number(touch.across)));
    return horizontal ? geom.y0 + (1 - a) * geom.h : geom.x0 + a * geom.w;
  });
  let label = $derived(touchLabel(control, touch));
  // The header carries three things; a narrow strip (a vertical ribbon, say)
  // can't fit them, so they drop in order of usefulness — the live note last.
  let narrow = $derived(width < 240);
  let veryNarrow = $derived(width < 150);
  let keyLabel = $derived(veryNarrow
    ? noteName(keyPc, flats)
    : `${noteName(keyPc, flats)} ${SCALE_LABELS[scaleName] ?? scaleName}`);

  // Where a position along the strip is drawn, and the middle across it.
  const alongPx = (t) => (horizontal ? geom.x0 + Math.max(0, Math.min(1, t)) * geom.w : geom.y0 + (1 - Math.max(0, Math.min(1, t))) * geom.h);
  let mid = $derived(horizontal ? geom.y0 + geom.h / 2 : geom.x0 + geom.w / 2);
  const at = (along, across) => (horizontal ? { x: along, y: across } : { x: across, y: along });
  // The touch's zone, and in snap mode the bubble pulled from the finger to the zone's centre.
  let touchZone = $derived(touch ? cells.find((c) => c.z.note === Math.round(Number(touch.note))) ?? null : null);
  let bubblePos = $derived.by(() => {
    if (markPos === null) return null;
    if (!(fxLive && motion.snapPull && mode !== 'glide' && touchZone)) return markPos;
    const centre = horizontal ? touchZone.r.x + touchZone.r.w / 2 : touchZone.r.y + touchZone.r.h / 2;
    return markPos + (centre - markPos) * pullAt(now - zoneSince);
  });
  let lift = $derived(fxLive && motion.lift && liftAt >= 0 ? liftScale(now - liftAt, isDown) : 1);
  let glowOf = (c) => {
    if (!fxLive) return 0;
    let g = 0;
    if (motion.zoneGlow) {
      if (touchZone && touchZone.z.note === c.z.note) g = 0.34;
      else if (played.has(c.z.note)) g = Math.max(g, 0.34 * glowFadeAt(now - played.get(c.z.note)));
    }
    if (motion.afterglow && !(touchZone && touchZone.z.note === c.z.note) && played.has(c.z.note)) g = Math.max(g, afterglowAt(now - played.get(c.z.note)));
    return g;
  };
  let trail = $derived(fxLive && motion.trail ? trailOf(samples, now) : []);
  let rings = $derived(fxLive ? ripples.map((r) => ({ ...r, ring: rippleAt(now - r.at) })).filter((r) => r.ring) : []);
  let words = $derived(fxLive ? thrown.map((w) => ({ ...w, t2: thrownAt(now - w.at) })).filter((w) => w.t2) : []);
  let intervalShown = $derived(fxLive && interval ? intervalAt(now - interval.at) : 0);
  let degrees = $derived(shows && motion.scaleDegrees ? cells.map((c) => ({ c, d: scaleDegreeOf(c.z.note, keyPc, SCALES[scaleName]) })).filter((x) => x.d > 0) : []);
</script>

<!-- data-nr-*: whether the Demo plays and which note the touch is on, for the checks to read. -->
<svg data-nr-demo={demoPlaying ? '1' : '0'} data-nr-note={touch ? Math.round(Number(touch.note)) : ''} class="ribbon" width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}>
  {#if showHeader}
    <rect x={PAD} y={PAD - 4} width={Math.max(10, width - PAD * 2)} height={headerH - 4} rx="6" fill={tone('rgba(20,20,32,1)')} stroke={tone('rgba(42,42,54,1)')} />
    <text x={PAD + 9} y={PAD + 9} font-size="10" fill={tone('rgba(232,232,238,1)')} style="font-weight:600">{keyLabel}</text>
    {#if !narrow}
      <text x={width / 2} y={PAD + 9} font-size="9" fill={labelCss} text-anchor="middle" opacity="0.8">{RIBBON_MODE_LABELS[mode] ?? mode}</text>
    {/if}
    <text x={width - PAD - 8} y={PAD + 9} font-size="10" fill={label ? touchCss : (echoSet.size ? echoCss : labelCss)} text-anchor="end" style="font-weight:600" opacity={label || echoSet.size ? 1 : 0.55}>
      {label || (echoSet.size ? `IN · ${echoSet.size}` : (veryNarrow ? `${zones.length}` : `${zones.length} zones`))}
    </text>
  {/if}

  <rect x={geom.x0 - 2} y={geom.y0 - 2} width={geom.w + 4} height={geom.h + 4} rx="5" fill={fieldCss} stroke="rgba(0,0,0,0.5)" stroke-width="1" />

  {#each cells as c (c.z.note)}
    {@const accent = c.z.isRoot ? rootCss : inKeyCss}
    <!-- Out-of-key semitones sit darker and inset, so a chromatic strip still
         reads as a keyboard rather than as a flat row of identical cells. -->
    {@const inset = c.z.inScale ? 0 : (horizontal ? Math.min(10, c.r.h * 0.2) : Math.min(10, c.r.w * 0.2))}
    <rect x={c.r.x + 0.5} y={c.r.y + 0.5 + (horizontal ? inset : 0)}
          width={Math.max(1, c.r.w - 1 - (horizontal ? 0 : inset))} height={Math.max(1, c.r.h - 1 - (horizontal ? inset : 0))}
          rx="3"
          fill={c.z.inScale ? zoneCss : tone('rgba(9,9,13,1)')}
          stroke={c.z.isRoot ? accent : 'rgba(255,255,255,0.05)'}
          stroke-width={c.z.isRoot ? 1.4 : 1}
          opacity={c.z.inScale ? 1 : 0.9} />
    {#if c.echo}
      {@const a = echoAlpha(c.z.note)}
      <rect x={c.r.x + 0.5} y={c.r.y + 0.5} width={Math.max(1, c.r.w - 1)} height={Math.max(1, c.r.h - 1)} rx="3"
            fill={echoCss} fill-opacity={0.18 * a} stroke={echoCss} stroke-width="2" stroke-opacity={a} />
    {/if}
    {@const glow = glowOf(c)}
    {#if glow > 0.01}
      <!-- Zone glow and afterglow: rx 2, never 3, which is how the checks find the zones themselves. -->
      <rect class="nr-zone-glow" x={c.r.x + 0.5} y={c.r.y + 0.5} width={Math.max(1, c.r.w - 1)} height={Math.max(1, c.r.h - 1)} rx="2"
            fill={touchCss} opacity={glow.toFixed(3)} />
    {/if}
    <!-- an accent stripe along the far edge marks in-key zones at a glance -->
    {#if c.z.inScale}
      {#if horizontal}
        <rect x={c.r.x + 2} y={c.r.y + 3} width={Math.max(1, c.r.w - 4)} height="3" rx="1.5" fill={accent} opacity={c.z.isRoot ? 1 : 0.55} />
      {:else}
        <rect x={c.r.x + 3} y={c.r.y + 2} width="3" height={Math.max(1, c.r.h - 4)} rx="1.5" fill={accent} opacity={c.z.isRoot ? 1 : 0.55} />
      {/if}
    {/if}
    {#if nameFits && (mode === 'snap' || c.z.isRoot || c.z.inScale)}
      <text x={c.r.x + c.r.w / 2} y={c.r.y + c.r.h - 5}
            font-size={Math.max(7, Math.min(9.5, (horizontal ? c.r.w : c.r.h) * 0.42))}
            fill={c.z.isRoot ? rootCss : labelCss} text-anchor="middle" opacity={c.z.isRoot ? 1 : 0.75}>
        {c.z.isRoot ? c.z.name : c.z.shortName}
      </text>
    {/if}
  {/each}

  <!-- the touch: a bright rail across the strip plus a bubble with the note -->
  {#each degrees as dg (dg.c.z.note)}
    {@const lit = touchZone && touchZone.z.note === dg.c.z.note}
    {@const p = at(alongPx((dg.c.z.index + 0.5) / Math.max(1, cells.length)), horizontal ? dg.c.r.y + 17 : dg.c.r.x + dg.c.r.w - 10)}
    <text class="nr-degree" x={p.x} y={p.y} font-size="9" fill={lit ? touchCss : labelCss} text-anchor="middle"
      style={lit ? 'font-weight:700' : 'font-weight:500'} opacity={lit ? 1 : 0.7}>{dg.d}</text>
  {/each}
  {#each trail as dot, i (i)}
    {@const p = at(alongPx(dot.t), mid)}
    <circle class="nr-trail" cx={p.x.toFixed(2)} cy={p.y.toFixed(2)} r="3" fill={touchCss} opacity={dot.a.toFixed(3)} />
  {/each}
  {#each rings as rg (rg.at)}
    {@const p = at(alongPx(rg.t), mid)}
    <circle class="nr-ripple" cx={p.x.toFixed(2)} cy={p.y.toFixed(2)} r={(6 + rg.ring.reach * 30).toFixed(2)} fill="none" stroke={touchCss} stroke-width="2" opacity={rg.ring.alpha.toFixed(3)} />
  {/each}
  <!-- the touch: a bright rail across the strip plus a bubble with the note -->
  {#if markPos !== null}
    {@const b = at(bubblePos, mid)}
    {@const grow = lift === 1 ? undefined : `translate(${b.x.toFixed(2)} ${b.y.toFixed(2)}) scale(${lift.toFixed(4)}) translate(${(-b.x).toFixed(2)} ${(-b.y).toFixed(2)})`}
    {#if horizontal}
      <line x1={markPos} y1={geom.y0 - 2} x2={markPos} y2={geom.y0 + geom.h + 2} stroke={touchCss} stroke-width="2" />
    {:else}
      <line x1={geom.x0 - 2} y1={markPos} x2={geom.x0 + geom.w + 2} y2={markPos} stroke={touchCss} stroke-width="2" />
    {/if}
    {#if bubblePos !== markPos}
      <!-- Snap pull: the bubble drawn at its zone's centre, a thread back to the finger. -->
      {@const f = at(markPos, mid)}
      <line class="nr-pull" x1={f.x} y1={f.y} x2={b.x} y2={b.y} stroke={touchCss} stroke-width="1" opacity="0.5" stroke-dasharray="2 2" />
    {/if}
    <g class="nr-bubble" data-nr-lift={lift === 1 ? undefined : lift.toFixed(3)} transform={grow}>
      <circle cx={b.x} cy={b.y} r="5" fill={touchCss} opacity="0.9" />
      <circle cx={b.x} cy={b.y} r="11" fill={touchCss} opacity="0.18" />
    </g>
    {#if fxLive && motion.pitchBubble && label}
      {@const w = Math.max(26, label.length * 6 + 10)}
      {@const top = horizontal ? { x: b.x, y: geom.y0 + 4 } : { x: geom.x0 + geom.w / 2, y: b.y - 22 }}
      <g class="nr-pitch-bubble">
        <rect x={top.x - w / 2} y={top.y} width={w} height="15" rx="7" fill="rgba(0,0,0,0.7)" stroke={touchCss} stroke-width="1" />
        <text x={top.x} y={top.y + 11} font-size="10" fill={touchCss} text-anchor="middle" style="font-weight:700">{label}</text>
      </g>
    {/if}
  {/if}
  {#if intervalShown > 0.01 && markPos !== null}
    {@const p = horizontal ? { x: markPos + 14, y: mid - 14 } : { x: mid + 14, y: markPos - 14 }}
    <text class="nr-interval" x={p.x} y={p.y} font-size="11" fill={touchCss} style="font-weight:700" stroke="rgba(0,0,0,0.6)" stroke-width="3" paint-order="stroke"
      opacity={intervalShown.toFixed(3)}>{interval.text}</text>
  {/if}
  {#each words as w (w.key)}
    {@const p = at(alongPx(w.t), horizontal ? geom.y0 + 14 : geom.x0 + geom.w / 2)}
    <text class="nr-note-thrown" x={p.x} y={p.y + w.t2.dy} font-size="12" fill={touchCss} text-anchor="middle" style="font-weight:700"
      stroke="rgba(0,0,0,0.6)" stroke-width="3" paint-order="stroke" opacity={w.t2.a.toFixed(3)}>{w.text}</text>
  {/each}

  <!-- the expression axis bead, when the cross axis is sending a CC -->
  {#if markPos !== null && acrossPos !== null}
    {#if horizontal}
      <circle cx={markPos} cy={acrossPos} r="3.5" fill="#fff" opacity="0.95" />
    {:else}
      <circle cx={acrossPos} cy={markPos} r="3.5" fill="#fff" opacity="0.95" />
    {/if}
  {/if}
</svg>

<style>
  .ribbon { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
</style>
