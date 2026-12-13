<script>
  // Phrase Sequencer — a step grid. Columns are steps, rows are scale degrees
  // (low at the bottom), the playing column is lit, and a tied cell joins the
  // one before it with a bar rather than sitting apart. Visual only; the clock
  // and the note output live in the preview surface, which shares phraseLayout
  // geometry (pad = 8). The live step arrives as Phrase.__step.
  //
  // Its motion (utils/phraseMotion.js; the Components showcase's Phrase), drawn here and never sent: the
  // playing column lit, each note flashing and its name thrown up as it plays, the columns just played
  // lit behind; the melody's contour, the sounding rows' labels lit, the bar lines flashing as the head
  // crosses them, each note's velocity in its cell; and a Demo that draws a pattern of its own, a hand
  // painting the grid taking it over. Only in Preview and the player (`live`), in one group (`phm`).
  import { onDestroy, untrack } from 'svelte';
  import {
    FLASH_MS, THROW_MS, BAR_MS, phraseMotionOf, composeAt, shiftAt, shiftedPattern, demoHeadAt, demoPlays, trailOf, flashAt,
    thrownAt, contourOf, onBar, velocityShare,
  } from '../utils/phraseMotion.js';
  import {
    phraseConfig, phraseSteps, phraseRows, phrasePattern, phraseMode,
    phraseGeometry, cellRect, rowLabel, rowLabelY, cellAt, isCellOn,
    phraseDirection, phraseSynced, phraseDivisionLabel, phraseRate, phraseSwing,
    stepAtIndex, rowToNote, noteLabel, phraseUseFlats, phraseVelocity,
    PHRASE_DIRECTION_LABELS,
  } from '../utils/phraseLayout.js';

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

  let cfg = $derived(phraseConfig(control));
  let steps = $derived(phraseSteps(control));
  let rows = $derived(phraseRows(control));
  let realPattern = $derived(phrasePattern(control));
  let showHeader = $derived(cfg.showHeader !== false);
  let showGutter = $derived(cfg.showGutter !== false);
  let headerH = $derived(showHeader ? 20 : 0);
  let gutterW = $derived(showGutter ? 26 : 0);
  let geom = $derived(phraseGeometry(width, height, steps, rows, PAD, headerH, gutterW));

  let faceCss = $derived(css(cfg.faceColour, 'rgba(20,20,32,1)'));
  let cellCss = $derived(css(cfg.cellColour, 'rgba(32,32,44,1)'));
  let noteCss = $derived(css(cfg.noteColour, 'rgba(57,217,138,1)'));
  let playCss = $derived(css(cfg.playColour, 'rgba(242,201,76,1)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));

  let running = $derived(cfg.running !== false);
  let realStep = $derived(cfg.__step === undefined ? -1 : Math.round(n(cfg.__step, -1)));

  // --- Motion ------------------------------------------------------------------------------------------
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);
  let motion = $derived(phraseMotionOf(cfg));
  let shows = $derived(live);                                   // information: the contour, the velocities
  let fxLive = $derived(live && !prefersReducedMotion());       // motion
  let demoOn = $derived(fxLive && motion.demo !== 'off' && cfg.__testSignals !== false);
  let held = $derived(cfg.__held === true);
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
  let compose = $derived(demoPlaying && motion.demo === 'compose' ? composeAt(now - demoSince, steps, rows) : null);
  let shift = $derived(demoPlaying && motion.demo === 'transpose' ? shiftAt(now - demoSince) : 0);
  // The pattern as drawn: the Demo's, else the phrase's own.
  let pattern = $derived(compose ? compose.pattern : shift ? shiftedPattern(realPattern, shift, rows) : realPattern);
  // The head as drawn: the phrase's own while it runs; a stopped phrase's Demo walks one of its own.
  let playStep = $derived(realStep >= 0 ? realStep : demoPlaying ? demoHeadAt(now - demoSince, steps, phraseRate(control)) : -1);
  // The bar line every N steps, so 16 steps read as four beats rather than as
  // sixteen identical boxes.
  let accentEvery = $derived(Math.max(1, Math.round(n(cfg.accentEvery, 4))));

  let cells = $derived.by(() => {
    const out = [];
    for (let step = 0; step < steps; step += 1) {
      for (let row = 0; row < rows; row += 1) {
        const cell = cellAt(pattern, step, row);
        const rect = cellRect(geom, step, row);
        // A tie is drawn as a join to the cell before it: the note is held, so
        // it should look held rather than like two separate notes.
        const prevOn = step > 0 && isCellOn(pattern, step - 1, row);
        out.push({
          key: `${step}:${row}`, step, row, rect,
          on: cell !== null,
          tie: cell?.tie === true && prevOn,
          accent: step % accentEvery === 0,
          loud: cell?.velocity != null && cell.velocity > 100,
          quiet: cell?.velocity != null && cell.velocity < 60,
          // A cell that only sometimes plays, that retriggers, or that holds
          // past its step has to LOOK different — otherwise the grid claims the
          // pattern is something it isn't.
          chance: cell && Number.isFinite(Number(cell.chance)) ? Math.max(0, Math.min(1, Number(cell.chance))) : 1,
          ratchet: cell ? Math.max(1, Math.min(8, Math.round(n(cell.ratchet, 1)))) : 1,
          long: cell && Number.isFinite(Number(cell.length)) ? Math.max(0.05, Number(cell.length)) : null,
        });
      }
    }
    return out;
  });

  let rowLabels = $derived.by(() => {
    if (!showGutter) return [];
    const out = [];
    // Only label what there is room for — a 24-row grid in 120px is unreadable
    // if every row gets text.
    const stride = geom.cellH < 9 ? Math.ceil(9 / Math.max(1, geom.cellH)) : 1;
    for (let row = 0; row < rows; row += stride) {
      out.push({ row, label: rowLabel(control, row), y: rowLabelY(geom, row) });
    }
    return out;
  });

  let rateLabel = $derived(`${phraseSynced(control)
    ? `⧗ ${phraseDivisionLabel(control)}`
    : `${phraseRate(control).toFixed(phraseRate(control) < 10 ? 1 : 0)}/s`}${
    phraseSwing(control) > 0 ? ` · sw ${Math.round(phraseSwing(control) * 100)}%` : ''}`);
  let dirLabel = $derived(phraseDirection(control) === 'forward'
    ? '' : ` · ${PHRASE_DIRECTION_LABELS[phraseDirection(control)]}`);
  // The head as it steps: when it reached this column, and the notes it began there, for their names.
  let stepAt = $state(-1);
  let thrown = $state.raw([]);            // { row, label, at }
  let lastStep = -1;
  $effect(() => {
    const st = playStep;
    untrack(() => {
      if (!fxLive || st === lastStep) { lastStep = st; return; }
      lastStep = st;
      if (st < 0) return;
      const t = nowMs();
      stepAt = t;
      if (motion.noteThrown) {
        const begun = [];
        for (let row = 0; row < rows; row += 1) {
          const cell = cellAt(pattern, st, row);
          if (cell && !cell.tie) begun.push({ row, step: st, label: noteLabel(rowToNote(control, row), phraseUseFlats(control)), at: t });
        }
        thrown = [...thrown.filter((h) => t - h.at < THROW_MS), ...begun].slice(-12);
      }
      kick(Math.max(FLASH_MS, THROW_MS, BAR_MS));
    });
  });
  let contour = $derived(shows && motion.contour ? contourOf(pattern, steps) : []);
  let soundingRows = $derived(shows && motion.rowLight && playStep >= 0 ? new Set(Array.from({ length: rows }, (_, r) => r).filter((r) => isCellOn(pattern, playStep, r))) : new Set());

  let keyLabel = $derived(phraseMode(control) === 'chromatic'
    ? 'chromatic'
    : `${noteLabel(rowToNote(control, 0), phraseUseFlats(control)).replace(/-?\d+$/, '')} ${String(cfg.scale ?? 'minor')}`);
</script>

<!-- data-ph-*: the Demo drawing, a hand on the grid, the step drawn, for the checks to read. -->
<svg class="phrase" data-ph-demo={demoPlaying ? motion.demo : ''} data-ph-held={held ? '1' : '0'} data-ph-step={playStep} data-ph-notes={Object.keys(pattern).length} data-ph-shift={shift} width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}>
  <rect x={PAD - 4} y={PAD - 4} width={Math.max(8, width - PAD * 2 + 8)} height={Math.max(8, height - PAD * 2 + 8)}
        rx="6" fill={faceCss} stroke={tone('rgba(42,42,54,1)')} />

  {#if showHeader}
    <circle cx={PAD + 3} cy={PAD + 5} r="3.5" fill={running ? noteCss : tone('rgba(90,90,100,1)')} />
    <text x={PAD + 12} y={PAD + 9} font-size="9.5" fill={labelCss} opacity="0.85">
      {keyLabel} · {steps} steps{dirLabel}
    </text>
    <text x={width - PAD} y={PAD + 9} font-size="9" fill={labelCss} text-anchor="end" opacity="0.7">{rateLabel}</text>
  {/if}

  <!-- the playing column, drawn under the cells so the notes stay readable -->
  {#if playStep >= 0 && playStep < steps}
    {@const r = cellRect(geom, playStep, rows - 1)}
    <rect x={r.x - 1} y={geom.y0 - 1} width={r.w + 2} height={geom.h + 2} rx="3"
          fill={playCss} opacity="0.16" />
  {/if}

  <!-- cells -->
  {#each cells as c (c.key)}
    <rect x={c.rect.x} y={c.rect.y} width={c.rect.w} height={c.rect.h} rx="2"
          fill={c.on ? noteCss : cellCss}
          opacity={c.on ? (c.quiet ? 0.55 : 1) : (c.accent ? 0.9 : 0.6)}
          stroke={c.accent && !c.on ? 'rgba(255,255,255,0.09)' : 'none'} />
    {#if c.on && c.loud}
      <rect x={c.rect.x} y={c.rect.y} width={c.rect.w} height={Math.max(1.5, c.rect.h * 0.22)} rx="1"
            fill="rgba(255,255,255,0.55)" />
    {/if}
    {#if c.on && c.long !== null && c.long > 1}
      <!-- a note held past its own step: drawn as the bar it actually occupies -->
      <rect x={c.rect.x} y={c.rect.y + c.rect.h * 0.32} rx="1"
            width={Math.max(2, (c.rect.w + geom.gap) * Math.min(c.long, 4) - geom.gap)}
            height={Math.max(1.5, c.rect.h * 0.36)} fill={noteCss} opacity="0.55" />
    {/if}
    {#if c.on && c.ratchet > 1}
      <!-- ratchet: one tick per hit, so you can count them without clicking -->
      {#each Array.from({ length: c.ratchet }, (_, k) => k) as k (k)}
        <rect x={c.rect.x + 1 + k * ((c.rect.w - 2) / c.ratchet)} y={c.rect.y + c.rect.h - 2.5}
              width={Math.max(1, (c.rect.w - 2) / c.ratchet - 1)} height="1.8"
              fill={tone('rgba(10,10,16,0.75)')} />
      {/each}
    {/if}
    {#if c.on && c.chance < 1}
      <!-- a maybe-note is drawn hollow: a filled cell that stays silent is a
           grid that lies about the pattern -->
      <rect x={c.rect.x + 1} y={c.rect.y + 1} width={Math.max(1, c.rect.w - 2)} height={Math.max(1, c.rect.h - 2)}
            rx="1.5" fill={faceCss} opacity={1 - c.chance} />
    {/if}
    {#if c.tie}
      <!-- the join into the previous step: a held note should look held -->
      <rect x={c.rect.x - geom.gap - 1} y={c.rect.y + c.rect.h * 0.35}
            width={geom.gap + 2} height={Math.max(1.5, c.rect.h * 0.3)} fill={noteCss} />
    {/if}
  {/each}

  {#if shows}
    <g class="phm">
      {#if motion.velocityBars}
        {#each cells.filter((c) => c.on) as c (`v${c.key}`)}
          {@const share = velocityShare(cellAt(pattern, c.step, c.row), phraseVelocity(control))}
          <rect class="phm-velocity" x={c.rect.x + c.rect.w - 3} y={c.rect.y + c.rect.h * (1 - share)} width="2" height={c.rect.h * share} fill={tone('rgba(10,10,16,0.7)')} />
        {/each}
      {/if}
      {#if fxLive && motion.headTrail && playStep >= 0}
        {#each trailOf(playStep, steps) as st, k (st)}
          {@const r = cellRect(geom, st, rows - 1)}
          <rect class="phm-trail" x={r.x - 1} y={geom.y0 - 1} width={r.w + 2} height={geom.h + 2} rx="3" fill={playCss} fill-opacity={(0.12 * (1 - k / 3)).toFixed(3)} />
        {/each}
      {/if}
      {#if fxLive && motion.columnGlow && playStep >= 0 && playStep < steps}
        {@const r = cellRect(geom, playStep, rows - 1)}
        <rect class="phm-column" x={r.x - 2} y={geom.y0 - 2} width={r.w + 4} height={geom.h + 4} rx="3" fill="none" stroke={playCss} stroke-width="1.5" stroke-opacity="0.9" />
        <rect class="phm-column-wash" x={r.x - 1} y={geom.y0 - 1} width={r.w + 2} height={geom.h + 2} rx="3" fill={playCss} fill-opacity={(0.12 + 0.2 * flashAt(now - stepAt, 260)).toFixed(3)} />
      {/if}
      {#if fxLive && motion.noteFlash && playStep >= 0}
        {@const f = flashAt(now - stepAt)}
        {#if f > 0}
          {#each cells.filter((c) => c.on && c.step === playStep) as c (`f${c.key}`)}
            <rect class="phm-flash" x={c.rect.x - 1.5} y={c.rect.y - 1.5} width={c.rect.w + 3} height={c.rect.h + 3} rx="2.5" fill="#ffffff" fill-opacity={(0.75 * f).toFixed(3)} />
          {/each}
        {/if}
      {/if}
      {#if fxLive && motion.barFlash && playStep >= 0 && onBar(playStep, accentEvery)}
        {@const f = flashAt(now - stepAt, BAR_MS)}
        {#if f > 0}
          {@const r = cellRect(geom, playStep, rows - 1)}
          <line class="phm-bar" x1={r.x - geom.gap / 2 - 0.5} y1={geom.y0 - 3} x2={r.x - geom.gap / 2 - 0.5} y2={geom.y0 + geom.h + 3} stroke={playCss} stroke-width="2" stroke-opacity={f.toFixed(3)} />
        {/if}
      {/if}
      {#if contour.length > 1}
        <polyline class="phm-contour" points={contour.map((p) => { const r = cellRect(geom, p.step, p.row); return `${(r.x + r.w / 2).toFixed(2)},${(r.y + r.h / 2).toFixed(2)}`; }).join(' ')}
                  fill="none" stroke={tone('rgba(255,255,255,0.75)')} stroke-width="1.5" stroke-linejoin="round" stroke-linecap="round" />
      {/if}
      {#each [...soundingRows] as row (`r${row}`)}
        {#if showGutter}
          <rect class="phm-row" x={geom.gutterX} y={rowLabelY(geom, row) - 7} width={geom.gutterW - 1} height="9" rx="2" fill={noteCss} fill-opacity="0.35" />
        {/if}
      {/each}
      {#if fxLive && motion.noteThrown}
        {#each thrown as h (`${h.at}:${h.row}`)}
          {@const k = thrownAt(now - h.at)}
          {#if k}
            {@const r = cellRect(geom, h.step, h.row)}
            <text class="phm-thrown" x={(r.x + r.w / 2).toFixed(2)} y={(r.y - 2 + k.dy).toFixed(2)} font-size="9" fill={noteCss} text-anchor="middle" opacity={k.a.toFixed(3)}
                  style="font-weight:700;paint-order:stroke" stroke={tone('rgba(8,8,12,0.85)')} stroke-width="2.5">{h.label}</text>
          {/if}
        {/each}
      {/if}
      {#if compose?.hand}
        <!-- The Compose demo's hand, painting its next note. -->
        {@const r = cellRect(geom, compose.hand.step, compose.hand.row)}
        <circle class="phm-hand" cx={r.x + r.w / 2} cy={r.y + r.h / 2} r={Math.max(6, Math.min(r.w, r.h) * 0.9)} fill="none" stroke={tone('rgba(255,255,255,0.9)')} stroke-width="1.5" />
      {/if}
    </g>
  {/if}

  <!-- row gutter -->
  {#each rowLabels as r (r.row)}
    <text x={geom.gutterX + geom.gutterW - 4} y={r.y} font-size="8" fill={labelCss}
          text-anchor="end" opacity="0.6">{r.label}</text>
  {/each}
</svg>

<style>
  .phrase { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
</style>
