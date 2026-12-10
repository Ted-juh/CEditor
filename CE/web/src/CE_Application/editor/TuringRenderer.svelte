<script>
  // Turing Modulator — a row of step bars (height = value), the live step glowing,
  // an optional gate row, and a "lock ↔ evolve" hint from the randomness. Visual
  // only; the clock + mutation are driven by the preview surface, which shares
  // turingLayout geometry (pad = 8). Live clock arrives via Turing.__phase, the
  // evolving register via Turing.__steps.
  //
  // Its motion (utils/turingMotion.js; the Components showcase's Turing machine), drawn here and never
  // sent: the step playing glowing, flashing as the head reaches it, the steps just played lit behind it,
  // each value thrown up as it plays; a step that changes by chance flashing, its old height a ghost;
  // how locked the loop is, a meter and a padlock; the seam marked as the head comes round; the gate's
  // light flashing as a step opens it, the threshold across the bars, a ring from the gate; and a Demo
  // that draws the register by a hand drawn as one, or lets it evolve by itself, in Preview only
  // (`__testSignals`: never in a plug-in), a hand on the bars (`__held`) taking it over. Only in Preview
  // and the player (`live`), all of it in one group (`tgm`), its rects rounded by 3, never the 2 the
  // behaviour checks pick the bars and wells by.
  import { onDestroy, untrack } from 'svelte';
  import {
    turingMotionOf, seedDemoAt, driftDemoAt, demoPlays, trailOf, wrapped, flashAt, thrownAt, ringAt, ghostAt, changedSteps,
    valueText, lockOf, FLASH_MS, THROW_MS, RING_MS, GHOST_MS, SEAM_MS,
  } from '../utils/turingMotion.js';
  import {
    turingConfig, turingSteps, turingLength, turingStepIndex, stepOutput, gateAt,
    turingGeometry, stepRect, turingSynced, turingDivisionLabel,
  } from '../utils/turingLayout.js';
  // Reuse the SAME major/minor tick generator the sliders use (pure — keyed only
  // on major/minor counts), so the value-scale divisions match across the app.
  import { buildSliderTickStops } from '../utils/sliderGeometry.js';

  let { control = null, width = 0, height = 0, live = false } = $props();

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

  let cfg = $derived(turingConfig(control));
  let realSteps = $derived(turingSteps(control));
  let length = $derived(turingLength(control));
  let quant = $derived(n(cfg.quantizeLevels, 0));
  let gateThresh = $derived(n(cfg.gateThreshold, 0.5));
  let head = $derived(turingStepIndex(control));

  let showGate = $derived(cfg.showGate !== false);
  let gateH = $derived(showGate ? 10 : 0);
  let geom = $derived(turingGeometry(width, height - gateH, length, PAD));

  let barCss = $derived(css(cfg.barColour, 'rgba(57,217,138,1)'));
  let headCss = $derived(css(cfg.headColour, 'rgba(242,201,76,1)'));
  let fieldCss = $derived(css(cfg.fieldColour, 'rgba(14,14,19,1)'));
  let labelCss = $derived(css(cfg.labelColour, 'rgba(185,185,185,1)'));

  let font = $derived(control?._children?.Text?._children?.Font ?? null);
  let fontFamily = $derived(String(font?.family ?? 'Arial'));

  // Value-scale divisions (horizontal lines), from the shared slider generator.
  let divs = $derived(cfg.showDivisions === true
    ? buildSliderTickStops({ majorTickCount: n(cfg.majorTickCount, 5), minorTickCount: n(cfg.minorTickCount, 0) })
    : { major: [], minor: [] });
  function divY(normalized) { return geom.y0 + (1 - Math.max(0, Math.min(1, normalized))) * geom.h; }

  // --- Motion ------------------------------------------------------------------------------------------
  function prefersReducedMotion() {
    return typeof window !== 'undefined' && window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }
  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : 0);
  let motion = $derived(turingMotionOf(cfg));
  let shows = $derived(live);                                   // information: the lock, the threshold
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

  // The Demo draws the register while no hand paints it and for a while after one lets go.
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
  let seed = $derived(demoPlaying && motion.demo === 'seed' ? seedDemoAt(now - demoSince, realSteps, length) : null);
  let drift = $derived(demoPlaying && motion.demo === 'drift' ? driftDemoAt(now - demoSince, realSteps, length, n(cfg.rate, 2)) : null);
  let steps = $derived(seed ? seed.steps : drift ? drift.steps : realSteps);

  // The head stepping: when it reached each step, when it came round the seam, when the gate opened.
  let stepAt = $state(-1);
  let stepIdx = $state(-1);
  let seamAt = $state(-1);
  let gateAt2 = $state(-1);
  let lastHead = untrack(() => head);
  $effect(() => {
    const h = head;
    untrack(() => {
      if (!fxLive || h === lastHead) { lastHead = h; return; }
      const t = now;
      if (wrapped(lastHead, h)) { seamAt = t; kick(SEAM_MS); }
      stepAt = t;
      stepIdx = h;
      if (gateAt(steps, h, gateThresh) === 1) { gateAt2 = t; kick(RING_MS); }
      kick(Math.max(FLASH_MS, THROW_MS));
      lastHead = h;
    });
  });
  // A step changed by chance (the register evolving, the Drift demo), not by a hand or the Seed demo:
  // its old height, and when.
  let changes = $state.raw(new Map());      // step -> { old, at }
  let lastSteps = untrack(() => steps.slice());
  let lastSource = '';
  $effect(() => {
    const st = steps;
    const source = seed ? 'seed' : drift ? 'drift' : 'real';
    untrack(() => {
      if (fxLive && (motion.changeFlash || motion.changeGhost) && !held && source !== 'seed' && source === lastSource) {
        const moved = changedSteps(lastSteps, st);
        if (moved.length) {
          const next = new Map(changes);
          for (const i of moved) next.set(i, { old: lastSteps[i], at: now });
          changes = next;
          kick(GHOST_MS);
        }
      }
      lastSteps = st.slice();
      lastSource = source;
    });
  });
  let lock = $derived(lockOf(drift ? drift.chance : rnd));

  let bars = $derived.by(() => steps.map((s, i) => {
    const v = stepOutput(steps, i, quant);
    const r = stepRect(geom, i, v);
    return { i, v, r, isHead: i === head, gate: gateAt(steps, i, gateThresh) === 1 };
  }));
  let rnd = $derived(Math.max(0, Math.min(1, n(cfg.randomness, 0))));
  let gateY = $derived(height - gateH / 2);
  let synced = $derived(turingSynced(control));
</script>

<!-- data-tg-*: the Demo drawing, a hand on the bars, the step playing, for the checks to read. -->
<svg class="turing" data-tg-demo={demoPlaying ? motion.demo : ''} data-tg-held={held ? '1' : '0'} data-tg-head={head} width={width} height={height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`} style={`font-family:${fontFamily};`}>
  <rect x={geom.x0 - 2} y={geom.y0 - 2} width={geom.w + 4} height={geom.h + 4} rx="5" fill={fieldCss} stroke="rgba(0,0,0,0.5)" stroke-width="1" />

  <!-- value-scale divisions (same generator as the sliders' ticks) -->
  {#each divs.minor as d (d.key)}
    <line x1={geom.x0} y1={divY(d.normalized)} x2={geom.x0 + geom.w} y2={divY(d.normalized)} stroke={labelCss} stroke-width="1" opacity="0.1" />
  {/each}
  {#each divs.major as d (d.key)}
    <line x1={geom.x0} y1={divY(d.normalized)} x2={geom.x0 + geom.w} y2={divY(d.normalized)} stroke={labelCss} stroke-width="1" opacity="0.22" />
  {/each}

  {#each bars as b (b.i)}
    <!-- track well -->
    <rect x={b.r.x} y={b.r.topY} width={b.r.w} height={b.r.fullH} rx="2" fill="rgba(255,255,255,0.04)" />
    <!-- value bar -->
    <rect x={b.r.x} y={b.r.y} width={b.r.w} height={b.r.h} rx="2" fill={b.isHead ? headCss : barCss} opacity={b.isHead ? 1 : 0.72} />
    <!-- head column highlight -->
    {#if b.isHead}
      <rect x={b.r.x} y={b.r.topY} width={b.r.w} height={b.r.fullH} rx="2" fill="none" stroke={headCss} stroke-width="1.5" opacity="0.9" />
    {/if}
  {/each}

  <!-- gate row -->
  {#if showGate}
    {#each bars as b (b.i)}
      <circle cx={b.r.x + b.r.w / 2} cy={height - gateH / 2} r={Math.min(3.5, b.r.w / 2 - 0.5)}
              fill={b.gate ? (b.isHead ? headCss : barCss) : 'rgba(255,255,255,0.12)'} opacity={b.gate ? (b.isHead ? 1 : 0.8) : 1} />
    {/each}
  {/if}

  <!-- lock ↔ evolve hint -->
  <text x={geom.x0 + geom.w} y={geom.y0 + 9} font-size="9" fill={labelCss} text-anchor="end" opacity="0.6">
    {synced ? `⧗ ${turingDivisionLabel(control)} · ` : ''}{rnd <= 0.001 ? 'locked' : rnd >= 0.999 ? 'chaos' : `evolve ${Math.round(rnd * 100)}%`}
  </text>

  {#if shows}
    <g class="tgm">
      {#if motion.thresholdLine}
        <!-- The gate's threshold across the bars: a step above it opens the gate. -->
        {@const ty = geom.y0 + (1 - gateThresh) * geom.h}
        <line class="tgm-threshold" x1={geom.x0} y1={ty} x2={geom.x0 + geom.w} y2={ty} stroke={headCss} stroke-width="1" stroke-dasharray="4 3" opacity="0.75" />
        {#each bars as b (`t${b.i}`)}
          {#if b.v >= gateThresh}
            <rect class="tgm-above" x={b.r.x} y={b.r.y} width={b.r.w} height={Math.max(0, ty - b.r.y)} rx="3" fill="none" stroke={headCss} stroke-width="1" opacity="0.55" />
          {/if}
        {/each}
      {/if}
      {#if fxLive && motion.headTrail}
        {#each trailOf(head, bars.length) as i, k (k)}
          {@const b = bars[i]}
          {#if b}
            <rect class="tgm-trail" x={b.r.x} y={b.r.y} width={b.r.w} height={b.r.h} rx="3" fill={headCss} opacity={(0.45 - k * 0.13).toFixed(3)} />
          {/if}
        {/each}
      {/if}
      {#if fxLive && motion.headGlow && bars[head]}
        {@const b = bars[head]}
        <rect class="tgm-glow" x={b.r.x - 3} y={b.r.topY - 3} width={b.r.w + 6} height={b.r.fullH + 6} rx="5" fill={headCss} opacity="0.14" />
        <rect class="tgm-glow-rim" x={b.r.x - 2} y={b.r.topY - 2} width={b.r.w + 4} height={b.r.fullH + 4} rx="4" fill="none" stroke={headCss} stroke-width="3" opacity="0.35" />
      {/if}
      {#if fxLive && motion.stepFlash && stepIdx >= 0 && bars[stepIdx]}
        {@const f = flashAt(now - stepAt)}
        {#if f > 0.01}
          {@const b = bars[stepIdx]}
          <rect class="tgm-flash" x={b.r.x} y={b.r.y} width={b.r.w} height={b.r.h} rx="3" fill="#ffffff" opacity={(0.7 * f).toFixed(3)} />
        {/if}
      {/if}
      {#if fxLive && (motion.changeFlash || motion.changeGhost)}
        {#each [...changes] as [i, ch] (i)}
          {@const b = bars[i]}
          {#if b}
            {@const g = ghostAt(now - ch.at)}
            {#if motion.changeGhost && g > 0.01}
              {@const old = stepRect(geom, i, Math.max(0, Math.min(1, n(ch.old, 0))))}
              <rect class="tgm-ghost" x={old.x} y={old.y} width={old.w} height={old.h} rx="3" fill="none" stroke={labelCss} stroke-width="1" stroke-dasharray="2 2" opacity={(0.9 * g).toFixed(3)} />
            {/if}
            {#if motion.changeFlash}
              {@const f = flashAt(now - ch.at, FLASH_MS * 1.4)}
              {#if f > 0.01}
                <rect class="tgm-change" x={b.r.x - 1} y={b.r.y - 1} width={b.r.w + 2} height={b.r.h + 2} rx="3" fill="none" stroke="#ffffff" stroke-width="2" opacity={f.toFixed(3)} />
              {/if}
            {/if}
          {/if}
        {/each}
      {/if}
      {#if fxLive && motion.valueThrown && stepIdx >= 0 && bars[stepIdx]}
        {@const t = thrownAt(now - stepAt)}
        {#if t}
          {@const b = bars[stepIdx]}
          <text class="tgm-thrown" x={b.r.x + b.r.w / 2} y={(b.r.y - 4 + t.dy).toFixed(2)} font-size="11" fill={headCss} text-anchor="middle" opacity={t.a.toFixed(3)}
                style="font-weight:700;font-variant-numeric:tabular-nums;paint-order:stroke" stroke="rgba(0,0,0,0.6)" stroke-width="3">{valueText(b.v)}</text>
        {/if}
      {/if}
      {#if fxLive && motion.loopSeam}
        {@const f = flashAt(now - seamAt, SEAM_MS)}
        {#if f > 0.01}
          <rect class="tgm-seam" x={geom.x0 - 2} y={geom.y0 - 2} width={geom.w + 4} height={geom.h + 4} rx="5" fill="none" stroke={headCss} stroke-width="2" opacity={f.toFixed(3)} />
          <line class="tgm-seam-mark" x1={geom.x0 - 1} y1={geom.y0} x2={geom.x0 - 1} y2={geom.y0 + geom.h} stroke={headCss} stroke-width="3" opacity={f.toFixed(3)} />
        {/if}
      {/if}
      {#if motion.lockMeter}
        <!-- How locked the loop is: a padlock, shut when nothing changes, and a meter full when locked. -->
        {@const lx = geom.x0 + 4}
        {@const ly = geom.y0 + 3}
        <path class="tgm-lock-shackle" d={lock.shut ? `M ${lx + 1.5} ${ly + 4} v -1.5 a 2.5 2.5 0 0 1 5 0 v 1.5` : `M ${lx + 1.5} ${ly + 4} v -1.5 a 2.5 2.5 0 0 1 5 0 v -1`} fill="none" stroke={labelCss} stroke-width="1.2" />
        <rect class="tgm-lock-body" x={lx} y={ly + 4} width="8" height="6" rx="1.5" fill={lock.shut ? headCss : labelCss} opacity="0.9" />
        <rect class="tgm-lock-track" x={lx + 11} y={ly + 5.5} width="34" height="3" rx="1.5" fill="rgba(255,255,255,0.12)" />
        <rect class="tgm-lock-meter" data-locked={lock.locked.toFixed(3)} x={lx + 11} y={ly + 5.5} width={(34 * lock.locked).toFixed(2)} height="3" rx="1.5" fill={headCss} />
      {/if}
      {#if showGate && bars[head]}
        {@const b = bars[head]}
        {@const cx = b.r.x + b.r.w / 2}
        {#if fxLive && motion.gateFlash && b.gate}
          {@const f = flashAt(now - gateAt2, FLASH_MS * 1.5)}
          <circle class="tgm-gate-flash" cx={cx} cy={gateY} r={(3.5 + 3 * f).toFixed(2)} fill={headCss} opacity={(0.35 + 0.65 * f).toFixed(3)} />
        {/if}
        {#if fxLive && motion.gateRing}
          {@const r = ringAt(now - gateAt2)}
          {#if r}
            <circle class="tgm-gate-ring" cx={cx} cy={gateY} r={r.r.toFixed(2)} fill="none" stroke={headCss} stroke-width="1.5" opacity={r.a.toFixed(3)} />
          {/if}
        {/if}
      {/if}
      {#if seed?.pen}
        <!-- The Seed demo's hand: its pen over the bar it is drawing. -->
        {@const px = geom.x0 + seed.pen.x * geom.w}
        {@const py = geom.y0 + (1 - seed.pen.v) * geom.h}
        <circle class="tgm-pen-halo" cx={px} cy={py} r="7" fill={headCss} opacity="0.3" />
        <circle class="tgm-pen" cx={px} cy={py} r="3" fill="#ffffff" />
      {/if}
    </g>
  {/if}
</svg>

<style>
  .turing { position: absolute; inset: 0; display: block; pointer-events: none; overflow: visible; }
</style>
