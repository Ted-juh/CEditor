<script>
  // Arpeggiator — a lane of step cells (one per note in the walk), the playhead
  // lit, rests dimmed, note names in the cells, and a header strip with the
  // source / pattern / rate. Visual only; the clock and the note output live in
  // the preview surface, which shares arpLayout geometry (pad = 8). Live phase
  // arrives via Arp.__phase and the linked Chord Pad's held notes via
  // Arp.__sourceNotes.
  //
  // Its motion (utils/chordArpMotion.js; the Components showcase's Chord Pad and Arp), drawn here and
  // never sent: the head gliding to the next step, the steps just played fading behind it, the head's
  // cell popping, its note lit for as long as its gate holds, its name thrown up; and a Demo that walks
  // the notes by itself in Preview while the Arp is not running (`__testSignals`: never in a plug-in),
  // the real Run taking its place. Only in Preview and the player (`live`), never on the editor's
  // canvas; under reduced motion nothing walks but a real Run. With none of it on, it draws exactly as
  // it did: behaviourColours.mjs counts its rects by colour.
  import { onDestroy, untrack } from 'svelte';
  import {
    arpMotionOf, arpMoves, arpDemoStepAt, arpGlideAt, arpCometAlpha, arpPopAt, gateLightAt, thrownAt,
    COMET_STEPS, POP_MS, THROW_MS,
  } from '../utils/chordArpMotion.js';
  import {
    arpConfig, arpPattern, arpRate, arpBaseNotes, arpSequence,
    stepFires, stepEverFires, arpHead, arpUseFlats, midiNoteLabel,
    arpGeometry, arpCell, ARP_PATTERN_LABELS, arpSynced, arpDivisionLabel,
  } from '../utils/arpLayout.js';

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

  let cfg = $derived(arpConfig(control));
  let flats = $derived(arpUseFlats(control));
  let seq = $derived(arpSequence(control, arpBaseNotes(control)));
  // Where the phase is, or for "random" the cell the preview last played (Arp.__head).
  let realHead = $derived(seq.length ? arpHead(control, seq.length) : -1);

  // --- Motion ------------------------------------------------------------------------------------------
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);
  let motion = $derived(arpMotionOf(cfg));
  let fxLive = $derived(live && !prefersReducedMotion());
  let realRun = $derived(cfg.running !== false);
  let demoOn = $derived(fxLive && motion.demo !== 'off' && cfg.__testSignals !== false && !realRun && seq.length > 0);

  let now = $state(nowMs());
  let frame = 0;
  let until = 0;
  const runsOn = () => demoOn || (fxLive && realRun && arpMoves(motion));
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

  // Which step it is on: the Demo's walk, drawn only, or the real one.
  let demoSince = $state(-1);
  $effect(() => { if (demoOn) untrack(() => { if (demoSince < 0) demoSince = nowMs(); }); else untrack(() => { demoSince = -1; }); });
  let head = $derived(demoOn && demoSince >= 0 ? arpDemoStepAt(now - demoSince, seq.length, arpRate(control)).step : realHead);

  // What a step does as it plays, remembered by when.
  let lastHead = null;
  let prevHead = $state(null);
  let headAt = $state(-1);
  let interval = $state(160);
  let fired = $state.raw(new Map());        // step -> when it last played
  let words = $state.raw([]);               // { key, text, step, at }
  $effect(() => {
    const h = head;
    untrack(() => {
      if (h === lastHead) return;
      const t = nowMs();
      if (h < 0 || h === null) { lastHead = h; prevHead = null; return; }
      if (lastHead !== null && lastHead >= 0 && headAt >= 0) interval = Math.max(20, Math.min(2000, t - headAt));
      else interval = 1000 / arpRate(control);
      prevHead = lastHead;
      lastHead = h;
      headAt = t;
      if (!fxLive || !arpMoves(motion)) return;
      fired = new Map(fired).set(h, t);
      if (motion.noteThrown && seq[h] && stepEverFires(control, h, seq.length)) {
        const notes = seq[h];
        words = [...words.filter((w) => t - w.at < THROW_MS), { key: `${h}:${t}`, text: midiNoteLabel(notes[notes.length - 1], flats), step: h, at: t }].slice(-8);
      }
      kick(Math.max(POP_MS, THROW_MS, interval * COMET_STEPS));
    });
  });
  let gliding = $derived(fxLive && motion.glide && head >= 0);
  let headPos = $derived(gliding ? arpGlideAt(prevHead, head, now - headAt, interval) : head);
  let popScale = $derived(fxLive && motion.stepPop && headAt >= 0 ? arpPopAt(now - headAt) : 1);
  let gateGlow = $derived(fxLive && motion.gateLight && headAt >= 0 ? gateLightAt(now - headAt, interval, cfg.gate) : 1);
  let comet = $derived.by(() => {
    if (!fxLive || !motion.comet || head < 0) return [];
    const out = [];
    for (const [step, at] of fired) {
      if (step === head) continue;
      const a = arpCometAlpha(now - at, interval);
      if (a > 0.02) out.push({ step, a });
    }
    return out;
  });

  let fieldCss = $derived(css(cfg.fieldColour, 'rgba(16,16,23,1)'));
  let stepCss = $derived(css(cfg.stepColour, 'rgba(91,155,213,1)'));
  let headCss = $derived(css(cfg.headColour, 'rgba(242,201,76,1)'));
  let restCss = $derived(css(cfg.restColour, 'rgba(42,42,52,1)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));

  let showHeader = $derived(cfg.showHeader !== false);
  let headerH = $derived(showHeader ? 22 : 0);
  let geom = $derived(arpGeometry(width, height, Math.max(1, seq.length), PAD, headerH));

  let mutes = $derived(new Set((Array.isArray(cfg.mutes) ? cfg.mutes : []).map((m) => Math.round(n(m, 0)))));
  let cells = $derived.by(() => seq.map((notes, i) => ({
    i,
    notes,
    fires: stepEverFires(control, i, seq.length),
    muted: mutes.has(i),
    isHead: i === head,
    c: arpCell(geom, i),
    label: notes.length === 1 ? midiNoteLabel(notes[0], flats) : `${notes.length}♪`,
  })));

  // Header: where the notes come from, how they walk, how fast.
  let sourceHeld = $derived(Array.isArray(cfg.__sourceNotes) && cfg.__sourceNotes.length > 0);
  let sourceLabel = $derived.by(() => {
    const src = String(cfg.source ?? 'chord');
    if (src === 'link') return sourceHeld ? 'Linked' : 'Linked · idle';
    if (src === 'input') return sourceHeld ? 'MIDI in' : 'MIDI in · idle';
    return 'Chord';
  });
  // Synced, the speed IS the division — showing "6.0/s" next to a 16th note
  // would be two different answers to the same question.
  let synced = $derived(arpSynced(control));
  let rateLabel = $derived(synced
    ? `⧗ ${arpDivisionLabel(control)}`
    : `${arpRate(control).toFixed(arpRate(control) < 10 ? 1 : 0)}/s`);
  let running = $derived(cfg.running !== false);
</script>

<!-- data-arp-*: the step drawn as the head and whether the Demo walks it, for the checks to read. -->
<svg data-arp-head={head} data-arp-demo={demoOn ? '1' : '0'} class="arp" width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}>
  {#if showHeader}
    <rect x={PAD} y={PAD - 4} width={Math.max(10, width - PAD * 2)} height={headerH - 4} rx="6" fill={tone('rgba(20,20,32,1)')} stroke={tone('rgba(42,42,54,1)')} />
    <circle cx={PAD + 11} cy={PAD + 5} r="3.5" fill={running ? headCss : tone('rgba(90,90,100,1)')} />
    <text x={PAD + 20} y={PAD + 9} font-size="10" fill={tone('rgba(232,232,238,1)')} style="font-weight:600">
      {ARP_PATTERN_LABELS[arpPattern(control)] ?? arpPattern(control)}
    </text>
    <text x={width / 2} y={PAD + 9} font-size="9" fill={labelCss} text-anchor="middle" opacity="0.8">{sourceLabel}</text>
    <text x={width - PAD - 8} y={PAD + 9} font-size="9" fill={labelCss} text-anchor="end" opacity="0.8">
      {rateLabel}{cfg.swing > 0 ? ` · sw ${Math.round(n(cfg.swing, 0) * 100)}%` : ''}
    </text>
  {/if}

  <rect x={geom.x0 - 2} y={geom.y0 - 2} width={geom.w + 4} height={geom.h + 4} rx="5" fill={fieldCss} stroke="rgba(0,0,0,0.5)" stroke-width="1" />

  {#if !seq.length}
    <text x={width / 2} y={geom.y0 + geom.h / 2 + 4} font-size="10" fill={labelCss} text-anchor="middle" opacity="0.55">
      {String(cfg.source ?? 'chord') === 'link' ? 'hold a pad on the linked Chord Pad'
        : String(cfg.source ?? 'chord') === 'input' ? 'hold keys on the MIDI input'
        : 'no notes'}
    </text>
  {/if}

  {#each comet as c (c.step)}
    {@const cell = arpCell(geom, c.step)}
    <rect class="arp-comet" x={cell.x} y={cell.y} width={cell.w} height={cell.h} rx="4" fill={headCss} opacity={(0.35 * c.a).toFixed(3)} />
  {/each}

  {#each cells as s (s.i)}
    {@const popped = s.isHead && popScale !== 1}
    {@const ringed = s.isHead && !gliding}
    {@const pop = popped ? `translate(${(s.c.x + s.c.w / 2).toFixed(2)} ${(s.c.y + s.c.h / 2).toFixed(2)}) scale(${popScale.toFixed(3)}) translate(${(-(s.c.x + s.c.w / 2)).toFixed(2)} ${(-(s.c.y + s.c.h / 2)).toFixed(2)})` : undefined}
    <!-- cell well -->
    <rect x={s.c.x} y={s.c.y} width={s.c.w} height={s.c.h} rx="4"
          fill={s.fires ? 'rgba(255,255,255,0.05)' : restCss}
          stroke={ringed ? headCss : 'rgba(255,255,255,0.06)'} stroke-width={ringed ? 2 : 1}
          opacity={s.fires ? 1 : 0.75} transform={pop} data-arp-pop={popped ? '' : undefined} />
    <!-- the note block: taller for higher notes, so the shape of the walk reads -->
    {#if s.fires}
      {@const lo = 36}
      {@const hi = 96}
      {@const pitch = Math.max(0, Math.min(1, (s.notes[s.notes.length - 1] - lo) / (hi - lo)))}
      {@const bh = Math.max(4, (s.c.h - 18) * (0.25 + 0.75 * pitch))}
      <rect x={s.c.x + 3} y={s.c.y + s.c.h - 14 - bh} width={Math.max(2, s.c.w - 6)} height={bh} rx="2.5"
            fill={s.isHead && gateGlow >= 1 ? headCss : stepCss} opacity={s.isHead ? 1 : 0.7} transform={pop} />
      {#if s.isHead && gateGlow < 1 && gateGlow > 0.01}
        <!-- Gate light: the note lit for as long as its gate holds, then let go. -->
        <rect class="arp-gate" x={s.c.x + 3} y={s.c.y + s.c.h - 14 - bh} width={Math.max(2, s.c.w - 6)} height={bh} rx="2.5" fill={headCss} opacity={gateGlow.toFixed(3)} transform={pop} />
      {/if}
    {/if}
    {#if cfg.showNotes !== false && s.c.w >= 22 && s.c.h >= 26}
      <text x={s.c.x + s.c.w / 2} y={s.c.y + s.c.h - 4} font-size={Math.min(9, Math.max(7, s.c.w * 0.32))}
            fill={s.fires ? (s.isHead ? headCss : labelCss) : tone('rgba(110,110,120,1)')} text-anchor="middle">{s.label}</text>
    {/if}
    <!-- A hand-mute gets a strike; a Euclidean rest just stays dark, so the two
         kinds of silence read differently. -->
    {#if s.muted}
      <line x1={s.c.x + 4} y1={s.c.y + s.c.h / 2} x2={s.c.x + s.c.w - 4} y2={s.c.y + s.c.h / 2}
            stroke={labelCss} stroke-width="1.5" opacity="0.6" />
    {/if}
  {/each}

  {#if gliding && headPos >= 0}
    <!-- Glide: the head's ring slides to the next step instead of jumping. -->
    <rect class="arp-glide" x={geom.x0 + headPos * (geom.cellW + geom.gap)} y={geom.y0} width={geom.cellW} height={geom.h} rx="4" fill="none" stroke={headCss} stroke-width="2" />
  {/if}
  {#each words as w (w.key)}
    {@const t = thrownAt(now - w.at)}
    {#if t}
      {@const cell = arpCell(geom, w.step)}
      <!-- From the middle of its cell, up to its top: clear of the header strip above. -->
      <text class="arp-note-thrown" x={cell.x + cell.w / 2} y={cell.y + cell.h * 0.5 + t.dy} font-size="11" fill={headCss} text-anchor="middle" style="font-weight:700"
        stroke="rgba(0,0,0,0.6)" stroke-width="3" paint-order="stroke" opacity={t.a.toFixed(3)}>{w.text}</text>
    {/if}
  {/each}
</svg>

<style>
  .arp { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
</style>
