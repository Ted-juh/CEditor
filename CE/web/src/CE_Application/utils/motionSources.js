// motionSources.js — what Preview, its canvas and the scenery need to know of each component's own motion,
// said once: which section holds it, which controls carry that section, how it is read, and whether it moves.
//
// Each component the showcase gave motion of its own used to be told to the preview surface by a function
// of its own (editor/PanelPreviewSurface.svelte, apply<X>MotionSource: ten of them, nested one inside the
// next), each written the same way, and to the scenery by a line of its own (utils/sceneryModel.js
// isScenery; utils/sceneryCompile.js MOTION_AT_REST). They read this instead
// (docs/design/animation-editor-handoff.md, item 5).
//
// The canvas's overlays read each section's motion through it too (editor/CanvasControl.svelte, motionDrawn).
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
import { menuBarMotionOf, menuBarMoves } from './menuBarMotion.js';

const typeOf = (control) => String(control?._children?.Core?.controlType ?? '');
const typeIs = (...types) => (control) => types.includes(typeOf(control));

/**
 * Each section whose motion the preview surface hands its Demo permission to (`__testSignals`: never in an
 * exported plug-in), in the order it always did it:
 *
 *   carries(control)     whether this control's section is that motion's (its type; a Combobox and a
 *                        Listbox by what their Behavior says they are, as the surface always asked)
 *   motionOf(section)    the section's motion read whole, as its overlay draws it
 *   motionMoves(motion)  whether any of that motion is on
 *   moves(section)       the two together
 *   stillWhenOff         the section is inert while its motion is off, so a control of a scenery type that
 *                        carries it folds into the still ground then, and stays live while it moves
 *   drawnStill           the scenery compiler draws a control carrying it, while its motion is off
 */
const source = (section, carries, motionOf, motionMoves, more = {}) =>
  Object.freeze({ section, carries, motionOf, motionMoves, moves: (stored) => motionMoves(motionOf(stored)), ...more });

export const MOTION_SOURCES = Object.freeze([
  source('Label', typeIs('Label'), labelMotionOf, labelMoves, { stillWhenOff: true }),
  source('Combobox', (control) => String(control?._children?.Behavior?.buttonType ?? '').trim().toLowerCase() === 'combobox',
    comboboxMotionOf, comboboxMoves),
  source('Listbox', (control) => String(control?._children?.Behavior?.buttonType ?? '') === 'listbox', listboxMotionOf, listboxMoves),
  source('TextInput', typeIs('TextInput'), textInputMotionOf, textInputMoves),
  source('Spinner', typeIs('Number', 'Range'), spinnerMotionOf, spinnerMoves),
  source('Shape', typeIs('Shape'), shapeMotionOf, shapeMoves, { stillWhenOff: true }),
  source('TabContainer', typeIs('TabContainer'), tabMotionOf, tabMoves),
  source('ScrollArea', typeIs('ScrollArea'), scrollMotionOf, scrollMoves),
  source('Image', typeIs('Image'), imageMotionOf, imageMoves, { stillWhenOff: true, drawnStill: true }),
  source('Frame', typeIs('Group', 'Container'), frameMotionOf, frameMoves, { drawnStill: true }),
  source('MenuBar', typeIs('MenuBar'), menuBarMotionOf, menuBarMoves),
]);

const BY_SECTION = Object.freeze(Object.fromEntries(MOTION_SOURCES.map((entry) => [entry.section, entry])));

/**
 * A section's motion as the canvas draws it (editor/CanvasControl.svelte): read whole, and whether it plays
 * there (`live`: some of it on, and the control drawn in Preview or the plug-in, never the editor's canvas).
 * `section` is what the canvas read, or nothing when the control does not carry it: which control it reads
 * it from, and how it tells, are the canvas's, since each overlay is fed by a different stage of the drawing.
 */
export function motionDrawn(sectionName, section, previewing) {
  const entry = BY_SECTION[sectionName];
  const motion = section && entry ? entry.motionOf(section) : null;
  return { motion, live: !!motion && entry.motionMoves(motion) && !!previewing };
}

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
