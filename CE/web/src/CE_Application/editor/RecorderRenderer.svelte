<script>
  // Phrase Recorder — a piano roll of what you played, with a playhead. The
  // roll fits itself to the take's note range; a note held across the loop seam
  // is drawn as two bars so it looks as long as it sounds. Visual only; the
  // clock, the capture and the note output live in the preview surface, which
  // shares this geometry (pad = 8). The live phase arrives as Recorder.__phase.
  //
  // Its motion (utils/recorderMotion.js; the Components showcase's Recorder), drawn here and never sent:
  // each note lit as the playhead plays it, a glow along the playhead, each note's name thrown as it
  // starts, the row of what sounds lit in the gutter; the face rimmed red while it records, a note being
  // recorded growing with a bright tip, older passes fading back, the count-in's beats; a velocity stalk
  // under each note, the melody's contour, the roll flashing as the playhead comes round; and a Demo that
  // plays a take, or counts in, records, plays and overdubs one, by itself in Preview (`__testSignals`:
  // never in a plug-in), never a note sent, a hand that arms the real recorder taking it over. Only in
  // Preview and the player (`live`), all of it in one group (`rcm`).
  import { onDestroy, untrack } from 'svelte';
  import {
    recorderMotionOf, playDemoAt, recordDemoAt, demoPlays, sounding, notesStarted, lapped, noteText, thrownAt, flashAt, rimAt,
    passAlpha, contourOf, stalkOf, THROW_MS, SEAM_MS,
  } from '../utils/recorderMotion.js';
  import {
    recorderConfig, recorderState, recorderTake, recorderPhase, recorderPlaying,
    recorderGeometry, eventRects, playheadX, takeNoteRange, rowLabelFor,
    recorderUseFlats, recorderSynced, recorderBars, recorderSeconds,
    takeEventCount, lastPass, isRecordingState, RECORDER_STATE_LABELS,
  } from '../utils/noteRecorderLayout.js';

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

  let cfg = $derived(recorderConfig(control));
  let realState = $derived(recorderState(control));
  let realTake = $derived(recorderTake(control));
  let realPhase = $derived(recorderPhase(control));

  // --- Motion ------------------------------------------------------------------------------------------
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);
  let motion = $derived(recorderMotionOf(cfg));
  let shows = $derived(live);                                   // information: the stalks, the contour, the layers
  let fxLive = $derived(live && !prefersReducedMotion());       // motion
  let demoOn = $derived(fxLive && motion.demo !== 'off' && cfg.__testSignals !== false);
  // A hand has the real recorder: armed, recording or overdubbing.
  let held = $derived(realState !== 'idle');
  let now = $state(nowMs());
  let frame = 0;
  let until = 0;
  const runsOn = () => demoOn || (fxLive && motion.recPulse && held);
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
  let loopSecs = $derived(recorderSeconds(control));
  let demo = $derived(demoPlaying ? (motion.demo === 'record' ? recordDemoAt(now - demoSince, loopSecs) : playDemoAt(now - demoSince, loopSecs)) : null);
  let state = $derived(demo ? demo.state : realState);
  let take = $derived(demo ? { events: demo.events, pending: {} } : realTake);
  let phase = $derived(demo ? demo.phase : realPhase);
  let playingNow = $derived(demo ? demo.playing : recorderPlaying(control));

  // The playhead's passing: a note's name thrown as it starts, the roll flashing as it comes round.
  let thrown = $state.raw([]);              // { note, at }
  let seamAt = $state(-1);
  let lastPhase = untrack(() => phase);
  $effect(() => {
    const p = phase;
    untrack(() => {
      if (!fxLive || !playingNow) { lastPhase = p; return; }
      const t = now;
      if (lapped(lastPhase, p) && motion.seamFlash) { seamAt = t; kick(SEAM_MS); }
      if (motion.noteThrown) {
        const started = notesStarted(take.events, lastPhase, p);
        if (started.length) {
          thrown = [...thrown.filter((w) => t - w.at < THROW_MS), ...started.map((e) => ({ note: e.note, t: e.t, at: t }))].slice(-8);
          kick(THROW_MS);
        }
      }
      lastPhase = p;
    });
  });
  let showHeader = $derived(cfg.showHeader !== false);
  let showGutter = $derived(cfg.showGutter !== false);
  let headerH = $derived(showHeader ? 20 : 0);
  let gutterW = $derived(showGutter ? 26 : 0);
  let geom = $derived(recorderGeometry(width - gutterW, height, PAD, headerH));
  // The roll is inset by the gutter; the gutter itself sits to the left of it.
  let rollGeom = $derived({ ...geom, x0: geom.x0 + gutterW });

  let faceCss = $derived(css(cfg.faceColour, 'rgba(20,20,32,1)'));
  let noteCss = $derived(css(cfg.noteColour, 'rgba(86,204,242,1)'));
  let recCss = $derived(css(cfg.recordColour, 'rgba(235,87,87,1)'));
  let headCss = $derived(css(cfg.playheadColour, 'rgba(242,201,76,1)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));

  let range = $derived(takeNoteRange(take.events, Math.max(4, Math.round(n(cfg.minSpan, 12)))));
  let recording = $derived(isRecordingState(state));
  // The bar/beat grid behind the roll: a phrase you can't see the downbeat of
  // is a phrase you can't tell is late.
  let divisions = $derived(Math.max(1, Math.round(n(cfg.gridDivisions, recorderSynced(control) ? recorderBars(control) * 4 : 8))));

  let bars = $derived.by(() => {
    const out = [];
    // Newest pass on top: an overdub you just played should not hide behind the
    // layer underneath it.
    const top = lastPass(take);
    for (const e of take.events) {
      for (const [i, r] of eventRects(rollGeom, e, range).entries()) {
        out.push({
          key: `${e.pass}:${e.t}:${e.note}:${i}`, ...r,
          fresh: e.pass === top && top > 0,
          vel: e.velocity,
        });
      }
    }
    return out;
  });

  let rowLabels = $derived.by(() => {
    if (!showGutter) return [];
    const rows = Math.max(1, range.hi - range.lo + 1);
    const rowH = rollGeom.h / rows;
    const stride = rowH < 9 ? Math.ceil(9 / Math.max(1, rowH)) : 1;
    const flats = recorderUseFlats(control);
    const out = [];
    for (let r = 0; r < rows; r += stride) {
      out.push({ r, label: rowLabelFor(range.lo + r, flats), y: rollGeom.y0 + (rows - 1 - r) * rowH + rowH / 2 + 3 });
    }
    return out;
  });

  let lenLabel = $derived(recorderSynced(control)
    ? `⧗ ${recorderBars(control)} bar${recorderBars(control) === 1 ? '' : 's'}`
    : `${recorderSeconds(control).toFixed(1)}s`);
  let countLabel = $derived(takeEventCount(take) === 0 ? 'empty' : `${takeEventCount(take)} notes`);
</script>

<!-- data-rc-*: the Demo playing, the state drawn, a hand on the real recorder, for the checks to read. -->
<svg class="recorder" data-rc-demo={demoPlaying ? motion.demo : ''} data-rc-state={state} data-rc-held={held ? '1' : '0'} width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}>
  <rect x={PAD - 4} y={PAD - 4} width={Math.max(8, width - PAD * 2 + 8)} height={Math.max(8, height - PAD * 2 + 8)}
        rx="6" fill={faceCss} stroke={tone('rgba(42,42,54,1)')} />

  {#if showHeader}
    <!-- The state dot is red only when it is actually capturing. Armed pulses
         in the preview; here it is simply a distinct, dimmer red. -->
    <circle cx={PAD + 3} cy={PAD + 5} r="3.5"
            fill={recording ? recCss : state === 'armed' ? recCss : playingNow ? noteCss : tone('rgba(90,90,100,1)')}
            opacity={state === 'armed' ? 0.45 : 1} />
    <text x={PAD + 12} y={PAD + 9} font-size="9.5" fill={recording ? recCss : labelCss} opacity="0.9">
      {RECORDER_STATE_LABELS[state]} · {countLabel}
    </text>
    <text x={width - PAD} y={PAD + 9} font-size="9" fill={labelCss} text-anchor="end" opacity="0.7">{lenLabel}</text>
  {/if}

  <!-- the grid, behind everything -->
  {#each Array.from({ length: divisions + 1 }, (_, i) => i) as i (i)}
    {@const x = rollGeom.x0 + (i / divisions) * rollGeom.w}
    <line x1={x} y1={rollGeom.y0} x2={x} y2={rollGeom.y0 + rollGeom.h}
          stroke="rgba(255,255,255,0.07)" stroke-width={i % 4 === 0 ? 1.2 : 0.6} />
  {/each}

  {#if takeEventCount(take) === 0}
    <text x={rollGeom.x0 + rollGeom.w / 2} y={rollGeom.y0 + rollGeom.h / 2 + 3} font-size="10"
          fill={labelCss} text-anchor="middle" opacity="0.4">arm, then play</text>
  {/if}

  <!-- the notes -->
  {#each bars as b (b.key)}
    <rect x={b.x} y={b.y} width={b.w} height={b.h} rx="1.5"
          fill={b.fresh ? recCss : noteCss}
          opacity={0.35 + 0.65 * Math.min(1, b.vel / 110)} />
  {/each}

  <!-- the playhead, over the notes so you can see what it is on -->
  {#if playingNow || recording}
    {@const x = playheadX(rollGeom, phase)}
    <line x1={x} y1={rollGeom.y0 - 2} x2={x} y2={rollGeom.y0 + rollGeom.h + 2}
          stroke={recording ? recCss : headCss} stroke-width="1.5" />
  {/if}

  <!-- row gutter -->
  {#each rowLabels as r (r.r)}
    <text x={rollGeom.x0 - 4} y={r.y} font-size="8" fill={labelCss} text-anchor="end" opacity="0.55">{r.label}</text>
  {/each}

  {#if shows}
    {@const rows = Math.max(1, range.hi - range.lo + 1)}
    {@const rowH = rollGeom.h / rows}
    {@const rowY = (note) => rollGeom.y0 + (rows - 1 - (Math.max(range.lo, Math.min(range.hi, note)) - range.lo)) * rowH}
    {@const newest = take.events.reduce((m, e) => Math.max(m, e.pass ?? 0), 0)}
    <g class="rcm">
      {#if motion.passFade && newest > 0}
        <!-- Older passes drawn back under the newest: a veil over each, as deep as it is old. -->
        {#each take.events.filter((e) => (e.pass ?? 0) < newest) as e (`f${e.pass}:${e.t}:${e.note}`)}
          {#each eventRects(rollGeom, e, range) as r, k (k)}
            <rect class="rcm-veil" x={r.x} y={r.y} width={r.w} height={r.h} rx="1.5" fill={faceCss} opacity={(1 - passAlpha(e.pass ?? 0, newest)).toFixed(3)} />
          {/each}
        {/each}
      {/if}
      {#if motion.velocityStalks}
        <!-- Under each note, a stalk as tall as it was played, along the roll's foot. -->
        {#each take.events as e (`v${e.pass}:${e.t}:${e.note}`)}
          {@const x = rollGeom.x0 + e.t * rollGeom.w}
          <line class="rcm-stalk" x1={x + 0.5} y1={rollGeom.y0 + rollGeom.h} x2={x + 0.5} y2={rollGeom.y0 + rollGeom.h - Math.min(14, rollGeom.h * 0.3) * stalkOf(e.velocity)} stroke={noteCss} stroke-width="2" opacity="0.6" />
        {/each}
      {/if}
      {#if motion.contour && take.events.length > 1}
        {@const line = contourOf(take.events)}
        <polyline class="rcm-contour" points={line.map((e) => `${(rollGeom.x0 + e.t * rollGeom.w + 2).toFixed(1)},${(rowY(e.note) + rowH / 2).toFixed(1)}`).join(' ')} fill="none" stroke={headCss} stroke-width="1.2" stroke-linejoin="round" opacity="0.7" />
      {/if}
      {#if fxLive && motion.headGlow && (playingNow || recording)}
        {@const x = playheadX(rollGeom, phase)}
        <rect class="rcm-head-glow" x={x - 6} y={rollGeom.y0 - 2} width="12" height={rollGeom.h + 4} rx="6" fill={recording ? recCss : headCss} opacity="0.16" />
      {/if}
      {#if fxLive && motion.noteFlash && (playingNow || recording)}
        {#each take.events.filter((e) => sounding(e, phase)) as e (`s${e.pass}:${e.t}:${e.note}`)}
          {#each eventRects(rollGeom, e, range) as r, k (k)}
            <rect class="rcm-sounding" x={r.x - 1} y={r.y - 1} width={r.w + 2} height={r.h + 2} rx="2" fill="none" stroke="#ffffff" stroke-width="1.5" opacity="0.9" />
          {/each}
        {/each}
      {/if}
      {#if motion.rowLight && showGutter && (playingNow || recording)}
        {#each take.events.filter((e) => sounding(e, phase)) as e (`r${e.pass}:${e.t}:${e.note}`)}
          <rect class="rcm-row" x={rollGeom.x0} y={rowY(e.note)} width={rollGeom.w} height={rowH} fill={noteCss} opacity="0.1" />
          <text class="rcm-row-label" x={rollGeom.x0 - 4} y={rowY(e.note) + rowH / 2 + 3} font-size="8" fill={noteCss} text-anchor="end" style="font-weight:700">{noteText(e.note, recorderUseFlats(control))}</text>
        {/each}
      {/if}
      {#if fxLive && motion.inkTip && recording}
        <!-- A note being recorded: its bright tip at the playhead. -->
        {#each (demo ? demo.growing : take.events.filter((e) => sounding(e, phase) && (e.pass ?? 0) === newest)) as e (`i${e.t}:${e.note}`)}
          {@const x = playheadX(rollGeom, phase)}
          <circle class="rcm-ink-halo" cx={x} cy={rowY(e.note) + rowH / 2} r="6" fill={recCss} opacity="0.35" />
          <circle class="rcm-ink" cx={x} cy={rowY(e.note) + rowH / 2} r="2.5" fill="#ffffff" />
        {/each}
      {/if}
      {#if fxLive && motion.recPulse && (recording || state === 'armed')}
        {@const k = rimAt(now, state)}
        <rect class="rcm-rim" x={PAD - 5} y={PAD - 5} width={Math.max(8, width - PAD * 2 + 10)} height={Math.max(8, height - PAD * 2 + 10)} rx="7" fill="none" stroke={recCss} stroke-width="2" opacity={k.toFixed(3)} />
      {/if}
      {#if motion.countInBig && state === 'armed' && demo?.countLeft}
        <text class="rcm-count" x={rollGeom.x0 + rollGeom.w / 2} y={rollGeom.y0 + rollGeom.h / 2 + 9} font-size="26" fill={recCss} text-anchor="middle" style="font-weight:700" opacity="0.85">{demo.countLeft}</text>
      {/if}
      {#if fxLive && motion.seamFlash}
        {@const f = flashAt(now - seamAt)}
        {#if f > 0.01}
          <rect class="rcm-seam" x={rollGeom.x0} y={rollGeom.y0} width={rollGeom.w} height={rollGeom.h} fill={headCss} opacity={(0.18 * f).toFixed(3)} />
        {/if}
      {/if}
      {#if fxLive && motion.noteThrown}
        {#each thrown as w (`${w.at}:${w.note}:${w.t}`)}
          {@const k = thrownAt(now - w.at)}
          {#if k}
            <text class="rcm-thrown" x={rollGeom.x0 + w.t * rollGeom.w + 3} y={(rowY(w.note) - 2 + k.dy).toFixed(2)} font-size="10" fill={headCss} opacity={k.a.toFixed(3)}
                  style="font-weight:700;paint-order:stroke" stroke="rgba(0,0,0,0.6)" stroke-width="3">{noteText(w.note, recorderUseFlats(control))}</text>
          {/if}
        {/each}
      {/if}
    </g>
  {/if}
</svg>

<style>
  .recorder { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
</style>
