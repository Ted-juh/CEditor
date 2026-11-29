/**
 * materialLight.js — when a background's material can be drawn as light laid over it.
 *
 * A material filter lights what it wraps: lit = diffuse × colour + specular, kept to the wrapped
 * pixels' own coverage (MaterialFilter.svelte). EffectSurfaceActive can draw the diffuse and
 * specular light once, as bitmaps, and lay them over the live background with multiply and
 * plus-lighter, clipped to the background's shape (utils/materialRaster.js says why). That is the
 * same arithmetic exactly where the background is opaque within its shape and paints nothing
 * outside it. Anywhere else it is not:
 *
 *   - under a translucent fill the filter keeps the coverage squared, so a material on a faint
 *     wash all but vanishes, where light laid over it would be solid;
 *   - a layer clipped other than to the shape, or one with a shadow or blur of its own, paints
 *     outside the clip the light is held to, and the filter lit those pixels too;
 *   - a fill the caller painted on its own element is not inside the surface at all.
 *
 * So this says yes only to the plain, common case, and every other background keeps the filter.
 */

const HEX = /^(?:[0-9a-f]{6}|[0-9a-f]{8})$/i;

/**
 * Whether a background paints its shape opaque and nothing outside it.
 *
 *   fill              the background's Fill node
 *   absorbFill        the caller painted the fill itself (BackgroundRenderer's prop)
 *   visibleLayers     the fill layers that draw, in paint order ('solid', 'gradient', ...)
 *   layerHasEffects   (layerId) => whether that layer has surface effects of its own
 *   borderHasEffects  whether the border has surface effects of its own
 */
export function backgroundOpaqueInShape({
  fill, absorbFill = false, visibleLayers = [], layerHasEffects = () => false, borderHasEffects = false,
} = {}) {
  if (!fill || absorbFill) return false;
  // An opaque solid colour under everything else, so the whole shape is covered.
  if (!visibleLayers.includes('solid')) return false;
  const hex = String(fill.colour ?? '').replace(/^#/, '');
  if (!HEX.test(hex)) return false;
  if (hex.length === 8 && hex.slice(0, 2).toUpperCase() !== 'FF') return false;
  if ((fill.solidBlend ?? 'normal') !== 'normal') return false;
  // Every layer inside the shape the light is clipped to.
  for (const layerId of visibleLayers) {
    if ((fill[`${layerId}ClipMode`] ?? 'shape') !== 'shape') return false;
    if (layerHasEffects(layerId)) return false;
  }
  return !borderHasEffects;
}
