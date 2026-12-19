<script>
  import { reducedMotionNow } from '../utils/motionPreference.js';
  // Step Sequencer — steps across, tracks down, a playhead walking left to right.
  //
  // Visual only. The pattern and the geometry are `stepSequencerLayout.js`; the running position is
  // injected by the preview surface onto the section (`StepSequencer.__position`), because in the
  // editor the sequencer is stopped and drawing a playhead that never moves would suggest otherwise.
  //
  // Beat lines are heavier every fourth step. Without them a sixteen-step grid is sixteen identical
  // boxes and nobody can see where beat three is.
  //
  // Its motion (utils/stepSequencerMotion.js; the Components showcase's Step Sequencer), drawn here
  // and never sent: the playhead as a column, a line or rings, gliding between steps and leaving a
  // comet behind; a step that plays flashing, popping, rippling or decaying over its gate, its row's
  // name lit; beat lines flashing, step one marked as the cycle comes round, a wash across, cells as
  // tall as they are hard; the step, the bar and beat, and the notes thrown up; a step switched by
  // hand popping, a run painted leaving a trail; and a Demo that walks the pattern by itself in
  // Preview (`__testSignals`: never in a plug-in), the real run's playhead taking over when it runs.
  // Only in Preview and the player (`live`), never on the editor's canvas; under reduced motion
  // nothing moves but the real run's playhead, and what is information (the step, the bar and beat,
  // velocity as height) still shows.
  import { onDestroy, untrack } from 'svelte';
  import {
    beatLines, cellKey, sequencerConfig, sequencerGeometry, sequencerPattern, sequencerSteps,
    sequencerTracks, cellRect, sequencerDirection, stepMs, gateMs,
  } from '../utils/stepSequencerLayout.js';
  import {
    stepMotionOf, stepMotionMoves, demoStepAt, cameRound, glideAt, cometAlpha, triggerAt, rowLightAt, beatFlashAt,
    downbeatAt, sweepAt, velocityShare, thrownAt, stepCountText, barBeatText, noteText, editPopAt, paintTrailAt,
    patternChanges, COMET_STEPS, FLASH_MS, POP_MS, RIPPLE_MS, ROW_LIGHT_MS, BEAT_FLASH_MS, DOWNBEAT_MS, SWEEP_MS,
    THROW_MS, EDIT_POP_MS, PAINT_TRAIL_MS,
  } from '../utils/stepSequencerMotion.js';

  import PerformanceCell from './PerformanceCell.svelte';
  import { performancePath } from '../utils/performanceShapes.js';
  let { control = null, width = 0, height = 0, live = false } = $props();

  function css(hex, fallback = 'rgba(255,255,255,0.9)') {
    const s = String(hex ?? '').replace(/^#/, '').trim();
    if (/^[0-9a-fA-F]{8}$/.test(s)) {
      const a = parseInt(s.slice(0, 2), 16) / 255;
      return `rgba(${parseInt(s.slice(2, 4), 16)},${parseInt(s.slice(4, 6), 16)},${parseInt(s.slice(6, 8), 16)},${a})`;
    }
    return fallback;
  }
  const withAlpha = (rgba, a) => rgba.replace(/,\s*[\d.]+\)$/, `,${Math.max(0, Math.min(1, a)).toFixed(3)})`);
  function prefersReducedMotion() { return reducedMotionNow(); }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);

  let cfg = $derived(sequencerConfig(control));
  let geom = $derived(sequencerGeometry(width, height, control));
  let tracks = $derived(sequencerTracks(control));
  let pattern = $derived(sequencerPattern(control));
  let steps = $derived(sequencerSteps(control));
  let beats = $derived(beatLines(control));
  let motion = $derived(stepMotionOf(cfg));
  let shows = $derived(live);                                  // information: the step, bar and beat
  let fxLive = $derived(live && !prefersReducedMotion());      // motion
  let direction = $derived(sequencerDirection(control));
  let perStep = $derived(stepMs(control));
  let gate = $derived(gateMs(control));

  let gridCss = $derived(css(cfg.gridColour, 'rgba(46,46,54,1)'));
  let cellCss = $derived(css(cfg.cellColour, 'rgba(30,30,36,1)'));
  let onCss = $derived(css(cfg.cellOnColour, 'rgba(91,155,213,1)'));
  let headCss = $derived(css(cfg.playheadColour, 'rgba(91,155,213,0.53)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));
  const trackCss = (track) => (track.colour ? css(track.colour, onCss) : onCss);

  // `__position` only exists while the preview surface is running the sequencer. Absent means
  // stopped, and a stopped sequencer draws no playhead rather than one parked at step zero, unless
  // its Demo walks it.
  let realPos = $derived(cfg.__position ?? null);
  let demoOn = $derived(fxLive && motion.demo && cfg.__testSignals !== false && realPos === null);

  // --- A clock of its own, while the playhead moves or something fades ------------------------------
  let now = $state(nowMs());
  let frame = 0;
  let until = 0;
  const runsOn = () => demoOn || (fxLive && realPos !== null && stepMotionMoves(motion));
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

  // --- Which step it is on: the run's, or the Demo's -------------------------------------------------
  let demoSince = $state(-1);
  $effect(() => { if (demoOn) untrack(() => { if (demoSince < 0) demoSince = nowMs(); }); else untrack(() => { demoSince = -1; }); });
  let demo = $derived(demoOn && demoSince >= 0 ? demoStepAt(now - demoSince, steps, perStep, direction) : null);
  let shownStep = $derived(realPos !== null ? Math.max(0, Math.min(steps - 1, Math.round(realPos))) : (demo ? demo.step : null));

  // --- What a step does as it plays, remembered by when ---------------------------------------------
  let lastStep = null;
  let prevStep = $state(null);
  let stepAt = $state(-1);
  let interval = $state(125);
  let played = $state(0);
  let fired = $state.raw(new Map());       // step -> when it last played
  let rowLit = $state.raw(new Map());      // track id -> when its row last played
  let beatAt = $state.raw(new Map());      // beat line step -> when the playhead reached it
  let cycleAt = $state(-1);
  let words = $state.raw([]);              // notes thrown: { text, x, y, at }
  $effect(() => {
    const s = shownStep;
    untrack(() => {
      if (s === lastStep) return;
      const t = nowMs();
      if (s === null) { lastStep = null; prevStep = null; played = 0; return; }
      if (lastStep !== null && stepAt >= 0) interval = Math.max(20, Math.min(2000, t - stepAt));
      else interval = perStep;
      const from = lastStep;
      prevStep = from;
      lastStep = s;
      stepAt = t;
      played = demo ? demo.count + 1 : played + 1;
      if (!fxLive) return;
      fired = new Map(fired).set(s, t);
      if (cameRound(from, s, steps, direction)) cycleAt = t;
      if (beats.includes(s)) beatAt = new Map(beatAt).set(s, t);
      const lit = tracks.map((track, i) => ({ track, i, cell: pattern[cellKey(track.id, s)] }))
        .filter(({ track, cell }) => cell?.on && track.muted !== true);
      if (lit.length && motion.rowLight) {
        const next = new Map(rowLit);
        for (const { track } of lit) next.set(track.id, t);
        rowLit = next;
      }
      if (lit.length && motion.notesThrown) {
        const fresh = lit.map(({ track, i }) => {
          const r = cellRect(geom, i, s);
          return { text: noteText(track.note ?? 36), x: r.x + r.w / 2, y: r.y + Math.min(r.h, 12), at: t, colour: trackCss(track) };
        });
        words = [...words.filter((w) => t - w.at < THROW_MS), ...fresh].slice(-24);
      }
      kick(Math.max(FLASH_MS, POP_MS, RIPPLE_MS, gate, ROW_LIGHT_MS, BEAT_FLASH_MS, DOWNBEAT_MS, SWEEP_MS, THROW_MS, interval * COMET_STEPS));
    });
  });

  // --- What the hand changed: a step switched, a run painted -----------------------------------------
  let lastPattern = untrack(() => pattern);
  let edits = $state.raw(new Map());       // cell key -> { on, at }
  $effect(() => {
    const p = pattern;
    untrack(() => {
      const changes = patternChanges(lastPattern, p);
      lastPattern = p;
      if (!changes.length || !fxLive || !(motion.stepPop || motion.paintTrail)) return;
      const t = nowMs();
      const next = new Map(edits);
      for (const change of changes) next.set(change.key, { on: change.on, at: t });
      for (const [key, e] of next) if (t - e.at > Math.max(EDIT_POP_MS, PAINT_TRAIL_MS)) next.delete(key);
      edits = next;
      kick(Math.max(EDIT_POP_MS, PAINT_TRAIL_MS));
    });
  });

  // --- Where the playhead is drawn -------------------------------------------------------------------
  let headAt = $derived(shownStep === null ? null
    : (fxLive && motion.glide ? glideAt(prevStep, shownStep, now - stepAt, interval) : shownStep));
  let comet = $derived.by(() => {
    if (!fxLive || !motion.comet || shownStep === null) return [];
    const out = [];
    for (const [step, at] of fired) {
      if (step === shownStep) continue;
      const a = cometAlpha(now - at, interval);
      if (a > 0.02) out.push({ step, a });
    }
    return out;
  });
  // How long ago a step played. It is stamped just after the clock the frame is drawn on was read, so on
  // the frame it plays the difference is below nought: that is now, not before it. Read as before it,
  // the step stayed dark that frame, and on a page drawing slower than the gate Decay never lit at all.
  const ageOf = (at) => Math.max(0, now - at);
  let sweep = $derived(fxLive && motion.cycleSweep && cycleAt >= 0 ? sweepAt(ageOf(cycleAt)) : null);
  let downbeatGlow = $derived(fxLive && motion.downbeat && cycleAt >= 0 ? downbeatAt(ageOf(cycleAt)) : 0);
  let rectForm = $derived(geom.form === 'rect' || !geom.form);
  let tall = $derived(shows && motion.velocityHeight && rectForm);

  /** A lit cell, as it is drawn now: its rect, how it scales, the light over it, its ripple. */
  function cellLook(track, trackIndex, step, cell) {
    const rect = cellRect(geom, trackIndex, step);
    const on = cell?.on === true;
    let { x, y, w, h } = rect;
    if (on && tall) { const share = velocityShare(cell.velocity ?? 100); y += h * (1 - share); h *= share; }
    let scale = 1;
    let flash = 0;
    let ring = null;
    let trail = 0;
    let ghost = 0;
    if (fxLive) {
      const firedAt = fired.get(step);
      if (on && firedAt !== undefined && track.muted !== true && motion.trigger !== 'none') {
        const look = triggerAt(motion.trigger, ageOf(firedAt), gate);
        if (look) { scale = look.scale; flash = look.flash; ring = look.ring; }
      }
      const edit = edits.get(cellKey(track.id, step));
      if (edit) {
        if (motion.stepPop) {
          const pop = editPopAt(now - edit.at, edit.on);
          if (pop) { scale *= pop.scale; ghost = pop.ghost; }
        }
        if (motion.paintTrail) trail = paintTrailAt(now - edit.at);
      }
    }
    const cx = x + w / 2;
    const cy = y + h / 2;
    const transform = scale === 1 ? undefined
      : `translate(${cx.toFixed(2)} ${cy.toFixed(2)}) scale(${scale.toFixed(3)}) translate(${(-cx).toFixed(2)} ${(-cy).toFixed(2)})`;
    return { x, y, w, h, on, transform, flash, ring, trail, ghost };
  }
  const cellOpacity = (track, cell) => (track.muted ? 0.35 : (cell?.on ? (tall ? 1 : Math.max(0.35, (cell.velocity ?? 100) / 127)) : 1));

  // --- Readouts, in the lane of track names: the step at its top, bar and beat at its foot -----------
  let readSize = $derived(Math.max(7, Math.min(10, geom.cellH * 0.5)));
  let inLane = $derived(geom.headerW >= 36);
  let stepText = $derived(shows && motion.stepCount && shownStep !== null ? stepCountText(shownStep, steps) : '');
  let barText = $derived(shows && motion.barBeat && shownStep !== null
    ? barBeatText(Math.max(0, played - 1), shownStep, Number(cfg.beatEvery) || 4, steps) : '');
</script>

<!-- A light, a ghost or an outline over a cell, in the cell's own shape. -->
{#snippet overlay(look, cls, paint)}
  {#if rectForm}
    <rect class={cls} x={look.x} y={look.y} width={look.w} height={look.h} rx={2} transform={look.transform} {...paint} />
  {:else}
    <g transform={look.transform}><path class={cls} d={performancePath(geom.form, look.w, look.h)} transform={`translate(${look.x} ${look.y})`} {...paint} /></g>
  {/if}
{/snippet}

<!-- data-seq-*: the step it is on, whether the Demo walks it, and a cell popped, for the checks to read. -->
<svg class="seq" viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} width={width} height={height} aria-hidden="true"
  data-seq-step={shownStep ?? ''} data-seq-demo={demoOn ? '1' : '0'}>
  {#if sweep}
    {@const band = Math.max(geom.cellW * 2, geom.width * 0.18)}
    {@const front = geom.x0 + sweep.front * (geom.width + band)}
    <rect class="seq-sweep" x={Math.max(geom.x0, front - band)} y={geom.y0} width={Math.max(0, Math.min(front, geom.x0 + geom.width) - Math.max(geom.x0, front - band))} height={geom.height}
      fill={withAlpha(headCss, 1)} opacity={sweep.alpha.toFixed(3)} />
  {/if}

  {#each comet as c (c.step)}
    <rect class="seq-comet" x={geom.x0 + c.step * geom.cellW} y={geom.y0} width={geom.cellW} height={geom.height} fill={headCss} opacity={(0.7 * c.a).toFixed(3)} />
  {/each}

  {#if headAt !== null && motion.playheadStyle === 'column'}
    <rect class="seq-playhead"
      x={geom.x0 + headAt * geom.cellW} y={geom.y0}
      width={geom.cellW} height={geom.height}
      fill={headCss}
    />
  {/if}

  {#each tracks as track, trackIndex (track.id ?? trackIndex)}
    <text
      x={geom.pad} y={geom.y0 + trackIndex * geom.cellH + geom.cellH / 2 + 3}
      fill={labelCss} font-size={Math.min(10, geom.cellH * 0.6)}
      opacity={track.muted ? 0.4 : 1}
    >{track.label ?? `Track ${trackIndex + 1}`}</text>
    {#if fxLive && motion.rowLight && rowLit.has(track.id)}
      {@const lit = rowLightAt(ageOf(rowLit.get(track.id)))}
      {#if lit > 0}
        <text class="seq-row-lit" x={geom.pad} y={geom.y0 + trackIndex * geom.cellH + geom.cellH / 2 + 3}
          fill={withAlpha(trackCss(track), 1)} font-size={Math.min(10, geom.cellH * 0.6)} font-weight="700" opacity={lit.toFixed(3)}
        >{track.label ?? `Track ${trackIndex + 1}`}</text>
      {/if}
    {/if}

    {#each Array.from({ length: steps }, (_, step) => step) as step (step)}
      {@const cell = pattern[cellKey(track.id, step)]}
      {@const look = cellLook(track, trackIndex, step, cell)}
      {#if geom.form !== 'rect'}
        <g opacity={cellOpacity(track, cell)} transform={look.transform} data-seq-pop={look.transform ? '' : undefined}>
        <PerformanceCell form={geom.form} x={look.x} y={look.y} w={look.w} h={look.h} face={cellCss} ink={labelCss} accent={trackCss(track)} active={cell?.on === true} />
        </g>
      {:else}
        {#if tall && cell?.on}
          {@const r = cellRect(geom, trackIndex, step)}
          <rect x={r.x} y={r.y} width={r.w} height={r.h} rx={2} fill={cellCss} opacity={track.muted ? 0.35 : 1} />
        {/if}
        <rect
          x={look.x} y={look.y} width={look.w} height={look.h} rx={2}
          fill={cell?.on ? trackCss(track) : cellCss}
          opacity={cellOpacity(track, cell)}
          transform={look.transform}
          data-seq-pop={look.transform ? '' : undefined}
        />
      {/if}
      {#if look.flash > 0.01}
        {@render overlay(look, 'seq-flash', { fill: '#ffffff', opacity: look.flash.toFixed(3) })}
      {/if}
      {#if look.ring}
        <circle class="seq-ripple" cx={look.x + look.w / 2} cy={look.y + look.h / 2} r={(Math.min(look.w, look.h) / 2 + look.ring.reach * geom.cellW).toFixed(2)}
          fill="none" stroke={withAlpha(trackCss(track), 1)} stroke-width="1.5" opacity={look.ring.alpha.toFixed(3)} />
      {/if}
      {#if look.ghost > 0.01}
        {@render overlay(look, 'seq-ghost', { fill: withAlpha(trackCss(track), 1), opacity: (0.8 * look.ghost).toFixed(3) })}
      {/if}
      {#if look.trail > 0.01}
        {@render overlay(look, 'seq-trail', { fill: 'none', stroke: labelCss, 'stroke-width': 1.5, opacity: look.trail.toFixed(3) })}
      {/if}
    {/each}
  {/each}

  {#each beats as step (step)}
    {@const glow = fxLive && motion.beatFlash && beatAt.has(step) ? beatFlashAt(ageOf(beatAt.get(step))) : 0}
    <line
      x1={geom.x0 + step * geom.cellW} y1={geom.y0}
      x2={geom.x0 + step * geom.cellW} y2={geom.y0 + geom.height}
      stroke={gridCss} stroke-width="1.5"
    />
    {#if glow > 0.01}
      <line class="seq-beat-flash" x1={geom.x0 + step * geom.cellW} y1={geom.y0} x2={geom.x0 + step * geom.cellW} y2={geom.y0 + geom.height}
        stroke={withAlpha(headCss, 1)} stroke-width={(1.5 + 2.5 * glow).toFixed(2)} opacity={glow.toFixed(3)} />
    {/if}
  {/each}

  {#if shows && motion.downbeat}
    <rect class="seq-downbeat" x={geom.x0} y={geom.y0 - 1} width={geom.cellW} height="3" rx="1.5"
      fill={withAlpha(headCss, 1)} opacity={(0.55 + 0.45 * downbeatGlow).toFixed(3)} />
    {#if downbeatGlow > 0.01}
      <rect class="seq-downbeat-glow" x={geom.x0} y={geom.y0} width={geom.cellW} height={geom.height}
        fill={withAlpha(headCss, 1)} opacity={(0.3 * downbeatGlow).toFixed(3)} />
    {/if}
  {/if}

  {#if headAt !== null && motion.playheadStyle === 'line'}
    <line class="seq-playhead" x1={geom.x0 + (headAt + 0.5) * geom.cellW} y1={geom.y0 - 2} x2={geom.x0 + (headAt + 0.5) * geom.cellW} y2={geom.y0 + geom.height + 2}
      stroke={withAlpha(headCss, 1)} stroke-width="2" stroke-linecap="round" />
  {/if}
  {#if headAt !== null && motion.playheadStyle === 'ring'}
    {#each tracks as track, trackIndex (track.id ?? trackIndex)}
      {@const r = cellRect(geom, trackIndex, 0)}
      <rect class="seq-playhead" x={r.x - 1.5 + headAt * geom.cellW} y={r.y - 1.5} width={r.w + 3} height={r.h + 3} rx={3}
        fill="none" stroke={withAlpha(headCss, 1)} stroke-width="1.5" />
    {/each}
  {/if}

  {#each words as word, i (`${word.at}:${i}`)}
    {@const t = thrownAt(now - word.at)}
    {#if t}
      <text class="seq-note" x={word.x} y={word.y + t.dy} font-size={Math.max(8, Math.min(11, geom.cellH * 0.55))} font-weight="700"
        fill={word.colour} text-anchor="middle" opacity={t.a.toFixed(3)}>{word.text}</text>
    {/if}
  {/each}

  {#if stepText}
    {#if inLane}
      <text class="seq-step-count" x={geom.pad} y={geom.pad + readSize - 1} font-size={readSize} font-weight="700" fill={labelCss}>{stepText}</text>
    {:else}
      <text class="seq-step-count" x={geom.x0 + geom.width - 3} y={geom.y0 + readSize} font-size={readSize} font-weight="700" fill={labelCss} text-anchor="end">{stepText}</text>
    {/if}
  {/if}
  {#if barText}
    {#if inLane}
      <text class="seq-bar-beat" x={geom.pad} y={geom.y0 + geom.height - 1} font-size={readSize} fill={labelCss} opacity="0.85">{barText}</text>
    {:else}
      <text class="seq-bar-beat" x={geom.x0 + geom.width - 3} y={geom.y0 + geom.height - 3} font-size={readSize} fill={labelCss} text-anchor="end">{barText}</text>
    {/if}
  {/if}
</svg>

<style>
  .seq { display: block; overflow: visible; }
  text { font-family: inherit; pointer-events: none; user-select: none; }
</style>
