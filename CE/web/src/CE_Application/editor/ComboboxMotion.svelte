<!--
  ComboboxMotion.svelte — the Combobox's motion, drawn over the box (docs/design/component-presets.md, The
  Combobox; the numbers are utils/comboboxMotion.js): a flash as a choice lands, a dot for each option, the
  choice's place counted. The arrow turning is CanvasControl's (a class on the arrow); the list dropping
  open and its highlight gliding are the Preview surface's, which draws the list.

  In Preview and the exported plug-in only (CanvasControl mounts it when the control is live), and the
  Demo in Preview only (`demoAllowed`), never in a plug-in. Under reduced motion nothing moves: no flash,
  no Demo; the dots and the count still say where the choice is.

  The Demo says its choice through `demoText`, which CanvasControl draws in place of the shown option, so
  the text engine's swaps play on each change. Nothing is sent: the value is the combobox's own. Opening
  the list takes it over; two seconds after it closes (or a choice), it carries on.
-->
<script>
  import { onDestroy, untrack } from 'svelte';
  import { flashAt, placeOf, dotsFor, countText, demoChoice, demoPlays, FLASH_MS } from '../utils/comboboxMotion.js';

  let {
    motion,
    rows = [],
    shown = '',
    expanded = false,
    fxLive = false,
    demoAllowed = false,
    ink = 'currentColor',
    demoText = $bindable(null),
  } = $props();

  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : Date.now());
  const labelOf = (row) => String(row?.displayText ?? row?.label ?? row?.internalValue ?? '');

  let now = $state(nowMs());
  let releasedAt = $state(-1);
  let demoSince = $state(nowMs());
  let flashedAt = $state(-1);

  // A hand: the list opened holds the Demo; closing it (a choice, or not), and a choice made with the
  // keys, start the two seconds again.
  let wasExpanded = false;
  $effect(() => {
    const open = expanded;
    untrack(() => { if (wasExpanded && !open) releasedAt = nowMs(); wasExpanded = open; });
  });
  let lastShown = null;
  $effect(() => {
    const words = shown;
    untrack(() => { if (lastShown !== null && words !== lastShown) releasedAt = nowMs(); lastShown = words; });
  });

  let demoOn = $derived(fxLive && demoAllowed && motion.demo !== 'off' && rows.length >= 2);
  let playing = $derived(demoOn && demoPlays(now, releasedAt, expanded));
  // The Demo goes on from where the real choice is.
  let start = $state(0);
  let wasPlaying = false;
  $effect(() => {
    const on = playing;
    untrack(() => {
      if (on && !wasPlaying) { start = Math.max(0, placeOf(rows, shown)); demoSince = nowMs(); }
      wasPlaying = on;
    });
  });
  let demoIndex = $derived(playing ? demoChoice(now - demoSince, rows.length, start, motion.demo) : -1);
  let said = $derived(demoIndex >= 0 ? labelOf(rows[demoIndex]) : null);
  $effect(() => {
    const next = said;
    untrack(() => { if (demoText !== next) demoText = next; });
  });
  onDestroy(() => { demoText = null; });

  // Where the choice is, as drawn: the Demo's, or the real one.
  let chosen = $derived(demoIndex >= 0 ? demoIndex : placeOf(rows, shown));
  let lastChosen = null;
  $effect(() => {
    const at = chosen;
    untrack(() => { if (lastChosen !== null && at !== lastChosen && fxLive) flashedAt = nowMs(); lastChosen = at; });
  });
  let flash = $derived(motion.pickFlash && fxLive ? flashAt(now - flashedAt) : 0);
  let dots = $derived(motion.optionDots ? dotsFor(rows.length, chosen) : []);

  // The clock: while the Demo plays, or a flash fades.
  let moving = $derived(demoOn || (flashedAt >= 0 && now - flashedAt < FLASH_MS + 40));
  let raf = 0;
  function tick() {
    raf = 0;
    now = nowMs();
    if (moving) raf = requestAnimationFrame(tick);
  }
  $effect(() => {
    void flashedAt; void releasedAt;
    if (moving || flashedAt >= 0) untrack(() => { if (!raf && typeof requestAnimationFrame !== 'undefined') raf = requestAnimationFrame(tick); });
  });
  onDestroy(() => { if (raf) cancelAnimationFrame(raf); });
</script>

<!-- data-cb-*: what a check reads; none changes every frame. -->
<div class="cbm" aria-hidden="true" data-cb-demo={motion.demo} data-cb-playing={playing ? '1' : '0'} data-cb-chosen={chosen} style="--cbm-ink: {ink};">
  {#if motion.pickFlash}
    <div class="cbm-flash" style="opacity: {(flash * 0.45).toFixed(3)};"></div>
  {/if}
  {#if dots.length}
    <div class="cbm-dots">
      {#each dots as dot (dot.i)}<span class="cbm-dot" class:lit={dot.lit}></span>{/each}
    </div>
  {/if}
  {#if motion.optionCount && rows.length}
    <div class="cbm-count">{countText(rows.length, chosen)}</div>
  {/if}
</div>

<style>
  .cbm { position: absolute; inset: 0; pointer-events: none; z-index: 13; border-radius: inherit; }
  .cbm-flash { position: absolute; inset: 0; border-radius: inherit; background: var(--cbm-ink); }
  .cbm-dots {
    position: absolute;
    left: 0;
    right: 0;
    bottom: 3px;
    display: flex;
    justify-content: center;
    gap: 4px;
  }
  .cbm-dot { width: 4px; height: 4px; border-radius: 50%; background: var(--cbm-ink); opacity: 0.3; }
  .cbm-dot.lit { opacity: 1; transform: scale(1.35); }
  .cbm-count {
    position: absolute;
    right: 6px;
    bottom: 2px;
    font: 600 9px/1 'JetBrains Mono', ui-monospace, monospace;
    color: var(--cbm-ink);
    opacity: 0.8;
    letter-spacing: 0.02em;
  }
</style>
