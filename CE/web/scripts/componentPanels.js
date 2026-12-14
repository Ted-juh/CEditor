// componentPanels.js — the Components showcase: a folder a component, a panel for each group of that
// component's built-in animation presets (docs/design/component-presets.md). The Knob is the first:
// CE/panels/Components/Knob/, one panel a group, each in a control set of its own, every knob wearing
// one built-in preset, applied as the library applies it (linked, and carried by the panel), with a
// caption under it: the preset's name, what plays it and what you see.
//
// The presets are utils/knobPresets.js; this only lays them out. Change a preset there, run
// export-showcases.mjs, and the panels follow.

import { panelMaker, frames, COMPONENT_KIND, svg, picture } from './festivalKit.js';
import { KNOB_PRESETS, KNOB_PRESET_GROUPS } from '../src/CE_Application/utils/knobPresets.js';
import { SLIDER_PRESETS, SLIDER_PRESET_GROUPS } from '../src/CE_Application/utils/sliderPresets.js';
import { BUTTON_PRESETS, BUTTON_PRESET_GROUPS } from '../src/CE_Application/utils/buttonPresets.js';
import { CHOICE_PRESETS, CHOICE_PRESET_GROUPS } from '../src/CE_Application/utils/choicePresets.js';
import { METER_PRESETS, METER_PRESET_GROUPS } from '../src/CE_Application/utils/meterPresets.js';
import { LCD_PRESETS } from '../src/CE_Application/utils/lcdPresets.js';
import { KEYBOARD_PRESETS } from '../src/CE_Application/utils/keyboardPresets.js';
import { PIXEL_PRESETS } from '../src/CE_Application/utils/pixelPresets.js';
import { ENVELOPE_PRESETS } from '../src/CE_Application/utils/envelopePresets.js';
import { JOYSTICK_PRESETS } from '../src/CE_Application/utils/joystickPresets.js';
import { STEP_SEQUENCER_PRESETS } from '../src/CE_Application/utils/stepSequencerPresets.js';
import { WHEEL_PRESETS } from '../src/CE_Application/utils/wheelPresets.js';
import { DRUM_PAD_PRESETS } from '../src/CE_Application/utils/drumPadPresets.js';
import { CROSSFADER_PRESETS } from '../src/CE_Application/utils/crossfaderPresets.js';
import { CHORD_ARP_PRESETS } from '../src/CE_Application/utils/chordArpPresets.js';
import { NOTE_RIBBON_PRESETS } from '../src/CE_Application/utils/noteRibbonPresets.js';
import { TRANSPORT_PRESETS } from '../src/CE_Application/utils/transportPresets.js';
import { MATRIX_PRESETS } from '../src/CE_Application/utils/matrixPresets.js';
import { LOOPER_PRESETS } from '../src/CE_Application/utils/looperPresets.js';
import { shapePoints } from '../src/CE_Application/utils/looperMotion.js';
import { MACRO_PRESETS } from '../src/CE_Application/utils/macroPresets.js';
import { TURING_PRESETS } from '../src/CE_Application/utils/turingPresets.js';
import { RECORDER_PRESETS } from '../src/CE_Application/utils/recorderPresets.js';
import { ORBIT_PRESETS } from '../src/CE_Application/utils/orbitPresets.js';
import { KINETIC_PRESETS } from '../src/CE_Application/utils/kineticPresets.js';
import { CONSTELLATION_PRESETS } from '../src/CE_Application/utils/constellationPresets.js';
import { TIMBRE_PRESETS } from '../src/CE_Application/utils/timbrePresets.js';
import { ROUTER_PRESETS } from '../src/CE_Application/utils/routerPresets.js';
import { PHRASE_PRESETS } from '../src/CE_Application/utils/phrasePresets.js';
import { SETLIST_PRESETS } from '../src/CE_Application/utils/setlistPresets.js';
import { HARMONISER_PRESETS } from '../src/CE_Application/utils/harmoniserPresets.js';
import { SPLIT_ZONE_PRESETS } from '../src/CE_Application/utils/splitZonePresets.js';
import { CONSTRAINT_PRESETS } from '../src/CE_Application/utils/constraintPresets.js';
import { NUMPAD_PRESETS } from '../src/CE_Application/utils/numpadPresets.js';
import { PANIC_PRESETS } from '../src/CE_Application/utils/panicPresets.js';
import { STRIP_PRESETS } from '../src/CE_Application/utils/stripPresets.js';
import { LABEL_PRESETS } from '../src/CE_Application/utils/labelPresets.js';
import { COMBOBOX_PRESETS } from '../src/CE_Application/utils/comboboxPresets.js';
import { LISTBOX_PRESETS } from '../src/CE_Application/utils/listboxPresets.js';
import { TEXT_INPUT_PRESETS } from '../src/CE_Application/utils/textInputPresets.js';
import { NUMBER_PRESETS, RANGE_PRESETS } from '../src/CE_Application/utils/spinnerPresets.js';
import { PROGRESS_PRESETS } from '../src/CE_Application/utils/progressPresets.js';
import { SHAPE_PRESETS } from '../src/CE_Application/utils/shapePresets.js';
import { TAB_PRESETS } from '../src/CE_Application/utils/tabPresets.js';
import { SCROLL_PRESETS } from '../src/CE_Application/utils/scrollPresets.js';
import { IMAGE_PRESETS } from '../src/CE_Application/utils/imagePresets.js';
import { FRAME_PRESETS } from '../src/CE_Application/utils/framePresets.js';
import { MENU_BAR_PRESETS } from '../src/CE_Application/utils/menuBarPresets.js';
import { CURVE_PRESETS } from '../src/CE_Application/utils/curvePresets.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { LCD_PALETTES } from '../src/CE_Application/editor/LcdDisplayRenderer.svelte';
import { applyPresetPatch } from '../src/CE_Application/utils/animationPresetModel.js';
import { setNestedValue } from '../src/CE_Application/stores/controlTreeUtils.js';
import { getControlSet } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { knobTrackOf } from '../src/CE_Application/utils/knobTrack.js';

/** Write a patch as the editor writes one (stores/controls.js applyControlPatch, one path at a time). */
function applyPatch(control, patch) {
  for (const [path, value] of Object.entries(patch)) setNestedValue(control, path, value);
}

/**
 * Put a built-in preset on a control as Apply does; the panel carries what it puts on. With `setId`,
 * judged as that set draws the control too, as the library judges it (a key's lamp it does not draw).
 */
function wear(control, entry, carried, setId = '') {
  const drawn = setId ? resolveControlForSet(control, getControlSet(setId)) : null;
  const { patch, reason } = applyPresetPatch(control, entry.preset, { drawn });
  if (!patch) throw new Error(`${entry.id} does not fit ${control._children.Core.name}: ${reason}`);
  applyPatch(control, patch);
  // What follows it follows the panel's copy, an animation or the settings it set (the control's link,
  // utils/presetSettings.js), so the panel carries it, as Apply does (stores/animationPresetLibrary.js).
  if (Object.keys(entry.preset.animations).length || Object.keys(entry.preset.fields ?? {}).length) carried.set(entry.preset.id, entry.preset);
}

const pascal = (slug) => slug.replace(/(^|-)([a-z])/g, (_, __, c) => c.toUpperCase());

// Each group's panel: its control set, the panel's colour and its words' colours, and where each knob
// starts (a knob that stamps MAX starts near the top, one that overloads just under 90%).
const LOOKS = {
  numbers: { set: 'graphite-studio', bg: 'FF16181B', ink: 'FFE8EAED', how: 'FF5AB4FF', what: 'FF9AA3AD' },
  ticks: { set: 'chronograph', bg: 'FF121416', ink: 'FFEDEDE8', how: 'FFFFC857', what: 'FFA2A7AD' },
  touch: { set: 'edge-light', bg: 'FF1B1D20', ink: 'FFEDEFF2', how: 'FF7FD1C7', what: 'FFA0A8B0' },
  turning: { set: 'arc-line', bg: 'FF15171A', ink: 'FFE9ECEF', how: 'FFFF9F5A', what: 'FF9EA6AE' },
  attention: { set: 'touch-encoder', bg: 'FF101317', ink: 'FFE6EEF6', how: 'FF8FD3FF', what: 'FF98A4B0' },
  gestures: { set: 'hex-drive', bg: 'FF17181A', ink: 'FFEDEDED', how: 'FFFFD166', what: 'FFA3A3A3' },
  words: { set: 'heritage', bg: 'FF1C1A17', ink: 'FFF1EADC', how: 'FFE0B062', what: 'FFAFA594' },
};
const STARTS = { 'max-stamp': 0.9, overload: 0.8, 'rise-to-value': 0.65, 'fall-to-value': 0.3, 'ring-sweep': 0.4, 'from-the-synth': 0.4 };

const TILE_W = 270;
const TILE_H = 262;
const KNOB = 136;
const TOP = 96;
const READOUT_ROOM = 30;
const THROW_ROOM = 46;      // a word thrown from the tip: 14 px out, its flight, and half its height

/** The small scripts a group's panel runs: a stand-in synth for From the synth, and "look here". */
function addScripts(f, entries, noun) {
  if (entries.some((entry) => entry.slug === 'from-the-synth')) {
    // Nothing is plugged in, so a script plays the synth: a new value every two and a half seconds,
    // which the control hears as one from outside. Moving it yourself flashes nothing.
    f.script('The synth', `// Stands in for a synth sending this ${noun} new values: a value from outside, which the
// From the synth preset answers and ${noun === 'knob' ? 'a turn' : 'a move'} by hand does not.
function send() {
  set('FromTheSynth.normalizedValue', 0.15 + Math.random() * 0.7);
  after(2500, send);
}
after(1200, send);
`);
  }
  if (entries.some((entry) => entry.slug === 'reach-full')) {
    // Reach full is played by a script, as a panel would play it to say "look here".
    f.script('Look here', `// Plays the Reach full ${noun}'s own animation every four seconds, as a panel would to draw
// the eye to one control: ce.anim.play(control, animation).
function lookHere() {
  ce.anim.play('ReachFull', 'reachFull');
  after(4000, lookHere);
}
after(1500, lookHere);
`);
  }
}

/** A panel of one group: its knobs in rows of three, or four when there are more than nine, each with its caption. */
function groupPanel(group) {
  const look = LOOKS[group.id];
  const entries = KNOB_PRESETS.filter((entry) => entry.group === group.id);
  const columns = entries.length > 9 ? 4 : 3;
  const rows = Math.ceil(entries.length / columns);
  const width = columns * TILE_W + 60;
  const height = TOP + rows * TILE_H + 24;
  const f = panelMaker(`knob-${group.id}`, `Knob ${group.label}`, { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  const carried = new Map();
  f.label('Title', `Knob · ${group.label}`, 30, 22, 520, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', `${group.note}. Each knob wears one built-in preset: Preview (F5) plays it.`, 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });

  entries.forEach((entry, i) => {
    const x = 30 + (i % columns) * TILE_W;
    const y = TOP + Math.floor(i / columns) * TILE_H;
    const name = { 'name-value': 'Cutoff', decode: 'Resonance' }[entry.slug] ?? pascal(entry.slug);
    // A preset that shows the readout hangs it past the dial, and one that throws words from the
    // pointer's tip throws them past it, where the knob's own box would cut them off: such a knob
    // gets a box with room round the dial, the dial kept the size the others are.
    const readout = entry.preset.fields['Behavior.showHandleLabels'] === true;
    const throws = Object.values(entry.preset.animations).some((node) => node.kind === 'emit' && node.from !== 'centre');
    const room = throws ? THROW_ROOM : readout ? READOUT_ROOM : 0;
    const box = KNOB + 2 * room;
    const knob = f.add('Knob', name, Math.round(x + (TILE_W - box) / 2), y - (box - KNOB) / 2, box, box);
    const behavior = knob._children.Behavior;
    Object.assign(behavior, entry.knob);
    // Where it starts, as a share of its range: a knob of 0 to 100 starts at 50, not at 0.5.
    const [low, high] = [Number(behavior.min ?? 0), Number(behavior.max ?? 1)];
    behavior.defaultCurrentValue = low + (high - low) * (STARTS[entry.slug] ?? 0.5);
    if (room) behavior.circularDiameter = Math.round(2 * knobTrackOf(resolveControlForSet(knob, getControlSet(look.set)), KNOB, KNOB).radius);
    // Large enough to read from across the panel; a knob's own readout is set for a cramped one.
    if (readout) knob._children.Parts._children.labelCurrent._children.Text._children.Font.size = 14;
    knob._children.Core.description = `${entry.name}: ${entry.what}.`;
    let captionTop = y + KNOB + 10;
    if (entry.on === 'label') {
      // A knob has no words of its own: its name is a Label, and that Label wears the preset.
      const shows = f.label(`${name}Name`, '', x + 25, y + KNOB + 4, TILE_W - 50, 22, { size: 14, colour: look.how, family: 'JetBrains Mono', weight: 600 });
      shows._children.Text.shows = entry.label?.shows ?? 'name';
      shows._children.Text.showsControl = knob._children.Core.id;
      shows._children.Core.attachedTo = knob._children.Core.id;
      wear(shows, entry, carried);
      captionTop += 22;
    } else {
      wear(knob, entry, carried);
    }
    f.label(`${name}Caption`, entry.name, x + 10, captionTop, TILE_W - 20, 22, { size: 16, colour: look.ink });
    f.label(`${name}How`, entry.how.toUpperCase(), x + 10, captionTop + 22, TILE_W - 20, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600 });
    f.label(`${name}What`, entry.what, x + 14, captionTop + 40, TILE_W - 28, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25 });
  });

  addScripts(f, entries, 'knob');
  const panel = f.scenes([]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

/**
 * Together: scenes over a row of knobs rather than a preset on one. Sweep in is the built-in scene
 * preset Knobs sweep in, repeated over the row; Wave runs a wiggle along it, over and over; Follow the
 * leader moves four knobs' drawings after the first one's value, on a spring.
 */
function together() {
  const look = { set: 'diesel', bg: 'FF141518', ink: 'FFEDEEF0', how: 'FFB59CFF', what: 'FF9FA4AB' };
  const width = 900;
  const height = 560;
  const f = panelMaker('knob-together', 'Knob Together', { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  f.label('Title', 'Knob · Together', 30, 22, 520, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', 'scenes over a row of knobs: a scene preset plays one effect on many, each a little after the last.', 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });
  const lanes = [
    ['Sweep', 'Sweep in', 'PANEL OPENS', 'each knob sweeps in, 150 ms after the last'],
    ['Wave', 'Wave', 'ALWAYS', 'a wiggle runs along the row'],
    ['Follow', 'Follow the leader', 'TURN THE FIRST', 'the others\' drawings follow it, on a spring'],
  ];
  const D = 84;
  lanes.forEach(([key, name, how, what], lane) => {
    const y = 104 + lane * 148;
    f.label(`${key}Caption`, name, 30, y + 12, 200, 22, { size: 16, colour: look.ink, align: 'left' });
    f.label(`${key}How`, how, 30, y + 36, 200, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600, align: 'left' });
    f.label(`${key}What`, what, 30, y + 54, 200, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25, align: 'left' });
    for (let k = 0; k < 5; k += 1) {
      const knob = f.add('Knob', `${key}${k + 1}`, 250 + k * 124, y, D, D);
      knob._children.Behavior.defaultCurrentValue = key === 'Sweep' ? [0.7, 0.55, 0.4, 0.62, 0.3][k] : 0.5;
      if (key === 'Follow' && k === 0) knob._children.Core.description = 'The leader: turn it.';
    }
  });
  const sweep = { kind: 'value', easing: 'inOutCubic', iterations: 1, frames: [{ at: 0, value: 0 }, { at: 0.55, value: 1 }, { at: 1 }] };
  const wiggle = { kind: 'value', easing: 'inOutSine', iterations: 1, frames: [{ at: 0 }, { at: 0.15, by: 0.08 }, { at: 0.35, by: -0.08 }, { at: 0.55, by: 0.05 }, { at: 0.75, by: -0.02 }, { at: 1 }] };
  const follow = { kind: 'value', easing: 'linear', iterations: 1, frames: [{ at: 0, value: 0 }, { at: 1, value: 1 }] };
  for (let k = 0; k < 5; k += 1) {
    f.clip(`Sweep${k + 1}`, 'Value', 300 + k * 150, sweep, 1200, 0);
    f.clip(`Wave${k + 1}`, 'Value', 400 + k * 140, wiggle, 700, 1);
    if (k > 0) f.clip(`Follow${k + 1}`, 'Value', 0, follow, 1000, 2);
  }
  return f.scenes([
    { name: 'Sweep in', length: 300 + 4 * 150 + 1200, loop: false },
    { name: 'Wave', length: 3200, loop: true },
    { name: 'Follow the leader', length: 1000, trigger: { type: 'script' }, loop: false, clock: { source: 'value', control: 'Follow1', follow: 'spring' } },
  ]);
}

export const KNOB_PANELS = [
  ...KNOB_PRESET_GROUPS.map((group) => [`knob-${group.id}`, () => groupPanel(group)]),
  ['knob-together', together],
];

// --- The Slider ----------------------------------------------------------------------------------
//
// Vertical faders, a row of tiles a panel, each in a set of its own: a fader's own looks (a dot, a
// console cap, a billet, a lens) and its fill colours differ from set to set as much as a knob's.

const SLIDER_LOOKS = {
  // Soft is a set for a light panel, and its readout is its label ink (control.readout): on a dark
  // ground the readouts this panel is about would not show, so it is on Soft's own panel colour.
  numbers: { set: 'soft', bg: 'FFE8EAEE', ink: 'FF1C1E26', how: 'FF4A44C2', what: 'FF4A4F5C' },
  // Small ticks between the big ones, so "big, then small" has both.
  ticks: { set: 'dual-scale', bg: 'FF121416', ink: 'FFEDEDE8', how: 'FFFFC857', what: 'FFA2A7AD', settings: { showTicks: true, majorTickCount: 6, minorTickCount: 4 } },
  touch: { set: 'broadcast', bg: 'FF1B1D20', ink: 'FFEDEFF2', how: 'FF7FD1C7', what: 'FFA0A8B0' },
  moving: { set: 'frost', bg: 'FF15171A', ink: 'FFE9ECEF', how: 'FFFFD166', what: 'FF9EA6AE' },
  attention: { set: 'backlit', bg: 'FF101317', ink: 'FFE6EEF6', how: 'FF8FD3FF', what: 'FF98A4B0' },
  gestures: { set: 'carbon', bg: 'FF17181A', ink: 'FFEDEDED', how: 'FFFFD166', what: 'FFA3A3A3', settings: { showTicks: true } },
  words: { set: 'blueprint', bg: 'FF141A22', ink: 'FFE6EEF6', how: 'FF8EC5FF', what: 'FF9FB0C2' },
};
const SLIDER_STARTS = { 'max-stamp': 0.9, overload: 0.8, 'rise-to-value': 0.65, 'fall-to-value': 0.3, 'fill-sweep': 0.4, 'from-the-synth': 0.4 };
const SLIDER_TILE_W = 230;
const SLIDER_TILE_H = 340;
const FADER_W = 64;
const FADER_H = 220;
const SIDE_ROOM = 70;       // a readout, or a word thrown, beside the cap: to the right of the track

/** A panel of one group of the Slider's presets: its faders in a row, or two rows of six or four. */
function sliderGroupPanel(group) {
  const look = SLIDER_LOOKS[group.id];
  const entries = SLIDER_PRESETS.filter((entry) => entry.group === group.id);
  const columns = entries.length <= 6 ? entries.length : entries.length > 8 ? 6 : 4;
  const rows = Math.ceil(entries.length / columns);
  const width = columns * SLIDER_TILE_W + 60;
  const height = TOP + rows * SLIDER_TILE_H + 24;
  const f = panelMaker(`slider-${group.id}`, `Slider ${group.label}`, { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  const carried = new Map();
  f.label('Title', `Slider · ${group.label}`, 30, 22, 520, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', `${group.note}. Each slider wears one built-in preset: Preview (F5) plays it.`, 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });

  entries.forEach((entry, i) => {
    const x = 30 + (i % columns) * SLIDER_TILE_W;
    const y = TOP + Math.floor(i / columns) * SLIDER_TILE_H;
    const name = { 'name-value': 'Level', decode: 'Pan' }[entry.slug] ?? pascal(entry.slug);
    // A readout rides beside the cap, and words are thrown out to that side: such a fader's box has
    // room beside its track. A vertical track is centred across its box, so the box grows both ways
    // and the track stays in line with the others'.
    const readout = entry.preset.fields['Behavior.showHandleLabels'] === true;
    const throws = Object.values(entry.preset.animations).some((node) => node.kind === 'emit');
    const box = FADER_W + 2 * (readout || throws ? SIDE_ROOM : 0);
    const fader = f.add('Slider', name, Math.round(x + (SLIDER_TILE_W - box) / 2), y, box, FADER_H);
    const behavior = fader._children.Behavior;
    behavior.orientation = 'vertical';
    Object.assign(behavior, look.settings ?? {}, entry.knob);
    const [low, high] = [Number(behavior.min ?? 0), Number(behavior.max ?? 1)];
    behavior.defaultCurrentValue = low + (high - low) * (SLIDER_STARTS[entry.slug] ?? 0.5);
    if (readout) fader._children.Parts._children.labelCurrent._children.Text._children.Font.size = 14;
    fader._children.Core.description = `${entry.name}: ${entry.what}.`;
    let captionTop = y + FADER_H + 12;
    if (entry.on === 'label') {
      // Its name is a Label, and that Label wears the preset.
      const shows = f.label(`${name}Name`, '', x + 15, y + FADER_H + 6, SLIDER_TILE_W - 30, 22, { size: 14, colour: look.how, family: 'JetBrains Mono', weight: 600 });
      shows._children.Text.shows = entry.label?.shows ?? 'name';
      shows._children.Text.showsControl = fader._children.Core.id;
      shows._children.Core.attachedTo = fader._children.Core.id;
      wear(shows, entry, carried);
      captionTop += 22;
    } else {
      wear(fader, entry, carried);
    }
    f.label(`${name}Caption`, entry.name, x + 8, captionTop, SLIDER_TILE_W - 16, 22, { size: 16, colour: look.ink });
    f.label(`${name}How`, entry.how.toUpperCase(), x + 8, captionTop + 22, SLIDER_TILE_W - 16, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600 });
    f.label(`${name}What`, entry.what, x + 10, captionTop + 40, SLIDER_TILE_W - 20, 52, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25 });
  });
  addScripts(f, entries, 'slider');
  const panel = f.scenes([]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

/**
 * Together, on faders: a mixing desk's row. Sweep in sends each fader up to full and back, one after
 * another; Wave runs a wiggle along the row, over and over; Follow the leader moves the other faders'
 * drawings after the first one's value, on a spring.
 */
function sliderTogether() {
  const look = { set: 'aerospace', bg: 'FF121417', ink: 'FFEDEEF0', how: 'FF7FC8FF', what: 'FF9FA4AB' };
  const width = 1100;
  const height = 860;
  const f = panelMaker('slider-together', 'Slider Together', { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  f.label('Title', 'Slider · Together', 30, 22, 520, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', 'scenes over a row of faders: one effect on many, each a little after the last.', 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });
  const lanes = [
    ['Sweep', 'Sweep in', 'PANEL OPENS', 'each fader sweeps up and back, 150 ms after the last'],
    ['Wave', 'Wave', 'ALWAYS', 'a wiggle runs along the row'],
    ['Follow', 'Follow the leader', 'MOVE THE FIRST', 'the others\' drawings follow it, on a spring'],
  ];
  const H = 210;
  lanes.forEach(([key, name, how, what], lane) => {
    const y = 100 + lane * 250;
    f.label(`${key}Caption`, name, 30, y + 70, 220, 22, { size: 16, colour: look.ink, align: 'left' });
    f.label(`${key}How`, how, 30, y + 94, 220, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600, align: 'left' });
    f.label(`${key}What`, what, 30, y + 112, 220, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25, align: 'left' });
    for (let k = 0; k < 8; k += 1) {
      const fader = f.add('Slider', `${key}${k + 1}`, 280 + k * 100, y, 60, H);
      fader._children.Behavior.orientation = 'vertical';
      fader._children.Behavior.defaultCurrentValue = key === 'Sweep' ? [0.7, 0.55, 0.4, 0.62, 0.3, 0.5, 0.66, 0.45][k] : 0.5;
      if (key === 'Follow' && k === 0) fader._children.Core.description = 'The leader: move it.';
    }
  });
  const sweep = { kind: 'value', easing: 'inOutCubic', iterations: 1, frames: [{ at: 0, value: 0 }, { at: 0.55, value: 1 }, { at: 1 }] };
  const wiggle = { kind: 'value', easing: 'inOutSine', iterations: 1, frames: [{ at: 0 }, { at: 0.15, by: 0.08 }, { at: 0.35, by: -0.08 }, { at: 0.55, by: 0.05 }, { at: 0.75, by: -0.02 }, { at: 1 }] };
  const follow = { kind: 'value', easing: 'linear', iterations: 1, frames: [{ at: 0, value: 0 }, { at: 1, value: 1 }] };
  for (let k = 0; k < 8; k += 1) {
    f.clip(`Sweep${k + 1}`, 'Value', 300 + k * 150, sweep, 1200, 0);
    f.clip(`Wave${k + 1}`, 'Value', 400 + k * 120, wiggle, 700, 1);
    if (k > 0) f.clip(`Follow${k + 1}`, 'Value', 0, follow, 1000, 2);
  }
  return f.scenes([
    { name: 'Sweep in', length: 300 + 7 * 150 + 1200, loop: false },
    { name: 'Wave', length: 3400, loop: true },
    { name: 'Follow the leader', length: 1000, trigger: { type: 'script' }, loop: false, clock: { source: 'value', control: 'Follow1', follow: 'spring' } },
  ]);
}

export const SLIDER_PANELS = [
  ...SLIDER_PRESET_GROUPS.map((group) => [`slider-${group.id}`, () => sliderGroupPanel(group)]),
  ['slider-together', sliderTogether],
];


// --- The Button ----------------------------------------------------------------------------------
//
// Buttons in tiles, a panel a group, each in a set of its own: a device key (Tolex's cream cap, Pop's
// paper slip, Machined's hex with its lamp, Rackmount's legend bar) differs from set to set more than
// any other control. Each panel is the set's own panel colour, lightened where a mid grey would not
// let a caption read at 4.5:1 (Machined's and Rackmount's, as drawn under their finish); the captions
// read at 4.96:1 or better on each.

const BUTTON_LOOKS = {
  press: { set: 'tolex', bg: 'FF1C1A17', ink: 'FFF1E6CC', how: 'FFF08A5D', what: 'FFCDBF9E' },
  attention: { set: 'pop', bg: 'FFF6D96B', ink: 'FF1B1B1B', how: 'FF9C1F12', what: 'FF5A4A1E' },
  gestures: { set: 'machined', bg: 'FFC4C8CE', ink: 'FF1B1D20', how: 'FF0A2540', what: 'FF2A2D31' },
  // The second half, on a key's own parts: sets whose keys draw the part each group plays on. A lamp
  // that lights on both kinds of button (Stompbox's amber bar), a rocker that tilts over with a lamp
  // and a guard (Bakelite), a toggle with an O and I legend (Neon), a lamp on a light key (Porcelain).
  light: { set: 'stompbox', bg: 'FF242A2B', ink: 'FFF7F4EC', how: 'FFF2B84B', what: 'FFBDB8AC' },
  switch: { set: 'bakelite', bg: 'FF24262A', ink: 'FFF7F4EC', how: 'FFF08A3C', what: 'FFBDB8AC' },
  words: { set: 'neon', bg: 'FF0E1116', ink: 'FFEAF2FF', how: 'FF6EF2E8', what: 'FF8FA3B8' },
  signals: { set: 'porcelain', bg: 'FFD8D9D4', ink: 'FF202529', how: 'FF0E5A73', what: 'FF3A4045' },
  // Words thrown from the key, in its caption's colour: a set whose caption reads on a dark panel.
  // A timed button held to confirm: a key with a lamp that can fill.
  thrown: { set: 'switchboard', bg: 'FF232932', ink: 'FFF7F4EC', how: 'FF8CBDAC', what: 'FFB8C0CC' },
  hold: { set: 'hi-fi', bg: 'FF32383B', ink: 'FFF7F4EC', how: 'FF99C5B2', what: 'FFB8BCC2' },
};
// What each key says: a word a panel's key would carry, so the row reads as keys rather than labels.
const LEGENDS = {
  sink: 'Play', lift: 'Stop', 'bounce-back': 'Rec', jelly: 'Tap', tilt: 'Shift', 'focus-nod': 'Enter',
  pulse: 'Start', breathe: 'Sleep', wiggle: 'Help', 'beat-pulse': 'Tempo', 'look-here': 'Look', alarm: 'Alarm', 'pop-in': 'New',
  'double-flash': 'Mute', pop: 'Hold', nudge: 'Next', spin: 'Turn', 'wheel-bump': 'Scroll',
  'lamp-fade': 'Power', afterglow: 'Tap', flare: 'Fire', 'breathe-while-on': 'Standby', 'beat-blink': 'Tempo', 'from-the-synth': 'Sync',
  kick: 'Bypass', 'key-lights': 'Hold', 'housing-flash': 'Mute', 'guard-glow': 'Arm', 'caption-turns': 'Loop',
  'roll-in': 'Start', 'push-on-press': 'Next', 'o-i-roll': 'Power', 'hover-fade': 'Info', 'ink-flash': 'Copy', wipe: 'Clear',
  sent: 'Send', refused: 'Delete', pending: 'Hold', done: 'Save', working: 'Sync', alert: 'Alarm',
  'plus-one': 'Like', count: 'Tally', 'says-so': 'Mute', 'sent-word': 'Send', double: 'Boost', 'held-word': 'Hold',
  'lamp-fills': 'Erase', 'key-fills': 'Reset', swell: 'Purge', tremble: 'Wipe', confirmed: 'Commit',
};
// Toggles that start on: one that breathes while on, and one whose key is lit while on.
const STARTS_ON = new Set(['breathe-while-on', 'key-lights']);
const BUTTON_TILE_W = 260;
const BUTTON_TILE_H = 216;
const KEY_W = 200;
const KEY_H = 100;

/** A panel of one group of the Button's presets: rows of three, or four when there are seven or more. */
function buttonGroupPanel(group) {
  const look = BUTTON_LOOKS[group.id];
  const entries = BUTTON_PRESETS.filter((entry) => entry.group === group.id);
  const columns = entries.length >= 7 ? 4 : 3;
  const rows = Math.ceil(entries.length / columns);
  const width = columns * BUTTON_TILE_W + 60;
  const height = TOP + rows * BUTTON_TILE_H + 24;
  const f = panelMaker(`button-${group.id}`, `Button ${group.label}`, { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  const carried = new Map();
  f.label('Title', `Button · ${group.label}`, 30, 22, 520, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', `${group.note}. Each button wears one built-in preset: Preview (F5) plays it.`, 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });

  entries.forEach((entry, i) => {
    const x = 30 + (i % columns) * BUTTON_TILE_W;
    const y = TOP + Math.floor(i / columns) * BUTTON_TILE_H;
    const name = pascal(entry.slug);
    const button = f.add(entry.type ?? 'MomentaryButton', name, x + (BUTTON_TILE_W - KEY_W) / 2, y, KEY_W, KEY_H);
    button._children.Text.content = LEGENDS[entry.slug] ?? entry.name;
    button._children.Core.description = `${entry.name}: ${entry.what}.`;
    if (STARTS_ON.has(entry.slug)) button._children.Behavior.defaultValue = true;
    wear(button, entry, carried, look.set);
    const captionTop = y + KEY_H + 10;
    f.label(`${name}Caption`, entry.name, x + 10, captionTop, BUTTON_TILE_W - 20, 22, { size: 16, colour: look.ink });
    f.label(`${name}How`, entry.how.toUpperCase(), x + 10, captionTop + 22, BUTTON_TILE_W - 20, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600 });
    f.label(`${name}What`, entry.what, x + 14, captionTop + 40, BUTTON_TILE_W - 28, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25 });
  });
  if (entries.some((entry) => entry.slug === 'from-the-synth')) {
    // Nothing is plugged in, so a script plays the synth: it switches the toggle every three
    // seconds, which the toggle hears as a change from outside. Clicking it yourself flashes nothing.
    f.script('The synth', `// Stands in for a synth switching this toggle: a change from outside, which the From the
// synth preset answers and a click does not.
let switchedOn = false;
function send() {
  switchedOn = !switchedOn;
  set('FromTheSynth.normalizedValue', switchedOn ? 1 : 0);
  after(3000, send);
}
after(1200, send);
`);
  }
  if (entries.some((entry) => entry.slug === 'alert')) {
    f.script('Alert', `// Plays the Alert button's own animation every five seconds, as a panel calls for attention:
// ce.anim.play(control, animation).
function alert() {
  ce.anim.play('Alert', 'alert');
  after(5000, alert);
}
after(2000, alert);
`);
  }
  if (entries.some((entry) => entry.slug === 'look-here')) {
    f.script('Look here', `// Plays the Look here button's own animation every four seconds, as a panel would to draw the
// eye to one control: ce.anim.play(control, animation).
function lookHere() {
  ce.anim.play('LookHere', 'lookHere');
  after(4000, lookHere);
}
after(1500, lookHere);
`);
  }
  const panel = f.scenes([]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

/**
 * Together, on a row of keys: Pop in grows each in from nothing as the panel opens, one after
 * another; Wave lifts them in turn, over and over; Ripple sends a press along the row from the first,
 * each time it is clicked; Chase runs a light along the bars printed on the keys, a part of each.
 */
function buttonTogether() {
  const look = { set: 'rackmount', bg: 'FFBFC2C6', ink: 'FF1B1B1D', how: 'FF0A2540', what: 'FF2A2D31' };
  const width = 1040;
  const height = 706;
  const f = panelMaker('button-together', 'Button Together', { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  f.label('Title', 'Button · Together', 30, 22, 520, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', 'scenes over a row of keys: one effect on many, each a little after the last.', 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });
  const lanes = [
    ['PopIn', 'Pop in', 'PANEL OPENS', 'each key grows in from nothing, 120 ms after the last'],
    ['Wave', 'Wave', 'ALWAYS', 'the keys rise in turn along the row'],
    ['Ripple', 'Ripple', 'CLICK THE FIRST', 'a press runs along the row from it'],
    ['Chase', 'Chase', 'ALWAYS', 'a light runs along the keys\' legend bars'],
  ];
  const words = ['Kick', 'Snare', 'Hat', 'Clap', 'Tom', 'Rim'];
  const COUNT = words.length;
  lanes.forEach(([key, name, how, what], lane) => {
    const y = 110 + lane * 146;
    f.label(`${key}Caption`, name, 30, y + 8, 220, 22, { size: 16, colour: look.ink, align: 'left' });
    f.label(`${key}How`, how, 30, y + 32, 220, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600, align: 'left' });
    f.label(`${key}What`, what, 30, y + 50, 220, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25, align: 'left' });
    for (let k = 0; k < COUNT; k += 1) {
      const button = f.add('MomentaryButton', `${key}${k + 1}`, 270 + k * 124, y, 112, 84);
      button._children.Text.content = words[k];
      if (key === 'Ripple' && k === 0) button._children.Core.description = 'Click it: a press runs along the row.';
    }
  });
  // Pop in: each key hidden until its turn, then grown in past its size and settled.
  const POP = 500;
  const popLength = 300 + (COUNT - 1) * 120 + POP;
  for (let k = 0; k < COUNT; k += 1) {
    const at = (300 + k * 120) / popLength;
    const grown = (300 + k * 120 + 0.6 * POP) / popLength;
    f.clip(`PopIn${k + 1}`, 'Transform', 0, frames([{ at: 0, scale: 0.2, opacity: 0 }, { at, scale: 0.2, opacity: 0 }, { at: grown, scale: 1.1, opacity: 1 }, { at: 1, scale: 1, opacity: 1 }], { easing: 'linear' }), popLength, 0);
    f.clip(`Wave${k + 1}`, 'Transform', 400 + k * 140, frames([{ at: 0, y: 0 }, { at: 0.4, y: -10 }, { at: 1, y: 0 }], { easing: 'inOutSine' }), 560, 1);
    f.clip(`Ripple${k + 1}`, 'Transform', k * 90, frames([{ at: 0, scale: 1 }, { at: 0.35, scale: 0.9 }, { at: 0.7, scale: 1.05 }, { at: 1, scale: 1 }], { easing: 'outQuad' }), 360, 2);
    // On a key's own part: the bar printed on it (its symbol), lit amber in turn. A clip waiting for
    // its turn shows its first frame, so the first frame leaves the bar its own colour (it names no
    // fill), and the light comes on just after.
    f.clip(`Chase${k + 1}`, 'Parts.symbol', k * 200, frames([{ at: 0, scale: 1 }, { at: 0.08, fill: 'FFFFB347' }, { at: 0.5, fill: 'FFFFB347' }, { at: 1, scale: 1 }], { easing: 'linear' }), 500, 3);
  }
  return f.scenes([
    { name: 'Pop in', length: popLength, loop: false },
    { name: 'Wave', length: 3000, loop: true },
    { name: 'Ripple', length: (COUNT - 1) * 90 + 360, trigger: { type: 'event', controlId: f.ids.Ripple1, event: 'click' }, loop: false },
    { name: 'Chase', length: COUNT * 200 + 300, loop: true },
  ]);
}

export const BUTTON_PANELS = [
  ...BUTTON_PRESET_GROUPS.map((group) => [`button-${group.id}`, () => buttonGroupPanel(group)]),
  ['button-together', buttonTogether],
];

// --- The Choice group (docs/design/component-presets.md, The Choice group) -----------------------
//
// A panel a group, each in a set none of the other components' panels use, on that set's own panel
// colour, in the style that shows the group best: Attention's segmented strip in Atelier (a black
// thumb on cream), Choosing's keys in Ember (copper on dark brown). Each group offers a choice a
// panel would: waveforms, filter modes, an octave.

const CHOICE_LOOKS = {
  attention: { set: 'atelier', style: 'segmented', bg: 'FFD9D9D4', ink: 'FF1C1C1A', how: 'FF8C2F14', what: 'FF45453F' },
  choosing: { set: 'ember', style: 'buttons', bg: 'FF1F1A18', ink: 'FFFFF6EC', how: 'FFF08A24', what: 'FFC8B6A2' },
  // Phase 2, the options as parts: each preset in the style that shows what it moves (its `knob`).
  thumb: { set: 'eurorack', style: 'segmented', bg: 'FFC8CBCE', ink: 'FF1B1D20', how: 'FF0B4027', what: 'FF1C1F23' },
  chosen: { set: 'chrome', style: 'buttons', bg: 'FF10151F', ink: 'FFEEF3F8', how: 'FF2FC4FF', what: 'FF9AA6B4' },
  appear: { set: 'satellite', style: 'buttons', bg: 'FF162B35', ink: 'FFF7F4EC', how: 'FF70CFC0', what: 'FFB9C6CC' },
  hover: { set: 'ceramic', style: 'buttons', bg: 'FFE9E7E1', ink: 'FF2B2A26', how: 'FF1F4F72', what: 'FF4E4A43' },
  'new-options': { set: 'studio-white', style: 'segmented', bg: 'FFE1E3DE', ink: 'FF202529', how: 'FF22525A', what: 'FF41474C' },
};
// What each group offers, and which option it starts on.
const CHOICES = {
  pulse: [['Saw', 'Square', 'Tri', 'Sine'], 1],
  breathe: [['Off', 'Slow', 'Fast'], 1],
  wiggle: [['LP', 'BP', 'HP'], 0],
  'beat-pulse': [['1/4', '1/8', '1/16'], 1],
  'look-here': [['Mono', 'Poly', 'Uni'], 1],
  'pop-in': [['A', 'B', 'C', 'D'], 0],
  lean: [['-2', '-1', '0', '+1', '+2'], 2],
  blink: [['Saw', 'Square', 'Tri', 'Sine'], 0],
  tick: [['1', '2', '3', '4', '5', '6'], 0],
  slide: [['Saw', 'Square', 'Tri', 'Sine'], 1],
  spring: [['1', '2', '3', '4'], 0],
  stretch: [['A', 'B', 'C', 'D', 'E'], 0],
  'underline-glide': [['Mix', 'Env', 'LFO', 'Arp'], 0],
  'dot-hop': [['Off', 'Low', 'Mid', 'High'], 1],
  'lamp-run': [['1', '2', '3', '4', '5', '6'], 0],
  pop: [['Lo', 'Mid', 'Hi'], 1],
  'press-in': [['Mono', 'Poly', 'Uni'], 0],
  glow: [['Saw', 'Sqr', 'Tri'], 0],
  'label-roll': [['Hall', 'Room', 'Plate', 'Spring'], 0],
  'ink-flash': [['Edit', 'Mix', 'Save'], 0],
  cascade: [['Saw', 'Square', 'Tri', 'Sine'], 1],
  'fan-out': [['-2', '-1', '0', '+1', '+2'], 2],
  'typewriter-labels': [['Sine', 'Square', 'Noise'], 0],
  'drop-in': [['A', 'B', 'C', 'D'], 0],
  lift: [['Lo', 'Mid', 'Hi'], 1],
  spotlight: [['Rate', 'Depth', 'Shape', 'Sync'], 0],
  'grow-label': [['Mix', 'Env', 'LFO'], 0],
};
const CHOICE_TILE_W = 320;
const CHOICE_TILE_H = 170;
const GROUP_W = 280;
const GROUP_H = 40;

/** Give a choice group its options, the one at `start` chosen. */
function offer(group, labels, start) {
  const template = group._children.Value.rows[0];
  group._children.Value.rows = labels.map((label, i) => ({
    ...template,
    id: `opt_${i + 1}`, displayText: label, internalValue: `opt_${i + 1}`, sendValue: i, selectedByDefault: i === start,
  }));
  group._children.Behavior.defaultValue = `opt_${start + 1}`;
}

/** A panel of one group of the Choice group's presets, three to a row. */
function choiceGroupPanel(group) {
  const look = CHOICE_LOOKS[group.id];
  const entries = CHOICE_PRESETS.filter((entry) => entry.group === group.id);
  const columns = 3;
  const rows = Math.ceil(entries.length / columns);
  const width = columns * CHOICE_TILE_W + 60;
  const height = TOP + rows * CHOICE_TILE_H + 24;
  const f = panelMaker(`choice-${group.id}`, `Choice group ${group.label}`, { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  const carried = new Map();
  f.label('Title', `Choice group · ${group.label}`, 30, 22, 620, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', `${group.note}. Each group wears one built-in preset: Preview (F5) plays it.`, 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });
  entries.forEach((entry, i) => {
    const x = 30 + (i % columns) * CHOICE_TILE_W;
    const y = TOP + Math.floor(i / columns) * CHOICE_TILE_H;
    const name = pascal(entry.slug);
    const choice = f.add(entry.type ?? 'RadioButtonGroup', name, x + (CHOICE_TILE_W - GROUP_W) / 2, y, GROUP_W, GROUP_H);
    choice._children.Behavior.visualStyle = entry.knob?.['Behavior.visualStyle'] ?? look.style;
    choice._children.Core.description = `${entry.name}: ${entry.what}.`;
    const [labels, start] = CHOICES[entry.slug];
    offer(choice, labels, start);
    wear(choice, entry, carried, look.set);
    const captionTop = y + GROUP_H + 14;
    f.label(`${name}Caption`, entry.name, x + 10, captionTop, CHOICE_TILE_W - 20, 22, { size: 16, colour: look.ink });
    f.label(`${name}How`, entry.how.toUpperCase(), x + 10, captionTop + 22, CHOICE_TILE_W - 20, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600 });
    f.label(`${name}What`, entry.what, x + 14, captionTop + 40, CHOICE_TILE_W - 28, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25 });
  });
  if (entries.some((entry) => entry.slug === 'look-here')) {
    f.script('Look here', `// Plays the Look here group's own animation every four seconds, as a panel would to draw the
// eye to one control: ce.anim.play(control, animation).
function lookHere() {
  ce.anim.play('LookHere', 'lookHere');
  after(4000, lookHere);
}
after(1500, lookHere);
`);
  }
  const panel = f.scenes([]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

/**
 * New options: a group whose choice decides the options of the three below it (each row tagged with
 * the parent's choice it belongs to, utils/dependentChoices.js). Choose another section and each of
 * the three plays its preset over its new options.
 */
function choiceNewOptionsPanel(group) {
  const look = CHOICE_LOOKS[group.id];
  const entries = CHOICE_PRESETS.filter((entry) => entry.group === group.id);
  const width = 3 * CHOICE_TILE_W + 60;
  const height = TOP + 90 + CHOICE_TILE_H + 24;
  const f = panelMaker(`choice-${group.id}`, `Choice group ${group.label}`, { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  const carried = new Map();
  f.label('Title', `Choice group · ${group.label}`, 30, 22, 620, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', 'choose a section, and the three below take its options, each playing one built-in preset.', 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });
  const sections = [['osc', 'Oscillator', ['Saw', 'Square', 'Noise']], ['filter', 'Filter', ['LP', 'BP', 'HP']], ['amp', 'Amp', ['Gate', 'Env', 'Hold']]];
  const parent = f.add('RadioButtonGroup', 'Section', (width - 420) / 2, TOP, 420, GROUP_H);
  parent._children.Behavior.visualStyle = look.style;
  parent._children.Core.description = 'Choose a section: the groups below take its options.';
  offer(parent, sections.map(([, label]) => label), 0);
  parent._children.Value.rows.forEach((row, i) => { row.id = sections[i][0]; row.internalValue = sections[i][0]; });
  parent._children.Behavior.defaultValue = sections[0][0];
  entries.forEach((entry, i) => {
    const x = 30 + i * CHOICE_TILE_W;
    const y = TOP + 90;
    const name = pascal(entry.slug);
    const child = f.add('RadioButtonGroup', name, x + (CHOICE_TILE_W - GROUP_W) / 2, y, GROUP_W, GROUP_H);
    child._children.Behavior.visualStyle = entry.knob?.['Behavior.visualStyle'] ?? look.style;
    child._children.Core.description = `${entry.name}: ${entry.what}.`;
    const template = child._children.Value.rows[0];
    child._children.Value.rows = sections.flatMap(([section, , labels]) => labels.map((label, k) => ({
      ...template, id: `${section}_${k + 1}`, displayText: label, internalValue: `${section}_${k + 1}`, sendValue: k,
      selectedByDefault: section === sections[0][0] && k === 0, parentValue: section,
    })));
    child._children.Behavior.defaultValue = `${sections[0][0]}_1`;
    child._children.Value.dependsOn = parent._children.Core.id;
    wear(child, entry, carried, look.set);
    const captionTop = y + GROUP_H + 14;
    f.label(`${name}Caption`, entry.name, x + 10, captionTop, CHOICE_TILE_W - 20, 22, { size: 16, colour: look.ink });
    f.label(`${name}How`, entry.how.toUpperCase(), x + 10, captionTop + 22, CHOICE_TILE_W - 20, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600 });
    f.label(`${name}What`, entry.what, x + 14, captionTop + 40, CHOICE_TILE_W - 28, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25 });
  });
  const panel = f.scenes([]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

/**
 * Together, on rows of choice groups: Cascade in brings each group in after the last as the panel
 * opens; Wave lifts them in turn, over and over; Ripple sends a pulse along the row from the first,
 * each time a choice is made on it.
 */
function choiceTogether() {
  const look = { set: 'receiver', bg: 'FFC6C9CD', ink: 'FF1B1D20', how: 'FF0E3466', what: 'FF2F3338' };
  const width = 1040;
  const height = 560;
  const f = panelMaker('choice-together', 'Choice group Together', { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  f.label('Title', 'Choice group · Together', 30, 22, 620, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', 'scenes over a row of groups: one effect on many, each a little after the last.', 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });
  const lanes = [
    ['CascadeIn', 'Cascade in', 'PANEL OPENS', 'each group comes in, 140 ms after the last'],
    ['Wave', 'Wave', 'ALWAYS', 'the groups rise in turn along the row'],
    ['Ripple', 'Ripple', 'CHOOSE ON THE FIRST', 'a pulse runs along the row from it'],
  ];
  const offers = [['Saw', 'Sqr', 'Tri'], ['LP', 'BP', 'HP'], ['1/4', '1/8', '1/16'], ['Off', 'On'], ['A', 'B', 'C']];
  const COUNT = offers.length;
  lanes.forEach(([key, name, how, what], lane) => {
    const y = 120 + lane * 140;
    f.label(`${key}Caption`, name, 30, y, 220, 22, { size: 16, colour: look.ink, align: 'left' });
    f.label(`${key}How`, how, 30, y + 24, 220, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600, align: 'left' });
    f.label(`${key}What`, what, 30, y + 42, 220, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25, align: 'left' });
    for (let k = 0; k < COUNT; k += 1) {
      const choice = f.add('RadioButtonGroup', `${key}${k + 1}`, 270 + k * 150, y, 136, 40);
      choice._children.Behavior.visualStyle = 'segmented';
      offer(choice, offers[k], 0);
      if (key === 'Ripple' && k === 0) choice._children.Core.description = 'Choose on it: a pulse runs along the row.';
    }
  });
  const POP = 460;
  const popLength = 300 + (COUNT - 1) * 140 + POP;
  for (let k = 0; k < COUNT; k += 1) {
    const at = (300 + k * 140) / popLength;
    const grown = (300 + k * 140 + 0.6 * POP) / popLength;
    f.clip(`CascadeIn${k + 1}`, 'Transform', 0, frames([{ at: 0, scale: 0.6, opacity: 0, y: 10 }, { at, scale: 0.6, opacity: 0, y: 10 }, { at: grown, scale: 1.04, opacity: 1, y: 0 }, { at: 1, scale: 1, opacity: 1, y: 0 }], { easing: 'linear' }), popLength, 0);
    f.clip(`Wave${k + 1}`, 'Transform', 400 + k * 150, frames([{ at: 0, y: 0 }, { at: 0.4, y: -9 }, { at: 1, y: 0 }], { easing: 'inOutSine' }), 560, 1);
    f.clip(`Ripple${k + 1}`, 'Transform', k * 100, frames([{ at: 0, scale: 1 }, { at: 0.35, scale: 1.08 }, { at: 1, scale: 1 }], { easing: 'outQuad' }), 360, 2);
  }
  return f.scenes([
    { name: 'Cascade in', length: popLength, loop: false },
    { name: 'Wave', length: 2600, loop: true },
    { name: 'Ripple', length: (COUNT - 1) * 100 + 360, trigger: { type: 'event', controlId: f.ids.Ripple1, event: 'click' }, loop: false },
  ]);
}

export const CHOICE_PANELS = [
  ...CHOICE_PRESET_GROUPS.map((group) => [`choice-${group.id}`, () => (group.id === 'new-options' ? choiceNewOptionsPanel(group) : choiceGroupPanel(group))]),
  ['choice-together', choiceTogether],
];

// --- The Meter -----------------------------------------------------------------------------------
//
// A meter wearing each preset, three to a row, a panel a group, each in a set of its own: the plain
// bar (Graphite Classic), a valve VU (Valve), a ruler (Ivory); Together's rows of lamps in Phosphor.
// A meter shows a level that comes from elsewhere: where a preset needs one that moves (Readout), a
// script stands in for the signal; elsewhere each sits at a level of its own.

const METER_LOOKS = {
  attention: { set: 'graphite', bg: 'FF2C2D30', ink: 'FFF1F3F5', how: 'FF89C2FF', what: 'FFBFC9D3', size: [240, 44], meter: { segments: 16, segmentGap: 2 } },
  needle: { set: 'valve', bg: 'FF4A321F', ink: 'FFF6E7C8', how: 'FFE3C67A', what: 'FFD9C7A6', size: [210, 118], meter: {} },
  readout: { set: 'ivory', bg: 'FFEFEAE0', ink: 'FF22201C', how: 'FF1F5C88', what: 'FF4E4A43', size: [220, 64], meter: { valueMin: -48, valueMax: 0, valuePrecision: 1, valueSuffix: ' dB' } },
  // Phase 2: nothing is plugged in, so each meter runs a test signal (utils/meterMotion.js), which
  // moves it in Preview and never in an exported plug-in.
  parts: { set: 'anodised', bg: 'FFC2C7CD', ink: 'FF111317', how: 'FF0F2D4D', what: 'FF22262B', size: [208, 130], meter: { testSignal: 'program' } },
  level: { set: 'carbon-pro', bg: 'FF282D2E', ink: 'FFEDEFF0', how: 'FFFFB547', what: 'FFB9C0C2', size: [208, 130], meter: { testSignal: 'bursts' } },
  ballistics: {
    set: 'valve-console', bg: 'FF28231F', ink: 'FFF3E6CC', how: 'FFE6BC6E', what: 'FFD2C4AA', size: [208, 130], meter: { testSignal: 'program' },
    note: 'how the needle gets to each new level, set by one built-in preset a meter. All five hear one test signal',
  },
  segments: { set: 'gimbal-ring', bg: 'FF263238', ink: 'FFE6F2F1', how: 'FF9ED5D4', what: 'FFB1C5C8', size: [208, 130], meter: { testSignal: 'bursts' } },
  words: { set: 'reel', bg: 'FF5E6A5E', ink: 'FFF3EEDD', how: 'FFF0D58C', what: 'FFE4DECB', size: [208, 130], meter: { testSignal: 'program' } },
};
// A meter that wants other settings than its group's: numbers that read as whole decibels.
const METER_SETTINGS = { 'numbers-in-turn': { valueMin: -60, valueMax: 0, valueSuffix: ' dB' } };
// A preset that wants another signal than its group's: one that clips often, or one that moves all the time.
const METER_SIGNALS = { 'lamp-flash': 'bursts', cascade: 'program', sparkle: 'program', shatter: 'bursts' };
// The clip lamp, which no set draws, inside Anodised's dial face (its corner of the frame is off the case).
const METER_PART_LAYOUTS = { 'lamp-flash': { lamp: { x: 73, y: 20, width: 5, height: 8 } } };
// Where each starts: a sweep or a kick shows best from a level part-way up.
const METER_LEVELS = { 'self-test': 0.55, 'wake-up': 0.7, 'beat-kick': 0.45, 'tap-sweep': 0.4, shiver: 0.62, 'drop-out': 0.66 };
const METER_TILE_W = 320;

/** A panel of one group of the Meter's presets: a meter (and its reading, for Readout) a tile. */
function meterGroupPanel(group) {
  const look = METER_LOOKS[group.id];
  const entries = METER_PRESETS.filter((entry) => entry.group === group.id);
  const [mw, mh] = look.size;
  const reading = entries.some((entry) => entry.on === 'label');
  const tileH = mh + (reading ? 30 : 0) + 104;
  const columns = 3;
  const rows = Math.ceil(entries.length / columns);
  const width = columns * METER_TILE_W + 60;
  const height = TOP + rows * tileH + 10;
  const f = panelMaker(`meter-${group.id}`, `Meter ${group.label}`, { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  const carried = new Map();
  f.label('Title', `Meter · ${group.label}`, 30, 22, 620, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', look.note ? `${look.note}.` : `${group.note}. Each meter wears one built-in preset: Preview (F5) plays it.`, 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });
  entries.forEach((entry, i) => {
    const x = 30 + (i % columns) * METER_TILE_W;
    const y = TOP + Math.floor(i / columns) * tileH;
    const name = pascal(entry.slug);
    const meter = f.add('Meter', name, x + (METER_TILE_W - mw) / 2, y, mw, mh);
    Object.assign(meter._children.Meter, look.meter);
    const { valueMin = 0, valueMax = 1 } = look.meter;
    meter._children.Meter.value = valueMin + (valueMax - valueMin) * (METER_LEVELS[entry.slug] ?? 0.6);
    if (look.meter.testSignal) meter._children.Meter.testSignal = METER_SIGNALS[entry.slug] ?? look.meter.testSignal;
    Object.assign(meter._children.Meter, METER_SETTINGS[entry.slug] ?? {});
    for (const [part, layout] of Object.entries(METER_PART_LAYOUTS[entry.slug] ?? {})) Object.assign(meter._children.Parts._children[part]._children.Layout, layout);
    meter._children.Core.description = `${entry.name}: ${entry.what}.`;
    let captionTop = y + mh + 12;
    if (entry.on === 'label') {
      // A meter prints no reading of its own: its reading is a Label showing its value, which wears it.
      const shows = f.label(`${name}Reading`, '', x + 40, y + mh + 4, METER_TILE_W - 80, 26, { size: 18, colour: look.how, family: 'JetBrains Mono', weight: 600 });
      shows._children.Text.shows = entry.label?.shows ?? 'value';
      shows._children.Text.showsControl = meter._children.Core.id;
      shows._children.Core.attachedTo = meter._children.Core.id;
      wear(shows, entry, carried);
      captionTop += 30;
    } else {
      // Judged as the set draws it: a preset on a part the set does not draw is refused.
      wear(meter, entry, carried, look.set);
    }
    f.label(`${name}Caption`, entry.name, x + 10, captionTop, METER_TILE_W - 20, 22, { size: 16, colour: look.ink });
    f.label(`${name}How`, entry.how.toUpperCase(), x + 10, captionTop + 22, METER_TILE_W - 20, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600 });
    f.label(`${name}What`, entry.what, x + 14, captionTop + 40, METER_TILE_W - 28, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25 });
  });
  if (entries.some((entry) => entry.slug === 'look-here')) {
    f.script('Look here', `// Plays the Look here meter's own animation every four seconds, as a panel would to draw the
// eye to one control: ce.anim.play(control, animation).
function lookHere() {
  ce.anim.play('LookHere', 'lookHere');
  after(4000, lookHere);
}
after(1500, lookHere);
`);
  }
  if (reading) {
    const names = entries.map((entry) => pascal(entry.slug));
    f.script('Signal', `// Stands in for a signal: nothing is plugged in, so each meter's level wanders, in decibels,
// and the Label that shows its reading changes with it.
const meters = ${JSON.stringify(names)};
const level = {};
function wander() {
  for (const name of meters) {
    const next = Math.min(-3, Math.max(-42, (level[name] ?? -18) + (Math.random() - 0.5) * 14));
    level[name] = next;
    ce.components.meter.value(name, next);
  }
  after(1200, wander);
}
after(900, wander);
`);
  }
  const panel = f.scenes([]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

/**
 * Together, on rows of meters, scenes over each row: Power-on sweeps each to full scale and back in
 * turn as the panel opens; Spectrum moves a row like an analyser, always; Chase runs a peak along a
 * row, over and over; Beat bounce kicks a row on each beat. What the meters draw moves, and hands
 * back to each one's level.
 */
function meterTogether() {
  const look = { set: 'phosphor', bg: 'FF0B0D0B', ink: 'FFD6FFE3', how: 'FF39FF7A', what: 'FF9CC7AA' };
  // Phosphor draws a meter as a block of lamps of one shape, about 2.3 times as wide as it is tall,
  // whatever the box: so a row of six small ones, side by side.
  const COUNT = 6;
  const width = 1000;
  const height = 112 + 4 * 118 + 10;
  const f = panelMaker('meter-together', 'Meter Together', { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  f.label('Title', 'Meter · Together', 30, 22, 620, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', 'scenes over a row of meters: what they draw moves, each a little after the last, and comes back to its level.', 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });
  const lanes = [
    ['PowerOn', 'Power-on', 'PANEL OPENS', 'each sweeps to full scale and back, in turn'],
    ['Spectrum', 'Spectrum', 'ALWAYS', 'the row moves like an analyser'],
    ['Chase', 'Chase', 'ALWAYS', 'a peak runs along the row'],
    ['Bounce', 'Beat bounce', 'TRANSPORT BEAT', 'the row kicks up on each beat'],
  ];
  const rest = [0.35, 0.5, 0.42, 0.6, 0.3, 0.46];
  lanes.forEach(([key, name, how, what], lane) => {
    const y = 112 + lane * 118;
    f.label(`${key}Caption`, name, 30, y + 10, 230, 22, { size: 16, colour: look.ink, align: 'left' });
    f.label(`${key}How`, how, 30, y + 34, 230, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600, align: 'left' });
    f.label(`${key}What`, what, 30, y + 52, 230, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25, align: 'left' });
    for (let k = 0; k < COUNT; k += 1) {
      const meter = f.add('Meter', `${key}${k + 1}`, 280 + k * 118, y + 8, 110, 48);
      meter._children.Meter.value = rest[k];
    }
  });
  // Pseudo-random but fixed heights, so the analyser looks the same each time it is opened.
  const heights = (k, n) => Array.from({ length: n }, (_, j) => 0.2 + 0.75 * Math.abs(Math.sin((k + 1) * 12.9898 + (j + 1) * 78.233) % 1));
  for (let k = 0; k < COUNT; k += 1) {
    f.clip(`PowerOn${k + 1}`, 'Value', 300 + k * 120, { kind: 'value', easing: 'inOutCubic', frames: [{ at: 0, value: 0 }, { at: 0.5, value: 1 }, { at: 1 }] }, 900, 0);
    const h = heights(k, 5);
    f.clip(`Spectrum${k + 1}`, 'Value', 0, { kind: 'value', easing: 'inOutSine', frames: [{ at: 0 }, { at: 0.2, value: h[0] }, { at: 0.4, value: h[1] }, { at: 0.6, value: h[2] }, { at: 0.8, value: h[3] }, { at: 1 }] }, 2400, 1);
    f.clip(`Chase${k + 1}`, 'Value', k * 110, { kind: 'value', easing: 'outQuad', frames: [{ at: 0 }, { at: 0.3, value: 0.95 }, { at: 1 }] }, 520, 2);
    f.clip(`Bounce${k + 1}`, 'Value', k * 18, { kind: 'value', easing: 'outQuad', frames: [{ at: 0 }, { at: 0.12, by: 0.15 + 0.3 * h[4] }, { at: 1 }] }, 440, 3);
  }
  return f.scenes([
    { name: 'Power-on', length: 300 + (COUNT - 1) * 120 + 900, loop: false },
    { name: 'Spectrum', length: 2400, loop: true },
    { name: 'Chase', length: (COUNT - 1) * 110 + 520 + 500, loop: true },
    { name: 'Beat bounce', length: (COUNT - 1) * 18 + 440, trigger: { type: 'beat', every: 1 }, loop: false },
  ]);
}

// Phase 1's three and Together, then phase 2's four.
const METER_PHASE_ONE = ['attention', 'needle', 'readout'];
export const METER_PANELS = [
  ...METER_PRESET_GROUPS.filter((group) => METER_PHASE_ONE.includes(group.id)).map((group) => [`meter-${group.id}`, () => meterGroupPanel(group)]),
  ['meter-together', meterTogether],
  ...METER_PRESET_GROUPS.filter((group) => !METER_PHASE_ONE.includes(group.id)).map((group) => [`meter-${group.id}`, () => meterGroupPanel(group)]),
];


// --- The LCD display ------------------------------------------------------------------------------
//
// Each LCD on a palette of its own (LcdDisplayRenderer's LCD_PALETTES), written on the display, so no
// control set reaches it: the owner kept the LCD apart from the sets. The panels are Graphite's, the
// factory look, which gives a display no glass of its own; the knobs that drive what an LCD reads are
// Graphite's too. Every LCD preset is settings (utils/lcdPresets.js), so the panels carry none.

const LCD_LOOK = { set: 'graphite', bg: 'FF17191C', ink: 'FFEDEFF2', how: 'FF8FD3FF', what: 'FFA9B2BB' };
const LCD_TILE_W = 320;
const LCD_SIZE = [260, 92];

/** An LCD on one of its own palettes: its four colours written on it, the set's left out. */
function onPalette(lcd, id) {
  const palette = LCD_PALETTES[id];
  Object.assign(lcd._children.Display, { palette: id, litColour: palette.lit, unlitColour: palette.unlit, screenColour: palette.screen, backlightColour: palette.backlight });
}

/** A knob that drives what an LCD reads: whole numbers from `min` to `max`, starting at `value`. */
function drivingKnob(f, name, x, y, size, { min, max, value }) {
  const knob = f.add('Knob', name, x, y, size, size);
  Object.assign(knob._children.Behavior, { min, max, step: 1, defaultValue: value, defaultCurrentValue: value });
  return knob;
}

/** Captions under a tile, as the other components' panels have them. */
function lcdCaptions(f, name, entry, x, top, look = LCD_LOOK) {
  f.label(`${name}Caption`, entry.name, x + 10, top, LCD_TILE_W - 20, 22, { size: 16, colour: look.ink });
  f.label(`${name}How`, entry.how.toUpperCase(), x + 10, top + 22, LCD_TILE_W - 20, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600 });
  f.label(`${name}What`, entry.what, x + 14, top + 40, LCD_TILE_W - 28, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25 });
}

/** A panel of LCD tiles: a title, a note, and per tile an LCD that wears one preset, set up by `tile`. */
function lcdPanel(slug, label, note, entries, tile, { extra = 0 } = {}) {
  const [w, h] = LCD_SIZE;
  const columns = 3;
  const tileH = h + extra + 104;
  const rows = Math.ceil(entries.length / columns);
  const width = columns * LCD_TILE_W + 60;
  const height = TOP + rows * tileH + 10;
  const f = panelMaker(`lcd-${slug}`, `LCD ${label}`, { set: LCD_LOOK.set, bg: LCD_LOOK.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  f.label('Title', `LCD · ${label}`, 30, 22, 620, 34, { size: 24, colour: LCD_LOOK.ink, align: 'left' });
  f.label('Note', note, 30, 58, width - 60, 22, { size: 13, colour: LCD_LOOK.what, weight: 400, align: 'left' });
  entries.forEach((entry, i) => {
    const x = 30 + (i % columns) * LCD_TILE_W;
    const y = TOP + Math.floor(i / columns) * tileH;
    const name = pascal(entry.slug);
    const lcd = f.add('LcdDisplay', name, x + (LCD_TILE_W - w) / 2, y, w, h);
    lcd._children.Core.description = `${entry.name}: ${entry.what}.`;
    tile(f, lcd, entry, { x, y, name });
    wear(lcd, entry, new Map(), LCD_LOOK.set);
    lcdCaptions(f, name, entry, x, y + h + extra + 12);
  });
  return f;
}

const lcdEntries = (group) => LCD_PRESETS.filter((entry) => entry.group === group);

// Motion: lines too long to fit, for the scrolls; a warning, for the blink; a name to edit, for the cursor.
const LCD_MOTION_SCREENS = {
  marquee: { palette: 'greenStn', lines: ['NOW PLAYING: MIDNIGHT DRIVE', 'BANK A   P07'] },
  'ping-pong': { palette: 'amber', lines: ['FILTER ENVELOPE AMOUNT', 'ENV 2    +32'] },
  'ticker-once': { palette: 'blueWhite', lines: ['WELCOME TO THE CE-1 POLYSYNTH', 'READY'] },
  blink: { palette: 'redLed', lines: ['** CLIPPING **', 'INPUT 1  -0.1 DB'] },
  cursor: { palette: 'vfdCyan', lines: ['NAME: INIT VOICE', 'TURN TO EDIT'], cursorRow: 0, cursorCol: 6 },
};
function lcdMotion() {
  const f = lcdPanel('motion', 'Motion', 'its own motion, each LCD wearing one built-in preset on a palette of its own: Preview (F5) plays it.', lcdEntries('motion'), (_, lcd, entry) => {
    const screen = LCD_MOTION_SCREENS[entry.slug];
    onPalette(lcd, screen.palette);
    Object.assign(lcd._children.Display, { lines: screen.lines, ...(screen.cursorRow !== undefined ? { cursorRow: screen.cursorRow, cursorCol: screen.cursorCol } : {}) });
  });
  return f.scenes([]);
}

// Screens: a graphic panel each, nothing written on it, so the layer plays alone.
const LCD_SCREEN_PALETTES = { wave: 'greenStn', scanner: 'redLed', rain: 'vfdCyan', starfield: 'blueWhite', spinner: 'amber', plasma: 'oledWhite' };
function lcdScreens() {
  const f = lcdPanel('screens', 'Screens', 'a graphic panel\'s own layer, which the preset turns on. Each LCD wears one built-in preset: Preview (F5) plays it.', lcdEntries('screens'), (_, lcd, entry) => {
    onPalette(lcd, LCD_SCREEN_PALETTES[entry.slug]);
    lcd._children.Display.lines = ['', ''];
  });
  return f.scenes([]);
}

// Power, as the panel opens; the Backlight, dimmed by an idle screen and flashed by a message.
const LCD_POWER_SCREENS = {
  'power-on': { palette: 'greenStn', lines: ['CE-1 POLYSYNTH', 'P01 INIT VOICE'] },
  'self-test': { palette: 'blueWhite', lines: ['SYSTEM OK', 'MEMORY 512K'] },
  'warm-up': { palette: 'vfdCyan', lines: ['WARMING UP', 'VFD READY'], segment: true },
  'boot-splash': { palette: 'amber', lines: ['P01 INIT VOICE', 'BANK A'], splash: 'CE-1|VERSION 2.0' },
  'dim-when-idle': { palette: 'greenStn', lines: ['LEVEL {value}', '{bar:16}'] },
  'flash-on-message': { palette: 'amber' },
};
function lcdPowerBacklight() {
  const entries = [...lcdEntries('power'), ...lcdEntries('backlight')];
  const knobSize = 44;
  const f = lcdPanel('power', 'Power & Backlight', 'in the screen as the panel opens (reopen Preview to see it again), and the backlight: press SAVE for a message.', entries, (f, lcd, entry, { x, y }) => {
    const screen = LCD_POWER_SCREENS[entry.slug];
    onPalette(lcd, screen.palette);
    const d = lcd._children.Display;
    if (screen.lines) d.lines = screen.lines;
    if (screen.segment) Object.assign(d, { panelType: 'segment', segmentType: '16' });
    if (screen.splash) d.splashText = screen.splash;
    const below = y + LCD_SIZE[1] + 6;
    if (entry.slug === 'dim-when-idle') {
      // Turn it, and the screen has something new: it wakes.
      const knob = drivingKnob(f, 'Level', x + (LCD_TILE_W - knobSize) / 2, below, knobSize, { min: 0, max: 100, value: 64 });
      d.valueSourceId = knob._children.Core.id;
    }
    if (entry.slug === 'flash-on-message') {
      // A SAVE key: pressed, the SAVED page comes up for a second and a half, an overlay.
      const save = f.add('MomentaryButton', 'Save', x + (LCD_TILE_W - 72) / 2, below + 4, 72, 36);
      save._children.Text.content = 'SAVE';
      Object.assign(d, {
        layouts: [
          { id: 'main', name: 'Main', lines: ['P01 INIT VOICE', 'PRESS SAVE'], zones: [] },
          { id: 'saved', name: 'Saved', lines: ['   ** SAVED **', '   P01 STORED'], zones: [] },
        ],
        pages: { defaultLayoutId: 'main', selectorSourceId: '', selectorMap: [], overlays: [{ id: 'saved', layoutId: 'saved', sourceId: save._children.Core.id, duration: 1500, dismiss: 'timer' }] },
      });
    }
  }, { extra: 50 });
  f.script('Signal', `// Turns Level now and then, so the screen that dims for want of anything new has something new
// and wakes. SAVE is pressed by hand: a key is read by its being pressed, not by a value.
function nudge() {
  set('Level', Math.round(20 + Math.random() * 70));
  after(16000, nudge);
}
after(16000, nudge);
`);
  return f.scenes([]);
}

// Change: each LCD reads a knob beside it; a script turns them now and then, as a hand would.
const LCD_CHANGE_SCREENS = {
  'roll-digits': { palette: 'greenStn', lines: ['TEMPO', '{value} BPM'], range: { min: 60, max: 180, value: 120 } },
  'flash-field': { palette: 'amber', lines: ['CUTOFF', '{value}'], range: { min: 0, max: 127, value: 64 } },
  'type-over': { palette: 'blueWhite', lines: ['PROGRAM', 'P-{value}'], range: { min: 1, max: 64, value: 7 } },
  ghosting: { palette: 'blackGrey', lines: ['RESONANCE', '{value} %'], range: { min: 0, max: 100, value: 35 } },
  decode: { palette: 'vfdCyan', lines: ['SEED', '{value}'], range: { min: 1000, max: 9999, value: 4821 } },
};
function lcdChange() {
  const knobSize = 44;
  const knobs = [];
  const f = lcdPanel('change', 'Change', 'in only the cells that changed, as its words change. Each LCD reads the knob under it: turn one, or watch a script turn them.', lcdEntries('change'), (f, lcd, entry, { x, y }) => {
    const screen = LCD_CHANGE_SCREENS[entry.slug];
    onPalette(lcd, screen.palette);
    const knobName = `${pascal(entry.slug)}Knob`;
    const knob = drivingKnob(f, knobName, x + (LCD_TILE_W - knobSize) / 2, y + LCD_SIZE[1] + 6, knobSize, screen.range);
    Object.assign(lcd._children.Display, { lines: screen.lines, valueSourceId: knob._children.Core.id });
    knobs.push([knobName, screen.range.min, screen.range.max, screen.range.value]);
  }, { extra: 50 });
  f.script('Signal', `// Turns each knob to a new value now and then, one after another, as a hand would: each LCD
// reads its knob, so its words change and its preset plays in the cells that changed.
const knobs = ${JSON.stringify(knobs)};
let turn = 0;
function next() {
  const knob = knobs[turn % knobs.length];
  const [name, min, max, now] = knob;
  // Never the value it has: a turn that changes nothing plays nothing.
  let value = Math.round(min + Math.random() * (max - min));
  if (value === now) value = value < max ? value + 1 : value - 1;
  knob[3] = value;
  set(name, value);
  turn += 1;
  after(700, next);
}
after(1500, next);
`);
  return f.scenes([]);
}

// Pages: three pages each, a soft key (>) to the next; a script turns the pages too.
const LCD_PAGE_PALETTES = { wipe: 'greenStn', slide: 'oledWhite', blank: 'amber', dissolve: 'vfdCyan' };
const LCD_PAGES = [
  { id: 'main', name: 'Main', lines: ['MAIN       P01', 'OSC FILTER AMP'] },
  { id: 'osc', name: 'Osc', lines: ['OSC 1      SAW', 'PITCH +0 DET 4'] },
  { id: 'filter', name: 'Filter', lines: ['FILTER    LP24', 'CUT 64  RES 12'] },
];
function lcdPages() {
  const names = [];
  const f = lcdPanel('pages', 'Pages', 'as its page changes. Three pages each: press > on the screen for the next, or watch a script turn them.', lcdEntries('pages'), (_, lcd, entry) => {
    onPalette(lcd, LCD_PAGE_PALETTES[entry.slug]);
    lcd._children.Display.layouts = LCD_PAGES.map((page, i) => ({
      ...page,
      zones: [{ id: 'next', name: 'next', row: 1, colStart: 16, colEnd: 16, show: 'static', text: '>', press: { layout: LCD_PAGES[(i + 1) % LCD_PAGES.length].id } }],
    }));
    lcd._children.Display.pages = { defaultLayoutId: 'main', selectorSourceId: '', selectorMap: [], overlays: [] };
    names.push(pascal(entry.slug));
  });
  f.script('Pages', `// Shows each LCD's next page every two and a half seconds, one after another.
const screens = ${JSON.stringify(names)};
const page = {};
let turn = 0;
function next() {
  const name = screens[turn % screens.length];
  page[name] = ((page[name] ?? 1) % 3) + 1;
  ce.components.lcd.layout(name, page[name]);
  turn += 1;
  after(650, next);
}
after(1500, next);
`);
  return f.scenes([]);
}

export const LCD_PANELS = [
  ['lcd-motion', lcdMotion],
  ['lcd-screens', lcdScreens],
  ['lcd-power', lcdPowerBacklight],
  ['lcd-change', lcdChange],
  ['lcd-pages', lcdPages],
];

// --- The Keyboard (docs/design/component-presets.md, The Keyboard) ---------------------------------
// Seven panels, one a group, each in a set no other component's panel uses. Every keyboard is two
// octaves, C3 to C5, wearing one preset; most play their Demo in Preview (utils/keyboardDemo.js), so
// they move with nothing plugged in and still play under the hand.

const KEYBOARD_LOOKS = {
  attention: { set: 'walnut', bg: 'FF4A3226', ink: 'FFF6ECD8', how: 'FFE8C77A', what: 'FFD8C7AE' },
  playing: { set: 'console', bg: 'FF5E6166', ink: 'FFF4F4F4', how: 'FFFFE08A', what: 'FFE6E7EA' },
  travel: { set: 'iris', bg: 'FF171C26', ink: 'FFF4F6FA', how: 'FF8FD3FF', what: 'FFAEB6C4' },
  light: { set: 'arcade', bg: 'FF202039', ink: 'FFF7F4EC', how: 'FFFF8FA0', what: 'FFC9C5D9' },
  'notes-in': { set: 'cassette-deck', bg: 'FF34383E', ink: 'FFF7F4EC', how: 'FFE8B49A', what: 'FFC9CCD1' },
  words: { set: 'brassworks', bg: 'FF242321', ink: 'FFF7F4EC', how: 'FFD8BA7F', what: 'FFBDB8AE' },
  together: { set: 'kiln', bg: 'FFEEE7DC', ink: 'FF1E1B18', how: 'FF8A3B12', what: 'FF3D3833' },
};
const KEYBOARD_TILE_W = 380;
const KEYBOARD_SIZE = [340, 96];
const keyboardEntries = (group) => KEYBOARD_PRESETS.filter((entry) => entry.group === group);

/**
 * A panel of keyboard tiles: a title, a note, and per tile a keyboard wearing one preset, set up by
 * `tile` (a demo to play, the panel's key), with its captions. `fields` are the panel's own (its key).
 */
function keyboardPanel(group, label, note, tile = () => {}, { fields = {}, script = null, lift = 0 } = {}) {
  const look = KEYBOARD_LOOKS[group];
  const entries = keyboardEntries(group);
  const [w, h] = KEYBOARD_SIZE;
  const columns = 2;
  // `lift`: room above each keyboard, for words thrown up from its keys.
  const tileH = h + 98 + lift;
  const rows = Math.ceil(entries.length / columns);
  const width = columns * KEYBOARD_TILE_W + 60;
  const height = TOP + rows * tileH + 10;
  const f = panelMaker(`keyboard-${group}`, `Keyboard ${label}`, { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false, ...fields } });
  f.label('Title', `Keyboard · ${label}`, 30, 22, 620, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', note, 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });
  const carried = new Map();
  entries.forEach((entry, i) => {
    const x = 30 + (i % columns) * KEYBOARD_TILE_W;
    const y = TOP + lift + Math.floor(i / columns) * tileH;
    const name = pascal(entry.slug);
    const kb = f.add('Keyboard', name, x + (KEYBOARD_TILE_W - w) / 2, y, w, h);
    kb._children.Core.description = `${entry.name}: ${entry.what}.`;
    // The words it throws, in the panel's lettering.
    kb._children.Text._children.Fill = { ...(kb._children.Text._children.Fill ?? {}), colour: look.ink };
    tile(kb, entry);
    wear(kb, entry, carried, look.set);
    f.label(`${name}Caption`, entry.name, x + 10, y + h + 12, KEYBOARD_TILE_W - 20, 22, { size: 16, colour: look.ink });
    f.label(`${name}How`, entry.how.toUpperCase(), x + 10, y + h + 34, KEYBOARD_TILE_W - 20, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600 });
    f.label(`${name}What`, entry.what, x + 14, y + h + 52, KEYBOARD_TILE_W - 28, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25 });
  });
  if (script) f.script(script.name, script.source);
  const panel = f.scenes([]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

const demo = (kind) => (kb) => { kb._children.Keyboard.demo = kind; };

const KEYBOARD_PANELS_LIST = [
  ['keyboard-attention', () => keyboardPanel('attention', 'Attention', 'the whole keyboard. Look here plays from a script; Beat pulse waits for the transport: press Play.', () => {}, {
    script: { name: 'Look here', source: `// Plays the Look here keyboard's own animation every four seconds, as a panel would to draw the
// eye to it: ce.anim.play(control, animation).
function lookHere() {
  ce.anim.play('LookHere', 'lookHere');
  after(4000, lookHere);
}
after(1500, lookHere);
` },
  })],
  ['keyboard-playing', () => keyboardPanel('playing', 'Playing', 'how it plays. The panel is in D minor: the keys out of it are shaded. Play them.', (kb) => {
    // The panel's key, D minor, as a keyboard following it carries it (stores/panelKeyActions.js).
    Object.assign(kb._children.Keyboard, { key: 2, scale: 'minor' });
  }, { fields: { musicalContext: { root: 2, scale: 'minor', enabled: true } } })],
  ['keyboard-travel', () => keyboardPanel('travel', 'Travel', 'how a key goes down and comes up. Each plays a phrase in Preview; play it yourself too.', demo('phrase'))],
  ['keyboard-light', () => keyboardPanel('light', 'Light', 'how a sounding key lights and fades. Each plays in Preview; play it yourself too.', (kb, entry) => demo(entry.slug === 'rainbow' ? 'chords' : 'phrase')(kb))],
  ['keyboard-notes-in', () => keyboardPanel('notes-in', 'Notes in', 'notes it shows that it did not play, drawn and never sent. Echo needs a MIDI keyboard plugged in.')],
  ['keyboard-words', () => keyboardPanel('words', 'Words', 'the names of what is played, thrown from the keys. Each plays in Preview; play a chord yourself.', (kb, entry) => demo(entry.slug === 'chord-names' ? 'chords' : 'phrase')(kb), { lift: 34 })],
  ['keyboard-together', () => keyboardPanel('together', 'Together', 'every key, one after another. Reopen Preview for the sweep and the reveal; drag across for the trail.', (kb, entry) => {
    if (entry.slug === 'ripple') demo('phrase')(kb);
    if (entry.slug === 'scale-reveal') Object.assign(kb._children.Keyboard, { key: 9, scale: 'minor' });
  }, { fields: { musicalContext: { root: 9, scale: 'minor', enabled: true } } })],
];

export const KEYBOARD_PANELS = KEYBOARD_PANELS_LIST;


// --- The Pixel Display (docs/design/component-presets.md, The Pixel Display) ----------------------
// Seven panels, one a group (Power and Backlight share one, as on the LCD), each in a set no other
// component's panel uses, chosen for its glass: the set dresses the screen (models/displayDesigns.js).
// Every display is 128 by 64 dots, wearing one preset, its elements placed by the dot.

const PIXEL_LOOKS = {
  attention: { set: 'atlas', bg: 'FF172D3B', ink: 'FFF7F4EC', how: 'FF76CCD0', what: 'FFC9D3DC' },
  screens: { set: 'field', bg: 'FF4F5A3C', ink: 'FFF1EBDC', how: 'FFFFC9A0', what: 'FFDCD6C6' },
  power: { set: 'helix', bg: 'FFD4D9D8', ink: 'FF202529', how: 'FF8A3020', what: 'FF3A4045' },
  change: { set: 'floating-halo', bg: 'FF151D25', ink: 'FFF7F4EC', how: 'FF83DDE5', what: 'FFAEB8C2' },
  pages: { set: 'ladder', bg: 'FF1B1B1D', ink: 'FFF1E6CF', how: 'FFE8C77A', what: 'FFC4BBA8' },
  elements: { set: 'prism-cap', bg: 'FF202A33', ink: 'FFF7F4EC', how: 'FFFFE27A', what: 'FFB9C4CC' },
  phosphor: { set: 'digital-grid', bg: 'FF242B36', ink: 'FFF7F4EC', how: 'FF8CF0B0', what: 'FFAFC7A8' },
};
const PIXEL_TILE_W = 320;
const PIXEL_SIZE = [260, 136];
const pixelEntries = (group) => PIXEL_PRESETS.filter((entry) => entry.group === group);

/** An element of a screen, its id fixed (`el_<tile>_<n>`) so the panels are the same each time they are made. */
function px(tile, n, kind, x, y, w, h, more = {}) {
  return { id: `el_${tile}_${n}`, name: more.name ?? `${kind}${n}`, kind, x, y, w, h, align: 'left', ...more };
}
const words = (tile, n, text, x, y, w, h, more = {}) => px(tile, n, 'static', x, y, w, h, { text, ...more });

/** A wave drawn in dots, as pixel art: `w` by `h`, `cycles` of it, its rises joined up. */
function waveArt(w, h, cycles = 3) {
  const bits = Array.from({ length: w * h }, () => '0');
  let last = null;
  for (let x = 0; x < w; x += 1) {
    const y = Math.round((h - 1) / 2 - ((h - 1) / 2) * Math.sin((x / w) * cycles * Math.PI * 2));
    const [a, b] = last === null ? [y, y] : [Math.min(last, y), Math.max(last, y)];
    for (let k = a; k <= b; k += 1) bits[k * w + x] = '1';
    last = y;
  }
  return bits.join('');
}

/** The screen a synth shows at rest: its name, the program, a wave. */
function homeScreen(tile) {
  return [
    words(tile, 1, 'CE-1', 4, 4, 0, 16, { name: 'model' }),
    words(tile, 2, 'POLYSYNTH', 58, 8, 0, 8, { name: 'kind' }),
    words(tile, 3, 'P01 INIT VOICE', 4, 28, 0, 8, { name: 'program' }),
    px(tile, 4, 'bitmap', 4, 44, 120, 14, { name: 'wave', bits: waveArt(120, 14) }),
  ];
}

/**
 * A panel of pixel display tiles: a title, a note, and per tile a display wearing one preset, set up
 * by `tile` (its elements, a knob to drive it), with its captions. `extra` is room under a display
 * for what drives it.
 */
function pixelPanel(look, groups, label, note, tile, { extra = 0, script = null } = {}) {
  const style = PIXEL_LOOKS[look];
  const entries = groups.flatMap(pixelEntries);
  const [w, h] = PIXEL_SIZE;
  const columns = 3;
  const tileH = h + extra + 104;
  const rows = Math.ceil(entries.length / columns);
  const width = columns * PIXEL_TILE_W + 60;
  const height = TOP + rows * tileH + 10;
  const f = panelMaker(`pixel-${look}`, `Pixel Display ${label}`, { set: style.set, bg: style.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  f.label('Title', `Pixel Display · ${label}`, 30, 22, 620, 34, { size: 24, colour: style.ink, align: 'left' });
  f.label('Note', note, 30, 58, width - 60, 22, { size: 13, colour: style.what, weight: 400, align: 'left' });
  const carried = new Map();
  entries.forEach((entry, i) => {
    const x = 30 + (i % columns) * PIXEL_TILE_W;
    const y = TOP + Math.floor(i / columns) * tileH;
    const name = pascal(entry.slug);
    const display = f.add('PixelDisplay', name, x + (PIXEL_TILE_W - w) / 2, y, w, h);
    display._children.Core.description = `${entry.name}: ${entry.what}.`;
    Object.assign(display._children.Pixel, { pixelsW: 128, pixelsH: 64 });
    tile(f, display, entry, { x, y, name, tile: entry.slug.replace(/-/g, '') });
    wear(display, entry, carried, style.set);
    const top = y + h + extra + 12;
    f.label(`${name}Caption`, entry.name, x + 10, top, PIXEL_TILE_W - 20, 22, { size: 16, colour: style.ink });
    f.label(`${name}How`, entry.how.toUpperCase(), x + 10, top + 22, PIXEL_TILE_W - 20, 16, { size: 10, colour: style.how, spacing: 1.5, weight: 600 });
    f.label(`${name}What`, entry.what, x + 14, top + 40, PIXEL_TILE_W - 28, 36, { size: 12, colour: style.what, weight: 400, lineHeight: 1.25 });
  });
  // A function, where the script names what the tiles made (their knobs, their displays).
  if (script) {
    const { name: scriptName, source } = typeof script === 'function' ? script() : script;
    f.script(scriptName, source);
  }
  const panel = f.scenes([]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

const pagesFrom = (first) => ({ defaultLayoutId: first, selectorSourceId: '', selectorMap: [], overlays: [] });

// Attention: the whole display, a screen of words each.
const PIXEL_ATTENTION_SCREENS = {
  pulse: [['TEMPO', 4, 6, 0, 8], ['120 BPM', 4, 24, 0, 24]],
  breathe: [['STANDBY', 0, 14, 128, 16, 'center'], ['TOUCH TO WAKE', 0, 42, 128, 8, 'center']],
  'look-here': [['LOOK HERE', 0, 10, 128, 16, 'center'], ['P01 INIT VOICE', 0, 40, 128, 8, 'center']],
  'pop-in': [['HELLO', 0, 18, 128, 24, 'center']],
  'beat-pulse': [['BEAT', 4, 6, 0, 8], ['1 2 3 4', 4, 26, 0, 16]],
};
function pixelAttention() {
  return pixelPanel('attention', ['attention'], 'Attention', 'the whole display. Look here plays from a script; Beat pulse waits for the transport: press Play.', (_, d, entry, { tile }) => {
    d._children.Pixel.elements = PIXEL_ATTENTION_SCREENS[entry.slug].map(([text, x, y, w, h, align = 'left'], n) => words(tile, n + 1, text, x, y, w, h, { align }));
  }, { script: { name: 'Look here', source: `// Plays the Look here display's own animation every four seconds, as a panel would to draw the
// eye to it: ce.anim.play(control, animation).
function lookHere() {
  ce.anim.play('LookHere', 'lookHere');
  after(4000, lookHere);
}
after(1500, lookHere);
` } });
}

// Screens: nothing placed on them, so the layer plays alone.
function pixelScreens() {
  return pixelPanel('screens', ['screens'], 'Screens', 'its own layer of dots, behind whatever is placed on it. Each display wears one built-in preset: Preview (F5) plays it.', () => {});
}

// Power, as the panel opens; the Backlight, dimmed by an idle screen and flashed by a message.
function pixelPowerBacklight() {
  const knobSize = 44;
  return pixelPanel('power', ['power', 'backlight'], 'Power & Backlight', 'in the dots as the panel opens (reopen Preview to see it again), and the backlight: press SAVE for a message.', (f, d, entry, { x, y, tile }) => {
    const p = d._children.Pixel;
    const below = y + PIXEL_SIZE[1] + 6;
    if (entry.slug === 'dim-when-idle') {
      // Turn it, and the screen has something new: it wakes.
      const knob = drivingKnob(f, 'Level', x + (PIXEL_TILE_W - knobSize) / 2, below, knobSize, { min: 0, max: 100, value: 64 });
      const id = knob._children.Core.id;
      p.elements = [
        words(tile, 1, 'LEVEL', 4, 6, 0, 8),
        px(tile, 2, 'value', 4, 20, 0, 24, { sourceId: id, name: 'level' }),
        px(tile, 3, 'hbar', 4, 50, 120, 8, { sourceId: id, frame: true, name: 'bar' }),
      ];
    } else if (entry.slug === 'flash-on-message') {
      // A SAVE key: pressed, the SAVED page comes up for a second and a half, an overlay.
      const save = f.add('MomentaryButton', 'Save', x + (PIXEL_TILE_W - 72) / 2, below + 4, 72, 36);
      save._children.Text.content = 'SAVE';
      p.layouts = [
        { id: 'main', name: 'Main', elements: [...homeScreen(`${tile}m`).slice(0, 3), words(`${tile}m`, 5, 'PRESS SAVE', 4, 46, 0, 8)] },
        { id: 'saved', name: 'Saved', elements: [words(`${tile}s`, 1, 'SAVED', 0, 12, 128, 24, { align: 'center' }), words(`${tile}s`, 2, 'P01 STORED', 0, 44, 128, 8, { align: 'center' })] },
      ];
      p.pages = { ...pagesFrom('main'), overlays: [{ id: 'saved', layoutId: 'saved', sourceId: save._children.Core.id, duration: 1500, dismiss: 'timer' }] };
    } else {
      p.elements = homeScreen(tile);
      if (entry.slug === 'boot-splash') p.splashText = 'CE-1|VERSION 2.0';
    }
  }, { extra: 50, script: { name: 'Signal', source: `// Turns Level now and then, so the screen that dims for want of anything new has something new
// and wakes. SAVE is pressed by hand: a key is read by its being pressed, not by a value.
function nudge() {
  set('Level', Math.round(20 + Math.random() * 70));
  after(16000, nudge);
}
after(16000, nudge);
` } });
}

// Change: each display reads a knob under it; a script turns them now and then, as a hand would.
const PIXEL_CHANGE_SCREENS = {
  roll: { label: 'TEMPO', suffix: ' BPM', range: { min: 60, max: 180, value: 120 } },
  flash: { label: 'CUTOFF', range: { min: 0, max: 127, value: 64 } },
  'type-over': { label: 'PROGRAM', prefix: 'P-', range: { min: 1, max: 64, value: 7 } },
  ghosting: { label: 'RESONANCE', suffix: ' %', range: { min: 0, max: 100, value: 35 } },
  decode: { label: 'SEED', range: { min: 1000, max: 9999, value: 4821 } },
  dissolve: { label: 'VOLUME', range: { min: 0, max: 100, value: 72 } },
};
function pixelChange() {
  const knobSize = 44;
  const knobs = [];
  return pixelPanel('change', ['change'], 'Change', 'in only the characters that changed. Each display reads the knob under it: turn one, or watch a script turn them.', (f, d, entry, { x, y, name, tile }) => {
    const screen = PIXEL_CHANGE_SCREENS[entry.slug];
    const knobName = `${name}Knob`;
    const knob = drivingKnob(f, knobName, x + (PIXEL_TILE_W - knobSize) / 2, y + PIXEL_SIZE[1] + 6, knobSize, screen.range);
    const id = knob._children.Core.id;
    d._children.Pixel.elements = [
      words(tile, 1, screen.label, 4, 4, 0, 8),
      px(tile, 2, 'value', 4, 20, 0, 24, { sourceId: id, prefix: screen.prefix ?? '', suffix: screen.suffix ?? '', name: 'reading' }),
      px(tile, 3, 'hbar', 4, 52, 120, 6, { sourceId: id, frame: true, name: 'bar' }),
    ];
    knobs.push([knobName, screen.range.min, screen.range.max, screen.range.value]);
  }, { extra: 50, script: () => ({ name: 'Signal', source: `// Turns each knob to a new value now and then, one after another, as a hand would: each display
// reads its knob, so its words change and its preset plays in the characters that changed.
const knobs = ${JSON.stringify(knobs)};
let turn = 0;
function next() {
  const knob = knobs[turn % knobs.length];
  const [name, min, max, now] = knob;
  // Never the value it has: a turn that changes nothing plays nothing.
  let value = Math.round(min + Math.random() * (max - min));
  if (value === now) value = value < max ? value + 1 : value - 1;
  knob[3] = value;
  set(name, value);
  turn += 1;
  after(700, next);
}
after(1500, next);
` }) });
}

// Pages: three pages each, which a script turns one display after another.
function pageScreens(tile) {
  return [
    { id: 'main', name: 'Main', elements: [
      words(`${tile}a`, 1, 'MAIN', 4, 4, 0, 8, { name: 'title' }), words(`${tile}a`, 2, 'P01', 88, 4, 36, 8, { align: 'right', name: 'where' }),
      words(`${tile}a`, 3, 'INIT VOICE', 4, 20, 0, 16, { name: 'what' }), words(`${tile}a`, 4, 'OSC FILTER AMP', 4, 50, 0, 8, { name: 'more' }),
    ] },
    { id: 'osc', name: 'Osc', elements: [
      words(`${tile}b`, 1, 'OSC 1', 4, 4, 0, 8, { name: 'title' }), words(`${tile}b`, 2, 'SAW', 88, 4, 36, 8, { align: 'right', name: 'where' }),
      px(`${tile}b`, 3, 'bitmap', 4, 18, 120, 24, { name: 'what', bits: waveArt(120, 24, 2) }), words(`${tile}b`, 4, 'PITCH +0 DET 4', 4, 50, 0, 8, { name: 'more' }),
    ] },
    { id: 'filter', name: 'Filter', elements: [
      words(`${tile}c`, 1, 'FILTER', 4, 4, 0, 8, { name: 'title' }), words(`${tile}c`, 2, 'LP24', 88, 4, 36, 8, { align: 'right', name: 'where' }),
      px(`${tile}c`, 3, 'adsr', 4, 16, 120, 28, { name: 'what' }), words(`${tile}c`, 4, 'CUT 64 RES 12', 4, 50, 0, 8, { name: 'more' }),
    ] },
  ];
}
function pixelPages() {
  const names = [];
  return pixelPanel('pages', ['pages'], 'Pages', 'as its page changes. Three pages each, which a script turns one display after another.', (_, d, entry, { name, tile }) => {
    d._children.Pixel.layouts = pageScreens(tile);
    d._children.Pixel.pages = pagesFrom('main');
    names.push(name);
  }, { script: () => ({ name: 'Pages', source: `// Shows each display's next page, one display after another, so each turns every few seconds.
const screens = ${JSON.stringify(names)};
const page = {};
let turn = 0;
function next() {
  const name = screens[turn % screens.length];
  page[name] = ((page[name] ?? 1) % 3) + 1;
  ce.components.pixel.layout(name, page[name]);
  turn += 1;
  after(650, next);
}
after(1500, next);
` }) });
}

// Every element: words too long, an alarm, bars a knob drives, pages that arrive, and elements with
// nothing behind them for the test signal.
function pixelElements() {
  const knobSize = 44;
  const driven = [];
  const flipped = [];
  return pixelPanel('elements', ['elements'], 'Every element', 'settings that reach every element at once. A script turns the knobs and the pages; the test signal plays in Preview only.', (f, d, entry, { x, y, name, tile }) => {
    const p = d._children.Pixel;
    const below = y + PIXEL_SIZE[1] + 6;
    const knob = () => {
      const k = drivingKnob(f, `${name}Knob`, x + (PIXEL_TILE_W - knobSize) / 2, below, knobSize, { min: 0, max: 100, value: 40 });
      driven.push(`${name}Knob`);
      return k._children.Core.id;
    };
    if (entry.slug === 'marquee') {
      p.elements = [
        words(tile, 1, 'NOW PLAYING', 4, 4, 0, 8),
        words(tile, 2, 'MIDNIGHT DRIVE - SIDE A - TRACK 3', 4, 20, 120, 16),
        words(tile, 3, 'BANK A  P07  INIT VOICE  POLY 8', 4, 48, 120, 8),
      ];
    } else if (entry.slug === 'blink') {
      p.elements = [words(tile, 1, '* CLIP *', 0, 12, 128, 16, { align: 'center' }), words(tile, 2, 'INPUT 1  -0.1 DB', 0, 42, 128, 8, { align: 'center' })];
    } else if (entry.slug === 'smooth-bars' || entry.slug === 'peak-hold') {
      const id = knob();
      p.elements = entry.slug === 'smooth-bars'
        ? [words(tile, 1, 'DRIVE', 4, 4, 0, 8), px(tile, 2, 'hbar', 4, 16, 120, 10, { sourceId: id, frame: true }), px(tile, 3, 'needle', 24, 30, 80, 32, { sourceId: id, frame: true })]
        : [words(tile, 1, 'PEAK', 4, 4, 0, 8), px(tile, 2, 'hbar', 4, 16, 120, 10, { sourceId: id, frame: true }),
          ...[0, 1, 2, 3].map((k) => px(tile, 3 + k, 'vbar', 8 + k * 30, 32, 22, 30, { sourceId: id, frame: true }))];
    } else if (entry.slug === 'slide-in' || entry.slug === 'bounce-in') {
      p.layouts = [
        { id: 'mix', name: 'Mix', elements: [words(`${tile}a`, 1, 'MIX', 4, 4, 0, 16), px(`${tile}a`, 2, 'icon', 112, 6, 0, 8, { icon: 'play' }), words(`${tile}a`, 3, 'CH 1  -3 DB', 4, 26, 0, 8), words(`${tile}a`, 4, 'PAN C', 4, 38, 0, 8), px(`${tile}a`, 5, 'bitmap', 4, 50, 120, 10, { bits: waveArt(120, 10, 4) })] },
        { id: 'fx', name: 'FX', elements: [words(`${tile}b`, 1, 'FX', 4, 4, 0, 16), px(`${tile}b`, 2, 'icon', 112, 6, 0, 8, { icon: 'star' }), words(`${tile}b`, 3, 'REVERB HALL', 4, 26, 0, 8), words(`${tile}b`, 4, 'TIME 2.4 S', 4, 38, 0, 8), px(`${tile}b`, 5, 'bitmap', 4, 50, 120, 10, { bits: waveArt(120, 10, 2) })] },
      ];
      p.pages = pagesFrom('mix');
      flipped.push(name);
    } else if (entry.slug === 'test-signal') {
      p.elements = [
        ...[0, 1, 2, 3].map((k) => px(tile, 1 + k, 'vbar', 4 + k * 12, 6, 9, 52, { frame: true })),
        px(tile, 5, 'scope', 56, 4, 68, 38, { frame: true }),
        words(tile, 6, 'LVL', 56, 50, 0, 8),
        px(tile, 7, 'pct', 82, 50, 0, 8, { suffix: '%' }),
      ];
    }
  }, { extra: 50, script: () => ({ name: 'Signal', source: `// Jumps each knob to a new level now and then, so the bars it drives have somewhere to ease to
// and a peak to hold; and turns the pages of the displays whose elements arrive.
const knobs = ${JSON.stringify(driven)};
const screens = ${JSON.stringify(flipped)};
function jump() {
  for (const name of knobs) set(name, Math.round(5 + Math.random() * 95));
  after(900, jump);
}
const page = {};
function turn() {
  for (const name of screens) {
    page[name] = ((page[name] ?? 1) % 2) + 1;
    ce.components.pixel.layout(name, page[name]);
  }
  after(3000, turn);
}
after(1000, jump);
after(3000, turn);
` }) });
}

// Phosphor: what moves leaves a trail; a band rolls down; pages left a while burn in.
function pixelPhosphor() {
  const burnt = [];
  return pixelPanel('phosphor', ['phosphor'], 'Phosphor', 'how its dots glow and go out. The burn-in display turns its page every five seconds.', (_, d, entry, { name, tile }) => {
    const p = d._children.Pixel;
    if (entry.slug === 'afterglow') {
      p.elements = [
        px(tile, 1, 'wave', 4, 4, 120, 36, { waveShape: 'sine', waveCycles: 2, waveSpeed: 0.6 }),
        words(tile, 2, 'P31 GREEN PHOSPHOR - AFTERGLOW', 4, 50, 120, 8, { scroll: true }),
      ];
    } else if (entry.slug === 'refresh-roll') {
      p.elements = [words(tile, 1, 'SCOPE', 4, 4, 0, 8), px(tile, 2, 'bitmap', 4, 16, 120, 28, { bits: waveArt(120, 28, 2) }), words(tile, 3, 'CH 1  1V/DIV', 4, 50, 0, 8)];
    } else {
      p.layouts = [
        { id: 'one', name: 'One', elements: [words(`${tile}a`, 1, 'CH 1', 4, 4, 0, 24), words(`${tile}a`, 2, 'GAIN +6 DB', 4, 36, 0, 8), words(`${tile}a`, 3, 'MUTE  SOLO', 4, 50, 0, 8)] },
        { id: 'two', name: 'Two', elements: [words(`${tile}b`, 1, 'CH 2', 60, 4, 0, 24), words(`${tile}b`, 2, 'PAN L 40', 60, 36, 0, 8), words(`${tile}b`, 3, 'SEND A', 60, 50, 0, 8)] },
      ];
      p.pages = pagesFrom('one');
      burnt.push(name);
    }
  }, { script: () => ({ name: 'Pages', source: `// Turns the burn-in display's page every five seconds: what each page showed that long stays
// faintly on the other, and heals.
const screens = ${JSON.stringify(burnt)};
const page = {};
function turn() {
  for (const name of screens) {
    page[name] = ((page[name] ?? 1) % 2) + 1;
    ce.components.pixel.layout(name, page[name]);
  }
  after(5000, turn);
}
after(5000, turn);
` }) });
}

export const PIXEL_PANELS = [
  ['pixel-attention', pixelAttention],
  ['pixel-screens', pixelScreens],
  ['pixel-power', pixelPowerBacklight],
  ['pixel-change', pixelChange],
  ['pixel-pages', pixelPages],
  ['pixel-elements', pixelElements],
  ['pixel-phosphor', pixelPhosphor],
];

// --- The Envelope (docs/design/component-presets.md, The Envelope) --------------------------------
// Six panels, one a group, each in a set no other component's panel uses: the set colours the curve
// (models/controlSetCoverage.js). Every envelope an ADSR (a DAHDSR where its stages are named) over
// 1.4 seconds; most run on a Demo of their own in Preview, and on the panel's keyboard and MIDI in.

const ENVELOPE_LOOKS = {
  attention: { set: 'balance', bg: 'FFEEECE4', ink: 'FF2A2622', how: 'FF8E3B27', what: 'FF4A4540' },
  play: { set: 'spool', bg: 'FF282620', ink: 'FFF4EEE4', how: 'FFDF744A', what: 'FFC9C1B2' },
  trace: { set: 'gemstone', bg: 'FF1E272C', ink: 'FFF2F6F8', how: 'FFB5D9E1', what: 'FFC9D3D8' },
  stages: { set: 'crown', bg: 'FF292728', ink: 'FFF2F0EC', how: 'FF91BEAF', what: 'FFC4C0BA' },
  shape: { set: 'tessera', bg: 'FFE8E3D7', ink: 'FF2A2520', how: 'FF8E3E1C', what: 'FF4A443C' },
  edit: { set: 'lever-dial', bg: 'FF34332D', ink: 'FFF3EFE4', how: 'FFD5B36D', what: 'FFC8C2B4' },
};
const ENVELOPE_TILE_W = 320;
const ENVELOPE_SIZE = [280, 150];
const envelopeEntries = (group) => ENVELOPE_PRESETS.filter((entry) => entry.group === group);

/** An ADSR's points: a quick rise, a fall to the sustain level, a long release. */
const ADSR = (tile) => [
  { id: `${tile}0`, x: 0, y: 0, curve: 'linear', tension: 0 },
  { id: `${tile}1`, x: 0.18, y: 1, curve: 'log', tension: 0 },
  { id: `${tile}2`, x: 0.42, y: 0.62, curve: 'exp', tension: 0 },
  { id: `${tile}3`, x: 1, y: 0, curve: 'exp', tension: 0 },
];
/** A DAHDSR's: a delay, the rise, a hold at the top, the fall, the release. */
const DAHDSR = (tile) => [
  { id: `${tile}0`, x: 0, y: 0, curve: 'linear', tension: 0 },
  { id: `${tile}1`, x: 0.08, y: 0, curve: 'linear', tension: 0 },
  { id: `${tile}2`, x: 0.22, y: 1, curve: 'log', tension: 0 },
  { id: `${tile}3`, x: 0.32, y: 1, curve: 'linear', tension: 0 },
  { id: `${tile}4`, x: 0.5, y: 0.55, curve: 'exp', tension: 0 },
  { id: `${tile}5`, x: 1, y: 0, curve: 'exp', tension: 0 },
];

/**
 * A panel of envelope tiles: a title, a note, and per tile an envelope wearing one preset, set up by
 * `tile` (its shape, a demo), with its captions; `below` adds what sits under the tiles (a keyboard).
 */
function envelopePanel(group, label, note, tile = () => {}, { script = null, below = 0, after = null } = {}) {
  const look = ENVELOPE_LOOKS[group];
  const entries = envelopeEntries(group);
  const [w, h] = ENVELOPE_SIZE;
  const columns = 3;
  const tileH = h + 104;
  const rows = Math.ceil(entries.length / columns);
  const width = columns * ENVELOPE_TILE_W + 60;
  const height = TOP + rows * tileH + below + 10;
  const f = panelMaker(`envelope-${group}`, `Envelope ${label}`, { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  f.label('Title', `Envelope · ${label}`, 30, 22, 620, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', note, 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });
  const carried = new Map();
  entries.forEach((entry, i) => {
    const x = 30 + (i % columns) * ENVELOPE_TILE_W;
    const y = TOP + Math.floor(i / columns) * tileH;
    const name = pascal(entry.slug);
    const env = f.add('Envelope', name, x + (ENVELOPE_TILE_W - w) / 2, y, w, h);
    env._children.Core.description = `${entry.name}: ${entry.what}.`;
    Object.assign(env._children.Envelope, { preset: 'adsr', points: ADSR(entry.slug.replace(/-/g, '')), sustainIndex: 2, timeMax: 1400 });
    tile(env, entry);
    wear(env, entry, carried, look.set);
    f.label(`${name}Caption`, entry.name, x + 10, y + h + 12, ENVELOPE_TILE_W - 20, 22, { size: 16, colour: look.ink });
    f.label(`${name}How`, entry.how.toUpperCase(), x + 10, y + h + 34, ENVELOPE_TILE_W - 20, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600 });
    f.label(`${name}What`, entry.what, x + 14, y + h + 52, ENVELOPE_TILE_W - 28, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25 });
  });
  if (after) after(f, { width, top: TOP + rows * tileH });
  if (script) f.script(script.name, script.source);
  const panel = f.scenes([]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

/** In Preview, an envelope plays notes of its own (never in a plug-in). */
const demoOn = (env) => { env._children.Envelope.demo = true; };

const ENVELOPE_PANELS_LIST = [
  ['envelope-attention', () => envelopePanel('attention', 'Attention', 'the whole envelope. Look here plays from a script; Beat pulse waits for the transport: press Play.', () => {}, {
    script: { name: 'Look here', source: `// Plays the Look here envelope's own animation every four seconds, as a panel would to draw the
// eye to it: ce.anim.play(control, animation).
function lookHere() {
  ce.anim.play('LookHere', 'lookHere');
  after(4000, lookHere);
}
after(1500, lookHere);
` },
  })],
  ['envelope-play', () => envelopePanel('play', 'Play', 'it runs itself as notes are played. Each plays its own notes in Preview; play the keyboard too: hold a key and press another.', (env, entry) => {
    if (entry.slug !== 'demo') demoOn(env);
  }, {
    below: 120,
    after: (f, { width, top }) => {
      const kb = f.add('Keyboard', 'Keys', 30, top + 6, width - 60, 96);
      kb._children.Core.description = 'Played, it runs every envelope here that runs on notes. It sends its notes as any keyboard does; the envelopes send nothing.';
    },
  })],
  ['envelope-trace', () => envelopePanel('trace', 'Trace', 'how its playhead looks as it runs. Each plays its own notes in Preview.', demoOn)],
  ['envelope-stages', () => envelopePanel('stages', 'Stages', 'the stage it is in, shown as it comes. Each plays its own notes in Preview.', (env, entry) => {
    demoOn(env);
    if (entry.slug === 'stage-names' || entry.slug === 'light-the-stage') Object.assign(env._children.Envelope, { preset: 'dahdsr', points: DAHDSR(entry.slug.replace(/-/g, '')), sustainIndex: 4 });
  })],
  ['envelope-shape', () => envelopePanel('shape', 'Shape', 'as its shape changes (a script reshapes two of them), and as the panel opens: stop and start Preview to see that again.', () => {}, {
    script: { name: 'Reshape', source: `// Reshapes the Morph and Ghost envelopes now and then, as a fader moved or a preset chosen would:
// their peak, their sustain level and when they reach it. ce.components.envelope.pointX/pointY.
const shapes = [[0.18, 1, 0.42, 0.62], [0.3, 0.8, 0.55, 0.3], [0.1, 1, 0.3, 0.85], [0.24, 0.9, 0.62, 0.45]];
let turn = 0;
function reshape() {
  const [ax, ay, sx, sy] = shapes[turn % shapes.length];
  for (const name of ['Morph', 'Ghost']) {
    ce.components.envelope.pointX(name, 3, sx);
    ce.components.envelope.pointY(name, 3, sy);
    ce.components.envelope.pointX(name, 2, ax);
    ce.components.envelope.pointY(name, 2, ay);
  }
  turn += 1;
  after(1800, reshape);
}
after(1500, reshape);
` },
  })],
  ['envelope-edit', () => envelopePanel('edit', 'Edit', 'under the hand: point at a point, and drag it.')],
];

export const ENVELOPE_PANELS = ENVELOPE_PANELS_LIST;

// --- The XY pad (docs/design/component-presets.md, The XY pad) -------------------------------------
// Seven panels, one a group, each in a set no other component's panel uses: the set colours the pad
// (models/controlSetCoverage.js). Most pads run a demo of their own in Preview, so what a preset
// draws as the puck moves is seen without a hand; a hand takes any of them over.

// The captions read at 4.5:1 on each panel as its set finishes it (utils/materialFilter.js
// finishedColour). Trail was to be on Obsidian, for its black glass pad: its glass finish draws the
// panel #737477 (measured #727477 in Chromium, 2026-11-29), where only near-pure white reads at
// 4.5:1 and its highlights dip under that, so it is on Recessed, the darkest plain panel left, whose
// quiet crosshair leaves the trail the brightest thing on the pad.
const JOYSTICK_LOOKS = {
  attention: { set: 'compact-rack', bg: 'FFBEC1BA', ink: 'FF1A1C1E', how: 'FF7A300A', what: 'FF3A3D40' },
  puck: { set: 'saddle', bg: 'FFB3873A', ink: 'FF1E140A', how: 'FF2C0A02', what: 'FF22170A' },
  trail: { set: 'recessed', bg: 'FF293138', ink: 'FFF2F4F8', how: 'FF7FD8E8', what: 'FFB8C0CC' },
  field: { set: 'chicken-head', bg: 'FF312C27', ink: 'FFF3EDE4', how: 'FFE8B26A', what: 'FFCFC6B8' },
  corners: { set: 'fan', bg: 'FFF1E6D8', ink: 'FF2A2420', how: 'FF9A3A1A', what: 'FF4A433C' },
  readout: { set: 'leatherbound', bg: 'FF171D24', ink: 'FFEEF2F6', how: 'FF8FD3FF', what: 'FFB0BAC4' },
  demo: { set: 'laboratory', bg: 'FF5F6B5E', ink: 'FFFFFFFF', how: 'FFFFF0C8', what: 'FFF0F2EE' },
};
const JOYSTICK_TILE_W = 320;
const JOYSTICK_SIZE = [200, 170];
const joystickEntries = (group) => JOYSTICK_PRESETS.filter((entry) => entry.group === group);

/**
 * A panel of XY pad tiles: a title, a note, and per tile a pad wearing one preset, set up by `tile`
 * (a demo of its own, a spring back, its corners' names), with its captions.
 */
function joystickPanel(group, label, note, tile = () => {}, { script = null } = {}) {
  const look = JOYSTICK_LOOKS[group];
  const entries = joystickEntries(group);
  const [w, h] = JOYSTICK_SIZE;
  const columns = Math.min(3, entries.length);
  const tileH = h + 104;
  const rows = Math.ceil(entries.length / columns);
  const width = Math.max(3, columns) * JOYSTICK_TILE_W + 60;
  const height = TOP + rows * tileH + 10;
  const f = panelMaker(`joystick-${group}`, `XY pad ${label}`, { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  f.label('Title', `XY pad · ${label}`, 30, 22, 620, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', note, 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });
  const carried = new Map();
  entries.forEach((entry, i) => {
    const x = 30 + (i % columns) * JOYSTICK_TILE_W;
    const y = TOP + Math.floor(i / columns) * tileH;
    const name = pascal(entry.slug);
    const pad = f.add('VectorJoystick', name, x + (JOYSTICK_TILE_W - w) / 2, y, w, h);
    pad._children.Core.description = `${entry.name}: ${entry.what}.`;
    tile(pad, entry);
    wear(pad, entry, carried, look.set);
    f.label(`${name}Caption`, entry.name, x + 10, y + h + 12, JOYSTICK_TILE_W - 20, 22, { size: 16, colour: look.ink });
    f.label(`${name}How`, entry.how.toUpperCase(), x + 10, y + h + 34, JOYSTICK_TILE_W - 20, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600 });
    f.label(`${name}What`, entry.what, x + 14, y + h + 52, JOYSTICK_TILE_W - 28, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25 });
  });
  if (script) f.script(script.name, script.source);
  const panel = f.scenes([]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

/** In Preview, a pad moves by itself (never in a plug-in); a hand takes it over. */
const demoOf = (kind) => (pad) => { pad._children.Joystick.demo = kind; };
/** Let go, the puck springs back to the middle: what Settle and Values thrown play on. */
const springBack = (pad) => Object.assign(pad._children.Joystick, { returnMode: 'center', returnTime: 450, returnCurve: 'exp' });
const DEMO_TURNS = ['circle', 'figure8', 'scribble'];

const JOYSTICK_PANELS_LIST = [
  ['joystick-attention', () => joystickPanel('attention', 'Attention', 'the whole pad. Look here plays from a script; Beat pulse waits for the transport: press Play.', () => {}, {
    script: { name: 'Look here', source: `// Plays the Look here pad's own animation every four seconds, as a panel would to draw the eye
// to it: ce.anim.play(control, animation).
function lookHere() {
  ce.anim.play('LookHere', 'lookHere');
  after(4000, lookHere);
}
after(1500, lookHere);
` },
  })],
  ['joystick-puck', () => joystickPanel('puck', 'Puck', 'under the hand: point at a pad, press it, drag the puck and let it go. Stretch moves by itself in Preview too.', (pad, entry) => {
    if (entry.slug === 'stretch') demoOf('scribble')(pad);
    if (entry.slug === 'settle') springBack(pad);
  })],
  ['joystick-trail', () => joystickPanel('trail', 'Trail', 'what the puck leaves behind it. Each moves by itself in Preview; take a puck and draw with it.', (pad, entry) => {
    demoOf(entry.slug === 'ink' || entry.slug === 'dots' ? 'scribble' : entry.slug === 'ribbon' ? 'figure8' : 'circle')(pad);
  })],
  ['joystick-field', () => joystickPanel('field', 'Field', 'the pad itself. Lit grid and Quadrant tint move in Preview; touch Grid ripple; restart Preview to see Draw on again.', (pad, entry) => {
    if (entry.slug === 'lit-grid') demoOf('circle')(pad);
    if (entry.slug === 'quadrant-tint') demoOf('figure8')(pad);
  })],
  ['joystick-corners', () => joystickPanel('corners', 'Corners', 'the four blends the pad sends, here a vector synth\'s four waves. Each moves in Preview; take a puck to a corner.', (pad, entry) => {
    pad._children.Joystick.cornerLabels = ['SAW', 'SQR', 'TRI', 'SIN'];
    // The figure eight reaches furthest into the corners, where a share grows a mark most; the circle
    // passes through every quadrant in turn, so each corner is nearest in turn.
    demoOf({ 'corner-weights': 'figure8', 'nearest-corner': 'circle', 'blend-readout': 'scribble' }[entry.slug])(pad);
  })],
  ['joystick-readout', () => joystickPanel('readout', 'Readout', 'its values where the eye already is. Each moves by itself in Preview but Values thrown: drag it and let go.', (pad, entry) => {
    if (entry.slug === 'values-thrown') springBack(pad);
    else demoOf(DEMO_TURNS[joystickEntries('readout').indexOf(entry) % DEMO_TURNS.length])(pad);
    if (entry.slug === 'axis-names') Object.assign(pad._children.Joystick, { xName: 'Cutoff', yName: 'Resonance' });
  })],
  ['joystick-demo', () => joystickPanel('demo', 'Demo', 'it moves by itself in Preview, drawn and never sent, never in a plug-in. Take the puck; let go and the demo comes back.')],
];

export const JOYSTICK_PANELS = JOYSTICK_PANELS_LIST;

// --- The Step Sequencer (docs/design/component-presets.md, The Step Sequencer) ------------------------
// Seven panels, each a group of utils/stepSequencerPresets.js, a sequencer a preset, two to a row, each
// playing a groove of its own. They walk by the Demo (drawn, never sent, never in a plug-in), so a
// showcase opened in Preview sends no note; Running still plays for real. Attention's stand still, so
// the whole sequencer's motion is what is seen; Edit's walk too, and wait for a hand to paint.
//
// The seven sets no other component's panel uses that a caption can be read on (Obsidian's glass is
// the eighth: no caption reached 4.5:1 there, The XY pad). Each its own panel colour, Flightdeck's
// lightened, as its metal finishes darker than a caption can be read on in its own colour.
const STEP_SEQ_LOOKS = {
  attention: { set: 'concave-studio', bg: 'FF363D40', ink: 'FFF4F6F5', how: 'FFA7C9C0', what: 'FFC4CCCA' },
  playhead: { set: 'deep-flute', bg: 'FF202629', ink: 'FFF7F4EC', how: 'FFE0B96F', what: 'FFC9CDCC' },
  trigger: { set: 'castellated', bg: 'FF24292B', ink: 'FFF7F4EC', how: 'FFD7A868', what: 'FFC6CBCC' },
  grid: { set: 'turret-stack', bg: 'FF303437', ink: 'FFF7F4EC', how: 'FFD5B67A', what: 'FFC8CCCD' },
  words: { set: 'pinstripe', bg: 'FF25272A', ink: 'FFF7F4EC', how: 'FFD2B888', what: 'FFC9C9C6' },
  edit: { set: 'coin-edge', bg: 'FF292D30', ink: 'FFF7F4EC', how: 'FFD7C08A', what: 'FFC8CBCD' },
  demo: { set: 'flightdeck', bg: 'FFD3D6D2', ink: 'FF14181B', how: 'FF4A1E12', what: 'FF2A2F33' },
};
const STEP_SEQ_TILE_W = 470;
const STEP_SEQ_SIZE = [440, 130];
const stepSeqEntries = (group) => STEP_SEQUENCER_PRESETS.filter((entry) => entry.group === group);

/** A pattern as the sequencer stores it: a cell per `[track, step, velocity]`. */
const seqPattern = (cells) => Object.fromEntries(cells.map(([track, step, velocity = 100]) => [`${track}:${step}`, { on: true, velocity }]));
/** Four on the floor, a backbeat, and hats that lean on the beat: the groove most tiles play. */
const GROOVE = seqPattern([
  ...[0, 4, 8, 12].map((step) => ['t0', step, 120]),
  ...[4, 12].map((step) => ['t1', step, 104]),
  [ 't1', 14, 60 ],
  ...Array.from({ length: 8 }, (_, i) => ['t2', i * 2, i % 2 ? 52 : 92]),
  [ 't2', 15, 40 ],
]);
/** A rising and falling line for Velocity as height: the hats loud to soft and back. */
const SWELL = seqPattern([
  ...[0, 6, 8, 14].map((step) => ['t0', step, 120]),
  ...[4, 12].map((step) => ['t1', step, 96]),
  ...Array.from({ length: 16 }, (_, i) => ['t2', i, Math.round(24 + 100 * Math.abs(Math.sin((i / 16) * Math.PI)))]),
]);
/** Notes to read: a bass line on a root, a fifth and an octave. */
const LINE_TRACKS = [
  { id: 't0', label: 'Root', note: 36, channel: 1, colour: 'FF5B9BD5', muted: false },
  { id: 't1', label: 'Fifth', note: 43, channel: 1, colour: 'FFF2C94C', muted: false },
  { id: 't2', label: 'Octave', note: 48, channel: 1, colour: 'FF39D98A', muted: false },
];
const LINE = seqPattern([[ 't0', 0, 110 ], [ 't0', 3, 90 ], [ 't1', 6, 100 ], [ 't0', 8, 110 ], [ 't2', 10, 95 ], [ 't1', 12, 100 ], [ 't2', 14, 90 ], [ 't1', 15, 70 ]]);

/** Each sequencer walks by itself in Preview (never in a plug-in), at a tempo of its own. */
const walks = (seq, { direction = 'forward', bpm = 112 } = {}) => Object.assign(seq._children.StepSequencer, { demo: true, direction, bpm });

/**
 * A panel of Step Sequencer tiles: a title, a note, and per tile a sequencer wearing one preset with
 * a pattern to play, set up by `tile`, with its captions. `tiles` lays out other tiles than one a
 * preset (the Demo's three walks).
 */
function stepSeqPanel(group, label, note, tile = () => {}, { script = null, tiles = null } = {}) {
  const look = STEP_SEQ_LOOKS[group];
  const entries = stepSeqEntries(group);
  const shown = tiles ?? entries.map((entry) => ({ entry, name: pascal(entry.slug), caption: entry.name, what: entry.what }));
  const [w, h] = STEP_SEQ_SIZE;
  const columns = Math.min(2, shown.length);
  const tileH = h + 104;
  const rows = Math.ceil(shown.length / columns);
  const width = 2 * STEP_SEQ_TILE_W + 60;
  const height = TOP + rows * tileH + 10;
  const f = panelMaker(`stepseq-${group}`, `Step Sequencer ${label}`, { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  f.label('Title', `Step Sequencer · ${label}`, 30, 22, 700, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', note, 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });
  const carried = new Map();
  shown.forEach(({ entry, name, caption, what }, i) => {
    const x = 30 + (i % columns) * STEP_SEQ_TILE_W + (shown.length === 1 ? STEP_SEQ_TILE_W / 2 : 0);
    const y = TOP + Math.floor(i / columns) * tileH;
    const seq = f.add('StepSequencer', name, x + (STEP_SEQ_TILE_W - w) / 2, y, w, h);
    seq._children.Core.description = `${caption}: ${what}.`;
    Object.assign(seq._children.StepSequencer, { pattern: { ...GROOVE }, steps: 16 });
    tile(seq, entry, i);
    wear(seq, entry, carried, look.set);
    f.label(`${name}Caption`, caption, x + 10, y + h + 12, STEP_SEQ_TILE_W - 20, 22, { size: 16, colour: look.ink });
    f.label(`${name}How`, entry.how.toUpperCase(), x + 10, y + h + 34, STEP_SEQ_TILE_W - 20, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600 });
    f.label(`${name}What`, what, x + 14, y + h + 52, STEP_SEQ_TILE_W - 28, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25 });
  });
  if (script) f.script(script.name, script.source);
  const panel = f.scenes([]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

const RUN = () => STEP_SEQUENCER_PRESETS.find((entry) => entry.slug === 'run');
const STEP_SEQ_PANELS_LIST = [
  ['stepseq-attention', () => stepSeqPanel('attention', 'Attention', 'the whole sequencer. Look here plays from a script; Beat pulse waits for the transport: press Play.', () => {}, {
    script: { name: 'Look here', source: `// Plays the Look here sequencer's own animation every four seconds, as a panel would to draw the
// eye to it: ce.anim.play(control, animation).
function lookHere() {
  ce.anim.play('LookHere', 'lookHere');
  after(4000, lookHere);
}
after(1500, lookHere);
` },
  })],
  ['stepseq-playhead', () => stepSeqPanel('playhead', 'Playhead', 'how the step it is on is shown. Each walks its pattern by itself in Preview, drawn and never sent.', (seq, entry, i) => {
    walks(seq, { bpm: [104, 112, 120, 96][i] });
  })],
  ['stepseq-trigger', () => stepSeqPanel('trigger', 'Trigger', 'a step as it plays. Each walks its pattern by itself in Preview, drawn and never sent.', (seq, entry, i) => {
    walks(seq, { bpm: [100, 108, 96, 112, 104][i] });
    if (entry.slug === 'decay') seq._children.StepSequencer.gate = 85;
  })],
  ['stepseq-grid', () => stepSeqPanel('grid', 'Grid', 'the beats, the cycle and how hard each step is. Each walks its pattern in Preview.', (seq, entry) => {
    walks(seq, { bpm: entry.slug === 'cycle-sweep' ? 132 : 108 });
    // Its set shapes the cells; velocity as height draws square ones taller and shorter, so this one
    // keeps the original rectangle against the set (Core.setOverrides pins it).
    if (entry.slug === 'velocity-height') {
      Object.assign(seq._children.StepSequencer, { pattern: { ...SWELL }, cellForm: 'rect' });
      seq._children.Core.setOverrides = ['StepSequencer.cellForm'];
    }
  })],
  ['stepseq-words', () => stepSeqPanel('words', 'Words', 'what it plays, to read. Each walks a bass line by itself in Preview, drawn and never sent.', (seq, entry) => {
    walks(seq, { bpm: entry.slug === 'notes-thrown' ? 96 : 108 });
    Object.assign(seq._children.StepSequencer, { tracks: LINE_TRACKS.map((track) => ({ ...track })), pattern: { ...LINE }, channel: 1 });
  })],
  ['stepseq-edit', () => stepSeqPanel('edit', 'Edit', 'steps switched by hand: click a step, or drag across a row to paint a run. It walks as you do.', (seq) => {
    walks(seq, { bpm: 92 });
  })],
  ['stepseq-demo', () => stepSeqPanel('demo', 'Demo', 'it walks its pattern by itself in Preview, drawn and never sent, never in a plug-in. Running plays for real.', (seq, entry, i) => {
    walks(seq, { direction: ['forward', 'pingpong', 'random'][i], bpm: 112 });
    // The column playhead sits behind the cells, and this set's shaped cells hide it but for their
    // gaps: rings show the walk plainly.
    seq._children.StepSequencer.playheadStyle = 'ring';
  }, {
    tiles: [
      { entry: RUN(), name: 'Run', caption: 'Run', what: RUN().what },
      { entry: RUN(), name: 'RunPingPong', caption: 'Run, ping-pong', what: 'the same Demo on a sequencer that walks out and back' },
      { entry: RUN(), name: 'RunRandom', caption: 'Run, random', what: 'and on one that walks at random, never the same step twice' },
    ],
  })],
];

export const STEP_SEQUENCER_PANELS = STEP_SEQ_PANELS_LIST;

// --- The pitch and mod wheels (docs/design/component-presets.md, The pitch and mod wheels) ----------
// Six panels, each a group of utils/wheelPresets.js. A tile is a pair, as on a keyboard: a pitch wheel
// and a mod wheel wearing the same preset, or the pitch wheel alone where the mod wheel cannot show it
// (what plays at rest wants a spring; semitones want a bend both ways). Most move by a Demo of their
// own, drawn and never sent; what plays under the hand waits for it.
//
// Every set has a showcase panel already, so these reuse sets, each once among the wheels: six that
// dress a synth, Ladder for the Wheel group as its wheels are flat (Rolling ridges turns a flat one).
const WHEEL_LOOKS = {
  attention: { set: 'bakelite', bg: 'FF24262A', ink: 'FFF3F1EC', how: 'FFD99963', what: 'FFC9CACC' },
  wheel: { set: 'ladder', bg: 'FF1B1B1D', ink: 'FFF1E6CF', how: 'FFE2C38E', what: 'FFC9C3B8' },
  light: { set: 'stompbox', bg: 'FF242A2B', ink: 'FFF2F0EA', how: 'FFC7A764', what: 'FFC5CACB' },
  readout: { set: 'cassette-deck', bg: 'FF34383E', ink: 'FFF4F2EE', how: 'FFE0A88C', what: 'FFCDD0D4' },
  trace: { set: 'diesel', bg: 'FF1C242A', ink: 'FFF0F4F4', how: 'FF9DCAC4', what: 'FFC3CBCE' },
  demo: { set: 'chronograph', bg: 'FF292D31', ink: 'FFF3F1EC', how: 'FFD4BA8E', what: 'FFC8CBCD' },
};
const WHEEL_TILE_W = 230;
const WHEEL_SIZE = [56, 200];
const WHEEL_GAP = 20;
const wheelEntries = (group) => WHEEL_PRESETS.filter((entry) => entry.group === group);

/**
 * A Label attached to `owner` that shows `shows` of it (utils/labelShows.js): a crossfader's A and B
 * words, a wheel's or a strip's value. Those controls draw no words of their own.
 */
function showsOf(f, owner, shows, name, x, y, w, h, style = {}) {
  const label = f.label(name, '', x, y, w, h, { size: 11, weight: 600, ...style });
  label._children.Text.shows = shows;
  label._children.Text.showsControl = owner._children.Core.id;
  label._children.Core.attachedTo = owner._children.Core.id;
  return label;
}
/** Whether a preset says a wheel's or strip's value in a unit: such a tile shows the value, in a Label over it. */
const saysValue = (entry) => entry?.preset?.fields?.['Ribbon.readoutUnit'] !== undefined;

/** Whether a preset fits a wheel of `type` in `setId` as the set draws it. */
function wheelFits(type, entry, setId) {
  const probe = resolveControlForSet(createControl(type), getControlSet(setId));
  return applyPresetPatch(probe, entry.preset, { drawn: probe }).patch !== null;
}

/**
 * A panel of wheel tiles: a title, a note, and per tile a pitch wheel and a mod wheel wearing one
 * preset (the pitch wheel alone where the mod wheel refuses it), set up by `tile(wheel, entry, type)`,
 * with the tile's captions.
 */
function wheelPanel(group, label, note, tile = () => {}, { script = null } = {}) {
  const look = WHEEL_LOOKS[group];
  const entries = wheelEntries(group);
  const [w, h] = WHEEL_SIZE;
  const columns = Math.min(4, entries.length);
  const tileH = h + 104;
  const rows = Math.ceil(entries.length / columns);
  const width = 4 * WHEEL_TILE_W + 60;
  const height = TOP + rows * tileH + 10;
  const f = panelMaker(`wheel-${group}`, `Pitch and mod wheels ${label}`, { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  f.label('Title', `Pitch and mod wheels · ${label}`, 30, 22, 760, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', note, 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });
  const carried = new Map();
  entries.forEach((entry, i) => {
    const x = 30 + (i % columns) * WHEEL_TILE_W;
    const y = TOP + Math.floor(i / columns) * tileH;
    const name = pascal(entry.slug);
    const types = wheelFits('ModWheel', entry, look.set) ? ['PitchWheel', 'ModWheel'] : ['PitchWheel'];
    const pairW = types.length * w + (types.length - 1) * WHEEL_GAP;
    types.forEach((type, k) => {
      const wheel = f.add(type, `${name}${type === 'PitchWheel' ? 'Pitch' : 'Mod'}`, x + (WHEEL_TILE_W - pairW) / 2 + k * (w + WHEEL_GAP), y, w, h);
      wheel._children.Core.description = `${entry.name}: ${entry.what}.`;
      tile(wheel, entry, type);
      wear(wheel, entry, carried, look.set);
      if (saysValue(entry)) {
        const t = wheel._children.Transform;
        showsOf(f, wheel, 'value', `${wheel._children.Core.name}Value`, t.x - 14, t.y - 15, w + 28, 14, { colour: look.ink });
      }
    });
    f.label(`${name}Caption`, entry.name, x + 10, y + h + 12, WHEEL_TILE_W - 20, 22, { size: 16, colour: look.ink });
    f.label(`${name}How`, entry.how.toUpperCase(), x + 10, y + h + 34, WHEEL_TILE_W - 20, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600 });
    f.label(`${name}What`, entry.what, x + 12, y + h + 52, WHEEL_TILE_W - 24, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25 });
  });
  if (script) f.script(script.name, script.source);
  const panel = f.scenes([]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

/** In Preview a wheel moves by itself (never in a plug-in): the pitch wheel a vibrato, the mod a swell, unless told. */
const wheelDemo = (wheel, type, kinds = {}) => { wheel._children.Ribbon.demo = kinds[type] ?? (type === 'PitchWheel' ? 'vibrato' : 'swell'); };

const WHEEL_PANELS_LIST = [
  ['wheel-attention', () => wheelPanel('attention', 'Attention', 'the whole wheel. Look here plays from a script; Beat pulse waits for the transport: press Play.', () => {}, {
    script: { name: 'Look here', source: `// Plays the Look here wheels' own animation every four seconds, as a panel would to draw the eye
// to them: ce.anim.play(control, animation).
function lookHere() {
  ce.anim.play('LookHerePitch', 'lookHere');
  ce.anim.play('LookHereMod', 'lookHere');
  after(4000, lookHere);
}
after(1500, lookHere);
` },
  })],
  ['wheel-wheel', () => wheelPanel('wheel', 'Wheel', 'the wheel itself. Bend Settle and Lift and let go; the others move by themselves in Preview.', (wheel, entry, type) => {
    if (entry.slug === 'rolling-ridges') wheelDemo(wheel, type, { PitchWheel: 'sweep', ModWheel: 'sweep' });
    if (entry.slug === 'detent-tick') wheelDemo(wheel, type);
  })],
  ['wheel-light', () => wheelPanel('light', 'Light', 'light that shows how far it is moved. Each moves by itself in Preview but the lamp: bend it.', (wheel, entry, type) => {
    if (entry.slug !== 'centre-lamp') wheelDemo(wheel, type, entry.slug === 'fill-rail' ? { ModWheel: 'sweep' } : {});
  })],
  ['wheel-readout', () => wheelPanel('readout', 'Readout', 'its value in a player\'s words. Each moves by itself in Preview but Values thrown: move it and let go.', (wheel, entry, type) => {
    if (entry.slug !== 'values-thrown') wheelDemo(wheel, type);
  })],
  ['wheel-trace', () => wheelPanel('trace', 'Trace', 'where it is against its rest, and where it was. Each moves by itself in Preview.', (wheel, entry, type) => {
    wheelDemo(wheel, type, entry.slug === 'echo' ? { PitchWheel: 'sweep', ModWheel: 'sweep' } : {});
  })],
  ['wheel-demo', () => wheelPanel('demo', 'Demo', 'it moves by itself in Preview, drawn and never sent, never in a plug-in. Take a wheel; let go and it comes back.')],
];

export const WHEEL_PANELS = WHEEL_PANELS_LIST;

// --- The Drum Pads (docs/design/component-presets.md, The Drum Pads) --------------------------------
// Six panels, each a group of utils/drumPadPresets.js, a tile a four by four grid of the General MIDI
// kit wearing one preset. Most strike a groove of their own by the Demo (drawn, never sent, never in a
// plug-in), and a hand takes it over: strike a pad, and the groove starts again two seconds after.
// Attention's stand still.
//
// Every set has a showcase panel already, so these reuse sets, each once among the drum pads: six whose
// pads are square, as a drum machine's are, each with a face of its own (raised, inset, glass).
const DRUM_LOOKS = {
  attention: { set: 'tolex', bg: 'FF2B2623', ink: 'FFF6EEDF', how: 'FFE8A08F', what: 'FFD2C9BC' },
  strike: { set: 'console', bg: 'FF1E2024', ink: 'FFF1F2F4', how: 'FFFF8A80', what: 'FFC5C8CE' },
  light: { set: 'backlit', bg: 'FF16181C', ink: 'FFEEF3F6', how: 'FF7FE3FF', what: 'FFBEC6CC' },
  roll: { set: 'machined', bg: 'FF262A2F', ink: 'FFF1F4F6', how: 'FFA6EEFF', what: 'FFC6CCD2' },
  words: { set: 'carbon', bg: 'FF1A1C1F', ink: 'FFF2F0EC', how: 'FFFFB27A', what: 'FFC4C6C9' },
  demo: { set: 'neon', bg: 'FF111722', ink: 'FFEAF7F8', how: 'FFB6FFFA', what: 'FFB9C6CE' },
};
const DRUM_TILE_W = 262;
const DRUM_SIZE = [226, 240];
const drumEntries = (group) => DRUM_PAD_PRESETS.filter((entry) => entry.group === group);

/**
 * A panel of Drum Pads tiles: a title, a note, and per tile a grid wearing one preset, set up by
 * `tile(pads, entry, i)` before it is worn (a Demo, a pad that rolls, a corner that flams), with the
 * tile's captions.
 */
function drumPanel(group, label, note, tile = () => {}, { script = null } = {}) {
  const look = DRUM_LOOKS[group];
  const entries = drumEntries(group);
  const [w, h] = DRUM_SIZE;
  const columns = Math.min(4, entries.length);
  const tileH = h + 104;
  const rows = Math.ceil(entries.length / columns);
  const width = 4 * DRUM_TILE_W + 60;
  const height = TOP + rows * tileH + 10;
  const f = panelMaker(`drumpads-${group}`, `Drum Pads ${label}`, { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  f.label('Title', `Drum Pads · ${label}`, 30, 22, 760, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', note, 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });
  const carried = new Map();
  const offset = ((4 - columns) * DRUM_TILE_W) / 2;
  entries.forEach((entry, i) => {
    const x = 30 + offset + (i % columns) * DRUM_TILE_W;
    const y = TOP + Math.floor(i / columns) * tileH;
    const name = pascal(entry.slug);
    const pads = f.add('DrumPads', name, x + (DRUM_TILE_W - w) / 2, y, w, h);
    pads._children.Core.description = `${entry.name}: ${entry.what}.`;
    tile(pads, entry, i);
    wear(pads, entry, carried, look.set);
    f.label(`${name}Caption`, entry.name, x + 10, y + h + 12, DRUM_TILE_W - 20, 22, { size: 16, colour: look.ink });
    f.label(`${name}How`, entry.how.toUpperCase(), x + 10, y + h + 34, DRUM_TILE_W - 20, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600 });
    f.label(`${name}What`, entry.what, x + 12, y + h + 52, DRUM_TILE_W - 24, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25 });
  });
  if (script) f.script(script.name, script.source);
  const panel = f.scenes([]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

/** In Preview a grid strikes a groove by itself (never in a plug-in): `kind` rock, breakbeat or four. */
const grooves = (pads, kind) => { pads._children.DrumPads.demo = kind; };

const DRUM_PANELS_LIST = [
  ['drumpads-attention', () => drumPanel('attention', 'Attention', 'the whole grid. Look here plays from a script; Beat pulse waits for the transport: press Play.', () => {}, {
    script: { name: 'Look here', source: `// Plays the Look here grid's own animation every four seconds, as a panel would to draw the eye
// to it: ce.anim.play(control, animation).
function lookHere() {
  ce.anim.play('LookHere', 'lookHere');
  after(4000, lookHere);
}
after(1500, lookHere);
` },
  })],
  ['drumpads-strike', () => drumPanel('strike', 'Strike', 'a pad as it is struck. Each strikes a groove by itself in Preview; strike a pad and it waits for you.', (pads, entry, i) => {
    grooves(pads, ['rock', 'breakbeat', 'four', 'rock'][i]);
  })],
  ['drumpads-light', () => drumPanel('light', 'Light', 'how hard, how lately, how often. Each strikes a groove by itself; strike higher on a pad for harder.', (pads, entry) => {
    grooves(pads, { 'velocity-light': 'breakbeat', afterglow: 'rock', heat: 'four', 'choke-snuff': 'four' }[entry.slug]);
    // Struck by hand, as hard as the strike is high on the pad, so the light has something to say.
    pads._children.DrumPads.velocityFrom = 'position';
  })],
  ['drumpads-roll', () => drumPanel('roll', 'Roll', 'rolls and flams. Each plays them in a groove by itself; hold the hat to roll it, strike a lower-left corner to flam.', (pads, entry) => {
    grooves(pads, entry.slug === 'roll-strobe' ? 'breakbeat' : 'rock');
    const d = pads._children.DrumPads;
    // The closed hat (pad 7, note 42) rolls while held; the lower-left corner of every pad flams.
    if (entry.slug === 'roll-strobe') d.pads = [...Array(6).fill(null).map(() => ({})), { roll: true }];
    if (entry.slug === 'flam') Object.assign(d, { zones: true, cornerBottomLeft: 'flam' });
  })],
  ['drumpads-words', () => drumPanel('words', 'Words', 'what was struck, to read. Each strikes a groove by itself in Preview; strike a pad and it waits for you.', (pads, entry, i) => {
    grooves(pads, ['rock', 'breakbeat', 'four'][i]);
  })],
  ['drumpads-demo', () => drumPanel('demo', 'Demo', 'a groove struck by itself in Preview, drawn and never sent, never in a plug-in. Strike a pad to take over.')],
];

export const DRUM_PAD_PANELS = DRUM_PANELS_LIST;

// --- The Crossfader (docs/design/component-presets.md, The Crossfader) ------------------------------
// Five panels, each a group of utils/crossfaderPresets.js, a tile a fader wearing one preset. Most move
// by a Demo of their own (drawn, never sent, never in a plug-in), a hand taking it over; what plays
// under the hand (Lift, Settle) waits for it. Attention's stand still.
//
// Sets reused, each once among the crossfaders, chosen for A and B sides of two colours, so the blend
// can be seen.
const XFADE_LOOKS = {
  attention: { set: 'graphite-studio', bg: 'FF1C1E21', ink: 'FFF0F2F4', how: 'FF8FC3FF', what: 'FFC3C7CC' },
  handle: { set: 'chrome', bg: 'FF141B24', ink: 'FFEEF4FA', how: 'FF7FD6FF', what: 'FFBFC9D3' },
  blend: { set: 'aerospace', bg: 'FF12161B', ink: 'FFF1F3F5', how: 'FFFFA466', what: 'FFC2C8CE' },
  words: { set: 'phosphor', bg: 'FF101410', ink: 'FFE9F5EC', how: 'FF6CFF9A', what: 'FFBCC9BF' },
  demo: { set: 'gimbal-ring', bg: 'FF1F282D', ink: 'FFF0F4F4', how: 'FFFFB07A', what: 'FFC4CDCF' },
};
const XFADE_TILE_W = 262;
const XFADE_SIZE = [226, 54];
const xfadeEntries = (group) => CROSSFADER_PRESETS.filter((entry) => entry.group === group);

/**
 * A panel of Crossfader tiles: a title, a note, and per tile a fader wearing one preset, set up by
 * `tile(fader, entry, i)` before it is worn (a Demo, a spring), with the tile's captions.
 */
function xfadePanel(group, label, note, tile = () => {}, { script = null } = {}) {
  const look = XFADE_LOOKS[group];
  const entries = xfadeEntries(group);
  const [w, h] = XFADE_SIZE;
  const columns = Math.min(4, entries.length);
  const tileH = h + 34 + 104;
  const rows = Math.ceil(entries.length / columns);
  const width = 4 * XFADE_TILE_W + 60;
  const height = TOP + rows * tileH + 10;
  const f = panelMaker(`crossfader-${group}`, `Crossfader ${label}`, { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  f.label('Title', `Crossfader · ${label}`, 30, 22, 760, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', note, 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });
  const carried = new Map();
  const offset = ((4 - columns) * XFADE_TILE_W) / 2;
  entries.forEach((entry, i) => {
    const x = 30 + offset + (i % columns) * XFADE_TILE_W;
    // Room above each fader for its names, the readout and a side's name thrown up.
    const y = TOP + Math.floor(i / columns) * tileH + 34;
    const name = pascal(entry.slug);
    const fader = f.add('Crossfader', name, x + (XFADE_TILE_W - w) / 2, y, w, h);
    fader._children.Core.description = `${entry.name}: ${entry.what}.`;
    tile(fader, entry, i);
    wear(fader, entry, carried, look.set);
    // Its A and B words, over the two ends of its travel, where its readout and a thrown name join them.
    const fx = x + (XFADE_TILE_W - w) / 2;
    showsOf(f, fader, 'start', `${name}A`, fx + 10, y - 6, 70, 14, { colour: look.what, align: 'left' });
    showsOf(f, fader, 'end', `${name}B`, fx + w - 80, y - 6, 70, 14, { colour: look.what, align: 'right' });
    f.label(`${name}Caption`, entry.name, x + 10, y + h + 12, XFADE_TILE_W - 20, 22, { size: 16, colour: look.ink });
    f.label(`${name}How`, entry.how.toUpperCase(), x + 10, y + h + 34, XFADE_TILE_W - 20, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600 });
    f.label(`${name}What`, entry.what, x + 12, y + h + 52, XFADE_TILE_W - 24, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25 });
  });
  if (script) f.script(script.name, script.source);
  const panel = f.scenes([]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

/** In Preview a fader moves by itself (never in a plug-in): `kind` sweep, cuts or drift. */
const xfades = (fader, kind) => { fader._children.Crossfader.demo = kind; };

const XFADE_PANELS_LIST = [
  ['crossfader-attention', () => xfadePanel('attention', 'Attention', 'the whole fader. Look here plays from a script; Beat pulse waits for the transport: press Play.', () => {}, {
    script: { name: 'Look here', source: `// Plays the Look here fader's own animation every four seconds, as a panel would to draw the eye
// to it: ce.anim.play(control, animation).
function lookHere() {
  ce.anim.play('LookHere', 'lookHere');
  after(4000, lookHere);
}
after(1500, lookHere);
` },
  })],
  ['crossfader-handle', () => xfadePanel('handle', 'Handle', 'the handle itself. Drag Lift and Settle and let go; the others move by themselves in Preview.', (fader, entry) => {
    if (entry.slug === 'detent-snap') xfades(fader, 'sweep');
    if (entry.slug === 'scratch-trail') xfades(fader, 'cuts');
    // A spring to the centre, for the handle to shudder as it arrives.
    if (entry.slug === 'settle') Object.assign(fader._children.Crossfader, { returnMode: 'center', returnTime: 220, returnCurve: 'ease' });
  })],
  ['crossfader-blend', () => xfadePanel('blend', 'Blend', 'how much of each side is heard. Each moves by itself in Preview; take a handle and it waits for you.', (fader, entry) => {
    xfades(fader, { 'side-glow': 'sweep', 'gain-meters': 'drift', 'blend-wash': 'sweep', 'cut-flash': 'cuts' }[entry.slug]);
  })],
  ['crossfader-words', () => xfadePanel('words', 'Words', 'the blend in a mixer\'s words. Each moves by itself in Preview; take a handle and it waits for you.', (fader, entry) => {
    xfades(fader, { percent: 'drift', decibels: 'sweep', 'side-thrown': 'cuts' }[entry.slug]);
  })],
  ['crossfader-demo', () => xfadePanel('demo', 'Demo', 'the handle moves by itself in Preview, drawn and never sent, never in a plug-in. Take it; let go and it comes back.')],
];

export const CROSSFADER_PANELS = XFADE_PANELS_LIST;

// --- The Chord Pad and Arp (docs/design/component-presets.md, The Chord Pad and Arp) -----------------
// Five panels, each a group of utils/chordArpPresets.js, a tile the control the preset is for: a Chord
// Pad, or an Arp; Attention's a Chord Pad with an Arp under it, both wearing it. The Chord Pads play a
// progression by themselves (drawn, never sent, never in a plug-in), a hand taking it over; the Arps
// are stopped, so nothing plays for real, and walk their own chord by their Demo. Attention's stand still.
//
// Sets reused, each once among these panels.
const CHORD_ARP_LOOKS = {
  attention: { set: 'ember', bg: 'FF221D1A', ink: 'FFF5EEE6', how: 'FFFFB46E', what: 'FFCFC6BC' },
  chord: { set: 'receiver', bg: 'FF151A24', ink: 'FFEEF2F7', how: 'FF9CC8FF', what: 'FFC0C7D1' },
  walk: { set: 'reel', bg: 'FF1D2320', ink: 'FFF1EEE4', how: 'FFE6C77A', what: 'FFC5C8BE' },
  words: { set: 'valve', bg: 'FF1E1814', ink: 'FFF6EBD8', how: 'FFF0C060', what: 'FFCFC3B0' },
  demo: { set: 'laboratory', bg: 'FF1E211C', ink: 'FFF2EFE6', how: 'FFE9A08A', what: 'FFC8C9C0' },
};
const CHORD_ARP_TILE_W = 262;
const CHORD_PAD_SIZE = [236, 250];
const ARP_SIZE = [236, 86];
const chordArpEntries = (group) => CHORD_ARP_PRESETS.filter((entry) => entry.group === group);

/** An Arp that plays nothing for real: stopped, walking its own chord by its Demo where it has one. */
function quietArp(arp) {
  Object.assign(arp._children.Arp, { running: false, source: 'chord', key: 9, scale: 'minor', octaves: 2, rate: 6, pattern: 'updown' });
}

/**
 * A panel of Chord Pad and Arp tiles: a title, a note, and per tile the control the preset is for (both,
 * for Attention), set up by `tile(control, entry, type)` before it is worn, with the tile's captions.
 * `tiles` lays out other tiles than one a preset (the Demo's wheel and grid).
 */
function chordArpPanel(group, label, note, tile = () => {}, { script = null, tiles = null } = {}) {
  const look = CHORD_ARP_LOOKS[group];
  const entries = chordArpEntries(group);
  const shown = tiles ?? entries.map((entry) => ({ entry, name: pascal(entry.slug), caption: entry.name, what: entry.what }));
  const both = group === 'attention';
  const rowH = both ? CHORD_PAD_SIZE[1] - 60 + 10 + ARP_SIZE[1] : CHORD_PAD_SIZE[1];
  const columns = Math.min(4, shown.length);
  const tileH = rowH + 104;
  const rows = Math.ceil(shown.length / columns);
  const width = 4 * CHORD_ARP_TILE_W + 60;
  const height = TOP + rows * tileH + 10;
  const f = panelMaker(`chordarp-${group}`, `Chord Pad and Arp ${label}`, { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  f.label('Title', `Chord Pad and Arp · ${label}`, 30, 22, 760, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', note, 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });
  const carried = new Map();
  const offset = ((4 - columns) * CHORD_ARP_TILE_W) / 2;
  shown.forEach(({ entry, name, caption, what }, i) => {
    const x = 30 + offset + (i % columns) * CHORD_ARP_TILE_W;
    const y = TOP + Math.floor(i / columns) * tileH;
    const types = both ? ['ChordPad', 'Arp'] : [entry.type];
    let at = y;
    for (const type of types) {
      const [w, h0] = type === 'ChordPad' ? CHORD_PAD_SIZE : ARP_SIZE;
      const h = both && type === 'ChordPad' ? h0 - 60 : h0;
      // A lone Arp sits in the middle of its row, as tall as a Chord Pad.
      const top = !both && type === 'Arp' ? y + (rowH - h) / 2 : at;
      const control = f.add(type, both ? `${name}${type === 'ChordPad' ? 'Pad' : 'Arp'}` : name, x + (CHORD_ARP_TILE_W - w) / 2, top, w, h);
      control._children.Core.description = `${caption}: ${what}.`;
      if (type === 'Arp') quietArp(control);
      if (both && type === 'ChordPad') Object.assign(control._children.ChordPad, { showPiano: false });
      tile(control, entry, type);
      wear(control, entry, carried, look.set);
      at += h + 10;
    }
    f.label(`${name}Caption`, caption, x + 10, y + rowH + 12, CHORD_ARP_TILE_W - 20, 22, { size: 16, colour: look.ink });
    f.label(`${name}How`, entry.how.toUpperCase(), x + 10, y + rowH + 34, CHORD_ARP_TILE_W - 20, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600 });
    f.label(`${name}What`, what, x + 12, y + rowH + 52, CHORD_ARP_TILE_W - 24, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25 });
  });
  if (script) f.script(script.name, script.source);
  const panel = f.scenes([]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

/** In Preview a Chord Pad plays a progression and an Arp walks, by themselves (never in a plug-in). */
const plays = (control, type) => {
  if (type === 'ChordPad') control._children.ChordPad.demo = 'progression';
  else control._children.Arp.demo = 'walk';
};
const DEMO_PRESET = (slug) => CHORD_ARP_PRESETS.find((entry) => entry.slug === slug);

const CHORD_ARP_PANELS_LIST = [
  ['chordarp-attention', () => chordArpPanel('attention', 'Attention', 'the whole control. Look here plays from a script; Beat pulse waits for the transport: press Play.', () => {}, {
    script: { name: 'Look here', source: `// Plays the Look here pair's own animation every four seconds, as a panel would to draw the eye to
// them: ce.anim.play(control, animation).
function lookHere() {
  ce.anim.play('LookHerePad', 'lookHere');
  ce.anim.play('LookHereArp', 'lookHere');
  after(4000, lookHere);
}
after(1500, lookHere);
` },
  })],
  ['chordarp-chord', () => chordArpPanel('chord', 'Chord', 'a chord as it is taken. Each plays a progression by itself in Preview; take a chord and it waits for you.', (pad, entry, type) => {
    plays(pad, type);
  })],
  ['chordarp-walk', () => chordArpPanel('walk', 'Walk', 'the Arp step by step. Each walks its chord by itself in Preview, drawn and never sent; Running plays for real.', (arp, entry, type) => {
    plays(arp, type);
  })],
  ['chordarp-words', () => chordArpPanel('words', 'Words', 'what is played, to read. Each plays by itself in Preview; take a chord and it waits for you.', (control, entry, type) => {
    plays(control, type);
  })],
  ['chordarp-demo', () => chordArpPanel('demo', 'Demo', 'each plays by itself in Preview, drawn and never sent, never in a plug-in. Take a chord to play it yourself.', (control, entry, type) => {
    if (type === 'ChordPad' && control._children.Core.name === 'ProgressionGrid') control._children.ChordPad.layout = 'grid';
  }, {
    tiles: [
      { entry: DEMO_PRESET('progression'), name: 'Progression', caption: 'Progression', what: DEMO_PRESET('progression').what },
      { entry: DEMO_PRESET('progression'), name: 'ProgressionGrid', caption: 'Progression, grid', what: 'the same four chords on a pad laid out as a grid' },
      { entry: DEMO_PRESET('walk'), name: 'Walk', caption: 'Walk', what: DEMO_PRESET('walk').what },
    ],
  })],
];

export const CHORD_ARP_PANELS = CHORD_ARP_PANELS_LIST;

// --- The Note Ribbon (docs/design/component-presets.md, The Note Ribbon) ------------------------------
// Five panels, each a group of utils/noteRibbonPresets.js, a tile a strip of two octaves in C major
// wearing one preset. All but Attention's play by a Demo finger of their own (drawn, never sent, never in
// a plug-in), a hand taking it over: put a finger on a strip and it waits for you.
//
// Sets reused, each once among these panels.
const RIBBON_LOOKS = {
  attention: { set: 'chrome', bg: 'FF141A22', ink: 'FFEEF3F8', how: 'FF8FD0FF', what: 'FFC0C9D2' },
  touch: { set: 'backlit', bg: 'FF15171B', ink: 'FFEEF2F5', how: 'FF7FE3FF', what: 'FFBEC5CB' },
  notes: { set: 'carbon', bg: 'FF1A1C1F', ink: 'FFF2F0EC', how: 'FFFFB27A', what: 'FFC4C6C9' },
  glide: { set: 'neon', bg: 'FF10161F', ink: 'FFEAF7F8', how: 'FFB6FFFA', what: 'FFB9C6CE' },
  demo: { set: 'rackmount', bg: 'FF1B1D21', ink: 'FFF0F1F3', how: 'FF9CFF8F', what: 'FFC2C6CC' },
};
const RIBBON_TILE_W = 262;
const RIBBON_SIZE = [236, 110];
const ribbonEntries = (group) => NOTE_RIBBON_PRESETS.filter((entry) => entry.group === group);

/**
 * A panel of Note Ribbon tiles: a title, a note, and per tile a strip wearing one preset, set up by
 * `tile(strip, entry, i)` before it is worn (a Demo, a mode), with the tile's captions.
 */
function ribbonPanel(group, label, note, tile = () => {}, { script = null } = {}) {
  const look = RIBBON_LOOKS[group];
  const entries = ribbonEntries(group);
  const [w, h] = RIBBON_SIZE;
  const columns = Math.min(4, entries.length);
  const tileH = h + 104;
  const rows = Math.ceil(entries.length / columns);
  const width = 4 * RIBBON_TILE_W + 60;
  const height = TOP + rows * tileH + 10;
  const f = panelMaker(`noteribbon-${group}`, `Note Ribbon ${label}`, { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  f.label('Title', `Note Ribbon · ${label}`, 30, 22, 760, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', note, 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });
  const carried = new Map();
  const offset = ((4 - columns) * RIBBON_TILE_W) / 2;
  entries.forEach((entry, i) => {
    const x = 30 + offset + (i % columns) * RIBBON_TILE_W;
    const y = TOP + Math.floor(i / columns) * tileH;
    const name = pascal(entry.slug);
    const strip = f.add('NoteRibbon', name, x + (RIBBON_TILE_W - w) / 2, y, w, h);
    strip._children.Core.description = `${entry.name}: ${entry.what}.`;
    tile(strip, entry, i);
    wear(strip, entry, carried, look.set);
    f.label(`${name}Caption`, entry.name, x + 10, y + h + 12, RIBBON_TILE_W - 20, 22, { size: 16, colour: look.ink });
    f.label(`${name}How`, entry.how.toUpperCase(), x + 10, y + h + 34, RIBBON_TILE_W - 20, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600 });
    f.label(`${name}What`, entry.what, x + 12, y + h + 52, RIBBON_TILE_W - 24, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25 });
  });
  if (script) f.script(script.name, script.source);
  const panel = f.scenes([]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

/** In Preview a strip plays by a Demo finger (never in a plug-in): `kind` melody, glide or arpeggio. */
const fingers = (strip, kind) => { strip._children.NoteRibbon.demo = kind; };

const RIBBON_PANELS_LIST = [
  ['noteribbon-attention', () => ribbonPanel('attention', 'Attention', 'the whole strip. Look here plays from a script; Beat pulse waits for the transport: press Play.', () => {}, {
    script: { name: 'Look here', source: `// Plays the Look here strip's own animation every four seconds, as a panel would to draw the eye
// to it: ce.anim.play(control, animation).
function lookHere() {
  ce.anim.play('LookHere', 'lookHere');
  after(4000, lookHere);
}
after(1500, lookHere);
` },
  })],
  ['noteribbon-touch', () => ribbonPanel('touch', 'Touch', 'the finger on the strip. Each plays by itself in Preview; put a finger on one and it waits for you.', (strip, entry) => {
    fingers(strip, { 'zone-glow': 'melody', trail: 'glide', ripple: 'arpeggio', lift: 'melody' }[entry.slug]);
  })],
  ['noteribbon-notes', () => ribbonPanel('notes', 'Notes', 'the notes it plays and where they sit in the scale. Each plays by itself in Preview.', (strip, entry) => {
    fingers(strip, { 'note-thrown': 'melody', 'scale-degrees': 'arpeggio', interval: 'melody', afterglow: 'arpeggio' }[entry.slug]);
  })],
  ['noteribbon-glide', () => ribbonPanel('glide', 'Glide', 'the pitch under the finger. Each slides by itself in Preview; the bubble\'s strip glides, the pull\'s snaps.', (strip, entry) => {
    fingers(strip, 'glide');
    // The bubble shows its cents on a strip that glides; the pull wants zones, so its strip snaps.
    strip._children.NoteRibbon.mode = entry.slug === 'pitch-bubble' ? 'glide' : 'snap';
  })],
  ['noteribbon-demo', () => ribbonPanel('demo', 'Demo', 'a finger on the strip by itself in Preview, drawn and never sent, never in a plug-in. Play it to take over.', (strip, entry) => {
    if (entry.slug === 'glide') strip._children.NoteRibbon.mode = 'glide';
  })],
];

export const NOTE_RIBBON_PANELS = RIBBON_PANELS_LIST;

// --- The Transport (docs/design/component-presets.md, The Transport) ----------------------------------
// Five panels, each a group of utils/transportPresets.js, a tile a transport wearing one preset. All but
// Attention's run by a Demo clock of their own (drawn, never the panel's real clock, never in a plug-in);
// pressing Play runs the real one in its place. Attention's stand still.
//
// Sets reused, each once among these panels.
const TRANSPORT_LOOKS = {
  attention: { set: 'graphite', bg: 'FF17191C', ink: 'FFEDEFF2', how: 'FFF2C94C', what: 'FFC2C6CC' },
  beat: { set: 'console', bg: 'FF1E2024', ink: 'FFF1F2F4', how: 'FFFF8A80', what: 'FFC5C8CE' },
  position: { set: 'blueprint', bg: 'FF0F1B2D', ink: 'FFEAF1FA', how: 'FFFFD166', what: 'FFBCCADB' },
  tempo: { set: 'valve', bg: 'FF1E1814', ink: 'FFF6EBD8', how: 'FFF0C060', what: 'FFCFC3B0' },
  demo: { set: 'aerospace', bg: 'FF12161B', ink: 'FFF1F3F5', how: 'FFFFA466', what: 'FFC2C8CE' },
};
const TRANSPORT_TILE_W = 262;
const TRANSPORT_SIZE = [236, 72];
const transportEntries = (group) => TRANSPORT_PRESETS.filter((entry) => entry.group === group);

/**
 * A panel of Transport tiles: a title, a note, and per tile a transport wearing one preset, set up by
 * `tile(transport, entry, i)` before it is worn (a Demo, a loop, a count-in, a swing), with its captions.
 */
function transportPanel(group, label, note, tile = () => {}, { script = null } = {}) {
  const look = TRANSPORT_LOOKS[group];
  const entries = transportEntries(group);
  const [w, h] = TRANSPORT_SIZE;
  const columns = Math.min(4, entries.length);
  const tileH = h + 30 + 104;
  const rows = Math.ceil(entries.length / columns);
  const width = 4 * TRANSPORT_TILE_W + 60;
  const height = TOP + rows * tileH + 10;
  const f = panelMaker(`transport-${group}`, `Transport ${label}`, { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  f.label('Title', `Transport · ${label}`, 30, 22, 760, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', note, 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });
  const carried = new Map();
  const offset = ((4 - columns) * TRANSPORT_TILE_W) / 2;
  entries.forEach((entry, i) => {
    const x = 30 + offset + (i % columns) * TRANSPORT_TILE_W;
    // Room above each for a count-in thrown up out of it.
    const y = TOP + Math.floor(i / columns) * tileH + 30;
    const name = pascal(entry.slug);
    const transport = f.add('Transport', name, x + (TRANSPORT_TILE_W - w) / 2, y, w, h);
    transport._children.Core.description = `${entry.name}: ${entry.what}.`;
    tile(transport, entry, i);
    wear(transport, entry, carried, look.set);
    f.label(`${name}Caption`, entry.name, x + 10, y + h + 12, TRANSPORT_TILE_W - 20, 22, { size: 16, colour: look.ink });
    f.label(`${name}How`, entry.how.toUpperCase(), x + 10, y + h + 34, TRANSPORT_TILE_W - 20, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600 });
    f.label(`${name}What`, entry.what, x + 12, y + h + 52, TRANSPORT_TILE_W - 24, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25 });
  });
  if (script) f.script(script.name, script.source);
  const panel = f.scenes([]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

/** In Preview a transport's clock is drawn running by itself (never the real one, never in a plug-in). */
const clocks = (transport, kind, fields = {}) => Object.assign(transport._children.Transport, { demo: kind, ...fields });

const TRANSPORT_PANELS_LIST = [
  ['transport-attention', () => transportPanel('attention', 'Attention', 'the whole transport. Look here plays from a script; Beat pulse waits for the transport: press Play on one.', () => {}, {
    script: { name: 'Look here', source: `// Plays the Look here transport's own animation every four seconds, as a panel would to draw the
// eye to it: ce.anim.play(control, animation).
function lookHere() {
  ce.anim.play('LookHere', 'lookHere');
  after(4000, lookHere);
}
after(1500, lookHere);
` },
  })],
  ['transport-beat', () => transportPanel('beat', 'Beat', 'the beat, to see without reading. Each runs a clock drawn by itself in Preview; Play runs the real one.', (transport, entry, i) => {
    clocks(transport, 'run', { bpm: [100, 120, 90, 120][i] });
  })],
  ['transport-position', () => transportPanel('position', 'Position', 'where it is. Each runs a clock drawn by itself in Preview: the loop goes round two bars, the count-in counts one.', (transport, entry) => {
    if (entry.slug === 'loop-sweep') clocks(transport, 'run', { bpm: 132, loopEnabled: true, loopStartBar: 1, loopLengthBars: 2 });
    else if (entry.slug === 'count-in-thrown') clocks(transport, 'countin', { bpm: 100, countInBars: 1 });
    else clocks(transport, 'run', { bpm: 150 });
  })],
  ['transport-tempo', () => transportPanel('tempo', 'Tempo', 'how fast and how it swings. Each runs a clock drawn by itself in Preview; the second swings.', (transport, entry) => {
    clocks(transport, 'run', entry.slug === 'swing-lean' ? { bpm: 96, swing: 0.6 } : { bpm: 112 });
  })],
  ['transport-demo', () => transportPanel('demo', 'Demo', 'a clock drawn running by itself in Preview, never the panel\'s real clock, never in a plug-in. Play runs the real one.', (transport, entry) => {
    if (entry.slug === 'count-in-and-run') transport._children.Transport.countInBars = 1;
  })],
];

export const TRANSPORT_PANELS = TRANSPORT_PANELS_LIST;

// --- The Matrix (docs/design/component-presets.md, The Matrix) -----------------------------------------
// Four panels, each a group of utils/matrixPresets.js, a tile a matrix wearing one preset, routed to show
// it. Most move their amounts by a Demo of their own (drawn, never sent, never in a plug-in), which a
// hand on a cell takes over; Change flash is set from outside, by the panel's script, as a synth would.
//
// Sets reused, each once among these panels.
const MATRIX_LOOKS = {
  attention: { set: 'broadcast', bg: 'FF1B1D20', ink: 'FFEDEFF2', how: 'FF7FD1C7', what: 'FFA0A8B0' },
  routes: { set: 'iris', bg: 'FF171C26', ink: 'FFF4F6FA', how: 'FF8FD3FF', what: 'FFAEB6C4' },
  hand: { set: 'diesel', bg: 'FF1C242A', ink: 'FFF0F4F4', how: 'FF9DCAC4', what: 'FFC3CBCE' },
  demo: { set: 'satellite', bg: 'FF162B35', ink: 'FFF7F4EC', how: 'FF70CFC0', what: 'FFB9C6CC' },
};
const MATRIX_TILE_W = 262;
const MATRIX_SIZE = [236, 150];
const matrixEntries = (group) => MATRIX_PRESETS.filter((entry) => entry.group === group);

/**
 * A panel of Matrix tiles: a title, a note, and per tile a matrix wearing one preset, set up by
 * `tile(matrix, entry, i)` before it is worn (its routes, a Demo), with its captions.
 */
function matrixPanel(group, label, note, tile = () => {}, { script = null } = {}) {
  const look = MATRIX_LOOKS[group];
  const entries = matrixEntries(group);
  const [w, h] = MATRIX_SIZE;
  const columns = Math.min(4, entries.length);
  const tileH = h + 16 + 104;
  const rows = Math.ceil(entries.length / columns);
  const width = 4 * MATRIX_TILE_W + 60;
  const height = TOP + rows * tileH + 10;
  const f = panelMaker(`matrix-${group}`, `Matrix ${label}`, { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  f.label('Title', `Matrix · ${label}`, 30, 22, 760, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', note, 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });
  const carried = new Map();
  const offset = ((4 - columns) * MATRIX_TILE_W) / 2;
  entries.forEach((entry, i) => {
    const x = 30 + offset + (i % columns) * MATRIX_TILE_W;
    const y = TOP + Math.floor(i / columns) * tileH + 16;
    const name = pascal(entry.slug);
    const matrix = f.add('Matrix', name, x + (MATRIX_TILE_W - w) / 2, y, w, h);
    matrix._children.Core.description = `${entry.name}: ${entry.what}.`;
    tile(matrix, entry, i);
    wear(matrix, entry, carried, look.set);
    f.label(`${name}Caption`, entry.name, x + 10, y + h + 12, MATRIX_TILE_W - 20, 22, { size: 16, colour: look.ink });
    f.label(`${name}How`, entry.how.toUpperCase(), x + 10, y + h + 34, MATRIX_TILE_W - 20, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600 });
    f.label(`${name}What`, entry.what, x + 12, y + h + 52, MATRIX_TILE_W - 24, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25 });
  });
  if (script) f.script(script.name, script.source);
  const panel = f.scenes([]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

/** Routes a matrix (row-major, four sources by four destinations) and, in Preview, a Demo of its own. */
const routes = (matrix, amounts, demo = 'off') => Object.assign(matrix._children.Matrix, { amounts, demo });
// A few routes each, some summing into one destination, some upside down.
const ROUTINGS = [
  [0.9, 0, 0, 0, 0, -0.5, 0, 0.3, 0, 0, 0.7, 0, 0.25, 0, 0, 0],
  [0.6, 0, 0.2, 0, 0, -0.9, 0, 0, 0.4, 0, 1, 0, 0, 0.3, 0, -0.6],
  [0.6, 0, 0, 0, 0, -0.45, 0, 0, 0, 0, 0.8, 0, 0, 0, 0, 0.3],
  [0.5, 0, 0, 0, 0.3, -0.4, 0, 0, 0, -0.3, 0.6, 0, 0, 0, 0.3, 0.8],
];

const MATRIX_PANELS_LIST = [
  ['matrix-attention', () => matrixPanel('attention', 'Attention', 'the whole matrix. Look here plays from a script; Beat pulse waits for the transport: press Play.', (matrix, entry, i) => {
    routes(matrix, ROUTINGS[i % ROUTINGS.length]);
  }, {
    script: { name: 'Look here', source: `// Plays the Look here matrix's own animation every four seconds, as a panel would to draw the eye
// to it: ce.anim.play(control, animation).
function lookHere() {
  ce.anim.play('LookHere', 'lookHere');
  after(4000, lookHere);
}
after(1500, lookHere);
` },
  })],
  ['matrix-routes', () => matrixPanel('routes', 'Routes', 'what goes where, and how much. Each sweeps its routes by itself in Preview; drag a cell to take over.', (matrix, entry, i) => {
    routes(matrix, ROUTINGS[i], entry.slug === 'source-pulse' ? 'off' : 'sweep');
  })],
  ['matrix-hand', () => matrixPanel('hand', 'Hand', 'a cell as it changes. A hand drawn by itself in Preview patches the first two; the panel\'s script sets the third.', (matrix, entry) => {
    routes(matrix, entry.slug === 'change-flash' ? new Array(16).fill(0) : ROUTINGS[2], entry.slug === 'change-flash' ? 'off' : 'patch');
  }, {
    script: { name: 'Set from outside', source: `// Sets one route of the Change flash matrix every second, as a script or the synth would: each change
// is a jump the matrix flashes. ce.components.matrix.cell(control, source, destination, amount).
const moves = [[1, 1, 0.8], [2, 3, -0.6], [3, 2, 0.5], [1, 1, 0], [4, 4, -0.9], [2, 3, 0], [3, 2, 0], [4, 4, 0]];
let k = 0;
function patch() {
  const [source, destination, amount] = moves[k % moves.length];
  ce.components.matrix.cell('ChangeFlash', source, destination, amount);
  k += 1;
  after(1000, patch);
}
after(1000, patch);
` },
  })],
  ['matrix-demo', () => matrixPanel('demo', 'Demo', 'the amounts moving by themselves in Preview, drawn and never sent, never in a plug-in. Drag a cell to take over.', (matrix, entry) => {
    routes(matrix, ROUTINGS[entry.slug === 'sweep' ? 1 : 2]);
  })],
];

export const MATRIX_PANELS = MATRIX_PANELS_LIST;

// --- The Looper (docs/design/component-presets.md, The Looper) -----------------------------------------
// Five panels, each a group of utils/looperPresets.js, a tile a looper wearing one preset, its loop
// running (its lanes are bound to nothing, so nothing is sent) with two takes already in it. Record's
// and Demo's draw takes by a hand of their own in Preview (drawn, never stored, never sent, never in a
// plug-in), which a hand that records takes over.
//
// Sets reused, each once among these panels.
const LOOPER_LOOKS = {
  attention: { set: 'graphite-studio', bg: 'FF1C1E21', ink: 'FFF0F2F4', how: 'FF8FC3FF', what: 'FFC3C7CC' },
  loop: { set: 'reel', bg: 'FF1D2320', ink: 'FFF1EEE4', how: 'FFE6C77A', what: 'FFC5C8BE' },
  curve: { set: 'phosphor', bg: 'FF101410', ink: 'FFE9F5EC', how: 'FF6CFF9A', what: 'FFBCC9BF' },
  record: { set: 'cassette-deck', bg: 'FF34383E', ink: 'FFF4F2EE', how: 'FFE0A88C', what: 'FFCDD0D4' },
  demo: { set: 'laboratory', bg: 'FF1E211C', ink: 'FFF2EFE6', how: 'FFE9A08A', what: 'FFC8C9C0' },
};
const LOOPER_TILE_W = 262;
const LOOPER_SIZE = [236, 132];
const looperEntries = (group) => LOOPER_PRESETS.filter((entry) => entry.group === group);

/**
 * A panel of Looper tiles: a title, a note, and per tile a looper wearing one preset, set up by
 * `tile(looper, entry, i)` before it is worn (its takes, its loop, a Demo), with its captions.
 */
function looperPanel(group, label, note, tile = () => {}, { script = null } = {}) {
  const look = LOOPER_LOOKS[group];
  const entries = looperEntries(group);
  const [w, h] = LOOPER_SIZE;
  const columns = Math.min(4, entries.length);
  const tileH = h + 16 + 104;
  const rows = Math.ceil(entries.length / columns);
  const width = 4 * LOOPER_TILE_W + 60;
  const height = TOP + rows * tileH + 10;
  const f = panelMaker(`looper-${group}`, `Looper ${label}`, { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  f.label('Title', `Looper · ${label}`, 30, 22, 760, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', note, 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });
  const carried = new Map();
  const offset = ((4 - columns) * LOOPER_TILE_W) / 2;
  entries.forEach((entry, i) => {
    const x = 30 + offset + (i % columns) * LOOPER_TILE_W;
    const y = TOP + Math.floor(i / columns) * tileH + 16;
    const name = pascal(entry.slug);
    const looper = f.add('Looper', name, x + (LOOPER_TILE_W - w) / 2, y, w, h);
    looper._children.Core.description = `${entry.name}: ${entry.what}.`;
    tile(looper, entry, i);
    wear(looper, entry, carried, look.set);
    f.label(`${name}Caption`, entry.name, x + 10, y + h + 12, LOOPER_TILE_W - 20, 22, { size: 16, colour: look.ink });
    f.label(`${name}How`, entry.how.toUpperCase(), x + 10, y + h + 34, LOOPER_TILE_W - 20, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600 });
    f.label(`${name}What`, entry.what, x + 12, y + h + 52, LOOPER_TILE_W - 24, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25 });
  });
  if (script) f.script(script.name, script.source);
  const panel = f.scenes([]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

/** Two takes already in a looper, its loop running at `seconds` a lap, and a Demo of its own in Preview. */
const takes = (looper, [a, b], { seconds = 3, demo = 'off' } = {}) => {
  const [first, second] = looper._children.Looper.lanes;
  Object.assign(looper._children.Looper, {
    running: true, loopSeconds: seconds, demo,
    lanes: [{ ...first, label: 'Cutoff', points: shapePoints(a) }, { ...second, label: 'Resonance', points: shapePoints(b) }],
  });
};
const TAKES = [['sine', 'steps'], ['hump', 'wander'], ['ramp', 'sine'], ['wander', 'hump']];

const LOOPER_PANELS_LIST = [
  ['looper-attention', () => looperPanel('attention', 'Attention', 'the whole looper. Look here plays from a script; Beat pulse waits for the transport: press Play.', (looper, entry, i) => {
    takes(looper, TAKES[i % TAKES.length]);
  }, {
    script: { name: 'Look here', source: `// Plays the Look here looper's own animation every four seconds, as a panel would to draw the eye
// to it: ce.anim.play(control, animation).
function lookHere() {
  ce.anim.play('LookHere', 'lookHere');
  after(4000, lookHere);
}
after(1500, lookHere);
` },
  })],
  ['looper-loop', () => looperPanel('loop', 'Loop', 'the loop going round. Each runs its loop in Preview, a lap every two and a half seconds.', (looper, entry, i) => {
    takes(looper, TAKES[i], { seconds: 2.5 });
  })],
  ['looper-curve', () => looperPanel('curve', 'Curve', 'each take as it plays, and what it sends. Each runs its loop in Preview.', (looper, entry, i) => {
    takes(looper, TAKES[(i + 1) % TAKES.length]);
  })],
  ['looper-record', () => looperPanel('record', 'Record', 'a take as it is drawn. A hand drawn by itself in Preview records each; press and move in a lane to take over.', (looper, entry, i) => {
    takes(looper, TAKES[i], { demo: 'draw' });
  })],
  ['looper-demo', () => looperPanel('demo', 'Demo', 'takes drawn by themselves in Preview, never stored, never sent, never in a plug-in. Record one to take over.', (looper, entry, i) => {
    takes(looper, TAKES[i + 2]);
  })],
];

export const LOOPER_PANELS = LOOPER_PANELS_LIST;

// --- The Macro (docs/design/component-presets.md, The Macro) -------------------------------------------
// Five panels, each a group of utils/macroPresets.js, a tile a macro wearing one preset, its four slots
// bound to nothing, so nothing is sent. All but Attention's are turned by a Demo of their own in Preview
// (drawn, never the Macro's value, never in a plug-in), which a hand on the knob takes over. Three to a
// row, wider than the other showcases' tiles: a macro's lanes want the room.
//
// Sets reused, each once among these panels.
const MACRO_LOOKS = {
  attention: { set: 'atlas', bg: 'FF172D3B', ink: 'FFF7F4EC', how: 'FF76CCD0', what: 'FFC9D3DC' },
  knob: { set: 'chronograph', bg: 'FF292D31', ink: 'FFF3F1EC', how: 'FFD4BA8E', what: 'FFC8CBCD' },
  lanes: { set: 'diesel', bg: 'FF1C242A', ink: 'FFF0F4F4', how: 'FF9DCAC4', what: 'FFC3CBCE' },
  links: { set: 'concave-studio', bg: 'FF363D40', ink: 'FFF4F6F5', how: 'FFA7C9C0', what: 'FFC4CCCA' },
  demo: { set: 'gemstone', bg: 'FF1E272C', ink: 'FFF2F6F8', how: 'FFB5D9E1', what: 'FFC9D3D8' },
};
const MACRO_TILE_W = 350;
const MACRO_SIZE = [320, 124];
const macroEntries = (group) => MACRO_PRESETS.filter((entry) => entry.group === group);

/**
 * A panel of Macro tiles: a title, a note, and per tile a macro wearing one preset, set up by
 * `tile(macro, entry, i)` before it is worn (its slots, a Demo), with its captions. Three to a row, two
 * where there are four.
 */
function macroPanel(group, label, note, tile = () => {}, { script = null } = {}) {
  const look = MACRO_LOOKS[group];
  const entries = macroEntries(group);
  const [w, h] = MACRO_SIZE;
  const columns = entries.length === 4 ? 2 : Math.min(3, entries.length);
  const tileH = h + 16 + 96;
  const rows = Math.ceil(entries.length / columns);
  const width = 3 * MACRO_TILE_W + 60;
  const height = TOP + rows * tileH + 10;
  const f = panelMaker(`macro-${group}`, `Macro ${label}`, { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  f.label('Title', `Macro · ${label}`, 30, 22, 760, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', note, 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });
  const carried = new Map();
  const offset = ((3 - columns) * MACRO_TILE_W) / 2;
  entries.forEach((entry, i) => {
    const x = 30 + offset + (i % columns) * MACRO_TILE_W;
    // Room above each for a value thrown up out of its knob.
    const y = TOP + Math.floor(i / columns) * tileH + 16;
    const name = pascal(entry.slug);
    const macro = f.add('Macro', name, x + (MACRO_TILE_W - w) / 2, y, w, h);
    macro._children.Core.description = `${entry.name}: ${entry.what}.`;
    tile(macro, entry, i);
    wear(macro, entry, carried, look.set);
    f.label(`${name}Caption`, entry.name, x + 10, y + h + 10, MACRO_TILE_W - 20, 22, { size: 16, colour: look.ink });
    f.label(`${name}How`, entry.how.toUpperCase(), x + 10, y + h + 32, MACRO_TILE_W - 20, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600 });
    f.label(`${name}What`, entry.what, x + 12, y + h + 50, MACRO_TILE_W - 24, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25 });
  });
  if (script) f.script(script.name, script.source);
  const panel = f.scenes([]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

/** In Preview a macro's knob is turned by a Demo of its own (drawn, never its value, never in a plug-in). */
const turns = (macro, demo, slots = null) => {
  Object.assign(macro._children.Macro, { demo, ...(slots ? { slots: macro._children.Macro.slots.map((slot, i) => ({ ...slot, ...slots[i] })) } : {}) });
};

const MACRO_PANELS_LIST = [
  ['macro-attention', () => macroPanel('attention', 'Attention', 'the whole macro. Look here plays from a script; Beat pulse waits for the transport: press Play.', () => {}, {
    script: { name: 'Look here', source: `// Plays the Look here macro's own animation every four seconds, as a panel would to draw the eye
// to it: ce.anim.play(control, animation).
function lookHere() {
  ce.anim.play('LookHere', 'lookHere');
  after(4000, lookHere);
}
after(1500, lookHere);
` },
  })],
  ['macro-knob', () => macroPanel('knob', 'Knob', 'the turn, round the ring. Each is turned by itself in Preview; turn one to take over.', (macro, entry) => {
    turns(macro, entry.slug === 'value-thrown' ? 'recall' : 'sweep');
  })],
  ['macro-lanes', () => macroPanel('lanes', 'Lanes', 'each slot as it follows the turn. Each is turned end to end by itself in Preview.', (macro, entry) => {
    if (entry.slug === 'curve') turns(macro, 'sweep', [{ curve: 'linear' }, { curve: 'exp' }, { curve: 'log' }, { curve: 'scurve', depth: 1 }]);
    else if (entry.slug === 'reach') turns(macro, 'sweep', [{ min: 0.2, max: 0.8 }, { depth: 0.6 }, { depth: -0.4, min: 0.3 }, { depth: 1, max: 0.5 }]);
    else turns(macro, 'sweep');
  })],
  ['macro-links', () => macroPanel('links', 'Links', 'what joins the knob to its slots. Each is turned end to end by itself in Preview.', (macro, entry) => {
    if (entry.slug === 'reverse-marks') turns(macro, 'sweep', [{}, { depth: -0.8 }, {}, { depth: -1 }]);
    else turns(macro, 'sweep');
  })],
  ['macro-demo', () => macroPanel('demo', 'Demo', 'the knob turned by itself in Preview, drawn and never sent, never in a plug-in. Turn it to take over.')],
];

export const MACRO_PANELS = MACRO_PANELS_LIST;

// --- The Turing machine (docs/design/component-presets.md, The Turing machine) ---------------------------
// Five panels, each a group of utils/turingPresets.js, a tile a machine wearing one preset, its clock
// running in Preview (its ports bound to nothing, so nothing is sent), most of them evolving a little.
// Demo's draw their registers by themselves (drawn, never the register sent, never in a plug-in), which a
// hand on the bars takes over.
//
// Sets reused, each once among these panels.
const TURING_LOOKS = {
  attention: { set: 'arcade', bg: 'FF202039', ink: 'FFF7F4EC', how: 'FFFF8FA0', what: 'FFC9C5D9' },
  step: { set: 'broadcast', bg: 'FF1B1D20', ink: 'FFEDEFF2', how: 'FF7FD1C7', what: 'FFA0A8B0' },
  chance: { set: 'prism-cap', bg: 'FF202A33', ink: 'FFF7F4EC', how: 'FFFFE27A', what: 'FFB9C4CC' },
  gate: { set: 'iris', bg: 'FF171C26', ink: 'FFF4F6FA', how: 'FF8FD3FF', what: 'FFAEB6C4' },
  demo: { set: 'tessera', bg: 'FFE8E3D7', ink: 'FF2A2520', how: 'FF8E3E1C', what: 'FF4A443C' },
};
const TURING_TILE_W = 262;
const TURING_SIZE = [236, 112];
const turingEntries = (group) => TURING_PRESETS.filter((entry) => entry.group === group);

/**
 * A panel of Turing machine tiles: a title, a note, and per tile a machine wearing one preset, set up by
 * `tile(turing, entry, i)` before it is worn (its clock, its chance, a Demo), with its captions.
 */
function turingPanel(group, label, note, tile = () => {}, { script = null } = {}) {
  const look = TURING_LOOKS[group];
  const entries = turingEntries(group);
  const [w, h] = TURING_SIZE;
  const columns = Math.min(4, entries.length);
  const tileH = h + 24 + 104;
  const rows = Math.ceil(entries.length / columns);
  const width = 4 * TURING_TILE_W + 60;
  const height = TOP + rows * tileH + 10;
  const f = panelMaker(`turing-${group}`, `Turing machine ${label}`, { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  f.label('Title', `Turing machine · ${label}`, 30, 22, 760, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', note, 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });
  const carried = new Map();
  const offset = ((4 - columns) * TURING_TILE_W) / 2;
  entries.forEach((entry, i) => {
    const x = 30 + offset + (i % columns) * TURING_TILE_W;
    // Room above each for a value thrown up out of its bars.
    const y = TOP + Math.floor(i / columns) * tileH + 24;
    const name = pascal(entry.slug);
    const turing = f.add('Turing', name, x + (TURING_TILE_W - w) / 2, y, w, h);
    turing._children.Core.description = `${entry.name}: ${entry.what}.`;
    tile(turing, entry, i);
    wear(turing, entry, carried, look.set);
    f.label(`${name}Caption`, entry.name, x + 10, y + h + 12, TURING_TILE_W - 20, 22, { size: 16, colour: look.ink });
    f.label(`${name}How`, entry.how.toUpperCase(), x + 10, y + h + 34, TURING_TILE_W - 20, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600 });
    f.label(`${name}What`, entry.what, x + 12, y + h + 52, TURING_TILE_W - 24, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25 });
  });
  if (script) f.script(script.name, script.source);
  const panel = f.scenes([]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

/** A machine's clock running in Preview, at `rate` steps a second, evolving by `randomness`, with a Demo. */
const steps = (turing, { rate = 3, randomness = 0.2, demo = 'off' } = {}) => Object.assign(turing._children.Turing, { running: true, rate, randomness, demo });

const TURING_PANELS_LIST = [
  ['turing-attention', () => turingPanel('attention', 'Attention', 'the whole machine. Look here plays from a script; Beat pulse waits for the transport: press Play.', (turing) => {
    steps(turing, { rate: 2 });
  }, {
    script: { name: 'Look here', source: `// Plays the Look here machine's own animation every four seconds, as a panel would to draw the eye
// to it: ce.anim.play(control, animation).
function lookHere() {
  ce.anim.play('LookHere', 'lookHere');
  after(4000, lookHere);
}
after(1500, lookHere);
` },
  })],
  ['turing-step', () => turingPanel('step', 'Step', 'the head walking the register. Each runs its clock in Preview, three steps a second.', (turing) => {
    steps(turing, { rate: 3, randomness: 0.15 });
  })],
  ['turing-chance', () => turingPanel('chance', 'Chance', 'what changes, and how locked the loop is. Each runs its clock in Preview; Lock drifts from locked to wild.', (turing, entry) => {
    if (entry.slug === 'lock') steps(turing, { rate: 3, randomness: 0.2, demo: 'drift' });
    else if (entry.slug === 'loop-seam') steps(turing, { rate: 5, randomness: 0.1 });
    else steps(turing, { rate: 3, randomness: 0.6 });
  })],
  ['turing-gate', () => turingPanel('gate', 'Gate', 'the gate as a step opens it. Each runs its clock in Preview, three steps a second.', (turing) => {
    steps(turing, { rate: 3, randomness: 0.3 });
  })],
  ['turing-demo', () => turingPanel('demo', 'Demo', 'the register drawn by itself in Preview, never sent, never in a plug-in. Paint the bars to take over.', (turing) => {
    steps(turing, { rate: 3, randomness: 0 });
  })],
];

export const TURING_PANELS = TURING_PANELS_LIST;

// --- The rest, from the Recorder on: one builder for them all ----------------------------------------------
// Every showcase panel from the Recorder on is the same shape as the ones above: a title, a note, and per
// tile a control wearing one preset with its three captions under it. `tiledPanel` is that shape once,
// for a component's `type`, its presets and its looks, its tiles `size` wide and tall in a `tileW` grid,
// `columns` to a row (two where there are four, when `pairs` says so), and room `above` each for what is
// thrown up out of it.
function tiledPanel({ prefix, title, type, presets, looks, group, label, note, size, tileW, columns: most = 4, pairs = false, above = 16, tile = () => {}, script = null }) {
  const look = looks[group];
  const entries = presets.filter((entry) => entry.group === group);
  const [w, h] = size;
  const columns = pairs && entries.length === 4 ? 2 : Math.min(most, entries.length);
  const tileH = h + above + 104;
  const rows = Math.ceil(entries.length / columns);
  const width = most * tileW + 60;
  const height = TOP + rows * tileH + 10;
  const f = panelMaker(`${prefix}-${group}`, `${title} ${label}`, { set: look.set, bg: look.bg, kind: COMPONENT_KIND, width, height, fields: { gridEnabled: false } });
  f.label('Title', `${title} · ${label}`, 30, 22, 760, 34, { size: 24, colour: look.ink, align: 'left' });
  f.label('Note', note, 30, 58, width - 60, 22, { size: 13, colour: look.what, weight: 400, align: 'left' });
  const carried = new Map();
  const offset = ((most - columns) * tileW) / 2;
  entries.forEach((entry, i) => {
    const x = 30 + offset + (i % columns) * tileW;
    const y = TOP + Math.floor(i / columns) * tileH + above;
    const name = pascal(entry.slug);
    const control = f.add(type, name, x + (tileW - w) / 2, y, w, h);
    control._children.Core.description = `${entry.name}: ${entry.what}.`;
    tile(control, entry, i, f);
    wear(control, entry, carried, look.set);
    if (saysValue(entry)) showsOf(f, control, 'value', `${name}Value`, x + (tileW - w) / 2, y - 15, w, 14, { colour: look.ink });
    f.label(`${name}Caption`, entry.name, x + 10, y + h + 12, tileW - 20, 22, { size: 16, colour: look.ink });
    f.label(`${name}How`, entry.how.toUpperCase(), x + 10, y + h + 34, tileW - 20, 16, { size: 10, colour: look.how, spacing: 1.5, weight: 600 });
    f.label(`${name}What`, entry.what, x + 12, y + h + 52, tileW - 24, 36, { size: 12, colour: look.what, weight: 400, lineHeight: 1.25 });
  });
  if (script) f.script(script.name, script.source);
  const panel = f.scenes([]);
  panel.animationPresets = [...carried.values()];
  return panel;
}

/** The Look here script every Attention panel runs: its own animation every four seconds. */
const lookHereScript = (what) => ({ name: 'Look here', source: `// Plays the Look here ${what}'s own animation every four seconds, as a panel would to draw the eye
// to it: ce.anim.play(control, animation).
function lookHere() {
  ce.anim.play('LookHere', 'lookHere');
  after(4000, lookHere);
}
after(1500, lookHere);
` });

// --- The Recorder (docs/design/component-presets.md, The Recorder) ---------------------------------------
// Five panels, three wide tiles to a row (two where there are four): a piano roll wants the width. Every
// recorder's own take is empty, so its playback sends nothing; all but Attention's play or record a take
// of their Demo's by themselves in Preview (drawn, never a note sent, never in a plug-in), which a hand
// arming the recorder takes over.
const RECORDER_LOOKS = {
  attention: { set: 'cassette-deck', bg: 'FF34383E', ink: 'FFF4F2EE', how: 'FFE0A88C', what: 'FFCDD0D4' },
  playback: { set: 'receiver', bg: 'FF151A24', ink: 'FFEEF2F7', how: 'FF9CC8FF', what: 'FFC0C7D1' },
  record: { set: 'console', bg: 'FF1E2024', ink: 'FFF1F2F4', how: 'FFFF8A80', what: 'FFC5C8CE' },
  take: { set: 'blueprint', bg: 'FF0F1B2D', ink: 'FFEAF1FA', how: 'FFFFD166', what: 'FFBCCADB' },
  demo: { set: 'spool', bg: 'FF282620', ink: 'FFF4EEE4', how: 'FFDF744A', what: 'FFC9C1B2' },
};
const recorderPanel = (group, label, note, tile, script = null) => tiledPanel({
  prefix: 'recorder', title: 'Recorder', type: 'Recorder', presets: RECORDER_PRESETS, looks: RECORDER_LOOKS,
  group, label, note, size: [320, 128], tileW: 350, columns: 3, pairs: true, above: 20, tile, script,
});
/** An empty take, a three-second loop, and in Preview a Demo of its own. */
const rolls = (recorder, demo) => Object.assign(recorder._children.Recorder, { take: { events: [], pending: {} }, playing: true, seconds: 3, demo });

export const RECORDER_PANELS = [
  ['recorder-attention', () => recorderPanel('attention', 'Attention', 'the whole recorder. Look here plays from a script; Beat pulse waits for the transport: press Play.', (r) => rolls(r, 'off'), lookHereScript('recorder'))],
  ['recorder-playback', () => recorderPanel('playback', 'Playback', 'the take as it plays. Each plays a take of its own by itself in Preview; no note is sent.', (r) => rolls(r, 'play'))],
  ['recorder-record', () => recorderPanel('record', 'Record', 'a take as it is laid down. Each counts in, records and overdubs by itself in Preview; click one to arm it yourself.', (r) => rolls(r, 'record'))],
  ['recorder-take', () => recorderPanel('take', 'Take', 'what was played, at a glance. Each plays a take of its own by itself in Preview.', (r) => rolls(r, 'play'))],
  ['recorder-demo', () => recorderPanel('demo', 'Demo', 'a take played or recorded by itself in Preview, never a note sent, never in a plug-in. Click to arm it yourself.', (r, entry) => rolls(r, entry.slug))],
];

// --- The Orbit (docs/design/component-presets.md, The Orbit) ---------------------------------------------
// Five panels, four tiles to a row: every orbit runs its clock in Preview, a cycle every three seconds and
// a bit, its satellites bound to nothing, so nothing is sent; Demo's are moved by themselves (drawn, never
// what is sent, never in a plug-in), which a hand dragging a satellite takes over.
const ORBIT_LOOKS = {
  attention: { set: 'satellite', bg: 'FF162B35', ink: 'FFF7F4EC', how: 'FF70CFC0', what: 'FFB9C6CC' },
  paths: { set: 'gimbal-ring', bg: 'FF1F282D', ink: 'FFF0F4F4', how: 'FFFFB07A', what: 'FFC4CDCF' },
  output: { set: 'dual-scale', bg: 'FF121416', ink: 'FFEDEDE8', how: 'FFFFC857', what: 'FFA2A7AD' },
  links: { set: 'floating-halo', bg: 'FF151D25', ink: 'FFF7F4EC', how: 'FF83DDE5', what: 'FFAEB8C2' },
  demo: { set: 'leatherbound', bg: 'FF171D24', ink: 'FFEEF2F6', how: 'FF8FD3FF', what: 'FFB0BAC4' },
};
const orbitPanel = (group, label, note, tile, script = null) => tiledPanel({
  prefix: 'orbit', title: 'Orbit', type: 'Orbit', presets: ORBIT_PRESETS, looks: ORBIT_LOOKS,
  group, label, note, size: [236, 150], tileW: 262, columns: 4, above: 16, tile, script,
});
/** Running at `rate` cycles a second in Preview, with a Demo of its own. */
const circles = (orbit, demo = 'off', rate = 0.3) => Object.assign(orbit._children.Orbit, { running: true, rate, demo });

export const ORBIT_PANELS = [
  ['orbit-attention', () => orbitPanel('attention', 'Attention', 'the whole orbit. Look here plays from a script; Beat pulse waits for the transport: press Play.', (o) => circles(o), lookHereScript('orbit'))],
  ['orbit-paths', () => orbitPanel('paths', 'Paths', 'the satellites going round. Each runs its clock in Preview, a cycle every three seconds and a bit.', (o) => circles(o))],
  ['orbit-output', () => orbitPanel('output', 'Output', 'what each satellite sends, and where it comes from. Each runs its clock in Preview.', (o) => circles(o))],
  ['orbit-links', () => orbitPanel('links', 'Links', 'how the satellites stand to one another. Each runs its clock in Preview.', (o) => circles(o))],
  ['orbit-demo', () => orbitPanel('demo', 'Demo', 'the orbit moved by itself in Preview, never sent, never in a plug-in. Drag a satellite to take over.', (o, entry) => circles(o, entry.slug))],
];

// --- The Kinetic (docs/design/component-presets.md, The Kinetic) -----------------------------------------
// Five panels, four tiles to a row: every box runs its ball in Preview, its ports bound to nothing, so
// nothing is sent; Demo's move balls of their own (drawn, never sent, never in a plug-in), which a hand
// flinging the real ball takes over.
const KINETIC_LOOKS = {
  attention: { set: 'compact-rack', bg: 'FFBEC1BA', ink: 'FF1A1C1E', how: 'FF7A300A', what: 'FF3A3D40' },
  ball: { set: 'neon', bg: 'FF10161F', ink: 'FFEAF7F8', how: 'FFB6FFFA', what: 'FFB9C6CE' },
  walls: { set: 'castellated', bg: 'FF24292B', ink: 'FFF7F4EC', how: 'FFD7A868', what: 'FFC6CBCC' },
  output: { set: 'broadcast', bg: 'FF1B1D20', ink: 'FFEDEFF2', how: 'FF7FD1C7', what: 'FFA0A8B0' },
  demo: { set: 'fan', bg: 'FFF1E6D8', ink: 'FF2A2420', how: 'FF9A3A1A', what: 'FF4A433C' },
};
const kineticPanel = (group, label, note, tile, script = null) => tiledPanel({
  prefix: 'kinetic', title: 'Kinetic', type: 'Kinetic', presets: KINETIC_PRESETS, looks: KINETIC_LOOKS,
  group, label, note, size: [236, 150], tileW: 262, columns: 4, above: 16, tile, script,
});
/** Its ball running in Preview, bouncing all but forever, with a Demo of its own. */
const bounces = (kinetic, demo = 'off', i = 0) => Object.assign(kinetic._children.Kinetic, {
  running: true, gravity: 0, restitution: 0.96, friction: 0.02, demo,
  // Each tile launched its own way, so no two boxes play the same path side by side.
  initial: { x: 0.25 + 0.15 * (i % 4), y: 0.3 + 0.12 * (i % 3), vx: 0.75 * Math.cos(0.9 + i * 1.3), vy: 0.75 * Math.sin(0.9 + i * 1.3) },
});

export const KINETIC_PANELS = [
  ['kinetic-attention', () => kineticPanel('attention', 'Attention', 'the whole box. Look here plays from a script; Beat pulse waits for the transport: press Play.', (k, e, i) => bounces(k, 'off', i), lookHereScript('box'))],
  ['kinetic-ball', () => kineticPanel('ball', 'Ball', 'the ball in flight. Each box runs its ball in Preview.', (k, e, i) => bounces(k, 'off', i))],
  ['kinetic-walls', () => kineticPanel('walls', 'Walls', 'the ball meeting a wall. Each box runs its ball in Preview.', (k, e, i) => bounces(k, 'off', i))],
  ['kinetic-output', () => kineticPanel('output', 'Output', 'what the ball sends, and where it is read. Each box runs its ball in Preview.', (k, e, i) => bounces(k, 'off', i))],
  ['kinetic-demo', () => kineticPanel('demo', 'Demo', 'a ball of its own moved by itself in Preview, never sent, never in a plug-in. Fling the ball to take over.', (k, entry, i) => bounces(k, entry.slug, i))],
];

// --- The Constellation (docs/design/component-presets.md, The Constellation) -----------------------------
// Five panels, four tiles to a row: every map lets its probe wander in Preview, its target ports bound to
// nothing, so nothing is sent; Demo's move a probe drawn of their own (never sent, never in a plug-in),
// which a hand on the probe or a star takes over.
const CONSTELLATION_LOOKS = {
  attention: { set: 'chronograph', bg: 'FF121416', ink: 'FFEDEDE8', how: 'FFFFC857', what: 'FFA2A7AD' },
  probe: { set: 'phosphor', bg: 'FF0B0D0B', ink: 'FFD6FFE3', how: 'FF39FF7A', what: 'FF9CC7AA' },
  stars: { set: 'blueprint', bg: 'FF141A22', ink: 'FFE6EEF6', how: 'FF8EC5FF', what: 'FF9FB0C2' },
  output: { set: 'diesel', bg: 'FF141518', ink: 'FFEDEEF0', how: 'FFB59CFF', what: 'FF9FA4AB' },
  demo: { set: 'receiver', bg: 'FFC6C9CD', ink: 'FF1B1D20', how: 'FF0E3466', what: 'FF2F3338' },
};
const constellationPanel = (group, label, note, tile, script = null) => tiledPanel({
  prefix: 'constellation', title: 'Constellation', type: 'Constellation', presets: CONSTELLATION_PRESETS, looks: CONSTELLATION_LOOKS,
  group, label, note, size: [236, 160], tileW: 262, columns: 4, above: 16, tile, script,
});
/** Its probe wandering in Preview, each tile at a pace of its own, or still with a Demo of its own. */
const wanders = (map, demo = 'off', i = 0) => Object.assign(map._children.Constellation, {
  running: demo === 'off', wanderRate: 0.05 + 0.012 * (i % 5), demo,
});

export const CONSTELLATION_PANELS = [
  ['constellation-attention', () => constellationPanel('attention', 'Attention', 'the whole map. Look here plays from a script; Beat pulse waits for the transport: press Play.', (m, e, i) => wanders(m, 'off', i), lookHereScript('map'))],
  ['constellation-probe', () => constellationPanel('probe', 'Probe', 'the probe as it travels. Each map lets its probe wander in Preview.', (m, e, i) => wanders(m, 'off', i))],
  ['constellation-stars', () => constellationPanel('stars', 'Stars', 'the presets on the map. Each map lets its probe wander in Preview.', (m, e, i) => wanders(m, 'off', i))],
  ['constellation-output', () => constellationPanel('output', 'Output', 'what the map sends, and how its stars are joined. Each map lets its probe wander in Preview.', (m, e, i) => wanders(m, 'off', i))],
  ['constellation-demo', () => constellationPanel('demo', 'Demo', 'the probe moved by itself in Preview, never sent, never in a plug-in. Drag the probe or a star to take over.', (m, entry, i) => wanders(m, entry.slug, i))],
];

// --- The Timbre (docs/design/component-presets.md, The Timbre) -------------------------------------------
// Five panels, four tiles to a row. A timbre pad has no clock: its puck moves under a hand. So every
// tile but Attention's moves its puck by a Wander demo (drawn, never sent, never in a plug-in), each from
// a place of its own, and the Demo panel's by their own Demos; its targets are bound to nothing.
const TIMBRE_LOOKS = {
  attention: { set: 'atelier', bg: 'FFE9E4DA', ink: 'FF1F1C18', how: 'FF8A3A12', what: 'FF4A443C' },
  puck: { set: 'neon', bg: 'FF10161F', ink: 'FFEAF7F8', how: 'FFB6FFFA', what: 'FFB9C6CE' },
  anchors: { set: 'carbon', bg: 'FF17181A', ink: 'FFEDEDED', how: 'FFC9B6FF', what: 'FFA3A3A3' },
  output: { set: 'laboratory', bg: 'FF5F6B5E', ink: 'FFFFFFFF', how: 'FFFFF0C8', what: 'FFF0F2EE' },
  demo: { set: 'frost', bg: 'FFDDE5EC', ink: 'FF14202B', how: 'FF0E4C7A', what: 'FF2E3C48' },
};
const timbrePanel = (group, label, note, tile, script = null) => tiledPanel({
  prefix: 'timbre', title: 'Timbre', type: 'Timbre', presets: TIMBRE_PRESETS, looks: TIMBRE_LOOKS,
  // Wider than most: an anchor's name sits beside it, and the default's ("Screaming Lead") meets its
  // neighbour's across a narrower pad.
  group, label, note, size: [300, 170], tileW: 326, columns: 4, above: 16, tile, script,
});
/** Its puck set somewhere of its own and, but on Attention's, moved by a Demo. */
const shapes = (pad, demo = 'wander', i = 0) => Object.assign(pad._children.Timbre, {
  x: 0.28 + 0.11 * (i % 5), y: 0.32 + 0.09 * ((i * 3) % 5), demo,
});

export const TIMBRE_PANELS = [
  ['timbre-attention', () => timbrePanel('attention', 'Attention', 'the whole pad. Look here plays from a script; Beat pulse waits for the transport: press Play.', (t, e, i) => shapes(t, 'off', i), lookHereScript('pad'))],
  ['timbre-puck', () => timbrePanel('puck', 'Puck', 'the puck as it moves. Each pad\'s puck wanders by a Demo in Preview; drag it to take over.', (t, e, i) => shapes(t, 'wander', i))],
  ['timbre-anchors', () => timbrePanel('anchors', 'Anchors', 'the patches the puck blends. Each pad\'s puck wanders by a Demo in Preview.', (t, e, i) => shapes(t, 'wander', i))],
  ['timbre-output', () => timbrePanel('output', 'Output', 'what the pad sends, and how the blend divides. Each puck wanders by a Demo in Preview.', (t, e, i) => shapes(t, 'wander', i))],
  ['timbre-demo', () => timbrePanel('demo', 'Demo', 'the puck moved by itself in Preview, never sent, never in a plug-in. Drag the puck or an anchor to take over.', (t, entry, i) => shapes(t, entry.slug, i))],
];

// --- The Router (docs/design/component-presets.md, The Router) -------------------------------------------
// Five panels, four tiles to a row. A router moves only as its controller does, and Preview has none: so
// every tile but Attention's moves its input by a Sweep demo (drawn, never sent, never in a plug-in), each
// from a value of its own, and the Demo panel's by their own Demos; its lanes are bound to nothing.
const ROUTER_LOOKS = {
  attention: { set: 'console', bg: 'FF5E6166', ink: 'FFF4F4F4', how: 'FFFFE08A', what: 'FFE6E7EA' },
  input: { set: 'chrome', bg: 'FF10151F', ink: 'FFEEF3F8', how: 'FF2FC4FF', what: 'FF9AA6B4' },
  curve: { set: 'gemstone', bg: 'FF1E272C', ink: 'FFF2F6F8', how: 'FFB5D9E1', what: 'FFC9D3D8' },
  lanes: { set: 'chronograph', bg: 'FF121416', ink: 'FFEDEDE8', how: 'FFFFC857', what: 'FFA2A7AD' },
  demo: { set: 'atelier', bg: 'FFE9E4DA', ink: 'FF1F1C18', how: 'FF8A3A12', what: 'FF4A443C' },
};
const routerPanel = (group, label, note, tile, script = null) => tiledPanel({
  prefix: 'router', title: 'Router', type: 'Router', presets: ROUTER_PRESETS, looks: ROUTER_LOOKS,
  group, label, note, size: [300, 150], tileW: 326, columns: 4, above: 16, tile, script,
});
/** Its test input set to a value of its own and, but on Attention's, moved by a Demo. */
const expresses = (router, demo = 'sweep', i = 0) => Object.assign(router._children.Router, {
  testInput: 0.12 + 0.17 * (i % 5), demo,
});

export const ROUTER_PANELS = [
  ['router-attention', () => routerPanel('attention', 'Attention', 'the whole router. Look here plays from a script; Beat pulse waits for the transport: press Play.', (r, e, i) => expresses(r, 'off', i), lookHereScript('router'))],
  ['router-input', () => routerPanel('input', 'Input', 'what comes in. Each router\'s input is swept by a Demo in Preview; a real controller takes over.', (r, e, i) => expresses(r, 'sweep', i))],
  ['router-curve', () => routerPanel('curve', 'Curve', 'the input shaped by the curve. Each input is swept by a Demo in Preview.', (r, e, i) => expresses(r, 'sweep', i))],
  ['router-lanes', () => routerPanel('lanes', 'Lanes', 'what each destination is sent. Each input is swept by a Demo in Preview.', (r, e, i) => expresses(r, 'sweep', i))],
  ['router-demo', () => routerPanel('demo', 'Demo', 'the input moved by itself in Preview, never sent, never in a plug-in. Drag a curve node to take over.', (r, entry, i) => expresses(r, entry.slug, i))],
];

// --- The Phrase (docs/design/component-presets.md, The Phrase) -------------------------------------------
// Four panels, four tiles to a row: every phrase but the Demo's runs its own clock in Preview, each at a
// pace of its own, playing its pattern on its channel; the Demo's stand stopped, walking heads of their
// own over patterns drawn, so nothing is played.
const PHRASE_LOOKS = {
  attention: { set: 'eurorack', bg: 'FFC8CBCE', ink: 'FF1B1D20', how: 'FF0B4027', what: 'FF1C1F23' },
  play: { set: 'backlit', bg: 'FF0E1014', ink: 'FFEAF0F6', how: 'FF7FD8FF', what: 'FFA2ACB6' },
  shape: { set: 'machined', bg: 'FF2A2D31', ink: 'FFF2F2F0', how: 'FFE8C27A', what: 'FFC2C4C6' },
  demo: { set: 'porcelain', bg: 'FFD8D9D4', ink: 'FF202529', how: 'FF0E5A73', what: 'FF3A4045' },
};
const phrasePanel = (group, label, note, tile, script = null) => tiledPanel({
  prefix: 'phrase', title: 'Phrase', type: 'Phrase', presets: PHRASE_PRESETS, looks: PHRASE_LOOKS,
  group, label, note, size: [260, 150], tileW: 286, columns: 4, above: 16, tile, script,
});
/** Running at a pace of its own; the Demo's stopped, its Demo walking a head of its own. */
const phrasePlays = (phrase, demo = 'off', i = 0) => Object.assign(phrase._children.Phrase, {
  running: demo === 'off', rate: 5 + 1.2 * (i % 5), demo,
});

export const PHRASE_PANELS = [
  ['phrase-attention', () => phrasePanel('attention', 'Attention', 'the whole grid. Look here plays from a script; Beat pulse waits for the transport: press Play.', (p, e, i) => phrasePlays(p, 'off', i), lookHereScript('grid'))],
  ['phrase-play', () => phrasePanel('play', 'Play', 'the head as it plays. Each phrase runs its own clock in Preview, each at its own pace.', (p, e, i) => phrasePlays(p, 'off', i))],
  ['phrase-shape', () => phrasePanel('shape', 'Shape', 'the pattern read as a melody. Each phrase runs its own clock in Preview.', (p, e, i) => phrasePlays(p, 'off', i))],
  ['phrase-demo', () => phrasePanel('demo', 'Demo', 'a pattern drawn by itself in Preview, never played, never in a plug-in. Paint a cell to take over.', (p, entry, i) => phrasePlays(p, entry.slug, i))],
];

// --- The Setlist (docs/design/component-presets.md, The Setlist) -----------------------------------------
// Four panels, four tiles to a row. A setlist changes only under a hand or a pedal, and Preview has
// neither: so every tile but Attention's is stepped by a Demo (drawn, never a scene recalled, never in a
// plug-in), each from a scene of its own, over a set of seven songs with tempos and programs.
const SETLIST_LOOKS = {
  attention: { set: 'gimbal-ring', bg: 'FF263238', ink: 'FFE6F2F1', how: 'FF9ED5D4', what: 'FFB1C5C8' },
  change: { set: 'frost', bg: 'FF15171A', ink: 'FFE9ECEF', how: 'FFFFD166', what: 'FF9EA6AE' },
  ahead: { set: 'blueprint', bg: 'FF141A22', ink: 'FFE6EEF6', how: 'FF8EC5FF', what: 'FF9FB0C2' },
  demo: { set: 'receiver', bg: 'FFC6C9CD', ink: 'FF1B1D20', how: 'FF0E3466', what: 'FF2F3338' },
};
const SETLIST_SONGS = [
  ['Opener', 120, 1], ['Drive', 132, 4], ['Ballad', 72, 12], ['Hold On', 96, 7], ['Breakdown', 110, null], ['Anthem', 128, 20], ['Closer', 84, 2],
];
const setlistPanel = (group, label, note, tile, script = null) => tiledPanel({
  prefix: 'setlist', title: 'Setlist', type: 'Setlist', presets: SETLIST_PRESETS, looks: SETLIST_LOOKS,
  group, label, note, size: [240, 150], tileW: 266, columns: 4, above: 16, tile, script,
});
/** Seven songs, the setlist on a song of its own and, but on Attention's, stepped by a Demo. */
const gigs = (setlist, demo = 'step', i = 0) => Object.assign(setlist._children.Setlist, {
  scenes: SETLIST_SONGS.map(([name, bpm, program], k) => ({
    id: `scene_${k + 1}`, name, note: '', values: {}, program, bankMsb: null, bankLsb: null, bpm, enabled: true, colour: '', ccs: [], sysex: [],
  })),
  index: (i * 2) % SETLIST_SONGS.length, demo,
});

export const SETLIST_PANELS = [
  ['setlist-attention', () => setlistPanel('attention', 'Attention', 'the whole list. Look here plays from a script; Beat pulse waits for the transport: press Play.', (l, e, i) => gigs(l, 'off', i), lookHereScript('setlist'))],
  ['setlist-change', () => setlistPanel('change', 'Change', 'one scene giving way to the next. Each set is stepped by a Demo in Preview; nothing is recalled.', (l, e, i) => gigs(l, 'step', i))],
  ['setlist-ahead', () => setlistPanel('ahead', 'Ahead', 'where the set is, and what comes next. Each set is stepped by a Demo in Preview.', (l, e, i) => gigs(l, 'step', i))],
  ['setlist-demo', () => setlistPanel('demo', 'Demo', 'the setlist moved by itself in Preview, never a scene recalled, never in a plug-in. Click a row to take over.', (l, entry, i) => gigs(l, entry.slug, i))],
];

// --- The Harmoniser (docs/design/component-presets.md, The Harmoniser) -----------------------------------
// Four panels, four tiles to a row. A harmoniser sounds only as a key is played, and Preview has no
// keyboard: so every tile but Attention's plays a Melody demo (drawn, never sent, never in a plug-in), each
// in a key of its own, and the Demo panel's their own Demos.
const HARMONISER_LOOKS = {
  attention: { set: 'ivory', bg: 'FFE9E4DA', ink: 'FF1F1C18', how: 'FF8A3A12', what: 'FF4A443C' },
  chord: { set: 'neon', bg: 'FF10161F', ink: 'FFEAF7F8', how: 'FFB6FFFA', what: 'FFB9C6CE' },
  keys: { set: 'console', bg: 'FF5E6166', ink: 'FFF4F4F4', how: 'FFFFE08A', what: 'FFE6E7EA' },
  demo: { set: 'heritage', bg: 'FF2A2420', ink: 'FFF3ECE0', how: 'FFE9B872', what: 'FFC9BFB0' },
};
const harmoniserPanel = (group, label, note, tile, script = null) => tiledPanel({
  prefix: 'harmoniser', title: 'Harmoniser', type: 'Harmoniser', presets: HARMONISER_PRESETS, looks: HARMONISER_LOOKS,
  group, label, note, size: [260, 140], tileW: 286, columns: 4, above: 16, tile, script,
});
/** In a key of its own and, but on Attention's, played by a Demo. */
const harmonises = (h, demo = 'melody', i = 0) => Object.assign(h._children.Harmoniser, { key: [0, 7, 2, 9, 5][i % 5], demo });

export const HARMONISER_PANELS = [
  ['harmoniser-attention', () => harmoniserPanel('attention', 'Attention', 'the whole keyboard. Look here plays from a script; Beat pulse waits for the transport: press Play.', (h, e, i) => harmonises(h, 'off', i), lookHereScript('harmoniser'))],
  ['harmoniser-chord', () => harmoniserPanel('chord', 'Chord', 'the harmony built on the note played. Each plays a tune by a Demo in Preview, in a key of its own.', (h, e, i) => harmonises(h, 'melody', i))],
  ['harmoniser-keys', () => harmoniserPanel('keys', 'Keys', 'the keys as they sound and let go. Each plays a tune by a Demo in Preview.', (h, e, i) => harmonises(h, 'melody', i))],
  ['harmoniser-demo', () => harmoniserPanel('demo', 'Demo', 'notes played by themselves in Preview, never sent, never in a plug-in. Press a key to take over.', (h, entry, i) => harmonises(h, entry.slug, i))],
];

// --- The Split Zone (docs/design/component-presets.md, The Split Zone) -----------------------------------
// Four panels, three wide tiles to a row (a keyboard wants the width). A splitter routes only what a
// keyboard plays, and Preview has none: so every tile but Attention's is played across its zones by a Demo
// (drawn, never sent, never in a plug-in), each split at a note of its own.
const SPLIT_LOOKS = {
  attention: { set: 'studio-white', bg: 'FFE9E4DA', ink: 'FF1F1C18', how: 'FF8A3A12', what: 'FF4A443C' },
  route: { set: 'phosphor', bg: 'FF0B0D0B', ink: 'FFD6FFE3', how: 'FF39FF7A', what: 'FF9CC7AA' },
  zones: { set: 'diesel', bg: 'FF141518', ink: 'FFEDEEF0', how: 'FFB59CFF', what: 'FF9FA4AB' },
  demo: { set: 'chrome', bg: 'FF10151F', ink: 'FFEEF3F8', how: 'FF2FC4FF', what: 'FF9AA6B4' },
};
const splitPanel = (group, label, note, tile, script = null) => tiledPanel({
  prefix: 'splitzone', title: 'Split Zone', type: 'SplitZone', presets: SPLIT_ZONE_PRESETS, looks: SPLIT_LOOKS,
  group, label, note, size: [340, 130], tileW: 366, columns: 3, pairs: true, above: 16, tile, script,
});
/** Split at a note of its own and, but on Attention's, played by a Demo. */
const splits = (sz, demo = 'play', i = 0) => {
  const at = 57 + (i % 5);
  const zones = sz._children.SplitZone.zones.map((z, k) => ({ ...z, ...(k === 0 ? { highNote: at } : k === 1 ? { lowNote: at + 1 } : {}) }));
  return Object.assign(sz._children.SplitZone, { zones, demo });
};

export const SPLIT_ZONE_PANELS = [
  ['splitzone-attention', () => splitPanel('attention', 'Attention', 'the whole splitter. Look here plays from a script; Beat pulse waits for the transport: press Play.', (z, e, i) => splits(z, 'off', i), lookHereScript('splitter'))],
  ['splitzone-route', () => splitPanel('route', 'Route', 'where each note goes. Each is played across its zones by a Demo in Preview; nothing is sent.', (z, e, i) => splits(z, 'play', i))],
  ['splitzone-zones', () => splitPanel('zones', 'Zones', 'the zones and their splits. Each is played by a Demo in Preview, split at a note of its own.', (z, e, i) => splits(z, 'play', i))],
  ['splitzone-demo', () => splitPanel('demo', 'Demo', 'notes or splits moved by themselves in Preview, never sent, never in a plug-in. Press a key to take over.', (z, entry, i) => splits(z, entry.slug, i))],
];

// --- The Constraint (docs/design/component-presets.md, The Constraint) -----------------------------------
// Four panels, four tiles to a row. A constraint moves only under a hand: so every tile but Attention's
// has its bars taken in turn by a Cycle demo (drawn, never sent, never in a plug-in), each under a rule of
// its own (a sum for the stack, which only a sum has).
const CONSTRAINT_LOOKS = {
  attention: { set: 'tolex', bg: 'FF1C1C1E', ink: 'FFEDEDED', how: 'FFFFB347', what: 'FFA7A9AD' },
  rule: { set: 'gemstone', bg: 'FF1E272C', ink: 'FFF2F6F8', how: 'FFB5D9E1', what: 'FFC9D3D8' },
  bars: { set: 'laboratory', bg: 'FF1E211C', ink: 'FFF2EFE6', how: 'FFE9A08A', what: 'FFC8C9C0' },
  demo: { set: 'gimbal-ring', bg: 'FF263238', ink: 'FFE6F2F1', how: 'FF9ED5D4', what: 'FFB1C5C8' },
};
const constraintPanel = (group, label, note, tile, script = null) => tiledPanel({
  prefix: 'constraint', title: 'Constraint', type: 'Constraint', presets: CONSTRAINT_PRESETS, looks: CONSTRAINT_LOOKS,
  group, label, note, size: [220, 150], tileW: 246, columns: 4, above: 16, tile, script,
});
const CONSTRAINT_RULES = ['sum', 'order', 'ratio', 'mirror'];
/** Under a rule of its own (a sum for the stack) and, but on Attention's, its bars taken by a Demo. */
const holds = (c, entry, demo = 'cycle', i = 0) => Object.assign(c._children.Constraint, {
  mode: entry?.slug === 'stack' ? 'sum' : CONSTRAINT_RULES[i % CONSTRAINT_RULES.length], demo,
});

export const CONSTRAINT_PANELS = [
  ['constraint-attention', () => constraintPanel('attention', 'Attention', 'the whole cell. Look here plays from a script; Beat pulse waits for the transport: press Play.', (c, e, i) => holds(c, e, 'off', i), lookHereScript('cell'))],
  ['constraint-rule', () => constraintPanel('rule', 'Rule', 'the rule answering a move. Each cell\'s bars are taken in turn by a Demo in Preview; nothing is sent.', (c, e, i) => holds(c, e, 'cycle', i))],
  ['constraint-bars', () => constraintPanel('bars', 'Bars', 'each bar, and how far it moved. Each cell\'s bars are taken in turn by a Demo in Preview.', (c, e, i) => holds(c, e, 'cycle', i))],
  ['constraint-demo', () => constraintPanel('demo', 'Demo', 'the bars dragged by themselves in Preview, never sent, never in a plug-in. Drag a bar to take over.', (c, entry, i) => holds(c, entry, entry.slug, i))],
];

// --- The Numpad (docs/design/component-presets.md, The Numpad) -------------------------------------------
// Four panels, five narrow tiles to a row (a keypad is tall). A pad types only under a hand: so every tile
// but Attention's types by a Demo (drawn, never sent, never in a plug-in), each over a range of its own.
const NUMPAD_LOOKS = {
  attention: { set: 'console', bg: 'FF5E6166', ink: 'FFF4F4F4', how: 'FFFFE08A', what: 'FFE6E7EA' },
  keys: { set: 'neon', bg: 'FF10161F', ink: 'FFEAF7F8', how: 'FFB6FFFA', what: 'FFB9C6CE' },
  display: { set: 'phosphor', bg: 'FF0B0D0B', ink: 'FFD6FFE3', how: 'FF39FF7A', what: 'FF9CC7AA' },
  demo: { set: 'carbon', bg: 'FF17181A', ink: 'FFEDEDED', how: 'FFFFD166', what: 'FFA3A3A3' },
};
const numpadPanel = (group, label, note, tile, script = null) => tiledPanel({
  prefix: 'numpad', title: 'Numpad', type: 'Numpad', presets: NUMPAD_PRESETS, looks: NUMPAD_LOOKS,
  group, label, note, size: [150, 190], tileW: 212, columns: 5, above: 16, tile, script,
});
// The Demo panel's second tile (Mistype) wants 0..127: its 200 and its 999 are meant to be refused.
const NUMPAD_RANGES = [255, 127, 199, 511, 999];
/** A range of its own and, but on Attention's, typing by a Demo. */
const types = (pad, demo = 'type', i = 0) => Object.assign(pad._children.Numpad, { max: NUMPAD_RANGES[i % NUMPAD_RANGES.length], demo });

export const NUMPAD_PANELS = [
  ['numpad-attention', () => numpadPanel('attention', 'Attention', 'the whole pad. Look here plays from a script; Beat pulse waits for the transport: press Play.', (p, e, i) => types(p, 'off', i), lookHereScript('pad'))],
  ['numpad-keys', () => numpadPanel('keys', 'Keys', 'each key as it is pressed. Each pad types by a Demo in Preview; nothing is sent.', (p, e, i) => types(p, 'type', i))],
  ['numpad-display', () => numpadPanel('display', 'Display', 'the readout as values are typed. Each pad types by a Demo in Preview, over a range of its own.', (p, e, i) => types(p, 'type', i))],
  ['numpad-demo', () => numpadPanel('demo', 'Demo', 'typing by itself in Preview, never sent, never in a plug-in. Press a key to take over.', (p, entry, i) => types(p, entry.slug, i))],
];

// --- The Panic (docs/design/component-presets.md, The Panic) ---------------------------------------------
// Four panels, four tiles to a row. A panic button fires only when pressed (or on Esc): so the Fire tiles
// and the Demo's are pressed by a Drill (drawn, never sent, never in a plug-in); the Scope ticks tile
// silences one channel, the drums', so its ticks show the difference.
const PANIC_LOOKS = {
  attention: { set: 'graphite-studio', bg: 'FF1E1F22', ink: 'FFEDEDED', how: 'FFFFB347', what: 'FFA7A9AD' },
  alarm: { set: 'stompbox', bg: 'FF1C1A17', ink: 'FFF1E6CC', how: 'FFF08A5D', what: 'FFCDBF9E' },
  fire: { set: 'flightdeck', bg: 'FFD3D6D2', ink: 'FF14181B', how: 'FF4A1E12', what: 'FF2A2F33' },
  demo: { set: 'switchboard', bg: 'FF1A1B1E', ink: 'FFEDEDED', how: 'FFFFB347', what: 'FFA7A9AD' },
};
const panicPanel = (group, label, note, tile, script = null) => tiledPanel({
  prefix: 'panic', title: 'Panic', type: 'Panic', presets: PANIC_PRESETS, looks: PANIC_LOOKS,
  group, label, note, size: [200, 76], tileW: 236, columns: 4, above: 16, tile, script,
});
/** Pressed by a Drill where it fires; the Scope ticks tile silencing the drums only. */
const alarms = (p, entry, demo = 'off') => Object.assign(p._children.Panic, entry?.slug === 'scope-ticks'
  ? { scope: 'channel', channel: 10, label: 'DRUMS OFF', demo }
  : { demo });

export const PANIC_PANELS = [
  ['panic-attention', () => panicPanel('attention', 'Attention', 'the whole button. Look here plays from a script; Beat pulse waits for the transport: press Play.', (p, e) => alarms(p, e, 'off'), lookHereScript('button'))],
  ['panic-alarm', () => panicPanel('alarm', 'Alarm', 'the button waiting, armed. Scope ticks silences the drums only, channel 10.', (p, e) => alarms(p, e, 'off'))],
  ['panic-fire', () => panicPanel('fire', 'Fire', 'the button firing. Each is pressed by a Drill in Preview; nothing is sent.', (p, e) => alarms(p, e, 'drill'))],
  ['panic-demo', () => panicPanel('demo', 'Demo', 'a fire drill in Preview, never sent, never in a plug-in. Press it to take over (that one is sent).', (p, entry) => alarms(p, entry, entry.slug))],
];

// --- The Touch strip (docs/design/component-presets.md, The Touch strip) ---------------------------------
// Five panels, four tiles to a row, each a flat strip laid across. A strip moves only under a finger:
// every tile but Attention's is touched by a Demo (drawn, never sent, never in a plug-in): tapped where a
// finger lands or lifts, swept where it slides.
// Sets that keep the Ribbon a flat strip: several (Carbon, Diesel, Edge Light) restyle it as a wheel, which
// the strip's own presets refuse.
const STRIP_LOOKS = {
  attention: { set: 'graphite-studio', bg: 'FF16181B', ink: 'FFE8EAED', how: 'FF5AB4FF', what: 'FF9AA3AD' },
  touch: { set: 'neon', bg: 'FF10161F', ink: 'FFEAF7F8', how: 'FFB6FFFA', what: 'FFB9C6CE' },
  light: { set: 'phosphor', bg: 'FF0B0D0B', ink: 'FFD6FFE3', how: 'FF39FF7A', what: 'FF9CC7AA' },
  readout: { set: 'blueprint', bg: 'FF141A22', ink: 'FFE6EEF6', how: 'FF8EC5FF', what: 'FF9FB0C2' },
  demo: { set: 'atelier', bg: 'FFE9E4DA', ink: 'FF1F1C18', how: 'FF8A3A12', what: 'FF4A443C' },
};
const stripPanel = (group, label, note, tile, script = null) => tiledPanel({
  prefix: 'strip', title: 'Touch strip', type: 'Ribbon', presets: STRIP_PRESETS, looks: STRIP_LOOKS,
  group, label, note, size: [236, 48], tileW: 262, columns: 4, above: 16, tile, script,
});
/** Laid across, a flat strip, touched by a Demo: tapped, or swept where it slides. */
const SWEPT = new Set(['trail', 'bend-light', 'fill-rail', 'led-ladder', 'midi-value']);
const touches = (r, entry, demo) => Object.assign(r._children.Ribbon, {
  orientation: 'horizontal', demo: demo ?? (SWEPT.has(entry?.slug) ? 'sweep' : 'tap'),
});

export const STRIP_PANELS = [
  ['strip-attention', () => stripPanel('attention', 'Attention', 'the whole strip. Look here plays from a script; Beat pulse waits for the transport: press Play.', (r, e) => touches(r, e, 'off'), lookHereScript('strip'))],
  ['strip-touch', () => stripPanel('touch', 'Touch', 'a finger on the strip. Each is tapped, or slid along, by a Demo in Preview; nothing is sent.', (r, e) => touches(r, e))],
  ['strip-light', () => stripPanel('light', 'Light', 'light that shows the value. Each is slid along by a Demo in Preview.', (r, e) => touches(r, e))],
  ['strip-readout', () => stripPanel('readout', 'Readout', 'its value, in words. Each is touched by a Demo in Preview.', (r, e) => touches(r, e))],
  ['strip-demo', () => stripPanel('demo', 'Demo', 'a finger drawn in Preview, never sent, never in a plug-in. Touch the strip to take over.', (r, entry) => touches(r, entry, entry.slug))],
];

// --- The Label (docs/design/component-presets.md, The Label) ---------------------------------------------
// Five panels, four tiles to a row, each tile a Label of its own words on a faint plate. What plays as the
// words change is shown by a Demo changing them (drawn, never in a plug-in); a Marquee's words are too long
// for it, on one line.
const LABEL_LOOKS = {
  attention: { set: 'graphite-studio', bg: 'FF16181B', ink: 'FFE8EAED', how: 'FF5AB4FF', what: 'FF9AA3AD', face: 'Space Grotesk' },
  arrive: { set: 'neon', bg: 'FF10161F', ink: 'FFEAF7F8', how: 'FFB6FFFA', what: 'FFB9C6CE', face: 'Space Grotesk' },
  change: { set: 'blueprint', bg: 'FF141A22', ink: 'FFE6EEF6', how: 'FF8EC5FF', what: 'FF9FB0C2', face: 'JetBrains Mono' },
  ink: { set: 'atelier', bg: 'FFE9E4DA', ink: 'FF1F1C18', how: 'FF8A3A12', what: 'FF4A443C', face: 'Space Grotesk' },
  demo: { set: 'phosphor', bg: 'FF0B0D0B', ink: 'FFD6FFE3', how: 'FF39FF7A', what: 'FF9CC7AA', face: 'JetBrains Mono' },
};
/** Each tile's own words, and the words its Demo goes through after them. */
const LABEL_WORDS = [
  ['Filter Cutoff', 'Resonance, Drive, Key Track'],
  ['Oscillator 1', 'Oscillator 2, Sub, Noise'],
  ['Envelope', 'Attack, Decay, Release'],
  ['LFO Rate', 'LFO Depth, Sync, Fade'],
  ['Chorus', 'Phaser, Flanger, Delay'],
  ['Patch 042', 'Patch 043, Patch 044, Patch 045'],
];
const labelPanel = (group, label, note, tile, script = null) => {
  const look = LABEL_LOOKS[group];
  return tiledPanel({
    prefix: 'label', title: 'Label', type: 'Label', presets: LABEL_PRESETS, looks: LABEL_LOOKS,
    group, label, note, size: [204, 44], tileW: 236, columns: 4, above: 16, script,
    tile: (c, entry, i) => {
      const [own, list] = LABEL_WORDS[i % LABEL_WORDS.length];
      const marquee = entry.slug === 'marquee';
      const words = marquee ? 'Filter envelope amount, velocity to cutoff' : own;
      c._children.Text = {
        ...c._children.Text,
        content: words,
        _children: {
          ...c._children.Text._children,
          Font: { ...c._children.Text._children.Font, family: look.face, size: 20, weight: 'Bold', weightValue: 700 },
          Fill: { ...c._children.Text._children.Fill, colour: look.ink },
        },
      };
      const bg = c._children.Background._children;
      bg.Fill = { ...bg.Fill, colour: look.ink.replace(/^FF/, '14') };
      bg.Border = { ...(bg.Border ?? {}), enabled: false };
      bg.Corners = { ...(bg.Corners ?? {}), radius: 6 };
      Object.assign(c._children.Label, { demoWords: list, ...tile(entry) });
    },
  });
};
/** Words changed by a Demo where something plays as they change; typed where a caret shows. */
const LABEL_TYPED = new Set(['caret']);
const LABEL_CHANGED = new Set(['underline', 'marker']);
const labelSays = (entry, group) => {
  if (group === 'demo') return { demo: entry.slug };
  if (group === 'change' || LABEL_CHANGED.has(entry.slug)) return { demo: 'words' };
  if (LABEL_TYPED.has(entry.slug)) return { demo: 'type' };
  return { demo: 'off' };
};

export const LABEL_PANELS = [
  ['label-attention', () => labelPanel('attention', 'Attention', 'the whole label. Look here plays from a script; Beat pulse waits for the transport: press Play.', (e) => labelSays(e, 'attention'), lookHereScript('label'))],
  ['label-arrive', () => labelPanel('arrive', 'Arrive', 'the words brought in as the panel opens: open it again (Preview) to see them come.', (e) => labelSays(e, 'arrive'))],
  ['label-change', () => labelPanel('change', 'Change', 'the words swapped as they change. Each is changed by a Demo in Preview; a script changing them plays the same.', (e) => labelSays(e, 'change'))],
  ['label-ink', () => labelPanel('ink', 'Ink', 'drawn on the words. Underline and Marker draw on as a Demo changes the words; the Caret\'s are typed.', (e) => labelSays(e, 'ink'))],
  ['label-demo', () => labelPanel('demo', 'Demo', 'the words changed in Preview, never in a plug-in. Words written by a script take over.', (e) => labelSays(e, 'demo'))],
];

// --- The Combobox (docs/design/component-presets.md, The Combobox) ---------------------------------------
// Five panels, four tiles to a row, each tile a combobox of a synth's options. What plays as the choice
// changes is shown by a Demo choosing (drawn, never sent); the list's Drop and Glide wait for a hand.
const COMBOBOX_LOOKS = {
  attention: { set: 'graphite', bg: 'FF17191C', ink: 'FFE8EAED', how: 'FF7FB8FF', what: 'FF9AA3AD' },
  choose: { set: 'pop', bg: 'FFF3EEE4', ink: 'FF1D1A16', how: 'FF9A3412', what: 'FF4A443C' },
  open: { set: 'frost', bg: 'FF1A2330', ink: 'FFEAF2FA', how: 'FF9CD3FF', what: 'FFA9B8C8' },
  place: { set: 'eurorack', bg: 'FF151515', ink: 'FFEDEDED', how: 'FFFFC857', what: 'FFA3A3A3' },
  demo: { set: 'ivory', bg: 'FFF1ECE2', ink: 'FF1E1B17', how: 'FF7A3E10', what: 'FF4B453D' },
};
/** Each tile's options. */
const COMBOBOX_OPTIONS = [
  ['Saw', 'Square', 'Triangle', 'Sine', 'Noise'],
  ['LP 24', 'LP 12', 'Band pass', 'High pass', 'Notch'],
  ['Poly', 'Mono', 'Legato', 'Unison'],
  ['Up', 'Down', 'Up-Down', 'Random', 'As played'],
  ['Hall', 'Room', 'Plate', 'Spring', 'Shimmer', 'Cave'],
];
// Room under the row for a list to open below its box: the list is kept inside the panel, and in a panel
// too short for it slides up over the box it hangs from, the arrow and all.
const COMBOBOX_LIST_ROOM = 40;
const comboboxPanel = (group, label, note, tile, script = null) => {
  const panel = comboboxTiles(group, label, note, tile, script);
  panel.height += COMBOBOX_LIST_ROOM;
  return panel;
};
const comboboxTiles = (group, label, note, tile, script) => tiledPanel({
  prefix: 'combobox', title: 'Combobox', type: 'Combobox', presets: COMBOBOX_PRESETS, looks: COMBOBOX_LOOKS,
  group, label, note, size: [180, 34], tileW: 236, columns: 4, above: 16, script,
  tile: (c, entry, i) => {
    const options = COMBOBOX_OPTIONS[i % COMBOBOX_OPTIONS.length];
    const template = c._children.Value.rows[0];
    const rows = options.map((words, k) => ({ ...template, id: `opt_${k + 1}`, displayText: words, internalValue: `opt_${k + 1}`, sendValue: k, selectedByDefault: k === 0 }));
    c._children.Value = { ...c._children.Value, rows };
    c._children.Behavior = { ...c._children.Behavior, defaultValue: rows[0].internalValue };
    c._children.Text = { ...c._children.Text, content: rows[0].displayText };
    Object.assign(c._children.Combobox, tile(entry));
  },
});
/** Chosen by a Demo where something plays as the choice changes. */
const COMBOBOX_CHOSEN = new Set(['pick-flash', 'dots', 'count']);
const comboboxChooses = (entry, group) => {
  if (group === 'demo') return { demo: entry.slug };
  if (group === 'choose' || COMBOBOX_CHOSEN.has(entry.slug)) return { demo: 'step' };
  return { demo: 'off' };
};

export const COMBOBOX_PANELS = [
  ['combobox-attention', () => comboboxPanel('attention', 'Attention', 'the whole box. Look here plays from a script; Beat pulse waits for the transport: press Play.', (e) => comboboxChooses(e, 'attention'), lookHereScript('combobox'))],
  ['combobox-choose', () => comboboxPanel('choose', 'Choose', 'the shown option swapped as the choice changes. Each is chosen by a Demo in Preview; nothing is sent.', (e) => comboboxChooses(e, 'choose'))],
  ['combobox-open', () => comboboxPanel('open', 'Open', 'the list opening. Click one to open its list; Pick flash is chosen by a Demo.', (e) => comboboxChooses(e, 'open'))],
  ['combobox-place', () => comboboxPanel('place', 'Place', 'where the choice is among the options. Each is chosen by a Demo in Preview.', (e) => comboboxChooses(e, 'place'))],
  ['combobox-demo', () => comboboxPanel('demo', 'Demo', 'an option chosen in Preview, never sent, never in a plug-in. Open the list to take over.', (e) => comboboxChooses(e, 'demo'))],
];

// --- The Listbox (docs/design/component-presets.md, The Listbox) -----------------------------------------
// Five panels, four tiles to a row, each tile a list of a synth's patches, longer than it shows. What plays
// under the pointer or as a pick lands is shown by a Demo browsing (drawn, never sent); the Cascade plays as
// the panel opens.
// Frost draws its rows as cards with the pick in a colour near theirs, so it shows the whole list, not a pick.
const LISTBOX_LOOKS = {
  attention: { set: 'frost', bg: 'FF1A2330', ink: 'FFEAF2FA', how: 'FF9CD3FF', what: 'FFA9B8C8' },
  hover: { set: 'neon', bg: 'FF10161F', ink: 'FFEAF7F8', how: 'FFB6FFFA', what: 'FFB9C6CE' },
  select: { set: 'graphite-studio', bg: 'FF16181B', ink: 'FFE8EAED', how: 'FF5AB4FF', what: 'FF9AA3AD' },
  rows: { set: 'ivory', bg: 'FFF1ECE2', ink: 'FF1E1B17', how: 'FF7A3E10', what: 'FF4B453D' },
  demo: { set: 'phosphor', bg: 'FF0B0D0B', ink: 'FFD6FFE3', how: 'FF39FF7A', what: 'FF9CC7AA' },
};
/** Each tile's patches: a bank of ten, a glyph each for the Icon reveal. */
const LISTBOX_PATCHES = [
  ['Warm Pad', 'Glass Bell', 'Acid Bass', 'Soft Strings', 'Brass Stab', 'Wire Lead', 'Choir Air', 'Sub Drone', 'Pluck Echo', 'Night Keys'],
  ['Analog Brass', 'Sync Lead', 'Fat Bass', 'Pulse Pad', 'Hollow Keys', 'Noise Sweep', 'Bell Tree', 'Saw Stack', 'Rubber Bass', 'Moon Pad'],
  ['Init Patch', 'Detuned Saw', 'PWM Strings', 'FM Piano', 'Vox Pad', 'Square Lead', 'Clav Funk', 'Organ 16\'', 'Drift Pad', 'Zap Kick'],
];
const LISTBOX_GLYPHS = ['♪', '◆', '●', '▲', '■', '✦', '◐', '♫', '✶', '◇'];
const listboxPanel = (group, label, note, tile, script = null) => tiledPanel({
  prefix: 'listbox', title: 'Listbox', type: 'Listbox', presets: LISTBOX_PRESETS, looks: LISTBOX_LOOKS,
  group, label, note, size: [190, 150], tileW: 236, columns: 4, above: 16, script,
  tile: (c, entry, i) => {
    const patches = LISTBOX_PATCHES[i % LISTBOX_PATCHES.length];
    const template = c._children.Value.rows[0];
    const rows = patches.map((words, k) => ({ ...template, id: `p${k + 1}`, displayText: words, internalValue: `p${k + 1}`, sendValue: k, selectedByDefault: k === 0, icon: LISTBOX_GLYPHS[k] }));
    c._children.Value = { ...c._children.Value, rows };
    c._children.Behavior = { ...c._children.Behavior, defaultValue: rows[0].internalValue };
    Object.assign(c._children.Listbox, tile(entry));
  },
});
/** Browsed by a Demo where something plays under the pointer or as a pick lands. */
const LISTBOX_STILL = new Set(['cascade', 'fade-edges']);
const listboxBrowses = (entry, group) => {
  if (group === 'demo') return { demo: entry.slug };
  if (group === 'attention' || LISTBOX_STILL.has(entry.slug)) return { demo: 'off' };
  return { demo: 'browse' };
};

export const LISTBOX_PANELS = [
  ['listbox-attention', () => listboxPanel('attention', 'Attention', 'the whole list. Look here plays from a script; Beat pulse waits for the transport: press Play.', (e) => listboxBrowses(e, 'attention'), lookHereScript('list'))],
  ['listbox-hover', () => listboxPanel('hover', 'Hover', 'the row under the pointer. Each is browsed by a Demo in Preview; point at one yourself and it waits for you.', (e) => listboxBrowses(e, 'hover'))],
  ['listbox-select', () => listboxPanel('select', 'Select', 'the picked row, and getting to it. Each is browsed by a Demo in Preview; nothing is sent.', (e) => listboxBrowses(e, 'select'))],
  ['listbox-rows', () => listboxPanel('rows', 'Rows', 'the rows arriving as the panel opens (start Preview again to see it), and the list going on.', (e) => listboxBrowses(e, 'rows'))],
  ['listbox-demo', () => listboxPanel('demo', 'Demo', 'the list browsed in Preview, never sent, never in a plug-in. Point at it to take over.', (e) => listboxBrowses(e, 'demo'))],
];

// --- The Text input (docs/design/component-presets.md, The Text input) -----------------------------------
// Four panels, four tiles to a row, each tile a field for a patch's name. A field moves only as a hand types:
// every tile but Attention's is typed into by a Demo (drawn, never sent); click one to type yourself.
const TEXT_INPUT_LOOKS = {
  attention: { set: 'pop', bg: 'FFF3EEE4', ink: 'FF1D1A16', how: 'FF9A3412', what: 'FF4A443C' },
  focus: { set: 'blueprint', bg: 'FF141A22', ink: 'FFE6EEF6', how: 'FF8EC5FF', what: 'FF9FB0C2' },
  type: { set: 'graphite', bg: 'FF17191C', ink: 'FFE8EAED', how: 'FF7FB8FF', what: 'FF9AA3AD' },
  demo: { set: 'eurorack', bg: 'FF151515', ink: 'FFEDEDED', how: 'FFFFC857', what: 'FFA3A3A3' },
};
const TEXT_INPUT_WORDS = ['Bright Pad, Bass 02, Glass Lead', 'Night Keys, Wire Lead', 'Init, Sub Drone, Pluck Echo', 'Moon Pad, Acid Bass'];
const textInputPanel = (group, label, note, tile, script = null) => tiledPanel({
  prefix: 'textinput', title: 'Text input', type: 'TextInput', presets: TEXT_INPUT_PRESETS, looks: TEXT_INPUT_LOOKS,
  group, label, note, size: [184, 32], tileW: 236, columns: 4, above: 24, script,
  tile: (c, entry, i) => {
    c._children.Text = { ...c._children.Text, content: 'Patch name' };
    Object.assign(c._children.TextInput, { demoWords: TEXT_INPUT_WORDS[i % TEXT_INPUT_WORDS.length], ...tile(entry) });
  },
});
/** Typed into by a Demo everywhere but Attention: a field moves only as it is typed in. */
const textInputTypes = (entry, group) => {
  if (group === 'demo') return { demo: entry.slug };
  if (group === 'attention') return { demo: 'off' };
  return { demo: entry.slug === 'commit-flash' ? 'words' : 'type' };
};

export const TEXT_INPUT_PANELS = [
  ['textinput-attention', () => textInputPanel('attention', 'Attention', 'the whole field. Look here plays from a script; Beat pulse waits for the transport: press Play.', (e) => textInputTypes(e, 'attention'), lookHereScript('field'))],
  ['textinput-focus', () => textInputPanel('focus', 'Focus', 'the field while it has the keys. Each is typed into by a Demo in Preview; click one to type yourself.', (e) => textInputTypes(e, 'focus'))],
  ['textinput-type', () => textInputPanel('type', 'Type', 'the keys, the letters and the commit. Each is typed into by a Demo in Preview; nothing is sent.', (e) => textInputTypes(e, 'type'))],
  ['textinput-demo', () => textInputPanel('demo', 'Demo', 'words typed in Preview, never sent, never in a plug-in. Click into one to take over.', (e) => textInputTypes(e, 'demo'))],
];

// --- The Number and the Range (docs/design/component-presets.md, The Number and the Range) ----------------
// Four panels each, four tiles to a row, each tile a spinner of a musical value with its own bounds. What
// plays as the value changes is shown by a Demo counting (drawn, never sent); press one to count yourself.
const NUMBER_LOOKS = {
  attention: { set: 'graphite-studio', bg: 'FF16181B', ink: 'FFE8EAED', how: 'FF5AB4FF', what: 'FF9AA3AD' },
  count: { set: 'neon', bg: 'FF10161F', ink: 'FFEAF7F8', how: 'FFB6FFFA', what: 'FFB9C6CE' },
  step: { set: 'blueprint', bg: 'FF141A22', ink: 'FFE6EEF6', how: 'FF8EC5FF', what: 'FF9FB0C2' },
  demo: { set: 'phosphor', bg: 'FF0B0D0B', ink: 'FFD6FFE3', how: 'FF39FF7A', what: 'FF9CC7AA' },
};
const RANGE_LOOKS = {
  attention: { set: 'frost', bg: 'FF1A2330', ink: 'FFEAF2FA', how: 'FF9CD3FF', what: 'FFA9B8C8' },
  count: { set: 'graphite', bg: 'FF17191C', ink: 'FFE8EAED', how: 'FF7FB8FF', what: 'FF9AA3AD' },
  step: { set: 'eurorack', bg: 'FF151515', ink: 'FFEDEDED', how: 'FFFFC857', what: 'FFA3A3A3' },
  demo: { set: 'ivory', bg: 'FFF1ECE2', ink: 'FF1E1B17', how: 'FF7A3E10', what: 'FF4B453D' },
};
/** Each tile's bounds: tempo, transpose, velocity, octave. */
const NUMBER_BOUNDS = [
  { min: 40, max: 240, step: 1, defaultValue: 120 },
  { min: -24, max: 24, step: 1, defaultValue: 0 },
  { min: 1, max: 127, step: 1, defaultValue: 100 },
  { min: -3, max: 3, step: 1, defaultValue: 0 },
];
/** Each tile's bounds and ends: a key range, a velocity range, channels, bars. */
const RANGE_BOUNDS = [
  { min: 0, max: 127, step: 1, defaultStartValue: 36, defaultEndValue: 84 },
  { min: 1, max: 127, step: 1, defaultStartValue: 40, defaultEndValue: 110 },
  { min: 1, max: 16, step: 1, defaultStartValue: 4, defaultEndValue: 10 },
  { min: 1, max: 64, step: 1, defaultStartValue: 12, defaultEndValue: 40 },
];
const spinnerPanel = (prefix, title, type, presets, looks, bounds, size) => (group, label, note, tile, script = null) => tiledPanel({
  prefix, title, type, presets, looks, group, label, note, size, tileW: 236, columns: 4, above: 24, script,
  tile: (c, entry, i) => {
    Object.assign(c._children.Behavior, bounds[i % bounds.length]);
    Object.assign(c._children.Spinner, tile(entry));
  },
});
const numberPanel = spinnerPanel('number', 'Number', 'Number', NUMBER_PRESETS, NUMBER_LOOKS, NUMBER_BOUNDS, [132, 38]);
const rangePanel = spinnerPanel('range', 'Range', 'Range', RANGE_PRESETS, RANGE_LOOKS, RANGE_BOUNDS, [200, 40]);
/** Counted by a Demo everywhere but Attention: a spinner moves only as it is stepped. */
const spinnerCounts = (entry, group) => {
  if (group === 'demo') return { demo: entry.slug };
  if (group === 'attention' || entry.slug === 'bar') return { demo: group === 'attention' ? 'off' : 'wander' };
  return { demo: 'count' };
};
const spinnerPanels = (prefix, make, what) => [
  [`${prefix}-attention`, () => make('attention', 'Attention', `the whole ${what}. Look here plays from a script; Beat pulse waits for the transport: press Play.`, (e) => spinnerCounts(e, 'attention'), lookHereScript(what))],
  [`${prefix}-count`, () => make('count', 'Count', 'the field as the value changes. Each is counted by a Demo in Preview; nothing is sent.', (e) => spinnerCounts(e, 'count'))],
  [`${prefix}-step`, () => make('step', 'Step', 'a step taken, and where the value sits. Each is counted by a Demo; press − or + yourself.', (e) => spinnerCounts(e, 'step'))],
  [`${prefix}-demo`, () => make('demo', 'Demo', 'the value moved in Preview, never sent, never in a plug-in. Press it to take over.', (e) => spinnerCounts(e, 'demo'))],
];

export const NUMBER_PANELS = spinnerPanels('number', numberPanel, 'number');
export const RANGE_PANELS = spinnerPanels('range', rangePanel, 'range');

// --- The Progress bar (docs/design/component-presets.md, The Progress bar) -------------------------------
// Four panels, four tiles to a row, each tile a bar laid across. A bar moves only as something gets on:
// every tile but Attention's is filled by a Demo (a test signal, Preview only, never in a plug-in).
const PROGRESS_LOOKS = {
  attention: { set: 'graphite-studio', bg: 'FF16181B', ink: 'FFE8EAED', how: 'FF5AB4FF', what: 'FF9AA3AD' },
  fill: { set: 'neon', bg: 'FF10161F', ink: 'FFEAF7F8', how: 'FFB6FFFA', what: 'FFB9C6CE' },
  // A full track, not a thin row of segments: the percentage and the marks read on it.
  done: { set: 'graphite', bg: 'FF17191C', ink: 'FFE8EAED', how: 'FF7FB8FF', what: 'FF9AA3AD' },
  demo: { set: 'eurorack', bg: 'FF151515', ink: 'FFEDEDED', how: 'FFFFC857', what: 'FFA3A3A3' },
};
const progressPanel = (group, label, note, tile, script = null) => tiledPanel({
  prefix: 'progress', title: 'Progress bar', type: 'ProgressBar', presets: PROGRESS_PRESETS, looks: PROGRESS_LOOKS,
  group, label, note, size: [200, 22], tileW: 236, columns: 4, above: 16, script,
  // Its Original parts: the bar's own fill, which a set drawing it as a device does not have.
  tile: (c, entry) => { c._children.Core.controlForm = 'original'; Object.assign(c._children.Progress, tile(entry)); },
});
/** Filled by a Demo everywhere but Attention: Stages where a mark or the flash wants a clear step. */
const progressFills = (entry, group) => {
  if (group === 'demo') return { demo: entry.slug };
  if (group === 'attention') return { demo: 'off' };
  return { demo: entry.slug === 'marks' ? 'stages' : 'load' };
};

export const PROGRESS_PANELS = [
  ['progress-attention', () => progressPanel('attention', 'Attention', 'the whole bar. Look here plays from a script; Beat pulse waits for the transport: press Play.', (e) => progressFills(e, 'attention'), lookHereScript('bar'))],
  ['progress-fill', () => progressPanel('fill', 'Fill', 'the fill, busy while it goes. Each is filled by a Demo in Preview.', (e) => progressFills(e, 'fill'))],
  ['progress-done', () => progressPanel('done', 'Done', 'how far it has got. Each is filled by a Demo in Preview.', (e) => progressFills(e, 'done'))],
  ['progress-demo', () => progressPanel('demo', 'Demo', 'the bar filled in Preview, as a test signal, never in a plug-in. A value given to it takes over.', (e) => progressFills(e, 'demo'))],
];

// --- The Shape (docs/design/component-presets.md, The Shape) ---------------------------------------------
// Four panels, four tiles to a row, each tile a shape of its own kind and colours: a ring, a hexagon, a
// star, a plate. Each plays by itself; the Morph is the Demo's.
const SHAPE_LOOKS = {
  attention: { set: 'graphite-studio', bg: 'FF16181B', ink: 'FFE8EAED', how: 'FF5AB4FF', what: 'FF9AA3AD' },
  line: { set: 'blueprint', bg: 'FF141A22', ink: 'FFE6EEF6', how: 'FF8EC5FF', what: 'FF9FB0C2' },
  body: { set: 'neon', bg: 'FF10161F', ink: 'FFEAF7F8', how: 'FFB6FFFA', what: 'FFB9C6CE' },
  demo: { set: 'atelier', bg: 'FFE9E4DA', ink: 'FF1F1C18', how: 'FF8A3A12', what: 'FF4A443C' },
};
/** Each tile's shape: its kind, fill and stroke. */
const SHAPE_TILES = [
  { kind: 'ellipse', fillColour: '00000000', strokeColour: 'FF5AB4FF', strokeWidth: 3, fillEnabled: false },
  { kind: 'hexagon', fillColour: '332AC3A6', strokeColour: 'FF2AC3A6', strokeWidth: 2 },
  { kind: 'star', fillColour: 'FFFFC24D', strokeColour: 'FFB8860B', strokeWidth: 1.5 },
  { kind: 'rectangle', cornerRadius: 10, fillColour: '33E5484D', strokeColour: 'FFE5484D', strokeWidth: 2 },
  { kind: 'triangle', fillColour: '33A78BFA', strokeColour: 'FFA78BFA', strokeWidth: 2 },
];
const shapePanel = (group, label, note, script = null) => tiledPanel({
  prefix: 'shape', title: 'Shape', type: 'Shape', presets: SHAPE_PRESETS, looks: SHAPE_LOOKS,
  group, label, note, size: [96, 80], tileW: 236, columns: 4, above: 24, script,
  tile: (c, entry, i) => { Object.assign(c._children.Shape, SHAPE_TILES[i % SHAPE_TILES.length]); },
});

export const SHAPE_PANELS = [
  ['shape-attention', () => shapePanel('attention', 'Attention', 'the whole shape. Look here plays from a script; Beat pulse waits for the transport: press Play.', lookHereScript('shape'))],
  ['shape-line', () => shapePanel('line', 'Line', 'its outline. Draw on plays as the panel opens: start Preview again to see it.')],
  ['shape-body', () => shapePanel('body', 'Body', 'the whole shape, turning, spreading and glowing.')],
  ['shape-demo', () => shapePanel('demo', 'Demo', 'other kinds in turn, in Preview only, never in a plug-in. Changing the shape takes over.')],
];

// --- The Tab container (docs/design/component-presets.md, The Tab container) ----------------------------
// Four panels, each tile a container with three pages of its own: two knobs, three sliders, two buttons, so
// a page change is seen. All but Attention's are paged by a Demo in Preview (drawn, never sent, never in a
// plug-in), which a hand on a tab takes over. Nothing on a page is bound, so a hand on it sends nothing.
const TAB_LOOKS = {
  attention: { set: 'rackmount', bg: 'FF1C1E22', ink: 'FFF0F1F3', how: 'FFFFB454', what: 'FFAFB4BB' },
  strip: { set: 'eurorack', bg: 'FF1A1A1C', ink: 'FFF2F2EE', how: 'FF7FD4FF', what: 'FFB5B5B0' },
  page: { set: 'studio-white', bg: 'FFE9E9E6', ink: 'FF1E1F22', how: 'FF0A56A8', what: 'FF4A4D52' },
  demo: { set: 'flightdeck', bg: 'FF10161C', ink: 'FFEAF0F5', how: 'FF7CE0A3', what: 'FFAAB6C0' },
};
const TAB_PAGES = [{ id: 'osc', label: 'OSC' }, { id: 'filter', label: 'FILTER' }, { id: 'amp', label: 'AMP' }];
/** A tile's pages and what is on them: knobs, sliders, buttons, a page each. */
function tabPagesOf(f, tc, name, demo) {
  Object.assign(tc._children.TabContainer, { pages: TAB_PAGES.map((page) => ({ ...page })), pageIndex: 0, stripSize: 24, demo });
  const on = (pageId, child) => f.nest(tc, child, { tabPageId: pageId });
  [0.3, 0.7].forEach((v, k) => {
    const knob = on('osc', f.add('Knob', `${name}Osc${k + 1}`, 44 + k * 84, 20, 52, 52));
    knob._children.Behavior = { ...(knob._children.Behavior ?? {}), value: v };
  });
  [0.25, 0.6, 0.85].forEach((v, k) => {
    const slider = on('filter', f.add('Slider', `${name}Filter${k + 1}`, 52 + k * 46, 12, 22, 76));
    slider._children.Behavior = { ...(slider._children.Behavior ?? {}), value: v };
  });
  ['Mono', 'Glide'].forEach((words, k) => {
    const button = on('amp', f.add('Button', `${name}Amp${k + 1}`, 30 + k * 84, 34, 72, 28));
    if (button._children.Text) button._children.Text.content = words;
  });
}
const tabPanel = (group, label, note, script = null) => tiledPanel({
  prefix: 'tab-container', title: 'Tab container', type: 'TabContainer', presets: TAB_PRESETS, looks: TAB_LOOKS,
  group, label, note, size: [236, 128], tileW: 262, columns: 4, above: 16, script,
  tile: (c, entry, i, f) => { tabPagesOf(f, c, pascal(entry.slug), group === 'attention' ? 'off' : 'tour'); },
});

export const TAB_PANELS = [
  ['tab-container-attention', () => tabPanel('attention', 'Attention', 'the whole container. Look here plays from a script; Beat pulse waits for the transport: press Play.', lookHereScript('container'))],
  ['tab-container-strip', () => tabPanel('strip', 'Strip', 'the tabs as the page changes. Each is paged by a Demo in Preview; click a tab to take over.')],
  ['tab-container-page', () => tabPanel('page', 'Page', 'the page as it changes. Each is paged by a Demo in Preview; click a tab to take over.')],
  ['tab-container-demo', () => tabPanel('demo', 'Demo', 'the pages in turn, drawn in Preview only, never sent, never in a plug-in. Click a tab to take over.')],
];

// --- The Scroll area (docs/design/component-presets.md, The Scroll area) --------------------------------
// Four panels, four tiles to a row, each tile a scroll area holding a list of patch names longer than it is
// tall. Content's and Bar's (but Hint, which is there until it is first scrolled) are browsed by a Demo in
// Preview (drawn, never sent, never in a plug-in); the wheel over one takes over. Nothing in them is bound.
const SCROLL_LOOKS = {
  attention: { set: 'cassette-deck', bg: 'FF2C2F35', ink: 'FFF4F2EE', how: 'FFE7B07A', what: 'FFCDD0D4' },
  content: { set: 'broadcast', bg: 'FF16191E', ink: 'FFEFF2F6', how: 'FF80D4FF', what: 'FFB2BAC4' },
  bar: { set: 'heritage', bg: 'FF231E19', ink: 'FFF6EEE2', how: 'FFE9B56B', what: 'FFC9BFB0' },
  demo: { set: 'phosphor', bg: 'FF0B120D', ink: 'FFE8F5EA', how: 'FF8DF0A6', what: 'FFA9BDAE' },
};
const PATCHES = ['Glass Pad', 'Analog Brass', 'Sub Bass', 'Bell Tree', 'Wide Strings', 'Acid Line', 'Soft Keys', 'Noise Sweep', 'Pluck Arp', 'Dark Drone', 'Tape Choir', 'Hollow Flute'];
/** A tile's list: a row per patch, numbered, longer than the area is tall. */
function scrollListOf(f, area, name, demo, ink) {
  Object.assign(area._children.ScrollArea, { direction: 'vertical', scrollbarSize: 8, demo });
  PATCHES.forEach((patch, k) => {
    const row = f.label(`${name}Row${k + 1}`, `${String(k + 1).padStart(2, '0')}  ${patch}`, 6, 6 + k * 26, 196, 22,
      { size: 12, weight: 500, colour: ink, fill: k % 2 ? '14FFFFFF' : '08FFFFFF', radius: 4, align: 'left', family: 'Inter' });
    f.nest(area, row);
  });
}
const scrollPanel = (group, label, note, script = null) => tiledPanel({
  prefix: 'scroll-area', title: 'Scroll area', type: 'ScrollArea', presets: SCROLL_PRESETS, looks: SCROLL_LOOKS,
  group, label, note, size: [220, 132], tileW: 262, columns: 4, above: 16, script,
  tile: (c, entry, i, f) => {
    const demo = group === 'demo' ? entry.slug : group === 'attention' || entry.slug === 'hint' ? 'off' : 'browse';
    scrollListOf(f, c, pascal(entry.slug), demo, SCROLL_LOOKS[group].ink);
  },
});

export const SCROLL_PANELS = [
  ['scroll-area-attention', () => scrollPanel('attention', 'Attention', 'the whole area. Look here plays from a script; Beat pulse waits for the transport: press Play.', lookHereScript('area'))],
  ['scroll-area-content', () => scrollPanel('content', 'Content', 'what it holds as it scrolls. Each is browsed by a Demo in Preview; scroll one with the wheel to take over.')],
  ['scroll-area-bar', () => scrollPanel('bar', 'Bar', 'where it is. Light and Readout are browsed by a Demo in Preview; scroll Hint to see it go.')],
  ['scroll-area-demo', () => scrollPanel('demo', 'Demo', 'the list moved by itself in Preview only, drawn, never sent, never in a plug-in. Scroll to take over.')],
];

// --- The Image (docs/design/component-presets.md, The Image) --------------------------------------------
// Four panels, four tiles to a row, each tile a picture of its own drawn here as SVG (a sunset over a grid,
// peaks under stars, a waveform poster, a circuit, an aurora), so the showcase carries no files. Develop and
// Reveal play as the panel opens: start Preview again to see them. Tilt follows the pointer; Look around's
// hand does it by itself in Preview.
const IMAGE_LOOKS = {
  attention: { set: 'gemstone', bg: 'FF1A1424', ink: 'FFF6F0FA', how: 'FFE7A6FF', what: 'FFC6BCD0' },
  picture: { set: 'pinstripe', bg: 'FF1D2026', ink: 'FFF1F3F6', how: 'FFFFC46B', what: 'FFB7BDC6' },
  light: { set: 'chronograph', bg: 'FF14181C', ink: 'FFF0F3F5', how: 'FF7FE3D2', what: 'FFAEB7BE' },
  demo: { set: 'flightdeck', bg: 'FF0E141A', ink: 'FFEAF0F5', how: 'FF8CC8FF', what: 'FFAAB6C0' },
};
const W_ = 240;
const H_ = 150;
const stops = (id, list, x2 = 0, y2 = 1) => `<linearGradient id="${id}" x1="0" y1="0" x2="${x2}" y2="${y2}">${list.map(([o, c]) => `<stop offset="${o}" stop-color="${c}"/>`).join('')}</linearGradient>`;
const IMAGE_PICTURES = [
  // A sunset over a grid.
  svg(`<defs>${stops('s', [[0, '#1b0b3a'], [0.55, '#b4246e'], [1, '#ff9a3c']])}${stops('g', [[0, '#2a0f4a'], [1, '#0b0520']])}</defs>
<rect width="${W_}" height="${H_}" fill="url(#s)"/><circle cx="120" cy="88" r="38" fill="#ffd35c"/>
${[0, 1, 2, 3, 4].map((k) => `<rect x="70" y="${74 + k * 7}" width="100" height="${2 + k * 0.6}" fill="#b4246e"/>`).join('')}
<rect y="96" width="${W_}" height="54" fill="url(#g)"/>
${Array.from({ length: 9 }, (_, k) => `<line x1="${120 + (k - 4) * 12}" y1="96" x2="${120 + (k - 4) * 60}" y2="150" stroke="#ff4fd8" stroke-width="1"/>`).join('')}
${[0, 1, 2, 3, 4].map((k) => `<line x1="0" y1="${98 + k * k * 2.4}" x2="${W_}" y2="${98 + k * k * 2.4}" stroke="#ff4fd8" stroke-width="1"/>`).join('')}`, W_, H_),
  // Peaks under stars.
  svg(`<defs>${stops('n', [[0, '#071229'], [0.45, '#2c4a7c'], [1, '#5577aa']])}</defs><rect width="${W_}" height="${H_}" fill="url(#n)"/>
${Array.from({ length: 34 }, (_, k) => `<circle cx="${(k * 53) % W_}" cy="${(k * 29) % 80}" r="${k % 5 ? 0.8 : 1.4}" fill="#fff" opacity="${0.4 + (k % 3) * 0.2}"/>`).join('')}
<circle cx="188" cy="30" r="13" fill="#f4f1de"/>
<path d="M0 150 L0 104 L40 70 L70 96 L108 52 L150 98 L182 78 L240 112 L240 150 Z" fill="#0c1527"/>
<path d="M108 52 L120 64 L112 64 L100 72 Z" fill="#e8eef7"/><path d="M40 70 L50 79 L36 81 Z" fill="#e8eef7"/>
<path d="M0 150 L0 126 L58 108 L104 128 L160 112 L240 132 L240 150 Z" fill="#060b16"/>`, W_, H_),
  // A waveform poster.
  svg(`<rect width="${W_}" height="${H_}" fill="#f1e9da"/><rect x="10" y="10" width="220" height="130" fill="none" stroke="#1d1d1d" stroke-width="2"/>
${Array.from({ length: 46 }, (_, k) => { const h = 8 + Math.abs(Math.sin(k * 0.47) * Math.cos(k * 0.13)) * 54; return `<rect x="${22 + k * 4.4}" y="${75 - h / 2}" width="2.6" height="${h}" fill="${k % 9 === 4 ? '#e4572e' : '#1d1d1d'}"/>`; }).join('')}
<rect x="22" y="118" width="60" height="6" fill="#e4572e"/>`, W_, H_),
  // A circuit.
  svg(`<rect width="${W_}" height="${H_}" fill="#0f3d2e"/>
${Array.from({ length: 10 }, (_, k) => `<path d="M${10 + k * 23} 0 V${30 + (k % 4) * 18} H${30 + k * 21} V150" fill="none" stroke="#c9a54b" stroke-width="2"/><circle cx="${30 + k * 21}" cy="${30 + (k % 4) * 18}" r="3.4" fill="#e7cf8a"/>`).join('')}
<rect x="88" y="52" width="64" height="46" rx="3" fill="#161616"/>${Array.from({ length: 7 }, (_, k) => `<rect x="${92 + k * 8.6}" y="47" width="3" height="6" fill="#bfbfbf"/><rect x="${92 + k * 8.6}" y="97" width="3" height="6" fill="#bfbfbf"/>`).join('')}`, W_, H_),
  // An aurora.
  svg(`<defs>${stops('a', [[0, '#020812'], [1, '#0b2236']])}${stops('b', [[0, '#3cffb4'], [0.5, '#2fd0ff'], [1, '#8a5cff']], 1, 0)}</defs>
<rect width="${W_}" height="${H_}" fill="url(#a)"/>
${[0, 1, 2].map((k) => `<path d="M-10 ${70 + k * 9} C 50 ${20 + k * 14} 110 ${100 - k * 8} 160 ${46 + k * 10} S 230 ${30 + k * 9} 250 ${54 + k * 6}" fill="none" stroke="url(#b)" stroke-width="${16 - k * 4}" opacity="${0.55 - k * 0.12}"/>`).join('')}
<path d="M0 150 L0 122 L30 114 L54 124 L90 110 L130 122 L170 108 L210 120 L240 112 L240 150 Z" fill="#03070c"/>`, W_, H_),
];
const imagePanel = (group, label, note, script = null) => tiledPanel({
  prefix: 'image', title: 'Image', type: 'Image', presets: IMAGE_PRESETS, looks: IMAGE_LOOKS,
  group, label, note, size: [W_, H_], tileW: 262, columns: 4, above: 16, script,
  tile: (c, entry, i) => {
    picture(c, IMAGE_PICTURES[i % IMAGE_PICTURES.length], 'cover');
    const corners = c._children.Background._children.Corners;
    c._children.Background._children.Corners = { ...(corners ?? {}), radius: 8 };
  },
});

export const IMAGE_PANELS = [
  ['image-attention', () => imagePanel('attention', 'Attention', 'the whole picture. Look here plays from a script; Beat pulse waits for the transport: press Play.', lookHereScript('picture'))],
  ['image-picture', () => imagePanel('picture', 'Picture', 'the picture itself. Develop and Reveal play as the panel opens: start Preview again to see them.')],
  ['image-light', () => imagePanel('light', 'Light', 'light on it. Move the pointer over Tilt to tilt it toward you.')],
  ['image-demo', () => imagePanel('demo', 'Demo', 'a hand going round, in Preview only, never in a plug-in. Move the pointer over it to take over.')],
];

// --- The Group and the Container (docs/design/component-presets.md, The Group and the Container) ----------
// Four panels, four tiles to a row, each tile a section of a synth: a Group titled as one (OSC, FILTER, AMP,
// LFO, FX) holding three knobs and a button, or, on Frame's, a Container holding the same. Nothing inside is
// bound, so a hand on it sends nothing. Brackets and Cascade play as the panel opens: start Preview again.
const FRAME_LOOKS = {
  attention: { set: 'valve-console', bg: 'FF231C16', ink: 'FFF6EEE4', how: 'FFF0B060', what: 'FFC9BEB0', accent: 'FFF0B060' },
  frame: { set: 'compact-rack', bg: 'FF17191C', ink: 'FFEEF0F2', how: 'FF6FD0FF', what: 'FFB0B6BD', accent: 'FF6FD0FF' },
  inside: { set: 'hi-fi', bg: 'FF1B1B1E', ink: 'FFF2F2F2', how: 'FFFFB56B', what: 'FFBDBDC2', accent: 'FFFFB56B' },
  demo: { set: 'laboratory', bg: 'FFE8EBEE', ink: 'FF1C2026', how: 'FF08466E', what: 'FF353A42', accent: 'FF5CD3FF' },
};
const FRAME_TITLES = ['OSC', 'FILTER', 'AMP', 'LFO', 'FX'];
/** A tile's section: a title (a Group's), three knobs and a button, nothing bound. */
function frameContentsOf(f, frame, name, i, accent) {
  // The light, the brackets, the glow and the ring in an accent of the look's own: some sets' are too quiet.
  frame._children.Frame.accentColour = accent;
  if (frame._children.Text) {
    frame._children.Text.content = FRAME_TITLES[i % FRAME_TITLES.length];
    // The title along the top, over the knobs, as a section's name is.
    const words = frame._children.Text._children;
    words.Position = { ...words.Position, justification: 'top' };
  }
  const top = frame._children.Core.controlType === 'Group' ? 30 : 14;
  [0.25, 0.55, 0.8].forEach((v, k) => {
    const knob = f.add('Knob', `${name}Knob${k + 1}`, 22 + k * 64, top, 46, 46);
    knob._children.Behavior = { ...(knob._children.Behavior ?? {}), value: v };
    f.nest(frame, knob);
  });
  const button = f.add('Button', `${name}Button`, 22, top + 58, 174, 24);
  if (button._children.Text) button._children.Text.content = 'Sync';
  f.nest(frame, button);
}
const framePanel = (group, label, note, script = null) => tiledPanel({
  prefix: 'group', title: group === 'frame' ? 'Container' : 'Group', type: group === 'frame' ? 'Container' : 'Group', presets: FRAME_PRESETS, looks: FRAME_LOOKS,
  group, label, note, size: [220, 130], tileW: 262, columns: 4, above: 16, script,
  tile: (c, entry, i, f) => {
    frameContentsOf(f, c, pascal(entry.slug), i, FRAME_LOOKS[group].accent);
  },
});

export const FRAME_PANELS = [
  ['group-attention', () => framePanel('attention', 'Attention', 'the whole section. Look here plays from a script; Beat pulse waits for the transport: press Play.', lookHereScript('group'))],
  ['group-frame', () => framePanel('frame', 'Frame', 'its edge. Brackets are drawn in as the panel opens: start Preview again to see them.')],
  ['group-inside', () => framePanel('inside', 'Inside', 'what it holds. Turn a knob in Lit; Cascade plays as the panel opens: start Preview again.')],
  ['group-demo', () => framePanel('demo', 'Demo', 'a light from control to control, in Preview only, never in a plug-in. Turn a knob to take over.')],
];

// --- The Menu Bar (docs/design/component-presets.md, The Menu Bar) ----------------------------------------
// Three panels, four tiles to a row, each tile a synth's bar: Patch, MIDI, View, Help, each with a menu of
// rows that run nothing, so a hand on it sends nothing. Title's and Demo's are lit in turn by a Demo in
// Preview (drawn, never opened, never in a plug-in), which a hand on the bar takes over.
const MENU_BAR_LOOKS = {
  attention: { set: 'atelier', bg: 'FFF0EFEA', ink: 'FF1E1E1C', how: 'FF8A4B12', what: 'FF45443F' },
  title: { set: 'blueprint', bg: 'FF0F1B2D', ink: 'FFEAF2FB', how: 'FF8FD3FF', what: 'FFB4C3D6' },
  demo: { set: 'neon', bg: 'FF0B0E13', ink: 'FFEFF7F7', how: 'FF6EF2E8', what: 'FFA9B9BD' },
};
/** A synth's bar: four titles, three with a menu of rows that run nothing. */
function synthBarRows() {
  const row = (fields) => ({ hint: '', shortcut: '', icon: '', iconName: '', action: 'none', target: '', value: '', run: '', enabled: true, danger: false, parent: '', ...fields });
  return [
    row({ id: 'patch', label: 'Patch' }),
    row({ id: 'init', label: 'Init patch', parent: 'patch' }),
    row({ id: 'save', label: 'Save', parent: 'patch' }),
    { id: 'sep1', separator: true, parent: 'patch' },
    row({ id: 'compare', label: 'Compare', parent: 'patch' }),
    row({ id: 'midi', label: 'MIDI' }),
    row({ id: 'learn', label: 'Learn', parent: 'midi' }),
    row({ id: 'channel', label: 'Channel 1', parent: 'midi' }),
    row({ id: 'view', label: 'View' }),
    row({ id: 'large', label: 'Larger', parent: 'view' }),
    row({ id: 'small', label: 'Smaller', parent: 'view' }),
    row({ id: 'help', label: 'Help' }),
  ];
}
const menuBarPanel = (group, label, note, script = null) => tiledPanel({
  prefix: 'menu-bar', title: 'Menu Bar', type: 'MenuBar', presets: MENU_BAR_PRESETS, looks: MENU_BAR_LOOKS,
  group, label, note, size: [236, 28], tileW: 262, columns: 4, above: 16, script,
  tile: (c) => { Object.assign(c._children.MenuBar, { rows: synthBarRows(), demo: group === 'attention' ? 'off' : 'tour' }); },
});

export const MENU_BAR_PANELS = [
  ['menu-bar-attention', () => menuBarPanel('attention', 'Attention', 'the whole bar. Look here plays from a script; Beat pulse waits for the transport: press Play.', lookHereScript('bar'))],
  ['menu-bar-title', () => menuBarPanel('title', 'Title', 'the titles. Each is lit in turn by a Demo in Preview; point at a title, or open one, to take over.')],
  ['menu-bar-demo', () => menuBarPanel('demo', 'Demo', 'the titles lit in turn, drawn in Preview only, never opened, never in a plug-in. Point at it to take over.')],
];

// --- The Curve Display (docs/design/component-presets.md, The Curve Display) -----------------------------
// Seven panels, four tiles to a row. A display draws one of three things, so each tile is set to draw
// what its preset shows: a filter, an equaliser or a waveform. What plays as the curve moves is moved by a
// Demo in Preview (drawn, never sent, never in a plug-in); the Dot panel waits for a hand; two scripts
// change what a Demo does not (a filter's type for Morph and Ghost, a waveform's level for Level breath).
const CURVE_LOOKS = {
  attention: { set: 'atelier', bg: 'FFF0EFEA', ink: 'FF1E1E1C', how: 'FF8A4B12', what: 'FF45443F' },
  curve: { set: 'blueprint', bg: 'FF0F1B2D', ink: 'FFEAF2FB', how: 'FF8FD3FF', what: 'FFB4C3D6' },
  dot: { set: 'chrome', bg: 'FF141B24', ink: 'FFEEF4FA', how: 'FF7FD6FF', what: 'FFBFC9D3' },
  filter: { set: 'aerospace', bg: 'FF12161B', ink: 'FFF1F3F5', how: 'FFFFA466', what: 'FFC2C8CE' },
  eq: { set: 'receiver', bg: 'FF151A24', ink: 'FFEEF2F7', how: 'FF9CC8FF', what: 'FFC0C7D1' },
  wave: { set: 'phosphor', bg: 'FF101410', ink: 'FFE9F5EC', how: 'FF6CFF9A', what: 'FFBCC9BF' },
  demo: { set: 'neon', bg: 'FF0B0E13', ink: 'FFEFF7F7', how: 'FF6EF2E8', what: 'FFA9B9BD' },
};
/** What each tile draws, and the Demo that moves it: by its group, and for a few by the preset itself. */
const CURVE_TILES = {
  attention: () => ({ mode: 'filter' }),
  curve: (slug) => (slug === 'line-glow' ? { mode: 'filter', demo: 'sweep' } : { mode: 'filter' }),
  dot: (slug) => (slug === 'grow-under-hand' ? { mode: 'eq' } : slug === 'drag-readout' ? { mode: 'wave', waveShape: 'pulse' } : { mode: 'filter' }),
  filter: () => ({ mode: 'filter', demo: 'sweep' }),
  eq: () => ({ mode: 'eq', demo: 'tour' }),
  wave: (slug) => ({ mode: 'wave', waveShape: slug === 'scan-dot' ? 'triangle' : slug === 'level-breath' ? 'saw' : 'sine' }),
  demo: (slug) => ({ mode: slug === 'sweep' ? 'filter' : slug === 'band-tour' ? 'eq' : 'wave' }),
};
const curvePanel = (group, label, note, script = null) => tiledPanel({
  prefix: 'curve-display', title: 'Curve Display', type: 'CurveDisplay', presets: CURVE_PRESETS, looks: CURVE_LOOKS,
  group, label, note, size: [226, 120], tileW: 262, columns: 4, above: 16, script,
  tile: (c, entry) => { Object.assign(c._children.Curve, CURVE_TILES[group](entry.slug)); },
});

export const CURVE_PANELS = [
  ['curve-display-attention', () => curvePanel('attention', 'Attention', 'the whole display. Look here plays from a script; Beat pulse waits for the transport: press Play.', lookHereScript('display'))],
  ['curve-display-curve', () => curvePanel('curve', 'Curve', 'the curve itself. Draw on plays as the panel opens: stop and start Preview to see it again. A script changes two filters\' type.', {
    name: 'Reshape', source: `// Changes the Morph and Ghost filters' type now and then, as a selector would:
// ce.components.curvedisplay.type(control, type).
const types = ['highpass', 'bandpass', 'notch', 'lowpass'];
let turn = 0;
function reshape() {
  for (const name of ['Morph', 'Ghost']) ce.components.curvedisplay.type(name, types[turn % types.length]);
  turn += 1;
  after(1800, reshape);
}
after(1500, reshape);
` })],
  ['curve-display-dot', () => curvePanel('dot', 'Dot', 'under the hand: point at a dot, take it, and drag it. An equaliser, two filters and a waveform.')],
  ['curve-display-filter', () => curvePanel('filter', 'Filter', 'what a filter\'s curve says. Each is swept by a Demo in Preview; drag the dot to take over.')],
  ['curve-display-eq', () => curvePanel('eq', 'EQ', 'an equaliser\'s bands. Each is toured by a Demo in Preview; drag a band to take over.')],
  ['curve-display-wave', () => curvePanel('wave', 'Wave', 'a waveform that runs. A script changes the level of the last.', {
    name: 'Level', source: `// Changes the Level breath waveform's level now and then, as an oscillator's level knob would:
// ce.components.curvedisplay.waveLevel(control, level).
const levels = [1, 0.55, 0.8, 0.35];
let turn = 0;
function level() {
  ce.components.curvedisplay.waveLevel('LevelBreath', levels[turn % levels.length]);
  turn += 1;
  after(1400, level);
}
after(1200, level);
` })],
  ['curve-display-demo', () => curvePanel('demo', 'Demo', 'what it draws moved by itself, in Preview only: never sent, never in a plug-in, moving no control. Drag a dot to take over.')],
];
