<!--
  TabMotion.svelte — the Tab container's motion, drawn over the strip and the page (docs/design/
  component-presets.md, The Tab container; the numbers are utils/tabMotion.js): a bar sliding to the tab
  showing, the new tab flashing and a ring spreading from it, the page coming in from the side it went or
  fading in, its name thrown up over it, a dot per page along its foot.

  In Preview and the exported plug-in only (CanvasControl mounts it when the container is live), and the
  Demo in Preview only (`demoAllowed`), never in a plug-in. Under reduced motion nothing moves: the bar and
  the dots still say which page shows, and jump to it; nothing flashes, spreads, slides or is thrown.

  The Demo hands its page to CanvasControl (`demoIndex`), which draws the container as on that page (its
  tab, and the children on it) from a copy, so nothing is sent: the session is never written. A hand on the
  container takes it over; two seconds after it lets go, or after the page it chose, it carries on from
  there. The page's children come in by an animation on the layer that holds them (Web Animations), so
  nothing is drawn twice and no child is mounted again for it.
-->
<script>
  import { onDestroy, untrack } from 'svelte';
  import { tabGeometry, tabRect } from '../utils/tabContainerLayout.js';
  import {
    flashAt, rippleAt, thrownAt, pageDirection, slideFrom, indicatorRect, tourPage, demoPlays,
    FLASH_MS, RIPPLE_MS, PAGE_MS, THROW_MS, TOUR_MS,
  } from '../utils/tabMotion.js';

  let {
    motion,
    control = null,         // the container as drawn (on the Demo's page while it plays)
    width = 0,
    height = 0,
    pages = [],
    realIndex = 0,          // the page the container is on: what a hand or a binding chose
    drawnIndex = 0,         // the page drawn: the Demo's, or the real one
    fxLive = false,
    demoAllowed = false,
    accent = 'currentColor',
    ink = 'currentColor',      // the active tab's lettering
    chip = 'rgba(0,0,0,0.6)',  // the active tab's colour: the name is drawn as a tab is, so it reads as one
    demoIndex = $bindable(null),
  } = $props();

  const nowMs = () => (typeof performance !== 'undefined' ? performance.now() : Date.now());
  let now = $state(nowMs());
  let releasedAt = $state(-1);
  let held = $state(false);
  let host = $state(null);

  // A hand anywhere on the container (a tab, or a control on the page) holds the Demo; letting go starts
  // the two seconds again. Listened for on the window, so a press that something inside stops still counts.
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
  // A page chosen another way (a binding, a script) holds it too.
  let lastReal = null;
  $effect(() => {
    const r = realIndex;
    untrack(() => { if (lastReal !== null && r !== lastReal) releasedAt = nowMs(); lastReal = r; });
  });

  let count = $derived(Math.max(1, pages.length));
  let demoOn = $derived(fxLive && demoAllowed && motion.demo !== 'off' && count > 1);
  let playing = $derived(demoOn && demoPlays(now, releasedAt, held));
  let demoSince = $state(nowMs());
  let from = $state(0);
  let wasPlaying = false;
  $effect(() => {
    const on = playing;
    untrack(() => {
      if (on && !wasPlaying) { from = realIndex; demoSince = nowMs(); }
      wasPlaying = on;
    });
  });
  let said = $derived(playing ? tourPage(now - demoSince, from, count) : null);
  $effect(() => {
    const s = said;
    untrack(() => { if (demoIndex !== s) demoIndex = s; });
  });
  onDestroy(() => { demoIndex = null; });

  // A page change, as drawn: when, which way, from which page. The marks (the bar, the flash, the ring, the
  // name, the dots) follow the page once it has been DRAWN, two frames on (`shown`): a change mounts the new
  // page's controls, which in WebKitGTK can hold a frame for half a second, and a glide, a flash or a fade
  // started before it would be over by the time anything was painted. The page's entrance is made at once,
  // paused on its first frame, so the new page is never seen in its place before it comes in.
  let changedAt = $state(-1);
  let dir = $state(0);
  let shown = $state(untrack(() => drawnIndex));   // where it starts; the effect below moves it
  let lastDrawn = null;
  let pending = 0;
  let geom = $derived(tabGeometry(width, height, control));
  const afterPaint = (fn) => {
    if (typeof requestAnimationFrame === 'undefined') { fn(); return 0; }
    return requestAnimationFrame(() => { pending = requestAnimationFrame(fn); });
  };
  $effect(() => {
    const d = drawnIndex;
    untrack(() => {
      if (lastDrawn !== null && d !== lastDrawn && fxLive) {
        dir = pageDirection(lastDrawn, d);
        const entrance = comeIn(dir);
        if (pending) cancelAnimationFrame(pending);
        pending = afterPaint(() => { pending = 0; shown = d; changedAt = nowMs(); entrance?.play(); });
      } else {
        shown = d;
      }
      lastDrawn = d;
    });
  });
  onDestroy(() => { if (pending && typeof cancelAnimationFrame !== 'undefined') cancelAnimationFrame(pending); });

  // The page comes in: the layer holding its children, moved from the side it went and faded up. On that
  // layer, not on a copy: the children are the page. Made paused, held on its first frame (`fill`), and
  // played once the page has been drawn.
  function comeIn(way) {
    if (!(motion.pageSlide || motion.pageFade)) return null;
    const root = host?.closest('.canvas-control');
    const layer = root?.querySelector(':scope > .children-clip > .children-origin');
    if (!layer?.animate) return null;
    for (const old of layer.getAnimations?.() ?? []) old.cancel();
    const at = motion.pageSlide ? slideFrom(way, geom.vertical, geom.page.w, geom.page.h) : { x: 0, y: 0 };
    const entrance = layer.animate([
      { transform: `translate(${at.x}px, ${at.y}px)`, opacity: motion.pageFade ? 0 : 1 },
      { transform: 'translate(0px, 0px)', opacity: 1 },
    ], { duration: PAGE_MS, easing: 'cubic-bezier(0.2, 0.7, 0.2, 1)', fill: 'backwards' });
    entrance.pause();
    return entrance;
  }

  let tab = $derived(tabRect(geom, shown, count));
  let bar = $derived(indicatorRect(tab, geom.edge));
  let flash = $derived(motion.tabFlash && fxLive ? flashAt(now - changedAt) : 0);
  let ring = $derived(motion.tabRipple && fxLive ? rippleAt(now - changedAt) : null);
  let thrown = $derived(motion.nameThrown && fxLive ? thrownAt(now - changedAt) : null);
  let name = $derived(String(pages[shown]?.label ?? `Page ${shown + 1}`));
  let strip = $derived(control?._children?.TabContainer?.showStrip !== false);

  let moving = $derived(demoOn || (changedAt >= 0 && now - changedAt < Math.max(FLASH_MS, RIPPLE_MS, PAGE_MS, THROW_MS) + 40));
  let raf = 0;
  let timer = 0;
  function frame() {
    raf = 0;
    now = nowMs();
    schedule();
  }
  // Every frame while something is changing; while the Demo only waits for its next page, four times a page.
  function schedule() {
    if (raf || timer) return;
    const busy = changedAt >= 0 && now - changedAt < Math.max(FLASH_MS, RIPPLE_MS, PAGE_MS, THROW_MS) + 40;
    if (busy && typeof requestAnimationFrame !== 'undefined') raf = requestAnimationFrame(frame);
    else if (moving) timer = setTimeout(() => { timer = 0; now = nowMs(); schedule(); }, TOUR_MS / 6);
  }
  $effect(() => {
    void changedAt; void releasedAt; void held; void demoOn;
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

<!-- data-tab-*: what a check reads; none changes every frame. -->
<div class="tbm" class:tbm-glides={fxLive} bind:this={host} aria-hidden="true" data-tab-demo={motion.demo} data-tab-playing={playing ? '1' : '0'} data-tab-page={drawnIndex} data-tab-shown={shown} style="--tbm-accent: {accent}; --tbm-ink: {ink}; --tbm-chip: {chip};">
  {#if strip && motion.indicator && !geom.cycleButton}
    <div class="tbm-indicator" style="left: {bar.x.toFixed(1)}px; top: {bar.y.toFixed(1)}px; width: {bar.w.toFixed(1)}px; height: {bar.h.toFixed(1)}px;"></div>
  {/if}
  {#if strip && flash > 0}
    <div class="tbm-flash" style="left: {tab.x + 1}px; top: {tab.y + 1}px; width: {Math.max(1, tab.w - 2)}px; height: {Math.max(1, tab.h - 2)}px; opacity: {(flash * 0.6).toFixed(3)};"></div>
  {/if}
  {#if strip && ring}
    <div class="tbm-ring" style="left: {(tab.x + 1 - ring.grow).toFixed(1)}px; top: {(tab.y + 1 - ring.grow).toFixed(1)}px; width: {(Math.max(1, tab.w - 2) + ring.grow * 2).toFixed(1)}px; height: {(Math.max(1, tab.h - 2) + ring.grow * 2).toFixed(1)}px; opacity: {ring.a.toFixed(3)};"></div>
  {/if}
  {#if thrown}
    <div class="tbm-name" style="left: {(geom.page.x + geom.page.w / 2).toFixed(1)}px; top: {(geom.page.y + geom.page.h / 2 + thrown.dy).toFixed(1)}px; opacity: {thrown.a.toFixed(3)};">{name}</div>
  {/if}
  {#if motion.pageDots && count > 1}
    <div class="tbm-dots" style="left: {geom.page.x}px; width: {geom.page.w}px; top: {(geom.page.y + geom.page.h - 12).toFixed(1)}px;">
      {#each pages as page, i (page.id ?? i)}
        <span class="tbm-dot" class:tbm-dot-on={i === shown}></span>
      {/each}
    </div>
  {/if}
</div>

<style>
  .tbm { position: absolute; inset: 0; pointer-events: none; z-index: 14; }
  .tbm-indicator { position: absolute; border-radius: 2px; background: var(--tbm-accent); box-shadow: 0 0 6px var(--tbm-accent); }
  /* The bar glides to the tab only where motion is allowed; under reduced motion it jumps there. */
  .tbm-glides .tbm-indicator { transition: left 300ms cubic-bezier(0.3, 0.7, 0.2, 1), top 300ms cubic-bezier(0.3, 0.7, 0.2, 1), width 300ms cubic-bezier(0.3, 0.7, 0.2, 1), height 300ms cubic-bezier(0.3, 0.7, 0.2, 1); }
  .tbm-flash { position: absolute; border-radius: 3px; background: var(--tbm-accent); }
  .tbm-ring { position: absolute; border-radius: 6px; border: 2px solid var(--tbm-accent); box-sizing: border-box; }
  .tbm-name {
    position: absolute;
    transform: translate(-50%, -50%);
    padding: 3px 9px;
    border-radius: 10px;
    background: var(--tbm-chip);
    box-shadow: 0 2px 8px rgba(0, 0, 0, 0.35);
    color: var(--tbm-ink);
    font: 700 12px/1.2 'Inter', system-ui, sans-serif;
    letter-spacing: 0.06em;
    white-space: nowrap;
  }
  .tbm-dots { position: absolute; height: 6px; display: flex; justify-content: center; align-items: center; gap: 5px; }
  .tbm-dot { display: block; width: 6px; height: 6px; border-radius: 3px; background: color-mix(in srgb, var(--tbm-ink) 35%, transparent); }
  .tbm-dot-on { width: 16px; background: var(--tbm-accent); }
  .tbm-glides .tbm-dot { transition: width 260ms ease, background-color 260ms ease; }
</style>
