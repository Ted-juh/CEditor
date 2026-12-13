<script>
  // Chord Pad — the panel's instrument. Draws either the WHEEL (circle of fifths:
  // majors outside, relative minors inside, the in-key chords lit as one wedge) or
  // the GRID (one pad per scale degree / note), plus a piano strip showing what's
  // sounding. Visual only; the playing is driven by the preview surface, which
  // shares chordPadLayout geometry. Held pads arrive via ChordPad.__held (a list
  // of pad ids) and the sounding notes via ChordPad.__notes.
  //
  // Its motion (utils/chordArpMotion.js; the Components showcase's Chord Pad and Arp), drawn here and
  // never sent: a held chord's pad blooming, the piano strip's keys lighting one by one in the order
  // the chord is voiced, a needle in the wheel's hub turning to it, lines from its pad to its keys, its
  // name or its numeral thrown up; and a Demo that plays a progression on the pads by itself in Preview
  // (`__testSignals`: never in a plug-in), a hand taking it over. Only in Preview and the player
  // (`live`), never on the editor's canvas; under reduced motion nothing moves, and the needle still
  // points at the chord last held.
  import { onDestroy, untrack } from 'svelte';
  import {
    chordMotionOf, chordMoves, bloomAt, strumKeyAt, needleAngle, needleAt, linesAt, progressionPads, progressionAt,
    progressionBarMs, chordDemoPlays, thrownAt, BLOOM_MS, STRUM_STEP_MS, KEY_FLASH_MS, NEEDLE_MS, LINES_MS, THROW_MS,
  } from '../utils/chordArpMotion.js';
  import {
    chordPadConfig, chordPadKey, chordPadScaleName, chordPadLayout, chordPadPads,
    wheelSlots, gridGeometry, gridCell, wheelGeometry, wheelSlotCenter,
    noteName, useFlats, SCALE_LABELS, padNotes,
  } from '../utils/chordPadLayout.js';

  let { control = null, width = 0, height = 0, tone = (colour) => colour, live = false } = $props();

  const PAD = 10;
  const HEADER = 30;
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

  let cfg = $derived(chordPadConfig(control));
  let layout = $derived(chordPadLayout(control));
  let keyPc = $derived(chordPadKey(control));
  let scaleName = $derived(chordPadScaleName(control));
  let flats = $derived(useFlats(keyPc, scaleName));
  let realHeld = $derived(new Set(Array.isArray(cfg.__held) ? cfg.__held : []));
  let realSounding = $derived(Array.isArray(cfg.__notes) ? cfg.__notes : []);
  // Notes arriving on the MIDI input (note input echo). Drawn distinctly from
  // locally-played pads: an outline ring rather than a fill, so you can always
  // tell what you pressed from what the outside world is playing.
  let echoNotes = $derived(Array.isArray(cfg.__echo) ? cfg.__echo : []);
  let echoSet = $derived(new Set(echoNotes));
  let echoOn = $derived(echoNotes.length > 0);

  let padCss = $derived(css(cfg.padColour, 'rgba(23,23,32,1)'));
  let inKeyCss = $derived(css(cfg.inKeyColour, 'rgba(91,155,213,1)'));
  let tonicCss = $derived(css(cfg.tonicColour, 'rgba(242,201,76,1)'));
  let minorCss = $derived(css(cfg.minorColour, 'rgba(155,138,255,1)'));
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

  let pianoH = $derived(cfg.showPiano !== false ? 26 : 0);
  let keyLabel = $derived(`${noteName(keyPc, flats)} ${SCALE_LABELS[scaleName] ?? scaleName}`);

  // --- grid model ---
  let pads = $derived(layout === 'grid' ? chordPadPads(control) : []);
  let gGeom = $derived(layout === 'grid'
    ? gridGeometry(width, height, Math.max(1, pads.length), Math.max(1, Math.round(n(cfg.gridCols, 4))), PAD, HEADER, pianoH)
    : null);
  let gridCells = $derived(gGeom ? pads.map((p, i) => ({ p, i, c: gridCell(gGeom, i) })) : []);

  // --- wheel model ---
  let slots = $derived(layout === 'wheel' ? wheelSlots(control) : []);
  let wGeom = $derived(layout === 'wheel' ? wheelGeometry(width, height - pianoH, PAD, HEADER) : null);
  let wheelNodes = $derived.by(() => {
    if (!wGeom) return [];
    const out = [];
    for (const s of slots) {
      out.push({ ...wheelSlotCenter(wGeom, s.index, 'major'), r: wGeom.rMajor, ch: s.major, ring: 'major', index: s.index });
      out.push({ ...wheelSlotCenter(wGeom, s.index, 'minor'), r: wGeom.rMinor, ch: s.minor, ring: 'minor', index: s.index });
    }
    return out;
  });

  // A pad is "echoed" when every one of its notes is arriving on the input —
  // which is what makes the wheel double as a chord analyser.
  function padEchoed(pad) {
    if (!echoOn || !pad) return false;
    const notes = padNotes(control, pad);
    return notes.length > 0 && notes.every((n) => echoSet.has(n));
  }
  // --- Motion ------------------------------------------------------------------------------------------
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);
  let motion = $derived(chordMotionOf(cfg));
  let shows = $derived(live);                                   // information: where the needle points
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

  // Every chord on the pad, with its slot on the wheel: the Demo's and the needle's.
  let chords = $derived(layout === 'wheel'
    ? slots.flatMap((s) => [{ ...s.major, slot: s.index }, { ...s.minor, slot: s.index }])
    : pads.map((p, i) => ({ ...p, slot: i })));
  let progression = $derived(demoOn ? progressionPads(chords, scaleName) : []);

  // The Demo holds a chord a bar, drawn only; a hand's chord takes its place, and it plays again a
  // while after the hand lets go.
  const demoSince = nowMs();
  let releasedAt = $state(-1);
  let lastRealHeld = 0;
  $effect(() => {
    const n = realHeld.size;
    untrack(() => {
      if (lastRealHeld > 0 && n === 0) { releasedAt = nowMs(); kick(16); }
      lastRealHeld = n;
    });
  });
  let demoPlaying = $derived(demoOn && progression.length > 0 && chordDemoPlays(now, releasedAt, realHeld.size > 0));
  let demoChord = $derived.by(() => {
    if (!demoPlaying) return null;
    const i = progressionAt(now - demoSince, progression.length);
    return i < 0 ? null : progression[i];
  });
  // What is drawn held, and sounding: the hand's, or the Demo's.
  let held = $derived(realHeld.size || !demoChord ? realHeld : new Set([demoChord.id]));
  let sounding = $derived(realHeld.size || !demoChord ? realSounding : padNotes(control, demoChord));

  // A chord taken, remembered by when: its bloom, its keys in order, the needle, its lines, its words.
  let taken = $state.raw(null);             // { id, notes, at }
  let needleFrom = $state(0);
  let needleTo = $state(0);
  let needleSince = $state(-1);
  let thrown = $state.raw([]);              // { key, text, roman, id, at }
  let lastHeldKey = '';
  $effect(() => {
    const key = [...held].sort().join(',');
    untrack(() => {
      if (key === lastHeldKey) return;
      const was = new Set(lastHeldKey ? lastHeldKey.split(',') : []);
      lastHeldKey = key;
      const fresh = [...held].find((id) => !was.has(id));
      if (!fresh) return;
      const chord = chords.find((c) => c.id === fresh);
      if (!chord) return;
      const t = nowMs();
      taken = { id: fresh, notes: [...sounding].sort((a, b) => a - b), at: t };
      if (layout === 'wheel') {
        needleFrom = needleSince >= 0 ? needleAt(needleFrom, needleTo, t - needleSince) : needleTo;
        needleTo = needleAngle(chord.slot);
        needleSince = fxLive ? t : t - NEEDLE_MS;
      }
      if (fxLive && (motion.chordThrown || motion.romanThrown)) {
        thrown = [...thrown.filter((w) => t - w.at < THROW_MS), { key: `${fresh}:${t}`, id: fresh, text: chord.name, roman: chord.roman ?? '', at: t }].slice(-6);
      }
      if (fxLive) kick(Math.max(BLOOM_MS, STRUM_STEP_MS * 8 + KEY_FLASH_MS, NEEDLE_MS, LINES_MS, THROW_MS));
    });
  });

  /** A pad's box, by id: a wheel node's centre and radius, or a grid cell. */
  function padBox(id) {
    if (layout === 'wheel') {
      const nd = wheelNodes.find((node) => node.ch.id === id);
      return nd ? { cx: nd.x, cy: nd.y, x: nd.x - nd.r, y: nd.y - nd.r, w: nd.r * 2, h: nd.r * 2, r: nd.r } : null;
    }
    const g = gridCells.find((cell) => cell.p.id === id);
    return g ? { cx: g.c.x + g.c.w / 2, cy: g.c.y + g.c.h / 2, x: g.c.x, y: g.c.y, w: g.c.w, h: g.c.h, r: 0 } : null;
  }
  let bloom = $derived.by(() => {
    if (!fxLive || !motion.bloom || !taken) return null;
    const b = bloomAt(now - taken.at);
    const box = b ? padBox(taken.id) : null;
    return box ? { ...b, box } : null;
  });
  // The keys of the chord taken, low to high: which have lit, and their flash (Strum light).
  let strumOrder = $derived.by(() => {
    const out = new Map();
    if (!taken) return out;
    taken.notes.forEach((note, i) => { const pc = ((note % 12) + 12) % 12; if (!out.has(pc)) out.set(pc, i); });
    return out;
  });
  function strumKey(pc) {
    if (!fxLive || !motion.strumLight || !taken || !strumOrder.has(pc)) return { lit: true, flash: 0 };
    return strumKeyAt(now - taken.at, strumOrder.get(pc), cfg.strumMs);
  }
  let needle = $derived(shows && motion.needle && layout === 'wheel'
    ? (needleSince >= 0 && fxLive ? needleAt(needleFrom, needleTo, now - needleSince) : needleTo) : null);
  let words = $derived(fxLive ? thrown.map((w) => ({ ...w, t: thrownAt(now - w.at), box: padBox(w.id) })).filter((w) => w.t && w.box) : []);

  // Pitch classes currently sounding (for the piano strip).
  let litPcs = $derived(new Set(sounding.map((m) => ((m % 12) + 12) % 12)));
  let echoPcs = $derived(new Set(echoNotes.map((m) => ((m % 12) + 12) % 12)));
  // The strip is pitch-class based, so a pitch class is as bright as its
  // hardest-played octave.
  let echoPcAlpha = $derived.by(() => {
    const out = {};
    for (const m of echoNotes) {
      const pc = ((m % 12) + 12) % 12;
      out[pc] = Math.max(out[pc] ?? 0, echoAlpha(m, 0.35));
    }
    return out;
  });
  const WHITE = [0, 2, 4, 5, 7, 9, 11];
  const BLACK_AFTER = [0, 1, 3, 4, 5];
  const BLACK_PC = [1, 3, 6, 8, 10];
  let pianoY = $derived(height - pianoH + 2);
  let pianoW = $derived(Math.max(10, width - PAD * 2));
  let whiteW = $derived(pianoW / 14);
  // The lines from a held pad to its keys (Voice lines): each note to its key, in the octave it sounds in.
  let voiceLines = $derived.by(() => {
    if (!shows || !motion.voiceLines || cfg.showPiano === false || !taken || !held.has(taken.id) || !taken.notes.length) return [];
    const box = padBox(taken.id);
    if (!box) return [];
    const base = taken.notes[0] - (((taken.notes[0] % 12) + 12) % 12);
    const drawn = fxLive ? linesAt(now - taken.at) : 1;
    return taken.notes.map((note) => {
      const pc = ((note % 12) + 12) % 12;
      const oct = Math.max(0, Math.min(1, Math.floor((note - base) / 12)));
      const white = WHITE.indexOf(pc);
      const x = white >= 0 ? PAD + (oct * 7 + white) * whiteW + whiteW / 2 : PAD + (oct * 7 + BLACK_AFTER[BLACK_PC.indexOf(pc)] + 1) * whiteW;
      return { key: note, x1: box.cx, y1: box.cy + (layout === 'wheel' ? box.r : box.h / 2) * 0.6, x2: x, y2: pianoY, drawn };
    });
  });
  let heldLabel = $derived.by(() => {
    if (!held.size) return '';
    const all = layout === 'wheel'
      ? slots.flatMap((s) => [s.major, s.minor])
      : pads;
    const hit = all.find((p) => held.has(p.id));
    return hit ? hit.name : '';
  });
</script>

<!-- data-chord-*: whether the Demo plays and which chord is drawn held, for the checks to read. -->
<svg class="chordpad" width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}
  data-chord-demo={demoPlaying ? '1' : '0'} data-chord-held={[...held].join(',')}>
  <!-- header: key + scale, mode -->
  <rect x={PAD} y={PAD - 4} width={Math.max(10, width - PAD * 2)} height={HEADER - 6} rx="8" fill={tone('rgba(20,20,32,1)')} stroke={tone('rgba(42,42,54,1)')} />
  <text x={PAD + 10} y={PAD + 13} font-size="12" fill={tone('rgba(232,232,238,1)')} style="font-weight:600">{keyLabel}</text>
  <text x={width - PAD - 10} y={PAD + 13} font-size="10" fill={heldLabel ? tonicCss : (echoOn ? echoCss : tonicCss)} text-anchor="end" style="font-weight:600">
    {heldLabel || (echoOn ? `IN · ${echoNotes.length}` : (String(cfg.mode ?? 'chords') === 'notes' ? 'Notes' : 'Chords'))}
  </text>

  {#if layout === 'wheel' && wGeom}
    <!-- guide rings -->
    <circle cx={wGeom.cx} cy={wGeom.cy} r={wGeom.ringMajor} fill="none" stroke="rgba(255,255,255,0.05)" />
    <circle cx={wGeom.cx} cy={wGeom.cy} r={wGeom.ringMinor} fill="none" stroke="rgba(255,255,255,0.05)" />

    {#each wheelNodes as nd (nd.ch.id)}
      {@const isHeld = held.has(nd.ch.id)}
      {@const accent = nd.ch.isTonic ? tonicCss : (nd.ring === 'minor' ? minorCss : inKeyCss)}
      {#if isHeld}
        <circle cx={nd.x} cy={nd.y} r={nd.r + 6} fill={accent} opacity="0.25" />
      {:else if padEchoed(nd.ch)}
        <circle cx={nd.x} cy={nd.y} r={nd.r + 4} fill="none" stroke={echoCss} stroke-width="2" opacity="0.9" />
      {/if}
      <circle cx={nd.x} cy={nd.y} r={nd.r}
              fill={isHeld ? tone('rgba(42,42,52,1)') : padCss}
              stroke={isHeld ? accent : (nd.ch.inKey ? accent : tone('rgba(42,42,52,1)'))}
              stroke-width={isHeld ? 2.5 : (nd.ch.inKey ? 1.5 : 1)}
              opacity={nd.ch.inKey ? 1 : 0.45} />
      <text x={nd.x} y={nd.y + (nd.ring === 'minor' ? 3.5 : 4.5)}
            font-size={nd.ring === 'minor' ? Math.max(7, nd.r * 0.62) : Math.max(8, nd.r * 0.66)}
            fill={isHeld ? '#fff' : (nd.ch.inKey ? tone('rgba(232,232,238,1)') : tone('rgba(120,120,132,1)'))}
            text-anchor="middle" style="font-weight:700">{nd.ch.name}</text>
      <!-- Romans sit OUTSIDE their ring: above the outer majors, below the inner
           minors — otherwise the two rings' labels collide in the middle. -->
      {#if cfg.showRomans !== false && nd.ch.inKey}
        <text x={nd.x} y={nd.ring === 'minor' ? nd.y + nd.r + 9 : nd.y - nd.r - 4}
              font-size="8.5" fill={accent} text-anchor="middle" style="font-weight:600" opacity="0.95">{nd.ch.roman}</text>
      {/if}
    {/each}

    <!-- hub: key + IV/V hints -->
    <circle cx={wGeom.cx} cy={wGeom.cy} r={wGeom.hubR} fill={tone('rgba(12,12,18,1)')} stroke={tone('rgba(42,42,54,1)')} />
    <text x={wGeom.cx} y={wGeom.cy - 1} font-size={Math.max(9, wGeom.hubR * 0.36)} fill={tone('rgba(232,232,238,1)')} text-anchor="middle" style="font-weight:700">{noteName(keyPc, flats)}</text>
    <text x={wGeom.cx} y={wGeom.cy + wGeom.hubR * 0.42} font-size={Math.max(7, wGeom.hubR * 0.24)} fill={labelCss} text-anchor="middle" opacity="0.7">{SCALE_LABELS[scaleName] ?? scaleName}</text>
    <text x={wGeom.cx - wGeom.hubR - 4} y={wGeom.cy - wGeom.hubR * 0.5} font-size="8" fill={inKeyCss} text-anchor="end" opacity="0.75">IV</text>
    <text x={wGeom.cx + wGeom.hubR + 4} y={wGeom.cy - wGeom.hubR * 0.5} font-size="8" fill={inKeyCss} text-anchor="start" opacity="0.75">V</text>
    {#if needle !== null}
      <!-- The needle: from the hub's rim to the inner ring, turned to the chord held last. -->
      {@const inner = Math.max(wGeom.hubR + 4, wGeom.ringMinor - wGeom.rMinor - 3)}
      <g class="chord-needle" data-chord-needle={needle.toFixed(1)} transform={`rotate(${needle.toFixed(2)} ${wGeom.cx.toFixed(2)} ${wGeom.cy.toFixed(2)})`}>
        <line x1={wGeom.cx} y1={wGeom.cy - wGeom.hubR - 1} x2={wGeom.cx} y2={wGeom.cy - inner} stroke={tonicCss} stroke-width="2.5" stroke-linecap="round" />
        <path d={`M ${wGeom.cx - 4} ${wGeom.cy - inner + 5} L ${wGeom.cx} ${wGeom.cy - inner - 2} L ${wGeom.cx + 4} ${wGeom.cy - inner + 5} Z`} fill={tonicCss} />
      </g>
    {/if}
  {/if}

  {#if layout === 'grid' && gGeom}
    {#each gridCells as g (g.p.id)}
      {@const isHeld = held.has(g.p.id)}
      {@const accent = g.p.isRoot ? tonicCss : inKeyCss}
      {#if isHeld}
        <rect x={g.c.x - 3} y={g.c.y - 3} width={g.c.w + 6} height={g.c.h + 6} rx="11" fill={accent} opacity="0.22" />
      {:else if padEchoed(g.p)}
        <rect x={g.c.x - 2} y={g.c.y - 2} width={g.c.w + 4} height={g.c.h + 4} rx="10" fill="none" stroke={echoCss} stroke-width="2" opacity="0.9" />
      {/if}
      <rect x={g.c.x} y={g.c.y} width={g.c.w} height={g.c.h} rx="8"
            fill={isHeld ? tone('rgba(32,32,42,1)') : padCss}
            stroke={isHeld ? accent : tone('rgba(44,44,56,1)')} stroke-width={isHeld ? 2 : 1} />
      <rect x={g.c.x + 7} y={g.c.y + 7} width={Math.max(2, g.c.w - 14)} height="3" rx="1.5" fill={accent} opacity={isHeld ? 1 : 0.65} />
      <text x={g.c.x + g.c.w / 2} y={g.c.y + g.c.h / 2 + 5}
            font-size={Math.max(11, Math.min(20, g.c.h * 0.34))}
            fill={isHeld ? '#fff' : tone('rgba(232,232,238,1)')} text-anchor="middle" style="font-weight:700">{g.p.name}</text>
      <!-- Roman sits under the colour strip; the chord tones own the bottom row,
           so a wide numeral (♭VII) can't run into a wide note list. -->
      {#if cfg.showRomans !== false && g.p.roman}
        <text x={g.c.x + 8} y={g.c.y + 22} font-size="9" fill={labelCss} opacity="0.8">{g.p.roman}</text>
      {/if}
      {#if g.p.noteNames && g.p.noteNames.length > 1 && g.c.h > 46}
        <text x={g.c.x + g.c.w / 2} y={g.c.y + g.c.h - 7} font-size="8.5" fill={isHeld ? accent : tone('rgba(122,122,132,1)')} text-anchor="middle">{g.p.noteNames.join('·')}</text>
      {/if}
    {/each}
  {/if}

  <!-- piano strip: what's sounding -->
  {#if cfg.showPiano !== false}
    <rect x={PAD - 1} y={pianoY - 1} width={pianoW + 2} height={pianoH - 2} rx="4" fill={tone('rgba(8,8,12,1)')} stroke={tone('rgba(32,32,42,1)')} />
    {#each Array(14) as _, i (i)}
      {@const pc = WHITE[i % 7]}
      {@const strum = strumKey(pc)}
      {@const lit = litPcs.has(pc) && strum.lit}
      {@const ech = echoPcs.has(pc)}
      <rect x={PAD + i * whiteW + 0.5} y={pianoY} width={Math.max(1, whiteW - 1)} height={pianoH - 4} rx="2"
            fill={lit ? tonicCss : (ech ? echoCss : tone('rgba(233,233,238,0.92)'))}
            fill-opacity={!lit && ech ? echoPcAlpha[pc] : 1} />
      {#if lit && strum.flash > 0.01}
        <rect class="chord-key-flash" x={PAD + i * whiteW + 0.5} y={pianoY} width={Math.max(1, whiteW - 1)} height={pianoH - 4} rx="2" fill="#ffffff" opacity={(0.85 * strum.flash).toFixed(3)} />
      {/if}
    {/each}
    {#each [0, 1] as oct (oct)}
      {#each BLACK_AFTER as wi, j (`${oct}_${j}`)}
        {@const strum = strumKey(BLACK_PC[j])}
        {@const lit = litPcs.has(BLACK_PC[j]) && strum.lit}
        {@const ech = echoPcs.has(BLACK_PC[j])}
        <rect x={PAD + (oct * 7 + wi + 1) * whiteW - whiteW * 0.32} y={pianoY} width={whiteW * 0.64} height={(pianoH - 4) * 0.62} rx="1.5"
              fill={lit ? tonicCss : (ech ? echoCss : tone('rgba(21,21,27,1)'))}
              fill-opacity={!lit && ech ? echoPcAlpha[BLACK_PC[j]] : 1}
              stroke="rgba(0,0,0,0.8)" stroke-width="0.5" />
        {#if lit && strum.flash > 0.01}
          <rect class="chord-key-flash" x={PAD + (oct * 7 + wi + 1) * whiteW - whiteW * 0.32} y={pianoY} width={whiteW * 0.64} height={(pianoH - 4) * 0.62} rx="1.5" fill="#ffffff" opacity={(0.85 * strum.flash).toFixed(3)} />
        {/if}
      {/each}
    {/each}
  {/if}

  {#each voiceLines as line (line.key)}
    <line class="chord-voice-line" x1={line.x1} y1={line.y1} x2={line.x1 + (line.x2 - line.x1) * line.drawn} y2={line.y1 + (line.y2 - line.y1) * line.drawn}
      stroke={tonicCss} stroke-width="1.5" stroke-linecap="round" opacity="0.55" />
  {/each}
  {#if bloom}
    {#if layout === 'wheel'}
      <circle class="chord-bloom" cx={bloom.box.cx} cy={bloom.box.cy} r={(bloom.box.r + 2 + bloom.reach * 18).toFixed(2)} fill="none" stroke={tonicCss} stroke-width="2.5" opacity={bloom.alpha.toFixed(3)} />
    {:else}
      {@const grow = 2 + bloom.reach * 12}
      <rect class="chord-bloom" x={bloom.box.x - grow} y={bloom.box.y - grow} width={bloom.box.w + grow * 2} height={bloom.box.h + grow * 2} rx={8 + grow} fill="none" stroke={tonicCss} stroke-width="2.5" opacity={bloom.alpha.toFixed(3)} />
    {/if}
  {/if}
  {#each words as w (w.key)}
    {#if motion.chordThrown}
      <text class="chord-thrown" x={w.box.cx} y={w.box.y - 4 + w.t.dy} font-size="13" fill={tonicCss} text-anchor="middle" style="font-weight:700"
        stroke="rgba(0,0,0,0.6)" stroke-width="3" paint-order="stroke" opacity={w.t.a.toFixed(3)}>{w.text}</text>
    {/if}
    {#if motion.romanThrown && w.roman}
      <text class="chord-roman-thrown" x={w.box.cx} y={w.box.y - (motion.chordThrown ? 18 : 4) + w.t.dy} font-size="12" fill={inKeyCss} text-anchor="middle" style="font-weight:700"
        stroke="rgba(0,0,0,0.6)" stroke-width="3" paint-order="stroke" opacity={w.t.a.toFixed(3)}>{w.roman}</text>
    {/if}
  {/each}
</svg>

<style>
  .chordpad { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
</style>
