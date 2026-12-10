<script>
  // Harmoniser — a keyboard showing what you played and what came out, and the
  // name of the chord. The keyboard fits the sounding range rather than a fixed
  // one, so a wide voicing isn't cropped. Visual only; the input, the chord and
  // the MIDI live in the preview surface, which shares this geometry (pad = 8).
  // Sounding pitches arrive as Harmoniser.__sounding, the played keys as
  // Harmoniser.__played.
  //
  // Its motion (utils/harmoniserMotion.js; the Components showcase's Harmoniser), drawn here and never
  // sent: the added notes blooming out from the played one, arcs from it to each, the chord's name thrown
  // up, each added key's interval; the sounding keys glowing, a released chord fading, the note names;
  // and a Demo that plays a melody or walks the scale drawn, a key pressed taking it over. Only in Preview
  // and the player (`live`), in one group (`hmm`).
  import { onDestroy, untrack } from 'svelte';
  import {
    BLOOM_MS, BLOOM_STAGGER_MS, THROW_MS, RELEASE_MS, harmoniserMotionOf, melodyAt, scaleAt, demoPlays, bloomAt, intervalName,
    thrownAt, arcPath, releaseAt,
  } from '../utils/harmoniserMotion.js';
  import {
    harmoniserConfig, harmoniserMode, harmoniserKey, harmoniserScaleName,
    harmoniserUseFlats, harmoniserRange, harmoniserKeys, chordLabel,
    HARMONY_MODE_LABELS, memoryShape, harmoniserSize, harmoniserVoicing,
    VOICING_LABELS, chordForNote, harmoniserScale,
  } from '../utils/harmoniserLayout.js';
  import { NOTE_SHARP, NOTE_FLAT, SCALE_LABELS, noteName } from '../utils/chordPadLayout.js';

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

  let cfg = $derived(harmoniserConfig(control));
  let showHeader = $derived(cfg.showHeader !== false);
  let headerH = $derived(showHeader ? 22 : 0);

  // The two live sets. Played keys are drawn differently from the ones the
  // harmoniser added — otherwise you can't tell what you did from what it did,
  // which is the one thing this display exists to show.
  let realSounding = $derived(new Set((Array.isArray(cfg.__sounding) ? cfg.__sounding : []).map(Number)));
  let realPlayed = $derived(new Set((Array.isArray(cfg.__played) ? cfg.__played : []).map(Number)));

  // --- Motion ------------------------------------------------------------------------------------------
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);
  let motion = $derived(harmoniserMotionOf(cfg));
  let shows = $derived(live);                                   // information: intervals, names
  let fxLive = $derived(live && !prefersReducedMotion());       // motion
  let demoOn = $derived(fxLive && motion.demo !== 'off' && cfg.__testSignals !== false);
  // A key down, by a hand or a keyboard, takes the Demo over.
  let held = $derived(realPlayed.size > 0);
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
    const h = held;
    untrack(() => {
      if (wasHeld && !h) { releasedAt = nowMs(); kick(16); }
      wasHeld = h;
    });
  });
  let demoPlaying = $derived(demoOn && demoPlays(now, releasedAt, held));
  let demoNote = $derived.by(() => {
    if (!demoPlaying) return null;
    const tonic = 60 + harmoniserKey(control);
    const at = motion.demo === 'scale' ? scaleAt(now - demoSince, tonic, harmoniserScale(control)) : melodyAt(now - demoSince, tonic, harmoniserScale(control));
    return at.note;
  });
  // What sounds as drawn: the Demo's note and its chord, else the harmoniser's own.
  let sounding = $derived(demoPlaying ? new Set(demoNote === null ? [] : chordForNote(control, demoNote)) : realSounding);
  let played = $derived(demoPlaying ? new Set(demoNote === null ? [] : [demoNote]) : realPlayed);

  let range = $derived(harmoniserRange(
    { counts: Object.fromEntries([...sounding].map((n) => [n, 1])), byNote: {} },
    control,
    Math.max(0, Math.round(Number(cfg.displayLow ?? 48) || 48)),
    Math.max(12, Math.round(Number(cfg.displaySpan ?? 24) || 24)),
  ));
  let keys = $derived(harmoniserKeys(range, width, height, PAD, headerH));

  let faceCss = $derived(css(cfg.faceColour, 'rgba(20,20,32,1)'));
  let whiteCss = $derived(css(cfg.whiteColour, 'rgba(232,232,238,1)'));
  let blackCss = $derived(css(cfg.blackColour, 'rgba(26,26,34,1)'));
  let playedCss = $derived(css(cfg.playedColour, 'rgba(242,201,76,1)'));
  let addedCss = $derived(css(cfg.addedColour, 'rgba(187,107,217,1)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));

  let flats = $derived(harmoniserUseFlats(control));
  let keyNames = $derived(flats ? NOTE_FLAT : NOTE_SHARP);
  let modeLabel = $derived(harmoniserMode(control) === 'memory'
    ? `memory · ${memoryShape(control).join(' ')}`
    : `${keyNames[harmoniserKey(control)]} ${SCALE_LABELS[harmoniserScaleName(control)] ?? harmoniserScaleName(control)}`);
  // The chord name for the LOWEST played key. With two fingers down there are
  // two chords and no single name; naming the lowest is the useful lie, and the
  // count says the rest.
  let chordName = $derived.by(() => {
    const lows = [...played].sort((a, b) => a - b);
    if (!lows.length) return '—';
    const label = chordLabel(control, lows[0]);
    return lows.length > 1 ? `${label}  +${lows.length - 1}` : label;
  });
  let voiceCount = $derived(sounding.size);
  // The chord as it changes: when, from which note; what was let go, to fade.
  let chordAt = $state(-1);
  let released = $state.raw([]);          // { note, at, played }
  let lastSounding = new Set();
  let lastPlayed = new Set();
  $effect(() => {
    const snd = sounding;
    const ply = played;
    untrack(() => {
      if (!fxLive) { lastSounding = snd; lastPlayed = ply; return; }
      const t = nowMs();
      const newLow = [...ply].sort((a, b) => a - b)[0];
      const oldLow = [...lastPlayed].sort((a, b) => a - b)[0];
      if (newLow !== undefined && newLow !== oldLow) { chordAt = t; kick(Math.max(BLOOM_MS + 6 * BLOOM_STAGGER_MS, THROW_MS)); }
      if (motion.releaseFade) {
        const gone = [...lastSounding].filter((nn) => !snd.has(nn)).map((nn) => ({ note: nn, at: t, played: lastPlayed.has(nn) }));
        if (gone.length) { released = [...released.filter((r) => t - r.at < RELEASE_MS && !snd.has(r.note)), ...gone]; kick(RELEASE_MS); }
      }
      lastSounding = snd;
      lastPlayed = ply;
    });
  });
  let lowPlayed = $derived([...played].sort((a, b) => a - b)[0] ?? null);
  let keyOf = $derived(new Map(keys.map((k) => [k.note, k])));
  // The added keys, nearest the played one first, for the bloom and the arcs.
  let added = $derived(lowPlayed === null ? [] : [...sounding].filter((nn) => !played.has(nn)).sort((a, b) => Math.abs(a - lowPlayed) - Math.abs(b - lowPlayed)));

  let voicingLabel = $derived(`${VOICING_LABELS[harmoniserVoicing(control)] ?? ''}${harmoniserMode(control) === 'diatonic' ? ` · ${harmoniserSize(control)}` : ''}`);
</script>

<!-- data-hm-*: the Demo playing, a key down, the note played as drawn, for the checks to read. -->
<svg class="harmoniser" data-hm-demo={demoPlaying ? motion.demo : ''} data-hm-held={held ? '1' : '0'} data-hm-played={lowPlayed ?? ''} width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}>
  <rect x={PAD - 4} y={PAD - 4} width={Math.max(8, width - PAD * 2 + 8)} height={Math.max(8, height - PAD * 2 + 8)}
        rx="6" fill={faceCss} stroke={tone('rgba(42,42,54,1)')} />

  {#if showHeader}
    <circle cx={PAD + 3} cy={PAD + 5} r="3.5" fill={voiceCount ? addedCss : tone('rgba(90,90,100,1)')} />
    <text x={PAD + 12} y={PAD + 9} font-size="10" fill={labelCss} opacity="0.95">{chordName}</text>
    <text x={width - PAD} y={PAD + 9} font-size="8.5" fill={labelCss} text-anchor="end" opacity="0.65">
      {modeLabel} · {voicingLabel}
    </text>
  {/if}

  {#each keys as k (k.note)}
    <rect x={k.x} y={k.y} width={Math.max(1, k.w - (k.black ? 0 : 1))} height={k.h}
          rx={k.black ? 1.5 : 2}
          fill={played.has(k.note) ? playedCss : sounding.has(k.note) ? addedCss : k.black ? blackCss : whiteCss}
          stroke={k.black ? 'rgba(0,0,0,0.6)' : 'rgba(0,0,0,0.35)'} stroke-width="0.7" />
  {/each}

  {#if shows}
    <g class="hmm">
      {#if fxLive && motion.keyGlow}
        {#each [...sounding] as nn (`g${nn}`)}
          {@const k = keyOf.get(nn)}
          {#if k}
            <rect class="hmm-glow" x={k.x - 1.5} y={k.y - 1.5} width={Math.max(1, k.w - (k.black ? 0 : 1)) + 3} height={k.h + 3} rx="3" fill="none"
                  stroke={played.has(nn) ? playedCss : addedCss} stroke-width="3" stroke-opacity="0.45" />
          {/if}
        {/each}
      {/if}
      {#if fxLive && motion.bloom}
        {#each added as nn, rank (`b${nn}`)}
          {@const k = keyOf.get(nn)}
          {@const b = bloomAt(now - chordAt, rank + 1)}
          {#if k && b < 1}
            <rect class="hmm-bloom" x={k.x} y={k.y} width={Math.max(1, k.w - (k.black ? 0 : 1))} height={k.h} rx={k.black ? 1.5 : 2} fill={k.black ? blackCss : whiteCss} fill-opacity={(1 - b).toFixed(3)} />
          {/if}
        {/each}
      {/if}
      {#if fxLive && motion.releaseFade}
        {#each released as r (`r${r.note}:${r.at}`)}
          {@const k = keyOf.get(r.note)}
          {@const f = releaseAt(now - r.at)}
          {#if k && f > 0 && !sounding.has(r.note)}
            <rect class="hmm-release" x={k.x} y={k.y} width={Math.max(1, k.w - (k.black ? 0 : 1))} height={k.h} rx={k.black ? 1.5 : 2} fill={r.played ? playedCss : addedCss} fill-opacity={f.toFixed(3)} />
          {/if}
        {/each}
      {/if}
      {#if motion.arcs && lowPlayed !== null && keyOf.get(lowPlayed)}
        {@const pk = keyOf.get(lowPlayed)}
        {#each added as nn (`a${nn}`)}
          {@const k = keyOf.get(nn)}
          {#if k}
            <path class="hmm-arc" d={arcPath(pk.x + pk.w / 2, k.x + k.w / 2, pk.y + 4, 12)} fill="none" stroke={addedCss} stroke-width="1.5" stroke-linecap="round" />
          {/if}
        {/each}
      {/if}
      {#if motion.intervals && lowPlayed !== null}
        {#each added as nn (`i${nn}`)}
          {@const k = keyOf.get(nn)}
          {#if k}
            <text class="hmm-interval" x={(k.x + k.w / 2).toFixed(2)} y={(k.y + k.h - 14).toFixed(2)} font-size="8" text-anchor="middle"
                  fill={tone('rgba(255,255,255,0.95)')} style="font-weight:700;paint-order:stroke" stroke={tone('rgba(20,10,30,0.7)')} stroke-width="2">{intervalName(lowPlayed, nn)}</text>
          {/if}
        {/each}
      {/if}
      {#if motion.noteNames}
        {#each [...sounding] as nn (`n${nn}`)}
          {@const k = keyOf.get(nn)}
          {#if k}
            <text class="hmm-name" x={(k.x + k.w / 2).toFixed(2)} y={(k.y + k.h - 4).toFixed(2)} font-size="7.5" text-anchor="middle"
                  fill={tone('rgba(255,255,255,0.95)')} style="font-weight:600;paint-order:stroke" stroke={tone('rgba(10,10,16,0.6)')} stroke-width="2">{noteName(nn, flats).replace(/-?\d+$/, '')}</text>
          {/if}
        {/each}
      {/if}
      {#if fxLive && motion.nameThrown && lowPlayed !== null}
        {@const k = thrownAt(now - chordAt)}
        {#if k}
          <text class="hmm-thrown" x={width / 2} y={(PAD + headerH + 18 + k.dy).toFixed(2)} font-size="15" fill={addedCss} text-anchor="middle" opacity={k.a.toFixed(3)}
                style="font-weight:800;paint-order:stroke" stroke={tone('rgba(8,8,12,0.85)')} stroke-width="3">{chordName}</text>
        {/if}
      {/if}
      {#if demoPlaying && motion.demo === 'melody' && lowPlayed !== null && keyOf.get(lowPlayed)}
        <!-- The Melody demo's hand, on the key it plays. -->
        {@const k = keyOf.get(lowPlayed)}
        <circle class="hmm-hand" cx={k.x + k.w / 2} cy={k.y + k.h * 0.75} r={Math.max(6, k.w * 0.55)} fill="none" stroke={tone('rgba(255,255,255,0.9)')} stroke-width="1.5" />
      {/if}
    </g>
  {/if}

  {#if voiceCount === 0}
    <text x={width / 2} y={PAD + headerH + (height - PAD * 2 - headerH) / 2 + 3} font-size="9.5"
          fill="rgba(0,0,0,0.35)" text-anchor="middle">play one note</text>
  {/if}
</svg>

<style>
  .harmoniser { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
</style>
