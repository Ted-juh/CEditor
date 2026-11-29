<script>
  /**
   * The panel's solid colour, finished in its material: one `.bg-layer` of PanelSurface and
   * PanelPreviewSurface, the same on both.
   *
   * The finish is a lit SVG filter (MaterialFilter.svelte). It is drawn ONCE into a bitmap
   * (utils/materialRaster.js says why, with the numbers) and the layer paints that, so something
   * moving on the panel repaints a picture rather than re-running noise and two lights beneath
   * itself every frame. Until the bitmap is ready, and wherever one cannot be made, the live filter
   * draws: the same pixels, only slower. utils/materialRasterSlot.svelte.js keeps the bitmap to
   * what the finish looks like (a new colour drops it at once, a zoom keeps it until a denser one
   * is ready).
   */
  import MaterialFilter from '../../CE_Panel/components/MaterialFilter.svelte';
  import { materialActive, materialPrimitives } from '../utils/materialFilter.js';
  import { materialRasterSpec } from '../utils/materialRaster.js';
  import { displayDensity, materialRasterSlot } from '../utils/materialRasterSlot.svelte.js';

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
  const raster = materialRasterSlot({
    look: () => look,
    node: () => layer,
    density: () => [scale, displayDensity()],
    specs: (node) => {
      const spec = materialRasterSpec(node, filterId);
      return spec ? [spec] : null;
    },
  });

  let url = $derived(lit ? raster.urls?.[0] ?? null : null);
  let liveStyle = $derived(lit ? `${layerStyle} filter: url(#${filterId});` : layerStyle);
  let style = $derived(url
    ? `${layerStyle} background-image: url("${url}"); background-size: 100% 100%; background-repeat: no-repeat;`
    : liveStyle);
</script>

{#if lit}
  <MaterialFilter id={filterId} {material} {lamp} />
{/if}
<!-- data-picture-style: a picture is drawn at its own scale, so its copy of this layer takes the
     live filter rather than a bitmap made for the screen (utils/domPicture.js). -->
<div
  class="bg-layer"
  bind:this={layer}
  {style}
  data-material-raster={url ? '' : undefined}
  data-picture-style={url ? liveStyle : undefined}
></div>

<style>
  .bg-layer {
    position: absolute;
    inset: 0;
    pointer-events: none;
    z-index: 0;
  }
</style>
