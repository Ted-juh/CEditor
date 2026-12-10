<script>
  // A surface that has something to draw: EffectSurface.svelte mounts this only then.
  import { surfaceShadows } from '../../CE_Application/utils/surfaceEffects.js';
  import { buildFilterCSS, buildBlendCSS } from '../../CE_Application/utils/effectsCSS.js';
  import { getContext } from 'svelte';
  import { materialActive, materialPrimitives } from '../../CE_Application/utils/materialFilter.js';
  import { CONTROL_SET_LAMP_CONTEXT_KEY } from '../../CE_Application/models/controlSets.js';
  import { materialMapSpecs, SURFACE_SCALE_CONTEXT_KEY } from '../../CE_Application/utils/materialRaster.js';
  import { displayDensity, materialRasterSlot } from '../../CE_Application/utils/materialRasterSlot.svelte.js';
  import MaterialFilter from './MaterialFilter.svelte';
  import ShadowFilter from './ShadowFilter.svelte';
  import ShadowCast from './ShadowCast.svelte';
  // `blend` is the blend mode the thing inside was given where it is edited — a fill layer's Blend
  // in the Background tab. A filter makes this wrapper an isolated group, and inside one a blend
  // mode has nothing beneath it to blend with: an image layer set to Multiply drew as Normal the
  // moment it gained a shadow or a filter. So the wrapper carries it instead, where the layers
  // below are. The surface's own Effects › Blend, when it says anything, wins.
  //
  // `materialShape` — `{ clip, opaque }`, from a caller that knows what it wraps (BackgroundRenderer,
  // for a control's background): the CSS that clips to the shape it paints, and whether it paints
  // that shape opaque and nothing outside it. Then the material's light can be drawn once and laid
  // over the live background instead of filtering it on every repaint (below).
  //
  // `castShape` — `{ parts }`, from a caller that knows the alpha of what it wraps and that it does
  // not change (utils/shadowCast.js): the shadows and bevel are then cast from that silhouette,
  // under and over the live content, instead of filtering it (below).
  let { effects = null, width = 0, height = 0, shadowsOnly = false, target = '', blend = 'normal', materialShape = null, castShape = null, children } = $props();
  let blendStyle = $derived(shadowsOnly ? ''
    : (buildBlendCSS(effects) || (blend && blend !== 'normal' ? `mix-blend-mode: ${blend};` : '')));
  const uid = $props.id();
  const id = `surface-effects-${uid}`;
  const materialId = `surface-material-${uid}`;
  let shadows = $derived(surfaceShadows(effects));
  // The material lights a SURFACE — a background, a fill layer, a border — never the whole
  // component, whose wrapper carries only its shadows (`shadowsOnly`) so text is not lit as if
  // it were embossed into the body. See utils/materialFilter.js.
  let material = $derived(shadowsOnly ? null : effects?._children?.Material ?? null);
  let lit = $derived(materialActive(material));
  let filterStyle = $derived(shadowsOnly ? '' : buildFilterCSS({ _children: {
    Filters: { blur: 0, brightness: 100, contrast: 100, saturation: 100, hueRotate: 0, grayscale: 0, sepia: 0, invert: 0, ...effects?._children?.Filters },
  } }).replace(/^filter:\s*/, '').replace(/;$/, ''));

  // THE LIGHT, DRAWN ONCE. A material filter re-runs its noise and its lamps for every region the
  // engine repaints, and WebKitGTK as the app runs it off Windows repaints a section's whole
  // finish whenever anything moves inside it: one Laboratory section under four moving bars drew 6
  // frames in 3 s (utils/materialRaster.js has the measurements). The light does not depend on
  // what it falls on, so for a background that is opaque within its shape it is drawn once, as a
  // diffuse map and a specular one (materialMapSpecs), and laid over the live background with
  // multiply and plus-lighter, clipped to the shape: the filter's own arithmetic, with nothing left
  // to re-run. The background itself stays live, so a pressed button's new colour or an animated
  // fill needs nothing redrawn. Until the maps are ready, and for any other surface, the filter.
  const lampFromContext = getContext(CONTROL_SET_LAMP_CONTEXT_KEY) ?? null;
  let setLamp = $derived(typeof lampFromContext === 'function' ? lampFromContext() : lampFromContext);
  const surfaceScale = getContext(SURFACE_SCALE_CONTEXT_KEY) ?? null;
  let wrapper = $state(null);
  let lightLook = $derived(lit && materialShape?.opaque === true
    ? JSON.stringify([materialPrimitives(material, setLamp), width, height]) : null);
  const light = materialRasterSlot({
    look: () => lightLook,
    node: () => wrapper,
    density: () => [typeof surfaceScale === 'function' ? surfaceScale() : 1, displayDensity()],
    specs: (node) => materialMapSpecs(node, materialId),
  });
  let lightUrls = $derived(lightLook ? light.urls : null);

  // THE SHADOWS, CAST FROM A SILHOUETTE. Where the caller knows the alpha of what this wraps and
  // that it does not change (`castShape`), the shadows and bevel are cast from a silhouette of it
  // and drawn once, and what it wraps is not filtered at all (ShadowCast.svelte says why and how).
  // Only for a surface with nothing but shadows: a material or a filter works on the content.
  let cast = $derived(castShape?.parts?.length && shadows.length && !lit && !filterStyle ? castShape.parts : null);
  let liveFilter = $derived([lit ? `url(#${materialId})` : '', shadows.length ? `url(#${id})` : '', filterStyle].filter(Boolean).join(' ') || 'none');
  let unlitFilter = $derived([shadows.length ? `url(#${id})` : '', filterStyle].filter(Boolean).join(' ') || 'none');
  // Isolated, as the filter made it: the light blends with this surface and nothing beneath it; and
  // what is cast blends within the surface as it did inside the filter.
  let surfaceStyle = $derived(cast
    ? `isolation: isolate; ${blendStyle}`
    : lightUrls
      ? `filter: ${unlitFilter}; isolation: isolate; ${blendStyle}`
      : `filter: ${liveFilter}; ${blendStyle}`);
</script>

{#if lit}
  <MaterialFilter id={materialId} {material} />
{/if}
{#if shadows.length && !cast}
  <ShadowFilter {id} {shadows} {width} {height} />
{/if}
<!-- Material first, so the shadows and bevel fall from the lit surface rather than the light
     being painted over them: the light maps are inside the surface the shadows are cast from.
     data-picture-style / data-picture-skip: a picture is drawn at its own scale, so its copy takes
     the live filter and leaves out maps made for the screen (utils/domPicture.js). -->
<div class="effect-surface" data-effect-surface={target} bind:this={wrapper}
  style={surfaceStyle}
  data-material-light={lightUrls ? '' : undefined}
  data-picture-style={lightUrls ? `filter: ${liveFilter}; ${blendStyle}` : undefined}>
  {#if cast}
    <ShadowCast {id} parts={cast} {shadows} {width} {height} surface={wrapper}>{@render children()}</ShadowCast>
  {:else}
    {@render children()}
  {/if}
  {#if lightUrls}
    {#each lightUrls as url, i (i)}
      <div class="material-light" data-picture-skip
        style={`background-image: url("${url}"); mix-blend-mode: ${i === 0 ? 'multiply' : 'plus-lighter'}; ${materialShape?.clip ?? ''}`}></div>
    {/each}
  {/if}
</div>

<style>
  .effect-surface { position: absolute; inset: 0; overflow: visible; pointer-events: none; }
  .material-light {
    position: absolute; inset: 0; pointer-events: none;
    background-size: 100% 100%; background-repeat: no-repeat;
  }
</style>
