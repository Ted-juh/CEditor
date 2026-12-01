// motionSources.js — what Preview and the scenery need to know of each component's own motion, said once:
// which section holds it, which controls carry that section, and whether it moves.
//
// Each component the showcase gave motion of its own used to be told to the preview surface by a function
// of its own (editor/PanelPreviewSurface.svelte, apply<X>MotionSource: ten of them, nested one inside the
// next), each written the same way, and to the scenery by a line of its own (utils/sceneryModel.js
// isScenery; utils/sceneryCompile.js MOTION_AT_REST). They read this instead
// (docs/design/animation-editor-handoff.md, item 5).
//
// Light on purpose: the player draws with the preview surface, in every exported plug-in, so this imports
// only the motion modules the surface imports anyway. models/componentMotion.js, the editor's registry of
// the same motion with its fields and tabs, names each of these by section, and componentMotion.test.js
// holds the two together.

import { labelMotionOf, labelMoves } from './labelMotion.js';
import { comboboxMotionOf, comboboxMoves } from './comboboxMotion.js';
import { listboxMotionOf, listboxMoves } from './listboxMotion.js';
import { textInputMotionOf, textInputMoves } from './textInputMotion.js';
import { spinnerMotionOf, spinnerMoves } from './spinnerMotion.js';
import { shapeMotionOf, shapeMoves } from './shapeMotion.js';
import { tabMotionOf, tabMoves } from './tabMotion.js';
import { scrollMotionOf, scrollMoves } from './scrollMotion.js';
import { imageMotionOf, imageMoves } from './imageMotion.js';
import { frameMotionOf, frameMoves } from './frameMotion.js';

const typeOf = (control) => String(control?._children?.Core?.controlType ?? '');
const typeIs = (...types) => (control) => types.includes(typeOf(control));

/**
 * Each section whose motion the preview surface hands its Demo permission to (`__testSignals`: never in an
 * exported plug-in), in the order it always did it:
 *
 *   carries(control)  whether this control's section is that motion's (its type; a Combobox and a Listbox
 *                     by what their Behavior says they are, as the surface always asked)
 *   moves(section)    whether any of it is on
 *   stillWhenOff      the section is inert while its motion is off, so a control of a scenery type that
 *                     carries it folds into the still ground then, and stays live while it moves
 *   drawnStill        the scenery compiler draws a control carrying it, while its motion is off
 */
export const MOTION_SOURCES = Object.freeze([
  { section: 'Label', carries: typeIs('Label'), moves: (section) => labelMoves(labelMotionOf(section)), stillWhenOff: true },
  {
    section: 'Combobox',
    carries: (control) => String(control?._children?.Behavior?.buttonType ?? '').trim().toLowerCase() === 'combobox',
    moves: (section) => comboboxMoves(comboboxMotionOf(section)),
  },
  {
    section: 'Listbox',
    carries: (control) => String(control?._children?.Behavior?.buttonType ?? '') === 'listbox',
    moves: (section) => listboxMoves(listboxMotionOf(section)),
  },
  { section: 'TextInput', carries: typeIs('TextInput'), moves: (section) => textInputMoves(textInputMotionOf(section)) },
  { section: 'Spinner', carries: typeIs('Number', 'Range'), moves: (section) => spinnerMoves(spinnerMotionOf(section)) },
  { section: 'Shape', carries: typeIs('Shape'), moves: (section) => shapeMoves(shapeMotionOf(section)), stillWhenOff: true },
  { section: 'TabContainer', carries: typeIs('TabContainer'), moves: (section) => tabMoves(tabMotionOf(section)) },
  { section: 'ScrollArea', carries: typeIs('ScrollArea'), moves: (section) => scrollMoves(scrollMotionOf(section)) },
  { section: 'Image', carries: typeIs('Image'), moves: (section) => imageMoves(imageMotionOf(section)), stillWhenOff: true, drawnStill: true },
  { section: 'Frame', carries: typeIs('Group', 'Container'), moves: (section) => frameMoves(frameMotionOf(section)), drawnStill: true },
]);

/** Whether this control's own motion, of this source, is on. */
export function sourceMoves(source, control) {
  const section = control?._children?.[source.section];
  return !!section && source.carries(control) && source.moves(section);
}

/**
 * The control as the preview surface hands it on: each section of it whose motion is on told whether its
 * Demo may play here. `resolved` is what the surface made of the control so far (`{ control, … }`), or
 * nothing yet; returned as it came when none of its motion is on.
 */
export function withMotionSources(control, resolved, testSignals) {
  let out = resolved;
  for (const source of MOTION_SOURCES) {
    const base = out?.control ?? control;
    if (!sourceMoves(source, base)) continue;
    const section = base._children[source.section];
    out = { ...out, control: { ...base, _children: { ...base._children, [source.section]: { ...section, __testSignals: testSignals } } } };
  }
  return out;
}

/** Whether a control moves by its own motion, in a section inert while that is off (the scenery's test). */
export function movesByItself(control) {
  return MOTION_SOURCES.some((source) => source.stillWhenOff && sourceMoves(source, control));
}

/**
 * The sections the scenery compiler draws while their motion is off, each with its test of being at rest:
 * `{ Image: (section) => boolean, Frame: … }` (utils/sceneryCompile.js).
 */
export const MOTION_AT_REST = Object.freeze(Object.fromEntries(MOTION_SOURCES
  .filter((source) => source.drawnStill)
  .map((source) => [source.section, (section) => !source.moves(section)])));
