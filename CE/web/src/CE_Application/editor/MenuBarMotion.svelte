<!--
  MenuBarMotion.svelte — the Menu Bar's motion, drawn over the bar (docs/design/component-presets.md, The
  Menu Bar; the numbers are utils/menuBarMotion.js): a line sliding along the bar to the title lit, the title
  whose menu opens flashing, and a ring spreading from it.

  In Preview and the exported plug-in only (CanvasControl mounts it when the bar is live), and the Demo in
  Preview only (`demoAllowed`), never in a plug-in. Under reduced motion nothing moves: the line still says
  which title is lit, and jumps to it; nothing flashes or spreads, and the Demo does not play.

  The titles are laid out by the browser (MenuBarRenderer.svelte), so where one is is asked of the page, by
  its `data-menubar-item`, as the surface asks where to open its menu.

  The Demo hands its title to CanvasControl (`demoLit`), which draws the bar with that title lit, as if its
  menu had opened: nothing opens and nothing runs. A hand on the bar takes it over, as does a title lit any
  other way (the pointer over it, the keys on it, its menu open); two seconds after, it carries on.
-->
<script>
  import { onDestroy, untrack } from 'svelte';
  import { flashAt, rippleAt, lineUnder, tourTitle, demoPlays, FLASH_MS, RIPPLE_MS, TOUR_MS } from '../utils/menuBarMotion.js';

  let {
    motion,
    width = 0,
    height = 0,
    open = '',              // the title whose menu is open
    lit = '',               // the title the pointer or the keys are on
    titleIds = [],          // the titles the Demo may light: those that can be picked
    fxLive = false,
    demoAllowed = false,
    accent = 'currentColor',
    demoLit = $bindable(null),
  } = $props();

  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : Date.now());
  let now = $state(nowMs());
  let releasedAt = $state(-1);
  let held = $state(false);
  let host = $state(null);

  // A hand anywhere on the bar holds the Demo; letting go starts the two seconds again.
  $effect(() => {
    if (!host || typeof window === 'undefined') return;
    const root = host.closest('.canvas-control') ?? host.parentElement;
    const down = (e) => { if (root?.contains(e.target)) held = true; };
    const up = () => { if (held) { held = false; releasedAt = nowMs(); } };
    window.addEventListener('pointerdown', down, true);
    window.addEventListener('pointerup', up, true);
    window.addEventListener('pointercancel', up, true);
    return () => {
      window.removeEventListener('pointerdown', down, true);
      window.removeEventListener('pointerup', up, true);
      window.removeEventListener('pointercancel', up, true);
    };
  });
  // So does a title lit another way: the pointer over the bar, the keys on it, a menu open.
  let real = $derived(open || lit || '');
  let wasReal = '';
  $effect(() => {
    const r = real;
    untrack(() => { if (wasReal && !r) releasedAt = nowMs(); wasReal = r; });
  });

  let demoOn = $derived(fxLive && demoAllowed && motion.demo !== 'off' && titleIds.length > 1);
  let playing = $derived(demoOn && !real && demoPlays(now, releasedAt, held));
  let demoSince = $state(nowMs());
  let wasPlaying = false;
  $effect(() => {
    const on = playing;
    untrack(() => {
      if (on && !wasPlaying) demoSince = nowMs();
      wasPlaying = on;
    });
  });
  // Of those, the ones the bar shows: a title past its end, under "»", is not lit by the Demo.
  let present = $state([]);
  function refreshPresent() {
    const root = host?.closest('.canvas-control');
    if (!root) return;
    const shown = new Set(Array.from(root.querySelectorAll('[data-menubar-item]'), (el) => el.getAttribute('data-menubar-item')));
    const next = titleIds.filter((id) => shown.has(id));
    if (next.length !== present.length || next.some((id, i) => id !== present[i])) present = next;
  }
  $effect(() => { void titleIds; void host; void width; untrack(refreshPresent); });
  let said = $derived(playing ? (tourTitle(now - demoSince, present.length ? present : titleIds) || null) : null);
  $effect(() => {
    const s = said;
    untrack(() => { if (demoLit !== s) demoLit = s; });
  });
  onDestroy(() => { demoLit = null; });

  // The title lit, and the one that has just "opened": a menu opening, or the Demo moving on.
  let which = $derived(said ?? real);
  let arrived = $derived(said ?? open ?? '');

  /** Where title `id` is, in the bar's own pixels (the canvas may be scaled), or null. */
  function rectOf(id) {
    if (!id || !host) return null;
    const root = host.closest('.canvas-control');
    const el = root?.querySelector(`[data-menubar-item="${CSS.escape(id)}"]`);
    if (!el) return null;
    const h = host.getBoundingClientRect();
    const b = el.getBoundingClientRect();
    const k = width > 0 && h.width > 0 ? h.width / width : 1;
    return { x: (b.left - h.left) / k, y: (b.top - h.top) / k, w: b.width / k, h: b.height / k };
  }

  // The line: under the title lit, where it stays (fading) when none is, so it slides from there next time.
  let lineRect = $state(null);
  let fontsIn = $state(0);
  $effect(() => {
    if (typeof document === 'undefined' || !document.fonts?.ready) return;
    let gone = false;
    document.fonts.ready.then(() => { if (!gone) fontsIn += 1; });
    return () => { gone = true; };
  });
  $effect(() => {
    const id = which;
    void width; void height; void host; void fontsIn;
    untrack(() => {
      const at = id ? rectOf(id) : null;
      if (at) lineRect = lineUnder(at);
    });
  });

  // A flash and a ring from the title that has just opened, measured as it does.
  let changedAt = $state(-1);
  let flashRect = $state(null);
  let lastArrived = '';
  $effect(() => {
    const id = arrived;
    untrack(() => {
      if (id && id !== lastArrived && fxLive) {
        const at = rectOf(id);
        if (at) { flashRect = at; changedAt = nowMs(); }
      }
      lastArrived = id;
    });
  });
  let flash = $derived(motion.titleFlash && fxLive && flashRect ? flashAt(now - changedAt, FLASH_MS) : 0);
  let ring = $derived(motion.titleRipple && fxLive && flashRect ? rippleAt(now - changedAt, RIPPLE_MS) : null);

  const busyFor = Math.max(FLASH_MS, RIPPLE_MS) + 40;
  let raf = 0;
  let timer = 0;
  function frame() {
    raf = 0;
    now = nowMs();
    schedule();
  }
  // Every frame while a flash or a ring plays; while the Demo only waits for its next title, four times a title.
  function schedule() {
    if (raf || timer) return;
    const busy = changedAt >= 0 && now - changedAt < busyFor;
    if (busy && typeof requestAnimationFrame !== 'undefined') raf = requestAnimationFrame(frame);
    else if (demoOn) timer = setTimeout(() => { timer = 0; refreshPresent(); now = nowMs(); schedule(); }, TOUR_MS / 4);
  }
  $effect(() => {
    void changedAt; void releasedAt; void held; void demoOn; void real;
    untrack(() => {
      if (raf && typeof cancelAnimationFrame !== 'undefined') { cancelAnimationFrame(raf); raf = 0; }
      if (timer) { clearTimeout(timer); timer = 0; }
      now = nowMs();
      schedule();
    });
  });
  onDestroy(() => {
    if (raf && typeof cancelAnimationFrame !== 'undefined') cancelAnimationFrame(raf);
    if (timer) clearTimeout(timer);
  });
</script>

<!-- data-menubar-*: what a check reads; none changes every frame. -->
<div class="mbm" class:mbm-glides={fxLive} bind:this={host} aria-hidden="true" data-menubar-demo={motion.demo} data-menubar-playing={playing ? '1' : '0'} data-menubar-shown={which} style="--mbm-accent: {accent};">
  {#if motion.indicator && lineRect}
    <div class="mbm-line" class:mbm-line-off={!which} style="left: {lineRect.x.toFixed(1)}px; top: {lineRect.y.toFixed(1)}px; width: {lineRect.w.toFixed(1)}px; height: {lineRect.h.toFixed(1)}px;"></div>
  {/if}
  {#if flash > 0}
    <div class="mbm-flash" style="left: {flashRect.x.toFixed(1)}px; top: {flashRect.y.toFixed(1)}px; width: {flashRect.w.toFixed(1)}px; height: {flashRect.h.toFixed(1)}px; opacity: {(flash * 0.55).toFixed(3)};"></div>
  {/if}
  {#if ring}
    <div class="mbm-ring" style="left: {(flashRect.x - ring.grow).toFixed(1)}px; top: {(flashRect.y - ring.grow * 0.5).toFixed(1)}px; width: {(flashRect.w + ring.grow * 2).toFixed(1)}px; height: {(flashRect.h + ring.grow).toFixed(1)}px; opacity: {ring.a.toFixed(3)};"></div>
  {/if}
</div>

<style>
  .mbm { position: absolute; inset: 0; pointer-events: none; z-index: 14; }
  .mbm-line { position: absolute; border-radius: 1px; background: var(--mbm-accent); box-shadow: 0 0 5px var(--mbm-accent); }
  .mbm-line-off { opacity: 0; }
  /* The line glides to the title only where motion is allowed; under reduced motion it jumps there. */
  .mbm-glides .mbm-line { transition: left 220ms cubic-bezier(0.3, 0.7, 0.2, 1), width 220ms cubic-bezier(0.3, 0.7, 0.2, 1), opacity 180ms ease; }
  .mbm-flash { position: absolute; border-radius: 3px; background: color-mix(in srgb, var(--mbm-accent) 45%, white); }
  .mbm-ring { position: absolute; border-radius: 6px; border: 2px solid var(--mbm-accent); box-sizing: border-box; }
</style>
