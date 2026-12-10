<!--
  FrameMotion.svelte — the Group's and the Container's motion (docs/design/component-presets.md, The Group and
  the Container; the numbers are utils/frameMotion.js): a light round the border, brackets at the corners, a
  glow, the frame lit while a hand is inside, what it holds arriving one after another, and a light going from
  one control inside to the next.

  In Preview and the exported plug-in only (CanvasControl mounts it when the frame is live), and the Demo in
  Preview only (`demoAllowed`), never in a plug-in. Under reduced motion nothing moves: the brackets are whole,
  the glow still, nothing arrives or travels; the frame is still lit while a hand is inside it, and dark after.

  Over the children (CanvasControl places it after them), so the light and the Spotlight's ring are on top.
  What it holds arrives by an animation on each of the layer's own children (Web Animations), so nothing is
  drawn twice and nothing is mounted again for it.
-->
<script>
  import { onDestroy, untrack } from 'svelte';
  import { bracketPaths, cascadeDelay, readingOrder, litAt, spotIndex, demoPlays, CASCADE_MS, LIT_FADE_MS } from '../utils/frameMotion.js';

  let {
    motion,
    width = 0,
    height = 0,
    radius = 0,
    fxLive = false,
    demoAllowed = false,
    accent = 'currentColor',
  } = $props();

  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : Date.now());
  let now = $state(nowMs());
  let host = $state(null);
  let held = $state(false);
  let releasedAt = $state(-1);

  const rootOf = () => host?.closest('.canvas-control') ?? null;
  const layerOf = () => rootOf()?.querySelector(':scope > .children-clip > .children-origin') ?? null;

  // A hand on anything inside: the frame lit, the Demo held; letting go starts both fading and the two seconds.
  $effect(() => {
    if (!host || typeof window === 'undefined') return;
    const down = (e) => { if (rootOf()?.contains(e.target)) { held = true; wake(); } };
    const up = () => { if (held) { held = false; releasedAt = nowMs(); wake(); } };
    window.addEventListener('pointerdown', down, true);
    window.addEventListener('pointerup', up, true);
    window.addEventListener('pointercancel', up, true);
    return () => {
      window.removeEventListener('pointerdown', down, true);
      window.removeEventListener('pointerup', up, true);
      window.removeEventListener('pointercancel', up, true);
    };
  });

  // Where each control inside is, in the frame's own units (the Preview may be scaled).
  function boxes() {
    const root = rootOf();
    const layer = layerOf();
    if (!root || !layer) return [];
    const r = root.getBoundingClientRect();
    const k = r.width / Math.max(1, width) || 1;
    return [...layer.children].map((el) => {
      const b = el.getBoundingClientRect();
      return { el, x: (b.left - r.left) / k, y: (b.top - r.top) / k, w: b.width / k, h: b.height / k, control: !!el.dataset?.controlId };
    }).filter((b) => b.w > 0 && b.h > 0);
  }

  // What it holds arriving as the panel opens: each of the layer's children in reading order, faded and
  // lifted in, one after another; held on its first frame until its turn (`fill: backwards`).
  let cascaded = false;
  $effect(() => {
    if (!host || cascaded || !(fxLive && motion.cascade)) return;
    cascaded = true;
    untrack(() => {
      const items = boxes();
      const order = readingOrder(items);
      order.forEach((index, turn) => {
        items[index].el.animate?.([
          { opacity: 0, transform: 'translateY(10px)' },
          { opacity: 1, transform: 'translateY(0px)' },
        ], { duration: CASCADE_MS, delay: cascadeDelay(turn), easing: 'cubic-bezier(0.2, 0.7, 0.2, 1)', fill: 'backwards' });
      });
    });
  });

  // The Spotlight: a ring going from one control inside to the next, in reading order.
  let demoOn = $derived(fxLive && demoAllowed && motion.demo === 'spotlight');
  let playing = $derived(demoOn && demoPlays(now, releasedAt, held));
  let demoSince = $state(nowMs());
  let wasPlaying = false;
  $effect(() => {
    const on = playing;
    untrack(() => { if (on && !wasPlaying) demoSince = nowMs(); wasPlaying = on; });
  });
  let spots = $state([]);
  function measureSpots() {
    const items = boxes().filter((b) => b.control);
    spots = readingOrder(items).map((i) => ({ x: items[i].x, y: items[i].y, w: items[i].w, h: items[i].h }));
  }
  $effect(() => {
    if (!host || !demoOn) return;
    untrack(() => { measureSpots(); });
    const again = setTimeout(measureSpots, 700);
    return () => clearTimeout(again);
  });
  let spot = $derived(playing && spots.length ? spotIndex(now - demoSince, spots.length) : -1);
  let ring = $derived(spot >= 0 ? spots[spot] : null);

  let lit = $derived(motion.lit ? (fxLive ? litAt(held, now - releasedAt) : (held ? 1 : 0)) : 0);

  // A clock only while the Demo runs (a few times a step) or the light fades after a hand.
  let timer = 0;
  let raf = 0;
  function wake() {
    if (typeof window === 'undefined') return;
    if (demoOn && !timer) {
      const step = () => { now = nowMs(); timer = setTimeout(step, 200); };
      step();
    }
    if (!raf && typeof requestAnimationFrame !== 'undefined') {
      const frame = () => {
        raf = 0;
        now = nowMs();
        if (!held && releasedAt >= 0 && now - releasedAt < LIT_FADE_MS + 40) raf = requestAnimationFrame(frame);
      };
      raf = requestAnimationFrame(frame);
    }
  }
  $effect(() => {
    void demoOn;
    untrack(() => {
      if (!demoOn && timer) { clearTimeout(timer); timer = 0; }
      wake();
    });
  });
  onDestroy(() => {
    if (timer) clearTimeout(timer);
    if (raf && typeof cancelAnimationFrame !== 'undefined') cancelAnimationFrame(raf);
  });

  let w = $derived(Math.max(1, width));
  let h = $derived(Math.max(1, height));
  let rx = $derived(Math.max(0, Math.min(Number(radius) || 0, w / 2, h / 2)));
</script>

<!-- data-frame-*: what a check reads; none changes every frame. -->
<div class="frm" class:frm-moves={fxLive} bind:this={host} aria-hidden="true" data-frame-demo={motion.demo} data-frame-playing={playing ? '1' : '0'} data-frame-spot={spot} style="--frm-accent: {accent}; border-radius: {rx}px;">
  {#if motion.glow}
    <div class="frm-glow" style="border-radius: {rx}px;"></div>
  {/if}
  {#if lit > 0}
    <div class="frm-lit" style="border-radius: {rx}px; opacity: {lit.toFixed(3)};"></div>
  {/if}
  {#if motion.trace || motion.brackets}
    <svg class="frm-svg" viewBox={`0 0 ${w} ${h}`} width={w} height={h}>
      {#if motion.trace}
        <!-- A wider, fainter copy under the light: a halo without a filter, which WebKitGTK would run again on
             every frame the light moves (CLAUDE.md, "a filter is slow there"). -->
        <rect class="frm-trace frm-halo" x="1" y="1" width={w - 2} height={h - 2} rx={Math.max(0, rx - 1)} fill="none" stroke="var(--frm-accent)" stroke-width="8" stroke-linecap="round" pathLength="1" stroke-dasharray="0.12 0.88" />
        <rect class="frm-trace" x="1" y="1" width={w - 2} height={h - 2} rx={Math.max(0, rx - 1)} fill="none" stroke="var(--frm-accent)" stroke-width="3" stroke-linecap="round" pathLength="1" stroke-dasharray="0.12 0.88" />
      {/if}
      {#if motion.brackets}
        {#each bracketPaths(w, h) as d, i (i)}
          <path class="frm-bracket" d={d} fill="none" stroke="var(--frm-accent)" stroke-width="2.5" stroke-linecap="round" stroke-linejoin="round" pathLength="1" stroke-dasharray="1" style="animation-delay: {(0.1 + i * 0.08).toFixed(2)}s;" />
        {/each}
      {/if}
    </svg>
  {/if}
  {#if ring}
    <div class="frm-spot" style="left: {(ring.x - 4).toFixed(1)}px; top: {(ring.y - 4).toFixed(1)}px; width: {(ring.w + 8).toFixed(1)}px; height: {(ring.h + 8).toFixed(1)}px;"></div>
  {/if}
</div>

<style>
  .frm { position: absolute; inset: 0; pointer-events: none; z-index: 14; }
  .frm-svg { position: absolute; inset: 0; overflow: visible; }
  .frm-trace { opacity: 0; }
  .frm-moves .frm-trace { opacity: 0.95; animation: frm-trace 3.2s linear infinite; }
  .frm-moves .frm-halo { opacity: 0.28; }
  @keyframes frm-trace { from { stroke-dashoffset: 1; } to { stroke-dashoffset: 0; } }
  /* Whole under reduced motion; drawn in from each corner where motion is allowed. */
  .frm-bracket { stroke-dashoffset: 0; }
  .frm-moves .frm-bracket { animation: frm-bracket 0.9s cubic-bezier(0.4, 0, 0.2, 1) both; }
  @keyframes frm-bracket { from { stroke-dashoffset: 1; } to { stroke-dashoffset: 0; } }
  .frm-glow { position: absolute; inset: 0; box-shadow: 0 0 14px var(--frm-accent), inset 0 0 8px var(--frm-accent); opacity: 0.4; }
  .frm-moves .frm-glow { animation: frm-glow 2.6s ease-in-out infinite; }
  @keyframes frm-glow { 0%, 100% { opacity: 0.2; } 50% { opacity: 0.75; } }
  .frm-lit { position: absolute; inset: 0; border: 2px solid var(--frm-accent); box-shadow: 0 0 12px var(--frm-accent); box-sizing: border-box; }
  .frm-spot { position: absolute; border-radius: 8px; border: 2px solid var(--frm-accent); box-shadow: 0 0 10px var(--frm-accent); box-sizing: border-box; }
  .frm-moves .frm-spot { transition: left 420ms cubic-bezier(0.3, 0.7, 0.2, 1), top 420ms cubic-bezier(0.3, 0.7, 0.2, 1), width 420ms cubic-bezier(0.3, 0.7, 0.2, 1), height 420ms cubic-bezier(0.3, 0.7, 0.2, 1); }
</style>
