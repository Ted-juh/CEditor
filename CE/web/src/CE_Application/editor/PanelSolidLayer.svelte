<script>
  /**
   * The panel's solid colour, finished in its material: one `.bg-layer` of PanelSurface and
   * PanelPreviewSurface, the same on both.
   *
   * The finish is a lit SVG filter (MaterialFilter.svelte). It is drawn ONCE into a bitmap
   * (utils/materialRaster.js says why, with the numbers) and the layer paints that, so something
   * moving on the panel repaints a picture rather than re-running noise and two lights beneath
   * itself every frame. Until the bitmap is ready, and wherever one cannot be made, the live filter
   * draws: the same pixels, only slower.
   *
   * What the finish looks like (material, lamp, size, colour) and how densely it is on screen (zoom,
   * display) are kept apart. When the look changes, the bitmap on screen is wrong and goes at once.
   * When only the density does, it is the right picture a little soft or a little wasteful, and
   * stays until its replacement is ready: a zoom never flashes back to the slow filter.
   */
  import { untrack } from 'svelte';
  import MaterialFilter from '../../CE_Panel/components/MaterialFilter.svelte';
  import { materialActive, materialPrimitives } from '../utils/materialFilter.js';
  import {
    acquireMaterialRaster, materialRasterEnabled, materialRasterSpec, releaseMaterialRaster,
  } from '../utils/materialRaster.js';

  let {
    layerStyle = '',   // the solid layer's CSS (utils/backgroundCSS.js buildSolidStyle)
    material = null,   // the panel's Material node, or null
    lamp = null,       // the panel's control set's lamp
    width = 0,
    height = 0,
    scale = 1,         // the surface's zoom: a change asks for a raster at the new density
  } = $props();

  const uid = $props.id();
  const filterId = `panel-material-${uid}`;
  let lit = $derived(materialActive(material));
  let look = $derived(lit ? JSON.stringify([materialPrimitives(material, lamp), width, height, layerStyle]) : null);

  let layer = $state(null);
  let raster = $state(null);        // { key, look, url }: the bitmap the layer paints
  let devicePixelRatio = $state(globalThis.devicePixelRatio || 1);
  // Whether the layer has a box at all: a surface mounted hidden is rastered once it is shown.
  let hasBox = $state(false);

  function observeBox(node) {
    if (typeof ResizeObserver !== 'function') { hasBox = true; return {}; }
    const observer = new ResizeObserver(([entry]) => {
      hasBox = entry.contentRect.width > 0 && entry.contentRect.height > 0;
    });
    observer.observe(node);
    return { destroy() { observer.disconnect(); } };
  }

  // Each raster shown holds one acquire; it is released when another replaces it.
  function show(next) {
    const previous = untrack(() => raster);
    if (previous === next) return;
    raster = next;
    if (previous) releaseMaterialRaster(previous.key);
  }

  $effect(() => {
    const wanted = look;
    void scale;
    void devicePixelRatio;
    const node = layer;
    if (!wanted || !node || !materialRasterEnabled()) {
      show(null);
      return;
    }
    // Hidden: nothing to measure, and nothing on screen to be slow. Keep whatever is shown.
    if (!hasBox) return;
    let cancelled = false;
    // A new look now: the live filter is drawing meanwhile. A new density once the zoom settles.
    const delay = untrack(() => raster)?.look === wanted ? 250 : 0;
    const timer = setTimeout(() => {
      // Read when it runs: the filter and the layer's colour are the DOM's by then.
      const spec = materialRasterSpec(node, filterId);
      if (!spec || cancelled) return;
      const { key, promise } = acquireMaterialRaster(spec);
      const current = untrack(() => raster);
      if (key === current?.key) {
        releaseMaterialRaster(key);
        // The same pixels under a new look: only the layer's opacity changed, say. Show them.
        if (current.look !== wanted) raster = { ...current, look: wanted };
        return;
      }
      promise.then((url) => {
        if (cancelled || !url) releaseMaterialRaster(key);
        else show({ key, look: wanted, url });
      });
    }, delay);
    return () => {
      cancelled = true;
      clearTimeout(timer);
    };
  });

  // Unmounted: give back the one shown.
  $effect(() => () => show(null));

  let rastered = $derived(lit && raster != null && raster.look === look);
  let liveStyle = $derived(lit ? `${layerStyle} filter: url(#${filterId});` : layerStyle);
  let style = $derived(rastered
    ? `${layerStyle} background-image: url("${raster.url}"); background-size: 100% 100%; background-repeat: no-repeat;`
    : liveStyle);
</script>

<svelte:window onresize={() => { devicePixelRatio = globalThis.devicePixelRatio || 1; }} />

{#if lit}
  <MaterialFilter id={filterId} {material} {lamp} />
{/if}
<!-- data-picture-style: a picture is drawn at its own scale, so its copy of this layer takes the
     live filter rather than a bitmap made for the screen (utils/domPicture.js). -->
<div
  class="bg-layer"
  bind:this={layer}
  use:observeBox
  {style}
  data-material-raster={rastered ? '' : undefined}
  data-picture-style={rastered ? liveStyle : undefined}
></div>

<style>
  .bg-layer {
    position: absolute;
    inset: 0;
    pointer-events: none;
    z-index: 0;
  }
</style>
