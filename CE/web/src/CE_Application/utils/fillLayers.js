// fillLayers.js — which of a Fill's four layers are switched on, said in one place.
//
// A Fill is four stackable layers, each with a flag of its own: `solidEnabled`, `gradientEnabled`,
// `imageEnabled`, `overlayEnabled`. The solid layer is on unless its flag says otherwise; the other
// three are off unless theirs says so. That is the whole rule.
//
// IT USED TO BE TWO RULES. Before the layers had flags a Background had one `mode` ('solid',
// 'gradient', 'image', 'overlay', or 'none', which meant overlay), and for a document saved then
// the flags were absent and `mode` decided. Six places carried that fallback, each written out by
// hand: BackgroundRenderer, the Background editor, plainFillCSS, partMask, partOutlines and
// partsToSvg, which could not read it from where it stood and refused the part instead. A control
// is rebuilt from its type's defaults on opening, flags included, so for a control the fallback had
// been dead since the flags arrived. It was live only for a component's parts, which are stored
// whole, and in the panels in this repository on 2026-12-12 no part's `mode` said anything its
// flags did not.
//
// So `mode` is gone: nothing reads it, nothing writes it, and a document from before
// (format 4 and older) is converted once, on opening, by migrateLegacyFillModes.

export const FILL_LAYERS = Object.freeze(['solid', 'gradient', 'image', 'overlay']);

/** Is this layer of the Fill switched on? Solid unless told otherwise; the rest only when told. */
export function fillLayerEnabled(fill, layerId) {
  return layerId === 'solid' ? fill?.solidEnabled !== false : fill?.[`${layerId}Enabled`] === true;
}

const isObject = (value) => value !== null && typeof value === 'object';

/**
 * Format 4 -> 5: what a Background's `mode` decided is written into its Fill's flags, and `mode`
 * is removed from the Background and from its Fill.
 *
 * ONLY A PART'S FLAGS ARE WRITTEN. A control in a document is a difference from its type's
 * defaults, so a flag that is absent there is the default, not unset, and `mode` never decided
 * anything for it; writing a flag from it would change what the control draws. A part is stored
 * whole, so an absent flag there is one that was never written, and `mode` spoke for it. `Children`
 * and a knob carried as a part (`meta.sliderControl`) hold controls again.
 *
 * Mutates and returns `doc` (panelFormat hands each step a copy of its own).
 */
export function migrateLegacyFillModes(doc) {
  const visit = (node, inPart) => {
    if (Array.isArray(node)) {
      for (const item of node) visit(item, inPart);
      return;
    }
    if (!isObject(node)) return;
    for (const [key, value] of Object.entries(node)) {
      if (!isObject(value)) continue;
      if (key === 'Background' && !Array.isArray(value)) convert(value, inPart);
      visit(value, key === 'Parts' ? true : (key === 'Children' || key === 'sliderControl' ? false : inPart));
    }
  };
  const convert = (background, inPart) => {
    const fill = background._children?.Fill;
    if (inPart && isObject(fill) && background.mode !== undefined) {
      const decided = background.mode === 'none' ? 'overlay' : (background.mode || 'solid');
      if (fill.solidEnabled === undefined && decided !== 'solid') fill.solidEnabled = false;
      for (const layer of FILL_LAYERS.slice(1)) {
        if (fill[`${layer}Enabled`] === undefined && decided === layer) fill[`${layer}Enabled`] = true;
      }
    }
    delete background.mode;
    if (isObject(fill)) delete fill.mode;
  };
  visit(doc, false);
  return doc;
}
