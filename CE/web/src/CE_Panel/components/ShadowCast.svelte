<script>
  /**
   * A surface's shadows and bevel, cast from a still silhouette of what it wraps (utils/shadowCast.js)
   * rather than filtering it: the outer paints under `children`, the inner ones and the bevel over
   * them, and `children` drawn as they are. EffectSurfaceActive mounts this only for a surface whose
   * caller knows that silhouette (`castShape`; today an XY pad), so no other surface pays for it.
   *
   * Every paint of the shadow filter (ShadowFilter.svelte) is made from its source's alpha alone, so
   * cast from a silhouette with the same alpha they are the same paints. Cast, they are also still,
   * and are drawn once, into bitmaps (materialRaster.js, shadowCastSpecs), as a material's light is.
   * Both halves matter in WebKitGTK, which the app and plug-in run on off Windows: it repaints
   * whatever overlaps what moves, and repaints a filtered element by running its filter again,
   * moving or not. Three XY pads moving under their set's bevel (the Components showcase's Demo
   * panel, Laboratory) drew 13 frames a second with the filter on them; with it on still silhouettes
   * over and under them, 15; with the silhouettes' paints drawn once, as fast as with no shadows.
   *
   * Until the bitmaps are ready the silhouettes are filtered live, and a picture (utils/domPicture.js)
   * draws them so too: it is drawn at its own scale, and leaves out what was made for the screen.
   */
  import { getContext } from 'svelte';
  import { shadowCastSpecs, SURFACE_SCALE_CONTEXT_KEY } from '../../CE_Application/utils/materialRaster.js';
  import { displayDensity, materialRasterSlot } from '../../CE_Application/utils/materialRasterSlot.svelte.js';
  import { shadowReach, silhouetteMarkup, silhouettePath } from '../../CE_Application/utils/shadowCast.js';
  import ShadowFilter from './ShadowFilter.svelte';

  // `id`: the surface's filter id, which the two filters here extend; `parts`: the silhouette;
  // `shadows`: the surface's (surfaceShadows); `surface`: the element the casts are drawn in.
  let { id, parts, shadows, width = 0, height = 0, surface = null, children } = $props();

  let layers = $derived([
    { over: false, filterId: `${id}-under`, shadows: shadows.filter((s) => !s.inner) },
    { over: true, filterId: `${id}-over`, shadows: shadows.filter((s) => s.inner) },
  ].filter((layer) => layer.shadows.length).map((layer) => ({ ...layer, reach: shadowReach(layer.shadows) })));

  const surfaceScale = getContext(SURFACE_SCALE_CONTEXT_KEY) ?? null;
  const raster = materialRasterSlot({
    look: () => JSON.stringify([parts, shadows, width, height]),
    node: () => surface,
    density: () => [typeof surfaceScale === 'function' ? surfaceScale() : 1, displayDensity()],
    specs: (node) => shadowCastSpecs(node, layers.map((layer) => ({ ...layer, markup: silhouetteMarkup(parts, 'cast') }))),
  });
  let urls = $derived(raster.urls);
</script>

{#each layers as layer (layer.filterId)}
  <ShadowFilter id={layer.filterId} shadows={layer.shadows} {width} {height} paintsOnly />
{/each}

{#snippet cast(layer, i)}
  {@const live = `filter: url(#${layer.filterId});`}
  {#if urls?.[i]}
    <div class="shadow-cast-raster" data-picture-skip
      style={`left: ${-layer.reach}px; top: ${-layer.reach}px; width: ${width + 2 * layer.reach}px; height: ${height + 2 * layer.reach}px; background-image: url("${urls[i]}");`}></div>
  {/if}
  <div class="shadow-cast" data-shadow-cast={layer.over ? 'over' : 'under'} style={urls?.[i] ? 'display: none;' : live} data-picture-style={live}>
    <svg class="silhouette" {width} {height} viewBox={`0 0 ${Math.max(1, width)} ${Math.max(1, height)}`}>
      {#each parts as part, j (j)}
        <path d={silhouettePath(part)} fill="#000" stroke={part.stroke > 0 ? `rgba(0,0,0,${part.stroke})` : undefined} stroke-width={part.stroke > 0 ? 1 : undefined} />
      {/each}
    </svg>
  </div>
{/snippet}

{#each layers as layer, i (layer.filterId)}{#if !layer.over}{@render cast(layer, i)}{/if}{/each}
{@render children()}
{#each layers as layer, i (layer.filterId)}{#if layer.over}{@render cast(layer, i)}{/if}{/each}

<style>
  .shadow-cast, .silhouette { position: absolute; inset: 0; pointer-events: none; }
  .shadow-cast-raster { position: absolute; pointer-events: none; background-size: 100% 100%; background-repeat: no-repeat; }
</style>
