<script>
  // One panel surface, edit or preview, whose panel and zoom can change while it is mounted: what
  // PanelSolidLayer does on a change (a zoom keeps its bitmap until a denser one is ready, a new
  // colour drops it at once) only happens on a surface that stays. See panelMaterial.entry.js.
  import PanelSurface from '../src/CE_Application/editor/PanelSurface.svelte';
  import PanelPreviewSurface from '../src/CE_Application/editor/PanelPreviewSurface.svelte';
  import { buildSolidStyle } from '../src/CE_Application/utils/backgroundCSS.js';

  let { initial } = $props();
  let view = $state({ ...initial });
  export function update(patch) { view = { ...view, ...patch }; }

  let bgLayers = $derived({ solid: buildSolidStyle(view.panel) });
</script>

{#if view.mode === 'edit'}
  <PanelSurface panel={view.panel} scale={view.scale} {bgLayers} gridStyle=""
    marquee={{ isActive: false }} marqueeRect={{ x: 0, y: 0, w: 0, h: 0 }} />
{:else}
  <PanelPreviewSurface panel={view.panel} scale={view.scale} {bgLayers} gridStyle="" />
{/if}
