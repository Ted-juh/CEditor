/**
 * animationPresetLibrary.js — where animation presets live, and the commands on them (the Animation
 * Designer's step 4; the model is utils/animationPresetModel.js).
 *
 * Three places, as the design has it:
 *
 *   - Built-in: the code presets in utils/animationPresets.js. Applied as they always were (a copy,
 *     with the state change they need); "Save as preset" on the result makes one of your own.
 *     And each component's presets (utils/knobPresets.js, the Knob's; utils/sliderPresets.js, the
 *     Slider's), which are data like yours:
 *     listed under their component, applied linked, carried by the panel that uses one. They are
 *     everyone's, so a panel that carries one never offers to add it to your library.
 *   - Mine: your library, in this machine's storage (localStorage, as control sets, card presets and
 *     saved scripts are — app settings drop keys they do not know). Survives every panel.
 *   - This panel: `panel.animationPresets`, written into the document as soon as a preset is used
 *     there, because a linked animation follows the panel's copy. That is how a panel carries the
 *     presets it uses to another machine and into the plug-in, and why deleting one from your library
 *     leaves every panel that uses it its own copy.
 *
 * A panel's copy wins over the library's of the same id, as card presets' does: it is what the
 * panel's animations were made from. Nothing here adds another person's presets to your library
 * behind your back; `adoptPanelPresets` is the "keep these" step, offered, not taken.
 *
 * Every command that changes the panel is one undo step. A library write is not in the document's
 * history, as a control set library write is not.
 */
import { derived, get, writable } from 'svelte/store';
import { activePanel, panels, updatePanel } from './panels.js';
import { applyControlPatch, applyControlPatchesById } from './controls.js';
import { activeControlSet, controlSetSources } from './controlSets.js';
import { resolveControlForSet } from '../models/controlSetFamilies.js';
import { beginHistoryTransaction, commitHistoryTransaction } from './history.js';
import { flatControls } from '../utils/containment.js';
import { readStoredJson, writeStoredJson } from '../utils/localStorageState.js';
import { KNOB_PRESETS, KNOB_PRESET_GROUPS } from '../utils/knobPresets.js';
import { SLIDER_PRESETS, SLIDER_PRESET_GROUPS } from '../utils/sliderPresets.js';
import { BUTTON_PRESETS, BUTTON_PRESET_GROUPS } from '../utils/buttonPresets.js';
import { CHOICE_PRESETS, CHOICE_PRESET_GROUPS } from '../utils/choicePresets.js';
import { METER_PRESET_GROUPS, METER_PRESETS } from '../utils/meterPresets.js';
import { LCD_PRESET_GROUPS, LCD_PRESETS } from '../utils/lcdPresets.js';
import { KEYBOARD_PRESET_GROUPS, KEYBOARD_PRESETS } from '../utils/keyboardPresets.js';
import { PIXEL_PRESET_GROUPS, PIXEL_PRESETS } from '../utils/pixelPresets.js';
import { ENVELOPE_PRESET_GROUPS, ENVELOPE_PRESETS } from '../utils/envelopePresets.js';
import { JOYSTICK_PRESET_GROUPS, JOYSTICK_PRESETS } from '../utils/joystickPresets.js';
import { STEP_SEQUENCER_PRESET_GROUPS, STEP_SEQUENCER_PRESETS } from '../utils/stepSequencerPresets.js';
import { WHEEL_PRESET_GROUPS, WHEEL_PRESETS } from '../utils/wheelPresets.js';
import { DRUM_PAD_PRESET_GROUPS, DRUM_PAD_PRESETS } from '../utils/drumPadPresets.js';
import { CROSSFADER_PRESET_GROUPS, CROSSFADER_PRESETS } from '../utils/crossfaderPresets.js';
import { CHORD_ARP_PRESET_GROUPS, CHORD_ARP_PRESETS } from '../utils/chordArpPresets.js';
import { NOTE_RIBBON_PRESET_GROUPS, NOTE_RIBBON_PRESETS } from '../utils/noteRibbonPresets.js';
import { TRANSPORT_PRESET_GROUPS, TRANSPORT_PRESETS } from '../utils/transportPresets.js';
import { MATRIX_PRESET_GROUPS, MATRIX_PRESETS } from '../utils/matrixPresets.js';
import { LOOPER_PRESET_GROUPS, LOOPER_PRESETS } from '../utils/looperPresets.js';
import { MACRO_PRESET_GROUPS, MACRO_PRESETS } from '../utils/macroPresets.js';
import { TURING_PRESET_GROUPS, TURING_PRESETS } from '../utils/turingPresets.js';
import { RECORDER_PRESET_GROUPS, RECORDER_PRESETS } from '../utils/recorderPresets.js';
import { ORBIT_PRESET_GROUPS, ORBIT_PRESETS } from '../utils/orbitPresets.js';
import { KINETIC_PRESET_GROUPS, KINETIC_PRESETS } from '../utils/kineticPresets.js';
import { CONSTELLATION_PRESET_GROUPS, CONSTELLATION_PRESETS } from '../utils/constellationPresets.js';
import { TIMBRE_PRESET_GROUPS, TIMBRE_PRESETS } from '../utils/timbrePresets.js';
import { ROUTER_PRESET_GROUPS, ROUTER_PRESETS } from '../utils/routerPresets.js';
import { PHRASE_PRESET_GROUPS, PHRASE_PRESETS } from '../utils/phrasePresets.js';
import { SETLIST_PRESET_GROUPS, SETLIST_PRESETS } from '../utils/setlistPresets.js';
import { HARMONISER_PRESET_GROUPS, HARMONISER_PRESETS } from '../utils/harmoniserPresets.js';
import { SPLIT_ZONE_PRESET_GROUPS, SPLIT_ZONE_PRESETS } from '../utils/splitZonePresets.js';
import { CONSTRAINT_PRESET_GROUPS, CONSTRAINT_PRESETS } from '../utils/constraintPresets.js';
import { NUMPAD_PRESET_GROUPS, NUMPAD_PRESETS } from '../utils/numpadPresets.js';
import { PANIC_PRESET_GROUPS, PANIC_PRESETS } from '../utils/panicPresets.js';
import { STRIP_PRESET_GROUPS, STRIP_PRESETS } from '../utils/stripPresets.js';
import { LABEL_PRESET_GROUPS, LABEL_PRESETS } from '../utils/labelPresets.js';
import { COMBOBOX_PRESET_GROUPS, COMBOBOX_PRESETS } from '../utils/comboboxPresets.js';
import { LISTBOX_PRESET_GROUPS, LISTBOX_PRESETS } from '../utils/listboxPresets.js';
import { TEXT_INPUT_PRESET_GROUPS, TEXT_INPUT_PRESETS } from '../utils/textInputPresets.js';
import { NUMBER_PRESET_GROUPS, NUMBER_PRESETS, RANGE_PRESET_GROUPS, RANGE_PRESETS } from '../utils/spinnerPresets.js';
import { PROGRESS_PRESET_GROUPS, PROGRESS_PRESETS } from '../utils/progressPresets.js';
import { SHAPE_PRESET_GROUPS, SHAPE_PRESETS } from '../utils/shapePresets.js';
import { TAB_PRESET_GROUPS, TAB_PRESETS } from '../utils/tabPresets.js';
import { SCROLL_PRESET_GROUPS, SCROLL_PRESETS } from '../utils/scrollPresets.js';
import { IMAGE_PRESET_GROUPS, IMAGE_PRESETS } from '../utils/imagePresets.js';
import { FRAME_PRESET_GROUPS, FRAME_PRESETS } from '../utils/framePresets.js';
import { MENU_BAR_PRESET_GROUPS, MENU_BAR_PRESETS } from '../utils/menuBarPresets.js';
import { CURVE_PRESET_GROUPS, CURVE_PRESETS } from '../utils/curvePresets.js';
import {
  LINK_KEY,
  PRESET_FORMAT,
  PRESET_FORMAT_VERSION,
  newPresetId,
  applyPresetPatch,
  buildPreset,
  clearOverrides,
  cleanPreset,
  detachNode,
  followedAnimation,
  followersUpdate,
  presetLink,
  presetWithAnimation,
  presetsInUse,
  readPresetFile,
  revertOverride,
} from '../utils/animationPresetModel.js';
import {
  detachSettingsPatch, followNewSettingsPatch, presetWithSettings, removeSettingsPatch, revertSettingsPatch,
  settingsFollowerCounts, settingsFollowersUpdate, settingsLink, settingsOverrides,
} from '../utils/presetSettings.js';

const STORAGE_KEY = 'ce.animationPresets.v1';

const cleanList = (list) => (Array.isArray(list) ? list.map(cleanPreset).filter(Boolean) : []);

/**
 * The components' built-in presets, as the library lists them: each component, its groups, and in
 * each group its presets with what plays them and what they do. The Knob's are the first, then the
 * Slider's, the Button's, the Choice group's, the Meter's and the LCD's.
 */
const byGroups = (groups, presets) => groups.map((group) => ({ ...group, entries: presets.filter((entry) => entry.group === group.id) }));
export const COMPONENT_PRESETS = Object.freeze([
  { component: 'Knob', groups: byGroups(KNOB_PRESET_GROUPS, KNOB_PRESETS) },
  { component: 'Slider', groups: byGroups(SLIDER_PRESET_GROUPS, SLIDER_PRESETS) },
  { component: 'Button', groups: byGroups(BUTTON_PRESET_GROUPS, BUTTON_PRESETS) },
  { component: 'Choice group', groups: byGroups(CHOICE_PRESET_GROUPS, CHOICE_PRESETS) },
  { component: 'Meter', groups: byGroups(METER_PRESET_GROUPS, METER_PRESETS) },
  { component: 'LCD', groups: byGroups(LCD_PRESET_GROUPS, LCD_PRESETS) },
  { component: 'Keyboard', groups: byGroups(KEYBOARD_PRESET_GROUPS, KEYBOARD_PRESETS) },
  { component: 'Pixel Display', groups: byGroups(PIXEL_PRESET_GROUPS, PIXEL_PRESETS) },
  { component: 'Envelope', groups: byGroups(ENVELOPE_PRESET_GROUPS, ENVELOPE_PRESETS) },
  { component: 'XY pad', groups: byGroups(JOYSTICK_PRESET_GROUPS, JOYSTICK_PRESETS) },
  { component: 'Step Sequencer', groups: byGroups(STEP_SEQUENCER_PRESET_GROUPS, STEP_SEQUENCER_PRESETS) },
  { component: 'Pitch and mod wheels', groups: byGroups(WHEEL_PRESET_GROUPS, WHEEL_PRESETS) },
  { component: 'Drum Pads', groups: byGroups(DRUM_PAD_PRESET_GROUPS, DRUM_PAD_PRESETS) },
  { component: 'Crossfader', groups: byGroups(CROSSFADER_PRESET_GROUPS, CROSSFADER_PRESETS) },
  { component: 'Chord Pad and Arp', groups: byGroups(CHORD_ARP_PRESET_GROUPS, CHORD_ARP_PRESETS) },
  { component: 'Note Ribbon', groups: byGroups(NOTE_RIBBON_PRESET_GROUPS, NOTE_RIBBON_PRESETS) },
  { component: 'Transport', groups: byGroups(TRANSPORT_PRESET_GROUPS, TRANSPORT_PRESETS) },
  { component: 'Matrix', groups: byGroups(MATRIX_PRESET_GROUPS, MATRIX_PRESETS) },
  { component: 'Looper', groups: byGroups(LOOPER_PRESET_GROUPS, LOOPER_PRESETS) },
  { component: 'Macro', groups: byGroups(MACRO_PRESET_GROUPS, MACRO_PRESETS) },
  { component: 'Turing machine', groups: byGroups(TURING_PRESET_GROUPS, TURING_PRESETS) },
  { component: 'Recorder', groups: byGroups(RECORDER_PRESET_GROUPS, RECORDER_PRESETS) },
  { component: 'Orbit', groups: byGroups(ORBIT_PRESET_GROUPS, ORBIT_PRESETS) },
  { component: 'Kinetic', groups: byGroups(KINETIC_PRESET_GROUPS, KINETIC_PRESETS) },
  { component: 'Constellation', groups: byGroups(CONSTELLATION_PRESET_GROUPS, CONSTELLATION_PRESETS) },
  { component: 'Timbre', groups: byGroups(TIMBRE_PRESET_GROUPS, TIMBRE_PRESETS) },
  { component: 'Router', groups: byGroups(ROUTER_PRESET_GROUPS, ROUTER_PRESETS) },
  { component: 'Phrase', groups: byGroups(PHRASE_PRESET_GROUPS, PHRASE_PRESETS) },
  { component: 'Setlist', groups: byGroups(SETLIST_PRESET_GROUPS, SETLIST_PRESETS) },
  { component: 'Harmoniser', groups: byGroups(HARMONISER_PRESET_GROUPS, HARMONISER_PRESETS) },
  { component: 'SplitZone', groups: byGroups(SPLIT_ZONE_PRESET_GROUPS, SPLIT_ZONE_PRESETS) },
  { component: 'Constraint', groups: byGroups(CONSTRAINT_PRESET_GROUPS, CONSTRAINT_PRESETS) },
  { component: 'Numpad', groups: byGroups(NUMPAD_PRESET_GROUPS, NUMPAD_PRESETS) },
  { component: 'Panic', groups: byGroups(PANIC_PRESET_GROUPS, PANIC_PRESETS) },
  { component: 'Touch strip', groups: byGroups(STRIP_PRESET_GROUPS, STRIP_PRESETS) },
  { component: 'Label', groups: byGroups(LABEL_PRESET_GROUPS, LABEL_PRESETS) },
  { component: 'Combobox', groups: byGroups(COMBOBOX_PRESET_GROUPS, COMBOBOX_PRESETS) },
  { component: 'Listbox', groups: byGroups(LISTBOX_PRESET_GROUPS, LISTBOX_PRESETS) },
  { component: 'Text input', groups: byGroups(TEXT_INPUT_PRESET_GROUPS, TEXT_INPUT_PRESETS) },
  { component: 'Number', groups: byGroups(NUMBER_PRESET_GROUPS, NUMBER_PRESETS) },
  { component: 'Range', groups: byGroups(RANGE_PRESET_GROUPS, RANGE_PRESETS) },
  { component: 'Progress bar', groups: byGroups(PROGRESS_PRESET_GROUPS, PROGRESS_PRESETS) },
  { component: 'Shape', groups: byGroups(SHAPE_PRESET_GROUPS, SHAPE_PRESETS) },
  { component: 'Tab container', groups: byGroups(TAB_PRESET_GROUPS, TAB_PRESETS) },
  { component: 'Scroll area', groups: byGroups(SCROLL_PRESET_GROUPS, SCROLL_PRESETS) },
  { component: 'Image', groups: byGroups(IMAGE_PRESET_GROUPS, IMAGE_PRESETS) },
  { component: 'Group and Container', groups: byGroups(FRAME_PRESET_GROUPS, FRAME_PRESETS) },
  { component: 'Menu Bar', groups: byGroups(MENU_BAR_PRESET_GROUPS, MENU_BAR_PRESETS) },
  { component: 'Curve Display', groups: byGroups(CURVE_PRESET_GROUPS, CURVE_PRESETS) },
]);

// The control types each component's presets are for: the type each entry was made on, and for the
// three whose entries predate that (the Knob's, the Slider's, the Button's) their own types, the Button's
// including the kinds of button no entry names.
const OWN_TYPES = { Knob: ['Knob'], Slider: ['Slider'], Button: ['Button', 'OneShotButton', 'CyclicButton'] };
const COMPONENT_OF_TYPE = new Map(COMPONENT_PRESETS.flatMap(({ component, groups }) => [...new Set([
  ...(OWN_TYPES[component] ?? []),
  ...groups.flatMap((group) => group.entries.map((entry) => entry.type)).filter(Boolean),
])].map((type) => [type, component])));

/** The component whose built-in presets are a control's own ('Tab container' for a TabContainer), or ''. */
export function presetComponentOf(control) {
  return COMPONENT_OF_TYPE.get(String(control?._children?.Core?.controlType ?? '')) ?? '';
}

const BUILT_IN_BY_ID = new Map(COMPONENT_PRESETS.flatMap(({ groups }) => groups.flatMap((group) => group.entries.map((entry) => [entry.id, entry.preset]))));

/** A built-in component preset by id, or null. */
export const builtInPreset = (id) => BUILT_IN_BY_ID.get(id) ?? null;

const BUILT_IN_COMPONENT = new Map(COMPONENT_PRESETS.flatMap(({ component, groups }) => groups.flatMap((group) => group.entries.map((entry) => [entry.id, component]))));

/** A preset's name as the library shows it: a built-in under its component, "Tab container › Slide". */
export function presetTitle(preset) {
  if (!preset) return '';
  const component = BUILT_IN_COMPONENT.get(preset.id);
  return component ? `${component} › ${preset.name}` : preset.name;
}

/** Mine: your library. Persisted; survives every panel. */
export const animationPresetLibrary = writable(cleanList(readStoredJson(STORAGE_KEY, [])));
animationPresetLibrary.subscribe((list) => { writeStoredJson(STORAGE_KEY, list); });

/** This panel: the presets the open panel carries. Read through from the document. */
export const panelAnimationPresets = derived(activePanel, ($panel) => cleanList($panel?.animationPresets));

/** The ids the open panel's animations follow. */
export const panelPresetsInUse = derived(activePanel, ($panel) => presetsInUse(flatControls($panel?.controls ?? [])));

/**
 * The panel's presets your library does not have: what opening a shared panel offers to add. A
 * built-in is not among them: every CONspire has it.
 */
export const presetsToAdopt = derived([panelAnimationPresets, animationPresetLibrary], ([$panel, $mine]) => {
  const known = new Set($mine.map((preset) => preset.id));
  return $panel.filter((preset) => !known.has(preset.id) && !BUILT_IN_BY_ID.has(preset.id));
});

/**
 * The panel a command works on: the one named, as the Animation Designer names its own (it is not the
 * active panel, stores/panels.js resolvePanelSelection), else the open one.
 */
function panelOf(panelId = null) {
  return panelId != null ? get(panels).find((panel) => panel.id === panelId) ?? null : get(activePanel);
}

/** A preset by id: the panel's copy first, then yours, then a built-in. */
export function presetById(id, panelId = null) {
  const carried = panelId != null ? cleanList(panelOf(panelId)?.animationPresets) : get(panelAnimationPresets);
  return carried.find((preset) => preset.id === id)
    ?? get(animationPresetLibrary).find((preset) => preset.id === id)
    ?? builtInPreset(id);
}

function controlsOfPanel(panelId = null) {
  return flatControls(panelOf(panelId)?.controls ?? []);
}

function controlById(id, panelId = null) {
  return controlsOfPanel(panelId).find((control) => control?._children?.Core?.id === id) ?? null;
}

/** Put a preset in the open panel (or the one named), replacing its copy of the same id. Inside a step. */
function carryInPanel(preset, panelId = null) {
  const panel = panelOf(panelId);
  if (!panel || !preset) return;
  const current = Array.isArray(panel.animationPresets) ? panel.animationPresets : [];
  const next = [...current.filter((entry) => entry?.id !== preset.id), preset];
  updatePanel(panel.id, { animationPresets: next });
}

/** Put a preset in your library, replacing your copy of the same id. */
function keepInLibrary(preset) {
  animationPresetLibrary.update((list) => [...list.filter((entry) => entry.id !== preset.id), preset]);
}

function step(label, fn) {
  const transaction = beginHistoryTransaction({ label });
  try {
    return fn();
  } finally {
    commitHistoryTransaction(transaction);
  }
}

/**
 * Save some of a control's animations as a preset. It is carried by this panel, and kept in your
 * library too unless `where` is 'panel'; the animations it was made from follow it from now on.
 * `{ preset }` or `{ reason }`.
 */
export function saveAnimationPreset(controlId, names, { name, category = '', tags = [], colours = 'keep', where = 'mine' } = {}) {
  const control = controlById(controlId);
  const { preset, reason } = buildPreset(control, names, { name, category, tags, colours });
  if (!preset) return { reason };
  step(`Save animation preset ${preset.name}`, () => {
    carryInPanel(preset);
    const patch = {};
    for (const from of Object.keys(preset.animations)) {
      const node = control._children.Animations._children[from];
      patch[`Animations.${from}`] = { ...node, [LINK_KEY]: { id: preset.id, revision: preset.revision, from } };
    }
    applyControlPatch(controlId, patch);
  });
  if (where !== 'panel') keepInLibrary(preset);
  return { preset };
}

/**
 * Put a preset on controls, linked unless `link` is false; it is carried by the panel when linked. On the
 * open panel, or with `panelId` on that one (the Animation Designer's). `{ applied: [{ controlId, names }],
 * refused: [{ controlId, reason }] }`.
 */
export function applyAnimationPreset(controlIds, presetId, { link = true, panelId = null } = {}) {
  const preset = presetById(presetId, panelId);
  const applied = [];
  const refused = [];
  if (!preset) return { applied, refused: controlIds.map((controlId) => ({ controlId, reason: 'That preset is gone.' })) };
  step(`Apply animation preset ${preset.name}`, () => {
    for (const controlId of controlIds) {
      const control = controlById(controlId, panelId);
      // Judged as the control is drawn too: a button's set decides which of a key's parts it shows.
      const drawn = control ? resolveControlForSet(control, get(activeControlSet), get(controlSetSources)) : null;
      const result = applyPresetPatch(control, preset, { link, drawn });
      if (!result.patch) { refused.push({ controlId, reason: result.reason }); continue; }
      if (panelId != null) applyControlPatchesById(new Map([[controlId, result.patch]]), panelId);
      else applyControlPatch(controlId, result.patch);
      // `worn`: the names it was already wearing, unchanged, and is put back in place of.
      applied.push({ controlId, names: result.names, worn: result.worn ?? [] });
    }
    // What follows it, an animation or the settings it set (utils/presetSettings.js), follows the
    // panel's copy: the panel carries it.
    if (link && applied.length && (Object.keys(preset.animations ?? {}).length || Object.keys(preset.fields ?? {}).length)) carryInPanel(preset, panelId);
  });
  return { applied, refused };
}

/** The preset a control's animation follows, and the animation in it, or nulls. */
export function followedBy(controlId, name) {
  const node = controlById(controlId)?._children?.Animations?._children?.[name];
  const link = presetLink(node);
  const preset = link ? presetById(link.id) : null;
  return { node, link, preset, followed: followedAnimation(node, preset) };
}

function writeAnimation(controlId, name, node, label) {
  step(label, () => applyControlPatch(controlId, { [`Animations.${name}`]: node }));
}

/** Put one overridden setting back to the preset's. */
export function revertAnimationOverride(controlId, name, key) {
  const { node, followed } = followedBy(controlId, name);
  if (!node || !followed) return;
  writeAnimation(controlId, name, revertOverride(node, followed, key), `Revert ${key}`);
}

/** Every setting back to the preset's; still linked. */
export function clearAnimationOverrides(controlId, name) {
  const { node, followed } = followedBy(controlId, name);
  if (!node || !followed) return;
  writeAnimation(controlId, name, clearOverrides(node, followed), 'Clear overrides');
}

/** The animation on its own, following nothing. */
export function detachAnimation(controlId, name) {
  const { node } = followedBy(controlId, name);
  if (!node) return;
  writeAnimation(controlId, name, detachNode(node), 'Detach from preset');
}

// --- Settings a preset set (utils/presetSettings.js) ----------------------------------------------

/**
 * What a control's settings follow: the link, the preset as the panel carries it (else your library's,
 * else a built-in), the settings it holds differently now, and a newer version of the preset to take:
 * the panel's, when this control is behind it (`newer`), or your library's or a built-in's, when the
 * panel is (`source`, which Bring it in takes for everything in the panel that follows it).
 */
export function settingsFollowedBy(controlId, id) {
  const control = controlById(controlId);
  const link = settingsLink(control, id);
  const carried = get(panelAnimationPresets).find((preset) => preset.id === id) ?? null;
  const mine = get(animationPresetLibrary).find((preset) => preset.id === id) ?? null;
  const builtIn = builtInPreset(id);
  const preset = carried ?? mine ?? builtIn;
  // What updatePanelPreset brings in: your library's, else the built-in.
  const source = mine ?? builtIn;
  return {
    control,
    link,
    preset,
    overrides: link ? settingsOverrides(control, link) : [],
    newer: !!(link && preset && preset.revision > link.revision),
    source: carried && source && source.revision > carried.revision ? source : null,
  };
}

function writeSettings(controlId, patch, label) {
  if (!patch || !Object.keys(patch).length) return;
  step(label, () => applyControlPatch(controlId, patch));
}

/** Put one setting back to what the preset set. */
export function revertSettingOverride(controlId, id, path) {
  const { control, link } = settingsFollowedBy(controlId, id);
  if (link) writeSettings(controlId, revertSettingsPatch(control, link, [path]), `Revert ${path}`);
}

/** Every setting back to what the preset set; still linked. */
export function clearSettingsOverrides(controlId, id) {
  const { control, link } = settingsFollowedBy(controlId, id);
  if (link) writeSettings(controlId, revertSettingsPatch(control, link), 'Clear overrides');
}

/** The settings left as they are, following nothing. */
export function detachSettings(controlId, id) {
  const { control, link } = settingsFollowedBy(controlId, id);
  if (link) writeSettings(controlId, detachSettingsPatch(control, id), 'Detach from preset');
}

/**
 * Take the preset's settings off: each the control still holds as the preset set it goes back to the
 * type's default, what the author changed since stays, and the link goes. `{ reset }` or `{ reason }`.
 */
export function removePresetSettings(controlId, id) {
  const { control, link, preset } = settingsFollowedBy(controlId, id);
  if (!link) return { reason: 'This control follows no such preset.' };
  const patch = removeSettingsPatch(control, id);
  writeSettings(controlId, patch, `Remove ${presetTitle(preset) || 'preset'}`);
  return { reset: Object.keys(patch).filter((path) => !path.startsWith('Animations')).length };
}

/** This control brought up to the version of the preset the panel carries. */
export function updateSettingsFollower(controlId, id) {
  const { control, link, preset, newer } = settingsFollowedBy(controlId, id);
  if (link && newer) writeSettings(controlId, followNewSettingsPatch(control, preset), `Update to ${presetTitle(preset)} v${preset.revision}`);
}

/**
 * Apply to preset: this control's settings become the preset's, a version on, and everything in the
 * panel that follows it takes them, but what each has changed itself — one undo step. Your library's
 * copy changes too, where you have one. `{ preset, followers }` or `{ reason }`.
 */
export function applySettingsToPreset(controlId, id) {
  const { control, link, preset } = settingsFollowedBy(controlId, id);
  if (!link || !preset) return { reason: 'These settings follow no preset this panel has.' };
  const next = cleanPreset(presetWithSettings(preset, control));
  if (!next) return { reason: 'The preset could not be written.' };
  let followers = 0;
  step(`Apply to animation preset ${next.name}`, () => {
    carryInPanel(next);
    const settings = settingsFollowersUpdate(controlsOfPanel(), next);
    for (const write of settings) applyControlPatch(write.controlId, write.patch);
    // Its animations, if it has any, are as they were: they only move to the new version.
    const writes = followersUpdate(controlsOfPanel(), preset, next);
    for (const write of writes) applyControlPatch(write.controlId, { [`Animations.${write.name}`]: write.node });
    followers = settings.length + writes.length;
  });
  if (get(animationPresetLibrary).some((entry) => entry.id === next.id)) keepInLibrary(next);
  return { preset: next, followers };
}

/**
 * Apply to preset: this animation's settings become the preset's, and every animation in the panel
 * that follows it takes them, except what each has overridden itself — one undo step. Your library's
 * copy changes too, where you have one. `{ preset, followers }` or `{ reason }`.
 */
export function applyToPreset(controlId, name) {
  const { node, link, preset } = followedBy(controlId, name);
  if (!node || !preset) return { reason: 'This animation follows no preset.' };
  const next = presetWithAnimation(preset, link.from, node);
  if (!next) return { reason: 'The preset could not be written.' };
  let followers = 0;
  step(`Apply to animation preset ${next.name}`, () => {
    carryInPanel(next);
    // This animation is now the preset's version, with nothing of its own.
    const writes = followersUpdate(controlsOfPanel(), preset, next)
      .map((write) => (write.controlId === controlId && write.name === name ? { ...write, node: clearOverrides(node, next.animations[link.from]) } : write));
    for (const write of writes) {
      write.node[LINK_KEY] = { ...write.node[LINK_KEY], revision: next.revision };
      applyControlPatch(write.controlId, { [`Animations.${write.name}`]: write.node });
    }
    // The controls that follow its settings move to the new version too: the same settings.
    for (const write of settingsFollowersUpdate(controlsOfPanel(), next)) applyControlPatch(write.controlId, write.patch);
    followers = writes.length;
  });
  if (get(animationPresetLibrary).some((entry) => entry.id === next.id)) keepInLibrary(next);
  return { preset: next, followers };
}

/**
 * Bring the panel's copy of a preset up to your library's newer version (or a built-in's, when a
 * newer CONspire changed it), and every animation that follows it with it. `{ followers }` or
 * `{ reason }`.
 */
export function updatePanelPreset(id) {
  const mine = get(animationPresetLibrary).find((preset) => preset.id === id) ?? builtInPreset(id);
  const carried = get(panelAnimationPresets).find((preset) => preset.id === id);
  if (!mine || !carried) return { reason: 'There is nothing to bring up to date.' };
  if (mine.revision <= carried.revision) return { reason: 'This panel has the newest version already.' };
  let followers = 0;
  step(`Update animation preset ${mine.name}`, () => {
    carryInPanel(mine);
    const writes = followersUpdate(controlsOfPanel(), carried, mine);
    for (const write of writes) applyControlPatch(write.controlId, { [`Animations.${write.name}`]: write.node });
    const settings = settingsFollowersUpdate(controlsOfPanel(), mine);
    for (const write of settings) applyControlPatch(write.controlId, write.patch);
    followers = writes.length + settings.length;
  });
  return { followers };
}

/** Rename, recategorise or retag a preset wherever it is; the animations that follow it are unchanged. */
export function describePreset(id, { name, category, tags }) {
  const change = (preset) => cleanPreset({ ...preset, name: name ?? preset.name, category: category ?? preset.category, tags: tags ?? preset.tags });
  const carried = get(panelAnimationPresets).find((preset) => preset.id === id);
  if (carried) step('Rename animation preset', () => carryInPanel(change(carried)));
  const mine = get(animationPresetLibrary).find((preset) => preset.id === id);
  if (mine) keepInLibrary(change(mine));
}

/**
 * Keep one animation — a clip of the Animation Designer, say — in your library as an effect of your
 * own, to drop on any control. Nothing follows it: the clip stays as it was. `{ preset }` or
 * `{ reason }`.
 */
export function saveEffectAsPreset(node, { name, category = '' } = {}) {
  const key = String(name ?? '').replace(/[^A-Za-z0-9_]+/g, '') || 'effect';
  const preset = cleanPreset({
    format: PRESET_FORMAT, version: PRESET_FORMAT_VERSION, id: newPresetId(), name, category, tags: [],
    colours: 'keep', revision: 1, animations: { [key]: { ...node, name: key } }, states: {}, fields: {},
  });
  if (!preset) return { reason: 'That effect could not be kept.' };
  keepInLibrary(preset);
  return { preset };
}

/** Take a preset out of your library. Every panel that carries it keeps its copy. */
export function removeFromLibrary(id) {
  animationPresetLibrary.update((list) => list.filter((preset) => preset.id !== id));
}

/**
 * Take a preset out of this panel. Not while anything follows it: detach those first, or the link
 * would name nothing. `{ removed }` or `{ reason }`.
 */
export function removeFromPanel(id) {
  const controls = controlsOfPanel();
  const animations = controls.reduce((count, control) => count
    + Object.values(control?._children?.Animations?._children ?? {}).filter((node) => presetLink(node)?.id === id).length, 0);
  const settings = settingsFollowerCounts(controls).get(id) ?? 0;
  if (animations || settings) {
    const who = [
      ...(animations ? [`${animations} animation${animations > 1 ? 's' : ''}`] : []),
      ...(settings ? [`the settings of ${settings} control${settings > 1 ? 's' : ''}`] : []),
    ].join(' and ');
    const one = animations === 1 && !settings;
    return { reason: `${who} ${one ? 'follows' : 'follow'} it here. Detach ${animations + settings > 1 ? 'them' : 'it'} first.` };
  }
  const panel = get(activePanel);
  if (!panel) return { reason: 'No panel is open.' };
  step('Remove animation preset from panel', () => {
    updatePanel(panel.id, { animationPresets: (panel.animationPresets ?? []).filter((preset) => preset?.id !== id) });
  });
  return { removed: true };
}

/** Add the panel's presets you lack to your library: the "keep these" for a panel you were sent. */
export function adoptPanelPresets() {
  const added = get(presetsToAdopt);
  for (const preset of added) keepInLibrary(preset);
  return added;
}

/**
 * Bring in a .mo-anim file's text: into your library, or only this panel. A preset you already have
 * in the same or a newer version is not replaced. `{ preset, replaced }` or `{ error }`.
 */
export function importPresetText(text, { where = 'mine' } = {}) {
  const { preset, error } = readPresetFile(text);
  if (!preset) return { error };
  const existing = where === 'panel'
    ? get(panelAnimationPresets).find((entry) => entry.id === preset.id)
    : get(animationPresetLibrary).find((entry) => entry.id === preset.id);
  if (existing && existing.revision >= preset.revision) {
    return { error: `You have “${existing.name}” already, in the same or a newer version.` };
  }
  if (where === 'panel') step(`Import animation preset ${preset.name}`, () => carryInPanel(preset));
  else keepInLibrary(preset);
  return { preset, replaced: !!existing };
}

/** For tests: start from an empty library. */
export function resetAnimationPresetLibraryForTesting(list = []) {
  animationPresetLibrary.set(cleanList(list));
}
