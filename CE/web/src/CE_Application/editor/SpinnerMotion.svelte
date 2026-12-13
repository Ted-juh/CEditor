<!--
  SpinnerMotion.svelte — the Number's and the Range's motion, drawn over the spinner's parts (docs/design/
  component-presets.md, The Number and the Range; the numbers are utils/spinnerMotion.js): the stepper the
  value went by flashing, the change thrown up from the field, a bar along the foot.

  In Preview and the exported plug-in only (CanvasControl mounts it when the control is live), and the
  Demo in Preview only (`demoAllowed`), never in a plug-in. Under reduced motion nothing moves: no Demo, no
  flash, nothing thrown; the bar still says where the value is.

  The Demo hands its values to CanvasControl (`demoValues`), which draws the spinner from a copy of the
  session holding them, so its fields, its states and the text engine's effects follow, and nothing is
  sent: the session itself is never written. A hand pressing it takes it over; two seconds after it lets go,
  or after a step it makes, it carries on from where the hand left it.
-->
<script>
  import { onDestroy, untrack } from 'svelte';
  import { flashAt, thrownAt, oldValueAt, deltaText, fractionOf, demoValue, demoRange, demoPlays, STEP_FLASH_MS, THROW_MS } from '../utils/spinnerMotion.js';

  let {
    motion,
    range = false,          // a Range: two values, low and high
    value = 0,              // a Number's value as drawn (the Demo's, or the real one)
    start = 0,              // a Range's low and high as drawn
    end = 0,
    realValue = 0,          // the real ones, for the Demo to start from and for a hand's steps
    realStart = 0,
    realEnd = 0,
    min = 0,
    max = 100,
    step = 1,
    held = false,
    fxLive = false,
    demoAllowed = false,
    ink = 'currentColor',
    accent = 'currentColor',
    demoValues = $bindable(null),
  } = $props();

  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : Date.now());
  let now = $state(nowMs());
  let releasedAt = $state(-1);
  let demoSince = $state(nowMs());
  let host = $state(null);

  // A hand: pressing holds the Demo; letting go, or a step it makes, starts the two seconds again.
  let wasHeld = false;
  $effect(() => {
    const h = held;
    untrack(() => { if (wasHeld && !h) releasedAt = nowMs(); wasHeld = h; });
  });
  let lastReal = null;
  $effect(() => {
    const key = range ? `${realStart}|${realEnd}` : String(realValue);
    untrack(() => { if (lastReal !== null && key !== lastReal) releasedAt = nowMs(); lastReal = key; });
  });

  let demoOn = $derived(fxLive && demoAllowed && motion.demo !== 'off');
  let playing = $derived(demoOn && demoPlays(now, releasedAt, held));
  let from = $state({ value: 0, start: 0, end: 0 });
  let wasPlaying = false;
  $effect(() => {
    const on = playing;
    untrack(() => {
      if (on && !wasPlaying) { from = { value: realValue, start: realStart, end: realEnd }; demoSince = nowMs(); }
      wasPlaying = on;
    });
  });
  let limits = $derived({ min, max, step });
  let said = $derived.by(() => {
    if (!playing) return null;
    const t = now - demoSince;
    return range ? demoRange(t, from.start, from.end, limits, motion.demo) : { value: demoValue(t, from.value, limits, motion.demo) };
  });
  // Handed over only when it changes, so CanvasControl resolves the copy once a step, not once a frame.
  let saidKey = $derived(said ? JSON.stringify(said) : '');
  $effect(() => {
    void saidKey;
    untrack(() => { if (JSON.stringify(demoValues ?? '') !== JSON.stringify(said ?? '')) demoValues = said; });
  });
  onDestroy(() => { demoValues = null; });

  // A step, as drawn: which way, and by how much; the stepper it went by flashes, the change is thrown.
  let lastDrawn = null;
  let stepAt = $state(-1);
  let stepDelta = $state(0);
  let oldText = $state('');
  $effect(() => {
    const drawn = range ? [start, end] : [value];
    untrack(() => {
      if (lastDrawn && fxLive) {
        const moved = range && drawn[0] === lastDrawn[0] ? 1 : 0;
        const d = drawn[moved] - lastDrawn[moved];
        if (Math.abs(d) > 1e-9) { stepAt = nowMs(); stepDelta = d; oldText = String(lastDrawn[moved]); }
      }
      lastDrawn = drawn;
    });
  });
  // For a Range, which end moved: the step said from that end's field.
  let movedEnd = $state('start');
  let lastEnds = null;
  $effect(() => {
    const ends = [start, end];
    untrack(() => {
      if (lastEnds) movedEnd = ends[1] !== lastEnds[1] && ends[0] === lastEnds[0] ? 'end' : 'start';
      lastEnds = ends;
    });
  });

  // Where the parts are: the steppers to flash, the field to throw from.
  let boxes = $state({});
  function measure() {
    const root = host?.parentElement;
    if (!root) return;
    const at = (name) => {
      const el = root.querySelector(`.interactive-part[data-part-name="${name}"]`);
      return el ? { x: el.offsetLeft, y: el.offsetTop, w: el.offsetWidth, h: el.offsetHeight } : null;
    };
    boxes = { decrement: at('decrement'), increment: at('increment'), valueField: at('valueField'), lowField: at('lowField'), highField: at('highField') };
  }
  $effect(() => { void host; untrack(() => { measure(); setTimeout(measure, 300); }); });

  let flash = $derived(motion.stepFlash && fxLive ? flashAt(now - stepAt) : 0);
  let flashBox = $derived(stepDelta >= 0 ? boxes.increment : boxes.decrement);
  let thrown = $derived(motion.deltaThrown && fxLive ? thrownAt(now - stepAt) : null);
  let throwBox = $derived(range ? (movedEnd === 'end' ? boxes.highField : boxes.lowField) : boxes.valueField);
  let fieldFlash = $derived(motion.fieldFlash && fxLive ? flashAt(now - stepAt, 480) : 0);
  let old = $derived(motion.oldValue && fxLive ? oldValueAt(now - stepAt, stepDelta < 0 ? -1 : 1) : null);
  let glow = $derived(motion.riseGlow && fxLive ? flashAt(now - stepAt, 620) : 0);
  let bar = $derived(range ? { a: fractionOf(start, min, max), b: fractionOf(end, min, max) } : { a: 0, b: fractionOf(value, min, max) });

  let moving = $derived(demoOn || (stepAt >= 0 && now - stepAt < Math.max(STEP_FLASH_MS, THROW_MS) + 40));
  let raf = 0;
  function tick() {
    raf = 0;
    now = nowMs();
    if (moving) raf = requestAnimationFrame(tick);
  }
  $effect(() => {
    void stepAt; void releasedAt;
    if (moving || stepAt >= 0) untrack(() => { if (!raf && typeof requestAnimationFrame !== 'undefined') raf = requestAnimationFrame(tick); });
  });
  onDestroy(() => { if (raf) cancelAnimationFrame(raf); });
</script>

<!-- data-sp-*: what a check reads; none changes every frame. -->
<div class="spm" bind:this={host} aria-hidden="true" data-sp-demo={motion.demo} data-sp-playing={playing ? '1' : '0'} style="--spm-ink: {ink}; --spm-accent: {accent};">
  {#if motion.stepFlash && flash > 0 && flashBox}
    <div class="spm-flash" data-sp-at={stepDelta >= 0 ? 'increment' : 'decrement'} style="left: {flashBox.x}px; top: {flashBox.y}px; width: {flashBox.w}px; height: {flashBox.h}px; opacity: {(flash * 0.55).toFixed(3)};"></div>
  {/if}
  {#if motion.fieldFlash && fieldFlash > 0 && throwBox}
    <div class="spm-field-flash" style="left: {throwBox.x}px; top: {throwBox.y}px; width: {throwBox.w}px; height: {throwBox.h}px; opacity: {(fieldFlash * 0.45).toFixed(3)};"></div>
  {/if}
  {#if old && throwBox}
    <div class="spm-old" style="left: {(throwBox.x + throwBox.w / 2).toFixed(1)}px; top: {(throwBox.y + throwBox.h / 2 + old.dy).toFixed(1)}px; opacity: {old.a.toFixed(3)};">{oldText}</div>
  {/if}
  {#if motion.riseGlow && glow > 0 && throwBox}
    <div class="spm-glow" data-sp-side={stepDelta < 0 ? 'bottom' : 'top'} style="left: {throwBox.x}px; width: {throwBox.w}px; {stepDelta < 0 ? `top: ${throwBox.y + throwBox.h - 3}px` : `top: ${throwBox.y}px`}; opacity: {glow.toFixed(3)};"></div>
  {/if}
  {#if thrown && throwBox}
    <div class="spm-thrown" style="left: {(throwBox.x + throwBox.w / 2).toFixed(1)}px; top: {(throwBox.y + thrown.dy).toFixed(1)}px; opacity: {thrown.a.toFixed(3)};">{deltaText(stepDelta, step)}</div>
  {/if}
  {#if motion.rangeBar}
    <div class="spm-bar"><div class="spm-bar-fill" style="left: {(bar.a * 100).toFixed(2)}%; width: {((bar.b - bar.a) * 100).toFixed(2)}%;"></div></div>
  {/if}
</div>

<style>
  .spm { position: absolute; inset: 0; pointer-events: none; z-index: 13; }
  .spm-flash { position: absolute; border-radius: 4px; background: var(--spm-accent); }
  .spm-thrown {
    position: absolute;
    transform: translate(-50%, -100%);
    font: 700 11px/1 'JetBrains Mono', ui-monospace, monospace;
    color: var(--spm-accent);
    white-space: nowrap;
  }
  .spm-field-flash { position: absolute; border-radius: 3px; background: var(--spm-accent); }
  .spm-old {
    position: absolute;
    transform: translate(-50%, -50%);
    font: 600 12px/1 'JetBrains Mono', ui-monospace, monospace;
    color: var(--spm-ink);
    white-space: nowrap;
  }
  .spm-glow { position: absolute; height: 3px; border-radius: 2px; background: var(--spm-accent); box-shadow: 0 0 8px var(--spm-accent); }
  .spm-bar { position: absolute; left: 4px; right: 4px; bottom: 2px; height: 2px; border-radius: 1px; background: color-mix(in srgb, var(--spm-ink) 18%, transparent); }
  .spm-bar-fill { position: absolute; top: 0; bottom: 0; border-radius: 1px; background: var(--spm-accent); }
</style>
