// componentTables.js — the value sets a component script verb may offer, read from the app.
//
// componentVerbs.js used to carry these as hand-typed literals beside the components. That is a
// bug factory, and it had already gone off once: its own comment records a phase-7 scale list that
// offered "pentatonic" and "chromatic" (which no component understands, so the verb wrote a name
// that silently did nothing) and omitted "pentatonicMaj"/"pentatonicMin" (which they do, so the
// verb refused a value that was perfectly valid).
//
// That fix was applied to scales and nowhere else. It was still true of TWENTY-FOUR of the
// twenty-eight enum verbs — `arp.pattern` accepted "converge" and "diverge", which the Arpeggiator
// has never had, and refused "chord", which it has; `envelope.preset` offered three shapes the
// engine has no case for and hid three it does; `arp.division` offered eight of the transport's
// fourteen note values while `ce.time.divisions()` — same panel, same script — already answered
// from all fourteen.
//
// So there are no literals here that the app does not own. Each table is imported from the module
// whose switch or lookup actually consumes the value, and the two the app had no util module for
// (the LCD's scroll, the Pixel display's animation mode) are pinned by componentEnums.test.js
// against the editor `<select>` that offers them. A verb can only offer what a component reads.

import { SCALE_NAMES } from './musicTheory.js';
import { DIVISION_IDS } from '../utils/transportLayout.js';
import { ARP_PATTERNS, ARP_SOURCES, SWING_SOURCES as ARP_SWING_SOURCES } from '../utils/arpLayout.js';
import { CHORDPAD_MODES, CHORD_TYPES, CHORDPAD_VOICINGS } from '../utils/chordPadLayout.js';
import { RIBBON_MODES } from '../utils/noteRibbonLayout.js';
import {
  PAD_MAPS, PAD_MODES, PAD_ORIGINS, PAD_VELOCITY_SOURCES, PAD_ZONE_ACTIONS,
} from '../utils/drumPadLayout.js';
import { CONSTELLATION_MODES } from '../utils/constellationLayout.js';
import { ORBIT_OUTPUTS } from '../utils/orbitLayout.js';
import { ROUTER_INPUT_SOURCES } from '../utils/routerLayout.js';
import { POLY_PRESSURE_MODES } from '../utils/midiNoteInput.js';
import { MACRO_CURVES } from '../utils/macroLayout.js';
import { CONSTRAINT_MODES } from '../utils/constraintLayout.js';
import { ENVELOPE_CURVES, ENVELOPE_PRESETS } from '../utils/envelopeLayout.js';
import { RETURN_CURVES, RETURN_MODES } from '../utils/returnToRest.js';
import { CROSSFADER_LAWS } from '../utils/crossfaderLayout.js';
import { JOYSTICK_RETURN_AXES } from '../utils/joystickLayout.js';
import { METER_SCALES } from '../utils/meterLayout.js';
import { TRANSPORT_SOURCES } from '../utils/transportLayout.js';
import { PANIC_SCOPES } from '../utils/panicLayout.js';
import { TAB_EDGES } from '../utils/tabContainerLayout.js';
import { SHAPE_KINDS } from '../utils/shapePrimitives.js';
import { MENU_BAR_OPENS, MENU_BAR_ALIGN } from '../utils/menuBarModel.js';
import { MENU_DENSITIES } from '../utils/menuModel.js';
import { STEP_DIVISION_IDS, STEP_DIRECTIONS } from '../utils/stepSequencerLayout.js';
import { VOICINGS, HARMONY_MODES, OUT_OF_KEY, VOICE_LEADING, MEMORY_PRESETS } from '../utils/harmoniserLayout.js';
import { SPLIT_PRESETS } from '../utils/splitZoneLayout.js';
import { PHRASE_SEEDS, PHRASE_DIRECTIONS } from '../utils/phraseLayout.js';
import { RECORDER_SOURCES } from '../utils/noteRecorderLayout.js';
import { ZONE_SHOW_KINDS } from '../utils/lcdZones.js';
import { PIXEL_ELEMENT_KINDS } from '../utils/pixelElements.js';
import { CURVE_FILTER_TYPES, CURVE_SLOPES, CURVE_MODES, CURVE_BAND_KINDS, CURVE_WAVE_SHAPES } from '../utils/curveLayout.js';

/* The LCD and the Pixel display have no layout module of their own — their behaviour lives in the
 * renderer and the editor. Declared here rather than invented into a new module, and held to the
 * editor's own picker by componentEnums.test.js, which reads the `<select>` out of the .svelte
 * source. Derived by test where it cannot be derived by import. */
export const LCD_SCROLLS = ['off', 'left', 'right'];
export const LCD_CURSORS = ['off', 'block', 'underline'];
export const PIXEL_ANIM_MODES = ['off', 'file', 'preset'];
// The effects LcdGraphicCanvas's presetInto draws; a name it does not know drew nothing.
export const ANIM_PRESETS = ['wave', 'scanner', 'rain', 'starfield', 'spinner', 'plasma'];
/* …and the coverage audit's crop. Same rule: each is held to the editor's own `<select>` by
 * componentEnums.test.js, because the value is consumed by a renderer conditional rather than by a
 * table any module exports. `orientation` is spelled by four components and they do NOT agree —
 * the Meter has an arc and the others do not — so they are four entries, not one shared list. */
export const CHORDPAD_LAYOUTS = ['wheel', 'grid'];
export const RIBBON_ORIENTATIONS = ['vertical', 'horizontal'];
export const RIBBON_STYLES = ['ribbon', 'wheel', 'wheel3d'];
export const NOTERIBBON_ORIENTATIONS = ['horizontal', 'vertical'];
export const NOTERIBBON_VELOCITY_SOURCES = ['fixed', 'position'];
export const NOTERIBBON_MOD_AXES = ['none', 'cc'];
export const CROSSFADER_ORIENTATIONS = ['horizontal', 'vertical'];
export const METER_ORIENTATIONS = ['horizontal', 'vertical', 'arc'];
export const MATRIX_CELL_STYLES = ['bar', 'fill', 'dot'];
export const LCD_SCROLL_MODES = ['loop', 'bounce'];
export const PIXEL_LAYOUT_TRANSITIONS = ['none', 'fade', 'slide'];
// The Listbox's choices are read by its renderer and by the preview's key and wheel handling, not
// from a table. Held to ListboxEditor's own pickers by componentEnums.test.js.
// What the Keyboard does with a key outside its scale: keyboardLayout compares the strings, and
// KeyboardEditor's picker is the list. Held to it by componentEnums.test.js.
export const KEYBOARD_SCALE_LOCKS = ['off', 'quantize', 'refuse'];
// What the Numpad's readout shows with nothing typed: numpadLayout compares the string, and
// NumpadEditor's picker is the list.
export const NUMPAD_PLACEHOLDERS = ['value', 'blank'];
// The Scroll Area's axes and its wheel: scrollAreaLayout compares the strings, and
// ScrollAreaEditor's pickers are the lists.
export const SCROLL_DIRECTIONS = ['vertical', 'horizontal', 'both'];
export const SCROLL_WHEEL_MODES = ['line', 'smooth'];
// A Shape's outline: shapePrimitives compares the strings, and ShapeEditor's pickers are the lists.
export const SHAPE_STROKE_STYLES = ['solid', 'dashed', 'dotted'];
export const SHAPE_LINE_CAPS = ['butt', 'round', 'square'];
export const LISTBOX_DENSITIES = ['comfortable', 'compact'];
export const LISTBOX_SCROLL_MODES = ['line', 'smooth'];
export const LISTBOX_TYPE_AHEAD = ['off', 'prefix', 'fuzzy'];
export const LISTBOX_CONFIRM_MODES = ['single', 'double', 'enter'];

/** The source of truth per verb, as `<family>.<verb>` — read by componentVerbs.js to build the
 *  spec, and by componentEnums.test.js to prove nothing drifted. */
export const VERB_VALUES = {
  'arp.pattern': ARP_PATTERNS,
  'arp.division': DIVISION_IDS,
  'arp.scale': SCALE_NAMES,
  'arp.chordType': CHORD_TYPES,
  'arp.source': ARP_SOURCES,
  'arp.swingSource': ARP_SWING_SOURCES,
  'chordpad.mode': CHORDPAD_MODES,
  'chordpad.scale': SCALE_NAMES,
  'chordpad.chordType': CHORD_TYPES,
  'chordpad.voicing': CHORDPAD_VOICINGS,
  'noteribbon.mode': RIBBON_MODES,
  'noteribbon.scale': SCALE_NAMES,
  'drumpads.map': PAD_MAPS,
  'drumpads.mode': PAD_MODES,
  'drumpads.origin': PAD_ORIGINS,
  'drumpads.velocityFrom': PAD_VELOCITY_SOURCES,
  'drumpads.rollRate': DIVISION_IDS,
  'chordpad.layout': CHORDPAD_LAYOUTS,
  'noteribbon.orientation': NOTERIBBON_ORIENTATIONS,
  'noteribbon.velocityFrom': NOTERIBBON_VELOCITY_SOURCES,
  'noteribbon.modAxis': NOTERIBBON_MOD_AXES,
  'ribbon.orientation': RIBBON_ORIENTATIONS,
  'ribbon.style': RIBBON_STYLES,
  'crossfader.orientation': CROSSFADER_ORIENTATIONS,
  'meter.orientation': METER_ORIENTATIONS,
  'matrix.cellStyle': MATRIX_CELL_STYLES,
  'lcd.anim': PIXEL_ANIM_MODES,
  'lcd.animPreset': ANIM_PRESETS,
  'lcd.scrollMode': LCD_SCROLL_MODES,
  // What a zone shows: the zone table's own picker reads the same list.
  'lcd.zoneKind': ZONE_SHOW_KINDS,
  'pixel.layoutTransition': PIXEL_LAYOUT_TRANSITIONS,
  // What an element is: the inspector's kind list reads the same one.
  'pixel.kind': PIXEL_ELEMENT_KINDS,
  // One table for all four corners: they offer the same vocabulary, and a corner that offered a
  // different set from its neighbour would be a surprise rather than a feature.
  ...Object.fromEntries(['TopLeft', 'TopRight', 'BottomLeft', 'BottomRight']
    .map((c) => [`drumpads.corner${c}`, PAD_ZONE_ACTIONS])),
  'turing.division': DIVISION_IDS,
  'constellation.mode': CONSTELLATION_MODES,
  // What a satellite sends: the engine's own list, which the inspector's select offers too.
  'orbit.nodeOutput': ORBIT_OUTPUTS,
  'router.source': ROUTER_INPUT_SOURCES.map((s) => String(s?.id ?? s)),
  'router.poly': POLY_PRESSURE_MODES,
  'macro.slotCurve': MACRO_CURVES,
  // Same evaluator, same vocabulary — see the note beside the verb.
  'router.curveShape': ENVELOPE_CURVES,
  'constraint.mode': CONSTRAINT_MODES,
  'envelope.preset': ENVELOPE_PRESETS,
  'envelope.pointCurve': ENVELOPE_CURVES,
  // One spring, one vocabulary: the ribbon, the crossfader and the joystick all answer from the
  // same two lists now that they share an implementation.
  'ribbon.returnMode': RETURN_MODES,
  'ribbon.returnCurve': RETURN_CURVES,
  'crossfader.returnMode': RETURN_MODES,
  'crossfader.returnCurve': RETURN_CURVES,
  'joystick.returnMode': RETURN_MODES,
  'joystick.returnCurve': RETURN_CURVES,
  'crossfader.law': CROSSFADER_LAWS,
  'joystick.returnAxes': JOYSTICK_RETURN_AXES,
  'meter.scale': METER_SCALES,
  'transport.source': TRANSPORT_SOURCES,
  'panic.scope': PANIC_SCOPES,
  'tabcontainer.edge': TAB_EDGES,
  'menubar.opens': MENU_BAR_OPENS,
  'menubar.align': MENU_BAR_ALIGN,
  'menubar.density': MENU_DENSITIES,
  'curvedisplay.type': CURVE_FILTER_TYPES,
  'curvedisplay.mode': CURVE_MODES,
  'curvedisplay.wave': CURVE_WAVE_SHAPES,
  'curvedisplay.bandKind': CURVE_BAND_KINDS,
  'curvedisplay.slope': CURVE_SLOPES,
  'shape.kind': SHAPE_KINDS,
  'shape.strokeStyle': SHAPE_STROKE_STYLES,
  'shape.lineCap': SHAPE_LINE_CAPS,
  'scrollarea.direction': SCROLL_DIRECTIONS,
  'scrollarea.scrollMode': SCROLL_WHEEL_MODES,
  'numpad.placeholder': NUMPAD_PLACEHOLDERS,
  'keyboard.scale': SCALE_NAMES,
  'keyboard.scaleLock': KEYBOARD_SCALE_LOCKS,
  'stepsequencer.division': STEP_DIVISION_IDS,
  'stepsequencer.direction': STEP_DIRECTIONS,
  'listbox.density': LISTBOX_DENSITIES,
  'listbox.scrollMode': LISTBOX_SCROLL_MODES,
  'listbox.typeAhead': LISTBOX_TYPE_AHEAD,
  'listbox.confirmMode': LISTBOX_CONFIRM_MODES,
  'lcd.scroll': LCD_SCROLLS,
  'lcd.cursor': LCD_CURSORS,
  'pixel.anim': PIXEL_ANIM_MODES,
  'pixel.animPreset': ANIM_PRESETS,
};

/** …and the same for the five hand-written families, whose reducers already validate against these
 *  but whose DOCUMENTATION named values that do not exist (`harmonyOutOfKey` was described as
 *  "skip"/"nearest"/"pass" where the engine has pass/nearest/mute). */
export const HAND_WRITTEN_VALUES = {
  'harmony.mode': HARMONY_MODES,
  'harmony.voicing': VOICINGS,
  'harmony.outOfKey': OUT_OF_KEY,
  'harmony.voiceLeading': VOICE_LEADING,
  'recorder.source': RECORDER_SOURCES,
  // splitPreset was described as "single"/"split"/"layer"/"three", none of which is a preset.
  'split.preset': SPLIT_PRESETS.map((p) => p.id),
  'phrase.seed': PHRASE_SEEDS.map((p) => p.id),
  'phrase.direction': PHRASE_DIRECTIONS,
  'harmony.shape': MEMORY_PRESETS.map((p) => p.id),
};
