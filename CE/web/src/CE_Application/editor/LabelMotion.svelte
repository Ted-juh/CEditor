<!--
  LabelMotion.svelte — the Label's motion, drawn over its words (docs/design/component-presets.md, The
  Label; the numbers are utils/labelMotion.js). CanvasControl puts it inside the words' own span, which
  is placed and aligned by the label's layout; it measures where the words are (a range over them), so an
  underline, a marker and a caret sit on the words wherever the label places them.

  In Preview and the exported plug-in only (CanvasControl mounts it when the control is live), and the
  Demo in Preview only (`demoAllowed`), never in a plug-in. Under reduced motion nothing moves: the
  underline and the marker are drawn whole, the caret stays lit, a marquee rests at the start of the words.

  The Demo says its words through `demoText`, which CanvasControl draws in place of the label's own, so
  the text engine's swaps play on each change. Words written to the label (by a script) take it over;
  two seconds after the last, it carries on.
-->
<script>
  import { onDestroy, untrack, tick as settled } from 'svelte';
  import {
    inkAt, marqueeAt, demoWordList, wordsAt, typeAt, demoPlays, INK_MS,
  } from '../utils/labelMotion.js';

  let {
    motion,
    words = '',
    ownWords = '',
    fxLive = false,
    demoAllowed = false,
    padLeft = 0,
    padRight = 0,
    markerColour = 'FFFFD54A',
    demoText = $bindable(null),
  } = $props();

  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : Date.now());

  let now = $state(nowMs());
  let changedAt = $state(nowMs());
  let releasedAt = $state(-1);
  let demoSince = $state(nowMs());
  let host = $state(null);

  // The words arriving (the panel opening) and each change after: the ink draws on again.
  let lastWords = null;
  $effect(() => {
    const w = words;
    untrack(() => {
      if (lastWords !== null && w !== lastWords) changedAt = nowMs();
      lastWords = w;
    });
  });
  // Words written to the label take the Demo over.
  let lastOwn = null;
  $effect(() => {
    const own = ownWords;
    untrack(() => {
      if (lastOwn !== null && own !== lastOwn) releasedAt = nowMs();
      lastOwn = own;
    });
  });

  let demoOn = $derived(fxLive && demoAllowed && motion.demo !== 'off');
  let list = $derived(demoWordList(ownWords, motion.demoWords));
  let playing = $derived(demoOn && demoPlays(now, releasedAt));
  let typed = $derived(playing && motion.demo === 'type' ? typeAt(now - demoSince, list) : null);
  let said = $derived.by(() => {
    if (!playing) return null;
    if (motion.demo === 'type') return typed.text || '​';
    return wordsAt(now - demoSince, list).text || null;
  });
  $effect(() => {
    const next = said;
    untrack(() => { if (demoText !== next) demoText = next; });
  });
  onDestroy(() => { demoText = null; });

  // The clock: while something moves.
  let ink = $derived(fxLive ? inkAt(now - changedAt) : 1);
  // The words measured again for a while after they change: a text effect may still be moving them.
  const SETTLE_MS = 1500;
  let moving = $derived(now - changedAt < SETTLE_MS || (fxLive && (demoOn || motion.marquee || ((motion.inkUnderline || motion.marker) && now - changedAt < INK_MS + 40))));
  let raf = 0;
  function tick() {
    raf = 0;
    now = nowMs();
    if (now - changedAt < SETTLE_MS) measureWords();
    if (moving) raf = requestAnimationFrame(tick);
  }
  $effect(() => {
    if (moving && !raf && typeof requestAnimationFrame !== 'undefined') untrack(() => { raf = requestAnimationFrame(tick); });
  });
  // A change while still: start the clock again.
  $effect(() => { void changedAt; void releasedAt; untrack(() => { if (!raf && typeof requestAnimationFrame !== 'undefined') raf = requestAnimationFrame(tick); }); });
  onDestroy(() => { if (raf) cancelAnimationFrame(raf); });

  // Where the words are in their span: a range over the glyphs, read against the span and scaled back to
  // the label's own pixels (the zoom, and a Pulse's scale, on the way). Not while the text engine's pieces
  // are moving (a Push slides them in): the marks would follow them; measured again once they rest.
  let extent = $state({ x: 0, w: 0, mid: 0, em: 0 });
  function measureWords() {
    const span = host?.parentElement;
    const glyphs = span?.querySelector('.text-glyphs');
    if (!span || !glyphs || typeof document === 'undefined') return;
    if (glyphs.getAnimations?.({ subtree: true }).some((a) => a.playState === 'running')) return;
    const range = document.createRange();
    range.selectNodeContents(glyphs);
    const r = range.getBoundingClientRect();
    const sr = span.getBoundingClientRect();
    const k = span.offsetWidth > 0 ? sr.width / span.offsetWidth : 0;
    if (!(k > 0)) return;
    const next = {
      x: (r.left - sr.left) / k,
      w: r.width / k,
      mid: (r.top - sr.top + r.height / 2) / k,
      em: parseFloat(getComputedStyle(glyphs).fontSize) || 12,
    };
    if (Object.keys(next).some((key) => Math.abs(next[key] - extent[key]) > 0.25)) extent = next;
  }
  // After the words are in the DOM: CanvasControl draws them in the same update, not always first.
  $effect(() => { void words; void host; untrack(() => { settled().then(measureWords); }); });
  if (typeof document !== 'undefined') document.fonts?.ready?.then(() => measureWords());

  // The marquee moves the words' span itself: from the words' start at the room's left to their end at its right.
  $effect(() => {
    const span = host?.parentElement;
    if (!span) return;
    if (!motion.marquee) { untrack(() => span.style.removeProperty('translate')); return; }
    const t = now;
    const { w } = extent;
    untrack(() => {
      const room = span.offsetParent;
      if (!room) return;
      const left = span.offsetLeft + extent.x;
      const over = w > room.clientWidth - padLeft - padRight + 0.5;
      const start = padLeft - left;
      const end = room.clientWidth - padRight - (left + w);
      const shift = over ? start + (fxLive ? marqueeAt(t, start - end) : 0) : 0;
      span.style.setProperty('translate', `${shift.toFixed(2)}px 0`);
      span.dataset.lmMarquee = over ? '1' : '0';
    });
  });
  onDestroy(() => { host?.parentElement?.style.removeProperty('translate'); });

  const css = (hex, alpha) => {
    const s = String(hex ?? '').replace(/^#/, '');
    if (!/^[0-9a-fA-F]{8}$/.test(s)) return null;
    const a = alpha * (parseInt(s.slice(0, 2), 16) / 255);
    return `rgba(${parseInt(s.slice(2, 4), 16)},${parseInt(s.slice(4, 6), 16)},${parseInt(s.slice(6, 8), 16)},${a.toFixed(3)})`;
  };
  // The underline and the caret are the words' own colour; the marker a highlighter's, through the words.
  let markerFill = $derived(css(markerColour, 0.42) ?? 'rgba(255,213,74,0.42)');
  let caretSteady = $derived(!fxLive || (typed?.typing ?? false));
</script>

<!-- data-lm-*: what a check reads; none changes every frame. -->
<span class="lm" bind:this={host} aria-hidden="true" data-lm-demo={motion.demo} data-lm-playing={playing ? '1' : '0'}>
  {#if motion.marker}
    <span class="lm-marker" style="left: {(extent.x - 0.15 * extent.em).toFixed(2)}px; width: {(ink * (extent.w + 0.3 * extent.em)).toFixed(2)}px; top: {(extent.mid - 0.36 * extent.em).toFixed(2)}px; height: {(0.8 * extent.em).toFixed(2)}px; background: {markerFill};"></span>
  {/if}
  {#if motion.inkUnderline}
    <span class="lm-underline" style="left: {extent.x.toFixed(2)}px; width: {(ink * extent.w).toFixed(2)}px; top: {(extent.mid + 0.42 * extent.em).toFixed(2)}px; height: {Math.max(1.5, 0.075 * extent.em).toFixed(2)}px;"></span>
  {/if}
  {#if motion.caret}
    <span class="lm-caret" class:lm-caret-blink={!caretSteady} style="left: {(extent.x + extent.w + 0.08 * extent.em).toFixed(2)}px; top: {(extent.mid - 0.5 * extent.em).toFixed(2)}px; height: {extent.em.toFixed(2)}px; width: {Math.max(1.5, 0.07 * extent.em).toFixed(2)}px;"></span>
  {/if}
</span>

<style>
  /* No box of its own: each mark is placed in the words' span, at the words as measured (measureWords). */
  .lm { display: contents; }
  .lm-underline, .lm-marker, .lm-caret { position: absolute; pointer-events: none; }
  .lm-underline, .lm-caret { background: currentColor; }
  .lm-underline { border-radius: 1px; }
  /* Behind the words: the span isolates itself while this is drawn (CanvasControl). */
  .lm-marker {
    z-index: -1;
    border-radius: 0.12em 0.3em 0.16em 0.28em;
  }
  .lm-caret-blink { animation: lm-caret 1.06s steps(1, end) infinite; }
  @keyframes lm-caret { 0% { opacity: 1; } 50% { opacity: 0; } }
</style>
