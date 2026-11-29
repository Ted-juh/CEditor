/**
 * materialRasterSlot.svelte.js — the rasters a mounted component shows, kept to what it looks like.
 *
 * PanelSolidLayer (a panel's finished colour) and EffectSurfaceActive (a background's light maps)
 * both draw a material once into bitmaps (utils/materialRaster.js) and need the same bookkeeping:
 *
 *   - What the result LOOKS like (material, lamp, size, colour) and how DENSELY it is on screen
 *     (zoom, display) are kept apart. A new look makes the rasters on screen wrong, and they go at
 *     once: the live filter draws until new ones are ready. A new density leaves them the right
 *     picture a little soft or a little wasteful, and they stay until their replacements are ready,
 *     after the zoom has settled: a zoom never flashes back to the slow filter.
 *   - A component with no box (mounted hidden) rasters nothing until it has one.
 *   - Each raster shown holds one acquire, released when another replaces it or on unmount; one let
 *     go of before it finished drawing is released when it does.
 *
 * Called during a component's initialisation, so its effects belong to that component.
 */
import { untrack } from 'svelte';
import { acquireMaterialRaster, materialRasterEnabled, releaseMaterialRaster } from './materialRaster.js';

// The display's density, for every slot: one listener, not one per lit surface.
let displayRatio = $state(globalThis.devicePixelRatio || 1);
if (typeof window !== 'undefined') {
  window.addEventListener('resize', () => { displayRatio = window.devicePixelRatio || 1; });
}
/** devicePixelRatio, as state: read it in an effect to follow a move to another display. */
export function displayDensity() { return displayRatio; }

// Whether an element has a box, for every slot: one ResizeObserver, not one per lit surface.
const boxWatchers = new Map();
let boxObserver = null;
function watchBox(element, onChange) {
  if (typeof ResizeObserver !== 'function') { onChange(true); return () => {}; }
  boxObserver ??= new ResizeObserver((entries) => {
    for (const entry of entries) boxWatchers.get(entry.target)?.(entry.contentRect.width > 0 && entry.contentRect.height > 0);
  });
  boxWatchers.set(element, onChange);
  boxObserver.observe(element);
  return () => { boxWatchers.delete(element); boxObserver.unobserve(element); };
}

/**
 * Options, all getters:
 *   look()     what the result looks like, at any density, as a string; null when nothing is to be
 *              rastered (no material, or one this surface cannot raster)
 *   node()     the element measured and drawn for; null until bound
 *   density()  read for its dependencies only: the zoom and display, whose change asks for rasters
 *              at a new density
 *   specs(el)  the raster specs, read from the page when the work runs; null when there is
 *              nothing to draw
 *
 * Returns `{ urls }`: the rasters' URLs, in the order of their specs, while they are of the current
 * look; otherwise null, and the caller draws the live filter.
 */
export function materialRasterSlot({ look, node, density, specs }) {
  let shown = $state(null);   // { keys, look, urls }
  let hasBox = $state(false);

  function show(next) {
    const previous = untrack(() => shown);
    if (previous === next) return;
    shown = next;
    if (previous) previous.keys.forEach(releaseMaterialRaster);
  }

  // Watched only while there is something to raster: most surfaces that mount a slot never have.
  let wanted = $derived(look() != null);
  $effect(() => {
    const element = node();
    if (!element || !wanted) return undefined;
    return watchBox(element, (has) => { hasBox = has; });
  });

  $effect(() => {
    const wanted = look();
    density();
    const element = node();
    if (!wanted || !element || !materialRasterEnabled()) {
      show(null);
      return undefined;
    }
    // Hidden: nothing to measure, and nothing on screen to be slow. Keep whatever is shown.
    if (!hasBox) return undefined;
    let cancelled = false;
    // A new look now: the live filter is drawing meanwhile. A new density once the zoom settles.
    const delay = untrack(() => shown)?.look === wanted ? 250 : 0;
    const timer = setTimeout(() => {
      // Read when it runs: the filter and the surface are the page's by then.
      const list = specs(element);
      if (!list?.length || cancelled) return;
      const held = list.map((spec) => acquireMaterialRaster(spec));
      const keys = held.map((h) => h.key);
      const current = untrack(() => shown);
      if (current && keys.length === current.keys.length && keys.every((key, i) => key === current.keys[i])) {
        keys.forEach(releaseMaterialRaster);
        // The same pixels under a new look (only the layer's opacity changed, say): show them.
        if (current.look !== wanted) shown = { ...current, look: wanted };
        return;
      }
      Promise.all(held.map((h) => h.promise)).then((urls) => {
        if (cancelled || urls.some((url) => !url)) keys.forEach(releaseMaterialRaster);
        else show({ keys, look: wanted, urls });
      });
    }, delay);
    return () => {
      cancelled = true;
      clearTimeout(timer);
    };
  });

  // Unmounted: give back the ones shown.
  $effect(() => () => show(null));

  return {
    get urls() {
      const current = shown;
      return current && current.look === look() ? current.urls : null;
    },
  };
}
