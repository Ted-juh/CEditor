// componentMotion.js — each component's own motion, described once: which section holds it, which
// types carry that section, where the inspector edits it, and its fields.
//
// A component's motion is settings of its own section (a Tab container's Slide is TabContainer.indicator),
// not animations, so nothing that lists animations sees it. This is what lets the Animation tab show
// it beside them (components/animation/MotionBlock.svelte) and count it, so that a control that moves is
// never said to have nothing. It is the start of the registry docs/design/animation-editor-handoff.md
// asks for (item 5): what each new component's motion otherwise costs a dozen hand-kept lists.
//
// The fields are the inspector's own, so there is one definition of each switch, its label and its
// choices: the field sets most sections draw (models/inspectorFieldSets.js), and for the LCD, the Pixel
// Display and the Keyboard, whose motion spreads over several of their editors' sections, the groups below,
// which those editors draw (FieldList's segmented buttons, scrubbers and percent numbers came for them).
// A cell no field describes (an LCD cursor counted from 1, a file to pick) is the editor's own snippet,
// a `slot` here, which the Animation tab leaves to the inspector.

import {
  ARP_MOTION_FIELDS, CHORDPAD_MOTION_FIELDS, COMBOBOX_MOTION_FIELDS, CONSTELLATION_MOTION_FIELDS, CONSTRAINT_MOTION_FIELDS,
  CROSSFADER_MOTION_FIELDS, CURVE_MOTION_FIELDS, DRUM_PAD_MOTION_FIELDS, ENVELOPE_MOTION_FIELDS, FIELD_SETS, FRAME_MOTION_FIELDS,
  HARMONISER_MOTION_FIELDS, IMAGE_MOTION_FIELDS, JOYSTICK_MOTION_FIELDS, KINETIC_MOTION_FIELDS, LABEL_MOTION_FIELDS,
  LISTBOX_MOTION_FIELDS, LOOPER_MOTION_FIELDS, MACRO_MOTION_FIELDS, MATRIX_MOTION_FIELDS, MENU_BAR_MOTION_FIELDS, METER_MOTION_FIELDS,
  NOTERIBBON_MOTION_FIELDS, NUMPAD_MOTION_FIELDS, ORBIT_MOTION_FIELDS, PANIC_MOTION_FIELDS, PHRASE_MOTION_FIELDS,
  PROGRESS_MOTION_FIELDS, RECORDER_MOTION_FIELDS, RIBBON_MOTION_FIELDS, ROUTER_MOTION_FIELDS, SCROLL_MOTION_FIELDS,
  SETLIST_MOTION_FIELDS, SHAPE_MOTION_FIELDS, SPINNER_MOTION_FIELDS, SPLIT_ZONE_MOTION_FIELDS, STEP_SEQUENCER_MOTION_FIELDS,
  TAB_MOTION_FIELDS, TEXT_INPUT_MOTION_FIELDS, TIMBRE_MOTION_FIELDS, TRANSPORT_MOTION_FIELDS, TURING_MOTION_FIELDS,
} from './inspectorFieldSets.js';
import { CHANGE_EFFECTS, CHANGE_LABELS, PAGE_EFFECTS, PAGE_LABELS, POWER_EFFECTS, POWER_LABELS } from '../utils/lcdEffects.js';
import {
  PIXEL_POWER_EFFECTS, PIXEL_POWER_LABELS, PIXEL_CHANGE_EFFECTS, PIXEL_CHANGE_LABELS, PIXEL_PAGE_EFFECTS, PIXEL_PAGE_LABELS,
  PIXEL_ENTRY_EFFECTS, PIXEL_ENTRY_LABELS, PIXEL_TEST_SIGNALS, PIXEL_TEST_SIGNAL_LABELS,
} from '../utils/pixelEffects.js';
import { fieldShown, selectOptions, toggleOn } from '../utils/inspectorFields.js';
import { flatControls } from '../utils/containment.js';

const ANIM_PRESETS = [['wave', 'Wave'], ['scanner', 'Scanner'], ['rain', 'Rain'], ['starfield', 'Starfield'], ['spinner', 'Spinner'], ['plasma', 'Plasma']];
const animPreset = (values) => String(values?.animMode ?? 'off') === 'preset';

// The LCD's (DisplayEditor.svelte draws them: Motion, Screen effects, and Animation, a graphic panel's). Its
// cursor's row and column (counted from 1, stored from 0), the splash's words and an animation file are the
// editor's own snippets, in place; the Animation tab leaves them to the editor.
const graphic = (values) => String(values?.panelType ?? '') === 'graphic';
export const LCD_MOTION_GROUPS = [
  { title: 'Motion', fields: [
    { key: 'scroll', kind: 'segmented', label: 'Scroll', span: 2, default: 'off', ariaLabel: 'Scroll direction', hint: "Marquee a line that's longer than the column count.", options: [['off', 'Off'], ['left', 'Left'], ['right', 'Right']] },
    { key: 'scrollMode', kind: 'segmented', label: 'Scroll Mode', span: 2, default: 'loop', ariaLabel: 'Scroll mode', hint: 'Loop wraps around; bounce ping-pongs back and forth.', options: [['loop', 'Loop'], ['bounce', 'Bounce']] },
    { key: 'scrollSpeed', kind: 'scrub', label: 'Speed', span: 2, min: 0, max: 60, step: 1, default: 4, hint: 'Scroll speed in characters per second.' },
    { key: 'scrollGap', kind: 'number', label: 'Gap', span: 1, compact: true, round: true, min: 0, step: 1, default: 3, hint: 'Blank characters between loop repeats.' },
    { key: 'scrollRepeat', kind: 'number', label: 'Repeat', numberLabel: 'Rep', span: 1, compact: true, round: true, min: 0, step: 1, default: 0, hint: 'Number of times to scroll, then settle. 0 = loop forever.' },
    { key: 'blink', kind: 'toggle', label: 'Blink', span: 1, defaultOn: false, hint: 'Blink the lit text on and off.' },
    { key: 'blinkRate', kind: 'number', label: 'Blink Rate', numberLabel: 'Rate', span: 1, compact: true, min: 60, max: 5000, step: 50, default: 500, hint: 'Time on, then off, in milliseconds.' },
    { key: 'cursor', kind: 'select', label: 'Cursor', span: 2, default: 'off', hint: 'Show a cursor cell.', options: [['off', 'Off'], ['block', 'Block'], ['underline', 'Underline']] },
    { key: 'cursorBlink', kind: 'toggle', label: 'Cursor Blink', span: 1, defaultOn: true, hint: 'Blink the cursor.' },
    { slot: 'cursorRow' },
    { slot: 'cursorCol' },
  ] },
  { title: 'Screen effects', fields: [
    { key: 'powerOn', kind: 'select', label: 'Power', span: 2, default: 'off', table: POWER_EFFECTS, hint: 'As the panel opens: the backlight fading up and the rows coming on, a row of solid blocks (a self-test), a VFD warming, or a splash line typed and held.', options: POWER_EFFECTS.map((value) => [value, POWER_LABELS[value]]) },
    { slot: 'splash', when: (values) => String(values?.powerOn ?? 'off') === 'splash' },
    { key: 'changeEffect', kind: 'select', label: 'Change', span: 2, default: 'off', table: CHANGE_EFFECTS, hint: 'As its words change, in only the cells that changed: they roll, flash, are typed again, leave a fading ghost, or flicker through other glyphs. Typed and decoded changes wait for a value turned without stopping to settle.', options: CHANGE_EFFECTS.map((value) => [value, CHANGE_LABELS[value]]) },
    { key: 'pageEffect', kind: 'select', label: 'Page', span: 2, default: 'off', table: PAGE_EFFECTS, hint: 'As its page changes, by a selector, an overlay or a soft key: wiped in a column at a time, slid in, blanked a moment, or dissolved.', options: PAGE_EFFECTS.map((value) => [value, PAGE_LABELS[value]]) },
    { key: 'idleDim', kind: 'number', label: 'Dim After', numberLabel: 'Idle s', span: 1, compact: true, round: true, clamp: 'min', min: 0, max: 600, step: 1, default: 0, hint: 'Seconds with nothing new on the screen before the backlight dims; anything new wakes it. 0 = never.' },
    { key: 'idleLevel', kind: 'number', label: 'Dim To', numberLabel: 'Level %', span: 1, compact: true, integer: true, min: 0, max: 100, step: 5, default: 30, hint: 'How bright the backlight dims to, in percent.' },
    { key: 'messageFlash', kind: 'toggle', label: 'Message Flash', span: 1, defaultOn: false, hint: 'The backlight flashes twice as an overlay page comes up, a SAVED or a MIDI RX.' },
  ] },
  { title: 'Animation', fields: [
    { key: 'animMode', kind: 'select', label: 'Mode', span: 4, default: 'off', when: graphic, hint: 'Dot-matrix animation played behind the zones/text. File = GIF/APNG or a sprite sheet; Preset = built-in effects.', options: [['off', 'Off'], ['file', 'File (GIF / sprite sheet)'], ['preset', 'Preset']] },
    { slot: 'animFile', when: (values) => String(values?.animMode ?? 'off') === 'file' },
    { key: 'animPreset', kind: 'select', label: 'Preset', span: 2, default: 'wave', hint: 'Built-in dot-matrix effect.', options: ANIM_PRESETS, when: (values) => graphic(values) && animPreset(values) },
    { key: 'animSpeed', kind: 'scrub', label: 'Speed', span: 2, min: 0.1, max: 5, step: 0.1, default: 1, hint: 'Preset speed multiplier.', when: (values) => graphic(values) && animPreset(values) },
  ] },
];

// The Pixel Display's (PixelDisplayEditor.svelte draws them: Screen effects, Every element, the Layouts
// section's transition, Animation). The splash's words and an animation file are the editor's own snippets.
export const PIXEL_MOTION_GROUPS = [
  { title: 'Screen effects', fields: [
    { key: 'powerOn', kind: 'select', label: 'Power', span: 2, default: 'off', table: PIXEL_POWER_EFFECTS, hint: "As the panel opens: the backlight and then the rows, every dot lit a moment, a VFD warming, a tube's line opening out, or a splash of words typed and held. In Preview and the plug-in.", options: PIXEL_POWER_EFFECTS.map((value) => [value, PIXEL_POWER_LABELS[value]]) },
    { slot: 'splash', when: (values) => String(values?.powerOn ?? 'off') === 'splash' },
    { key: 'changeEffect', kind: 'select', label: 'Change', span: 2, default: 'off', table: PIXEL_CHANGE_EFFECTS, hint: "As an element's words change, in only the characters that changed: they roll up a dot at a time, flash, are typed again, leave a fading ghost, scramble, or dissolve. Typed, decoded and dissolved changes wait for a value turned without stopping to settle.", options: PIXEL_CHANGE_EFFECTS.map((value) => [value, PIXEL_CHANGE_LABELS[value]]) },
    { key: 'pageEffect', kind: 'select', label: 'Page', span: 2, default: 'off', table: PIXEL_PAGE_EFFECTS, hint: "As its page changes: wiped in, blanked a moment, dissolved dot by dot, pixelated coarse to fine, or its elements arriving one after another. Takes over from the layout's fade or slide.", options: PIXEL_PAGE_EFFECTS.map((value) => [value, PIXEL_PAGE_LABELS[value]]) },
    { key: 'elementEntry', kind: 'select', label: 'Arrive', span: 2, default: 'off', table: PIXEL_ENTRY_EFFECTS, hint: "As a page shows, and as the panel opens, each element slides in from the left or drops in and bounces, one after another.", options: PIXEL_ENTRY_EFFECTS.map((value) => [value, PIXEL_ENTRY_LABELS[value]]) },
    { key: 'idleDim', kind: 'number', label: 'Dim After', numberLabel: 'Idle s', span: 1, compact: true, round: true, clamp: 'min', min: 0, max: 600, step: 1, default: 0, hint: "Seconds with nothing new on the screen before the backlight dims; anything new wakes it. 0 = never." },
    { key: 'idleLevel', kind: 'number', label: 'Dim To', numberLabel: 'Level %', span: 1, compact: true, integer: true, min: 0, max: 100, step: 5, default: 30, hint: "How bright the backlight dims to, in percent." },
    { key: 'messageFlash', kind: 'toggle', label: 'Message Flash', span: 1, defaultOn: false, hint: "The backlight flashes twice as an overlay page comes up." },
    { key: 'afterglowMs', kind: 'number', label: 'Afterglow', numberLabel: 'ms', span: 1, compact: true, integer: true, min: 0, max: 3000, step: 50, default: 0, hint: "Phosphor: how long a dot takes to fade as it goes out, in ms, leaving trails behind what moves. 0 = at once." },
    { key: 'refreshRoll', kind: 'toggle', label: 'Refresh Roll', span: 1, defaultOn: false, hint: "Phosphor: a brighter band rolls down the glass, as a filmed tube's does." },
    { key: 'burnIn', kind: 'toggle', label: 'Burn-in', span: 1, defaultOn: false, hint: "Phosphor: a dot lit a few seconds stays faintly when it goes out, and heals over fifteen." },
  ] },
  { title: 'Every element', fields: [
    { key: 'scrollAll', kind: 'toggle', label: 'Marquee', span: 1, defaultOn: false, hint: "Every line too long for its box scrolls, as an element's own Scroll does." },
    { key: 'blinkAll', kind: 'toggle', label: 'Blink', span: 1, defaultOn: false, hint: "Everything on the screen blinks, as an alarm does." },
    { key: 'smoothAll', kind: 'toggle', label: 'Smooth', span: 1, defaultOn: false, hint: "Every bar, slider and needle eases to its value." },
    { key: 'peakAll', kind: 'toggle', label: 'Peak Hold', span: 1, defaultOn: false, hint: "Every bar holds its peak a moment." },
    { key: 'testSignal', kind: 'select', label: 'Test Signal', span: 4, default: '', table: PIXEL_TEST_SIGNALS, hint: "In Preview only: the elements with nothing behind them move, bars and needles to a signal and readings stepping, so the screen can be judged with nothing connected. Never in an exported plug-in.", options: PIXEL_TEST_SIGNALS.map((value) => [value, PIXEL_TEST_SIGNAL_LABELS[value]]) },
  ] },
  { title: 'Layouts', fields: [
    { key: 'layoutTransition', kind: 'segmented', label: 'Transition', span: 2, default: 'none', ariaLabel: 'Layout transition', hint: "Animate the new layout in when switching (runtime preview).", options: [['none', 'None'], ['fade', 'Fade in'], ['slide', 'Slide in']] },
    { key: 'transitionMs', kind: 'scrub', label: 'Duration', span: 2, round: true, clamp: 'min', min: 0, max: 2000, step: 50, default: 250, hint: "Transition length (ms)." },
  ] },
  { title: 'Animation', fields: [
    { key: 'animMode', kind: 'select', label: 'Mode', span: 4, default: 'off', hint: "Dot-matrix animation played behind the elements. File = GIF/APNG or a sprite sheet; Preset = built-in effects.", options: [['off', 'Off'], ['file', 'File (GIF / sprite sheet)'], ['preset', 'Preset']] },
    { slot: 'animFile', when: (values) => String(values?.animMode ?? 'off') === 'file' },
    { key: 'animPreset', kind: 'select', label: 'Preset', span: 2, default: 'wave', hint: "Built-in dot-matrix effect.", options: ANIM_PRESETS, when: animPreset },
    { key: 'animSpeed', kind: 'scrub', label: 'Speed', span: 2, min: 0.1, max: 5, step: 0.1, default: 1, hint: "Preset speed multiplier.", when: animPreset },
    { key: 'animColour', kind: 'toggle', label: 'Colour', span: 1, defaultOn: false, hint: "Hue-cycling colour for the preset.", when: animPreset },
  ] },
];

// The Keyboard's (KeyboardEditor.svelte draws them: Action & light, Notes in). Its numbers stand alone,
// with no cell round them and no reset, as the editor always drew them.
export const KEYBOARD_MOTION_GROUPS = [
  { title: 'Action & light', fields: [
    { key: 'keyTravel', kind: 'select', label: 'Travel', span: 2, default: 'flat', hint: 'Flat: a held key takes the held colour at once. Dip: it goes down, its front lip closing up and a shadow falling from the keys behind, and comes back up over the release time.', options: [['flat', 'Flat'], ['dip', 'Dip']] },
    { key: 'pressMs', kind: 'number', label: 'Press ms', bare: true, reset: false, min: 0, max: 400, step: 5, default: 40 },
    { key: 'releaseMs', kind: 'number', label: 'Release ms', bare: true, reset: false, min: 0, max: 1200, step: 10, default: 90 },
    { key: 'spring', kind: 'number', label: 'Spring %', bare: true, reset: false, percent: true, min: 0, max: 100, step: 5, default: 0 },
    { key: 'keyGlow', kind: 'number', label: 'Glow %', bare: true, reset: false, percent: true, min: 0, max: 100, step: 5, default: 0 },
    { key: 'colourBy', kind: 'select', label: 'Light', span: 2, default: 'held', hint: 'The colour a sounding key lights in: the held colour, paler the softer it was played, or each note its own colour.', options: [['held', 'Held colour'], ['velocity', 'By velocity'], ['pitch', 'By note (rainbow)']] },
    { key: 'afterglowMs', kind: 'number', label: 'Afterglow ms', bare: true, reset: false, min: 0, max: 3000, step: 50, default: 0 },
    { key: 'lightGuide', kind: 'toggle', label: 'Light guide', span: 1, defaultOn: false, hint: 'A lamp above each key, lit while it sounds, as on a light-up keyboard.' },
  ] },
  { title: 'Notes in', fields: [
    { key: 'echo', kind: 'toggle', label: 'Echo', span: 1, defaultOn: false, hint: 'Light the keys for notes arriving on MIDI in. It only shows them: nothing is sent. Off by default, as a synth that echoes what you play back to its MIDI out would light every key twice.' },
    { key: 'echoChannel', kind: 'number', label: 'Echo ch', bare: true, reset: false, min: 0, max: 16, step: 1, default: 0, when: (values) => values?.echo === true },
    { key: 'demo', kind: 'select', label: 'Demo', span: 2, default: 'off', hint: 'Plays a phrase or chords on the keys in Preview, so the keyboard moves with nothing plugged in. It lights keys and sends no note, and never plays in an exported plug-in.', options: [['off', 'Off'], ['phrase', 'A phrase'], ['chords', 'Chords']] },
  ] },
];

const motion = (fields) => [{ title: 'Motion', fields }];

/**
 * Every component's motion: its section, the types that carry it (a Meter section is a Progress
 * bar's too, but its motion is the Meter's), the inspector tab that edits it (`tab`, `tabLabel`: as
 * panels/PropertiesPanel.svelte names it) and its fields, in groups.
 */
export const COMPONENT_MOTION = Object.freeze([
  { section: 'Meter', types: ['Meter'], tab: 'meter', tabLabel: 'Meter', groups: motion(METER_MOTION_FIELDS) },
  { section: 'Display', types: ['LcdDisplay'], tab: 'display', tabLabel: 'Display', groups: LCD_MOTION_GROUPS },
  { section: 'Keyboard', types: ['Keyboard'], tab: 'keyboard', tabLabel: 'Keyboard', groups: KEYBOARD_MOTION_GROUPS },
  { section: 'Pixel', types: ['PixelDisplay'], tab: 'pixel', tabLabel: 'Pixels', groups: PIXEL_MOTION_GROUPS },
  { section: 'Envelope', types: ['Envelope'], tab: 'envelope', tabLabel: 'Envelope', groups: motion(ENVELOPE_MOTION_FIELDS) },
  { section: 'Joystick', types: ['VectorJoystick'], tab: 'joystick', tabLabel: 'Joystick', groups: motion(JOYSTICK_MOTION_FIELDS) },
  { section: 'StepSequencer', types: ['StepSequencer'], tab: 'stepsequencer', tabLabel: 'Sequencer', groups: motion(STEP_SEQUENCER_MOTION_FIELDS) },
  { section: 'Ribbon', types: ['Ribbon', 'PitchWheel', 'ModWheel'], tab: 'ribbon', tabLabel: 'Ribbon', groups: motion(RIBBON_MOTION_FIELDS) },
  { section: 'DrumPads', types: ['DrumPads'], tab: 'drumpads', tabLabel: 'Drum Pads', groups: motion(DRUM_PAD_MOTION_FIELDS) },
  { section: 'Crossfader', types: ['Crossfader'], tab: 'crossfader', tabLabel: 'Crossfader', groups: motion(CROSSFADER_MOTION_FIELDS) },
  { section: 'Curve', types: ['CurveDisplay'], tab: 'curve', tabLabel: 'Curve', groups: motion(CURVE_MOTION_FIELDS) },
  { section: 'ChordPad', types: ['ChordPad'], tab: 'chordpad', tabLabel: 'Chord Pad', groups: motion(CHORDPAD_MOTION_FIELDS) },
  { section: 'Arp', types: ['Arp'], tab: 'arp', tabLabel: 'Arp', groups: motion(ARP_MOTION_FIELDS) },
  { section: 'NoteRibbon', types: ['NoteRibbon'], tab: 'noteribbon', tabLabel: 'Ribbon Keys', groups: motion(NOTERIBBON_MOTION_FIELDS) },
  { section: 'Transport', types: ['Transport'], tab: 'transport', tabLabel: 'Transport', groups: motion(TRANSPORT_MOTION_FIELDS) },
  { section: 'Matrix', types: ['Matrix'], tab: 'matrix', tabLabel: 'Matrix', groups: motion(MATRIX_MOTION_FIELDS) },
  { section: 'Looper', types: ['Looper'], tab: 'looper', tabLabel: 'Looper', groups: motion(LOOPER_MOTION_FIELDS) },
  { section: 'Macro', types: ['Macro'], tab: 'macro', tabLabel: 'Macro', groups: motion(MACRO_MOTION_FIELDS) },
  { section: 'Turing', types: ['Turing'], tab: 'turing', tabLabel: 'Turing', groups: motion(TURING_MOTION_FIELDS) },
  { section: 'Recorder', types: ['Recorder'], tab: 'recorder', tabLabel: 'Recorder', groups: motion(RECORDER_MOTION_FIELDS) },
  { section: 'Orbit', types: ['Orbit'], tab: 'orbit', tabLabel: 'Orbit', groups: motion(ORBIT_MOTION_FIELDS) },
  { section: 'Kinetic', types: ['Kinetic'], tab: 'kinetic', tabLabel: 'Kinetic', groups: motion(KINETIC_MOTION_FIELDS) },
  { section: 'Constellation', types: ['Constellation'], tab: 'constellation', tabLabel: 'Constellation', groups: motion(CONSTELLATION_MOTION_FIELDS) },
  { section: 'Timbre', types: ['Timbre'], tab: 'timbre', tabLabel: 'Timbre', groups: motion(TIMBRE_MOTION_FIELDS) },
  { section: 'Router', types: ['Router'], tab: 'router', tabLabel: 'Router', groups: motion(ROUTER_MOTION_FIELDS) },
  { section: 'Phrase', types: ['Phrase'], tab: 'phrase', tabLabel: 'Phrase', groups: motion(PHRASE_MOTION_FIELDS) },
  { section: 'Setlist', types: ['Setlist'], tab: 'setlist', tabLabel: 'Setlist', groups: motion(SETLIST_MOTION_FIELDS) },
  { section: 'Harmoniser', types: ['Harmoniser'], tab: 'harmoniser', tabLabel: 'Harmoniser', groups: motion(HARMONISER_MOTION_FIELDS) },
  { section: 'SplitZone', types: ['SplitZone'], tab: 'splitzone', tabLabel: 'Zones', groups: motion(SPLIT_ZONE_MOTION_FIELDS) },
  { section: 'Constraint', types: ['Constraint'], tab: 'constraint', tabLabel: 'Constraint', groups: motion(CONSTRAINT_MOTION_FIELDS) },
  { section: 'Numpad', types: ['Numpad'], tab: 'numpad', tabLabel: 'Numpad', groups: motion(NUMPAD_MOTION_FIELDS) },
  { section: 'Panic', types: ['Panic'], tab: 'panic', tabLabel: 'Panic', groups: motion(PANIC_MOTION_FIELDS) },
  { section: 'Label', types: ['Label'], tab: 'labelmotion', tabLabel: 'Label', groups: motion(LABEL_MOTION_FIELDS) },
  { section: 'Combobox', types: ['Combobox'], tab: 'combobox', tabLabel: 'Combobox', groups: motion(COMBOBOX_MOTION_FIELDS) },
  { section: 'Listbox', types: ['Listbox'], tab: 'listbox', tabLabel: 'Listbox', groups: motion(LISTBOX_MOTION_FIELDS) },
  { section: 'TextInput', types: ['TextInput'], tab: 'textinput', tabLabel: 'Text Input', groups: motion(TEXT_INPUT_MOTION_FIELDS) },
  { section: 'Spinner', types: ['Number', 'Range'], tab: 'spinner', tabLabel: 'Number', groups: motion(SPINNER_MOTION_FIELDS) },
  { section: 'Progress', types: ['ProgressBar'], tab: 'progress', tabLabel: 'Progress', groups: motion(PROGRESS_MOTION_FIELDS) },
  { section: 'Shape', types: ['Shape'], tab: 'shape', tabLabel: 'Shape', groups: motion(SHAPE_MOTION_FIELDS) },
  { section: 'TabContainer', types: ['TabContainer'], tab: 'tabcontainer', tabLabel: 'Pages', groups: motion(TAB_MOTION_FIELDS) },
  { section: 'ScrollArea', types: ['ScrollArea'], tab: 'scrollarea', tabLabel: 'Scroll', groups: motion(SCROLL_MOTION_FIELDS) },
  { section: 'Image', types: ['Image'], tab: 'image', tabLabel: 'Image', groups: motion(IMAGE_MOTION_FIELDS) },
  { section: 'Frame', types: ['Group', 'Container'], tab: 'frame', tabLabel: 'Frame', groups: motion(FRAME_MOTION_FIELDS) },
  { section: 'MenuBar', types: ['MenuBar'], tab: 'menubar', tabLabel: 'Menu bar', groups: motion(MENU_BAR_MOTION_FIELDS) },
]);

const typeOf = (control) => String(control?._children?.Core?.controlType ?? '');

/** The motion a control has: the registry's entries for its type whose section it carries. */
export function motionOf(control) {
  const type = typeOf(control);
  return COMPONENT_MOTION.filter((entry) => entry.types.includes(type) && control?._children?.[entry.section]);
}

/** The inspector tab's label for a control's motion section (a Range's Spinner tab says Range). */
export function motionTabLabel(entry, control) {
  return entry.section === 'Spinner' && typeOf(control) === 'Range' ? 'Range' : entry.tabLabel;
}

/** What a field's value is when nothing has changed it. */
function fieldDefault(field) {
  if (field.kind === 'toggle') return field.defaultOn === true;
  return field.default;
}

function fieldValue(field, values) {
  const stored = values?.[field.key];
  if (field.kind === 'toggle') return toggleOn(field, stored);
  return stored ?? fieldDefault(field);
}

/**
 * The fields of a section that are on: each shown field whose value is not what it is when nothing has
 * changed it, with what it is in words, as the inspector labels it ("Slide", "Demo: Tour").
 */
export function motionOn(entry, values) {
  const on = [];
  for (const group of entry.groups) {
    for (const field of group.fields) {
      if (!field.key || !fieldShown(field, values)) continue;
      const value = fieldValue(field, values);
      if (value === fieldDefault(field)) continue;
      on.push({ key: field.key, field, value, words: motionWords(field, value) });
    }
  }
  return on;
}

/** A setting in words, as the inspector labels it: "Slide", "Slide off", "Demo: Tour", "Morph 300". */
export function motionWords(field, value) {
  if (field.kind === 'toggle') return value ? field.label : `${field.label} off`;
  if (field.kind === 'select') {
    const option = selectOptions(field).find(([option]) => option === value);
    return `${field.label}: ${option ? option[1] : String(value)}`;
  }
  if (field.kind === 'range' && field.percent) return `${field.label.replace(/\s*%$/, '')} ${Math.round(Number(value) * 100)}%`;
  return `${field.label} ${value}`;
}

/** Everything a control's motion has on, across its sections: `[{ entry, on }]`, and how many. */
export function motionSummary(control) {
  const sections = motionOf(control).map((entry) => ({ entry, on: motionOn(entry, control._children[entry.section]) }));
  return { sections, count: sections.reduce((sum, { on }) => sum + on.length, 0) };
}

/**
 * The field a preset's setting path names, for a label: the section's motion fields first, then the
 * inspector's field set for the section; null for a setting nothing here describes (a part's).
 */
export function fieldForPath(path) {
  const [section, key, ...rest] = String(path ?? '').split('.');
  if (!key || rest.length) return null;
  for (const entry of COMPONENT_MOTION) {
    if (entry.section !== section) continue;
    for (const group of entry.groups) {
      const field = group.fields.find((candidate) => candidate.key === key);
      if (field) return field;
    }
  }
  return (FIELD_SETS[section] ?? []).find((candidate) => candidate.key === key) ?? null;
}

/** A preset's setting in words: the field's own label where one describes it, else its path. */
export function settingWords(path, value) {
  const field = fieldForPath(path);
  if (field) return motionWords(field, value);
  const name = String(path).split('.').slice(1).join(' › ').replace(/([a-z0-9])([A-Z])/g, '$1 $2').toLowerCase();
  const shown = typeof value === 'string' ? value : JSON.stringify(value);
  return `${name.charAt(0).toUpperCase()}${name.slice(1)}: ${shown}`;
}

/**
 * What of each control's own motion has no place on a scene's clock, and so is none of its scenes: its
 * transitions, which ease a state change rather than play over time (a Knob's Lift, Grip and Readout),
 * and its component's own motion, settings of its section (above: a Tab container's Slide). The
 * Designer lists them under Controls' own, off the timeline, with the way into the Animation tab, where
 * they are edited. `[{ controlId, name, transitions, motion }]`, each a list of words, for the controls
 * that have any.
 *
 * Here rather than in utils/sceneModel.js beside the scenes: the panel runtime and every control's
 * renderer import sceneModel.js, so the exported player does, and this reads the inspector's field sets
 * (motionSummary's words), 74 kB a running panel has no other use for.
 */
export function controlsOffTimeline(controls) {
  const out = [];
  for (const control of flatControls(controls ?? [])) {
    const controlId = control?._children?.Core?.id;
    if (!controlId) continue;
    const transitions = Object.entries(control._children.Animations?._children ?? {})
      .filter(([, node]) => String(node?.kind ?? 'transition') === 'transition')
      .map(([name]) => name);
    const motion = motionSummary(control).sections.flatMap(({ on }) => on.map((item) => item.words));
    if (transitions.length || motion.length) out.push({ controlId, name: String(control._children.Core.name || controlId), transitions, motion });
  }
  return out;
}

