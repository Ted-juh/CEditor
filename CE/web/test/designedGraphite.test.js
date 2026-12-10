// designedGraphite.test.js — new panels start on a designed Graphite; every document that names no
// set stays on Graphite Classic, exactly as it was (models/controlSets.js).
//
// Graphite was the least designed set on purpose: it is the base set, the look of every document
// from before sets, so it takes none of the designs. That also made it the look of every new panel.
// These pin the split: the base set is untouched and still unnamed in a file, a new panel names the
// designed one, and the designed one is Graphite with the forms its starter already drew with.

import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

import {
  BASE_CONTROL_SET, DEFAULT_CONTROL_SET_ID, NEW_PANEL_CONTROL_SET_ID, getControlSet, normalizeControlSet, resolveToken, serializeControlSet,
} from '../src/CE_Application/models/controlSets.js';
import { familyPatchFor, resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { meterDeviceDrawn } from '../src/CE_Application/models/meterDeviceParts.js';
import { createControlSetStarter } from '../src/CE_Application/models/controlSetStarter.js';
import { labelTreatmentFor } from '../src/CE_Application/models/labelDesigns.js';
import { sectionTreatmentFor } from '../src/CE_Application/models/sectionDesigns.js';
import { displayTreatmentFor } from '../src/CE_Application/models/displayDesigns.js';
import { grammarFor } from '../src/CE_Application/models/designGrammar.js';
import { DERIVED_ROLES } from '../src/CE_Application/models/personalSetDesigns.js';
import { contrast } from '../src/CE_Application/models/instrumentDesigns.js';
import { DEFAULT_GENERAL_SETTINGS, defaultControlSetId } from '../src/CE_Application/stores/runtimePreferences.js';
import { normalizeGeneralSettings } from '../src/CE_Application/stores/appSettingsSchema.js';
import { createPanel, serializePanel } from '../src/CE_Application/stores/panelModel.js';
import { duplicateControlSet } from '../src/CE_Application/stores/controlSetLibrary.js';
import { controlSetLibrary } from '../src/CE_Application/stores/controlSetLibraryStore.js';

const classic = getControlSet('graphite');
const designed = getControlSet(NEW_PANEL_CONTROL_SET_ID);
const form = (type, set) => resolveControlForSet(createControl(type), set)._children.Core.controlForm || '';

test('Graphite Classic is still the base set, takes no designs, and a file never names it', () => {
  assert.equal(DEFAULT_CONTROL_SET_ID, 'graphite');
  assert.equal(BASE_CONTROL_SET, classic);
  assert.equal(classic.name, 'Graphite Classic');
  assert.deepEqual(normalizeControlSet(undefined), { id: 'graphite' }, 'a document that names no set is on Classic');
  assert.equal(serializeControlSet({ id: 'graphite' }), null);
  assert.equal(labelTreatmentFor(classic), null);
  assert.equal(sectionTreatmentFor(classic), null);
  assert.equal(displayTreatmentFor(classic), null);
  assert.equal(grammarFor(classic), null);
  assert.deepEqual(Object.keys(classic.families).sort(), ['Button', 'Combobox', 'Knob', 'MomentaryButton', 'Slider', 'ToggleButton'],
    'Classic carries only the families it always had');
  assert.equal(form('Knob', classic), '', 'its knob is the one it always drew');
});

test('a new panel starts on the designed Graphite and its file says so', () => {
  assert.notEqual(NEW_PANEL_CONTROL_SET_ID, DEFAULT_CONTROL_SET_ID);
  assert.ok(designed, 'the new-panel default is a built-in');
  assert.equal(designed.name, 'Graphite');
  assert.equal(DEFAULT_GENERAL_SETTINGS.defaultControlSetId, NEW_PANEL_CONTROL_SET_ID);
  assert.equal(normalizeGeneralSettings({}).defaultControlSetId, NEW_PANEL_CONTROL_SET_ID);
  assert.equal(normalizeGeneralSettings({ defaultControlSetId: '' }).defaultControlSetId, NEW_PANEL_CONTROL_SET_ID);

  defaultControlSetId.set(DEFAULT_GENERAL_SETTINGS.defaultControlSetId);
  const panel = createPanel();
  assert.deepEqual(panel.controlSet, { id: NEW_PANEL_CONTROL_SET_ID });
  assert.deepEqual(panel.controlSets, [], 'a built-in is named, not carried');
  assert.deepEqual(JSON.parse(serializePanel(panel)).controlSet, { id: NEW_PANEL_CONTROL_SET_ID },
    'the file names it, so it keeps its look whatever the base set is');
});

test('an installed default of Graphite nobody chose moves to the designed one; a choice stays', () => {
  // Every settings file written before the designed Graphite says 'graphite', chosen or not.
  assert.equal(normalizeGeneralSettings({ defaultControlSetId: 'graphite' }).defaultControlSetId, NEW_PANEL_CONTROL_SET_ID);
  assert.equal(normalizeGeneralSettings({ defaultControlSetId: 'graphite' }).defaultControlSetChosen, false);
  // A pick made in Settings, Classic included, is kept from then on.
  const chosen = normalizeGeneralSettings({ defaultControlSetId: 'graphite', defaultControlSetChosen: true });
  assert.equal(chosen.defaultControlSetId, 'graphite');
  assert.equal(normalizeGeneralSettings(chosen).defaultControlSetId, 'graphite', 'and survives being read again');
  // Any other default was a choice whatever the flag says.
  assert.equal(normalizeGeneralSettings({ defaultControlSetId: 'tolex' }).defaultControlSetId, 'tolex');
  assert.equal(normalizeGeneralSettings({ defaultControlSetId: 'my-amp' }).defaultControlSetId, 'my-amp');
  // The Settings picker is what records the choice.
  const picker = readFileSync(new URL('../src/CE_Application/settings/ControlSetsSettings.svelte', import.meta.url), 'utf8');
  assert.match(picker, /updateGeneralSettings\(\{ defaultControlSetId: event\.target\.value, defaultControlSetChosen: true \}\)/);
});

test('New Control Set is a copy of the designed Graphite, and keeps its designs', () => {
  const settings = readFileSync(new URL('../src/CE_Application/settings/ControlSetsSettings.svelte', import.meta.url), 'utf8');
  assert.match(settings, /duplicateControlSet\(getControlSet\(NEW_PANEL_CONTROL_SET_ID\), 'New Control Set'\)/);
  try {
    const made = duplicateControlSet(designed, 'New Control Set');
    assert.equal(made.basedOn, NEW_PANEL_CONTROL_SET_ID, 'its lineage is the designed Graphite');
    assert.equal(form('Knob', made), form('Knob', designed), 'its knob is the disc');
    assert.ok(labelTreatmentFor(made) && sectionTreatmentFor({ ...made, id: made.basedOn }), 'its labels and sections are designed');
    assert.ok(familyPatchFor(made, 'Macro') && familyPatchFor(made, 'Shape'), 'and its instruments and shapes');
  } finally {
    controlSetLibrary.set([]);
  }
});

test('the designed Graphite is Graphite: its colours, lettering, lamp, buttons and slider', () => {
  for (const [name, value] of Object.entries(classic.tokens)) {
    if (name.startsWith('display.') || name === 'panel.surface' || DERIVED_ROLES.includes(name)) continue;
    assert.equal(designed.tokens[name], value, name);
  }
  assert.deepEqual(designed.type, classic.type);
  assert.deepEqual(designed.lamp, classic.lamp);
  assert.deepEqual(designed.families.Slider, classic.families.Slider);
  for (const type of ['Button', 'MomentaryButton', 'ToggleButton', 'TimedButton', 'OneShotButton']) {
    assert.equal(form(type, designed), '', `${type}: Graphite's flat button, its legend on its face`);
  }
});

test('it draws the knob Graphite\'s starter already drew with, and its meters plain', () => {
  const starter = createControlSetStarter('graphite');
  const starterControl = (type) => starter.controls.find((c) => c._children.Core.controlType === type);
  // The starter's meter is Graphite's flat bar, drawn as the meter's parts (models/meterFormParts.js).
  const starterMeter = starterControl('Meter');
  const parts = starterMeter._children.Parts._children;
  assert.equal(starterMeter._children.Core.controlForm || '', '', 'no form');
  assert.equal(parts.track.visible, true, 'a groove');
  assert.equal(parts.indicator.motion, 'fill', 'the value as a bar filling it');
  assert.equal(parts.scale.visible, false, 'no scale');
  // A new panel's meter and progress bar are drawn plain, as Graphite Classic's are: the parts bar
  // drew a 49 by 10 sliver in a new meter's box before it learned to fill one, and the plain meter has
  // the orientations and colour frames the bar lacked (models/controlSetCoverage.js, OWN_MECHANISMS).
  for (const type of ['Meter', 'ProgressBar']) {
    assert.equal(meterDeviceDrawn(resolveControlForSet(createControl(type), designed)), false, `${type}: drawn plain`);
  }
  // The knob is Graphite's flat disc, drawn as the knob's parts in both (models/knobFormParts.js).
  const knobPart = (control, name) => control._children.Parts._children[name];
  const designedKnob = resolveControlForSet(createControl('Knob'), designed);
  for (const knob of [starterControl('Knob'), designedKnob]) {
    assert.equal(knob._children.Core.controlForm || '', '', 'no form');
    assert.equal(knobPart(knob, 'bodyCap').visible, true, 'a disc');
    assert.equal(knobPart(knob, 'pointerCurrent').kind, 'line', 'a bar for a pointer');
    assert.equal(knobPart(knob, 'bodyTrackFill').visible, true, 'the value as an arc');
  }
});

test('it takes every design the other sets take, from Graphite\'s own colours', () => {
  assert.ok(labelTreatmentFor(designed), 'labels');
  assert.ok(sectionTreatmentFor(designed), 'sections');
  assert.ok(grammarFor(designed), 'a grammar');
  assert.ok(displayTreatmentFor(designed), 'displays');
  for (const type of ['Macro', 'Turing', 'Keyboard', 'LcdDisplay', 'PixelDisplay', 'Shape']) assert.ok(familyPatchFor(designed, type), type);
  assert.equal(resolveToken('panel.surface', designed), designed.panel.colour, 'its labels sit on its own panel');
  // Its display is in its own blue, and reads.
  assert.equal(resolveToken('display.lit', designed), resolveToken('accent.hot', designed));
  assert.ok(contrast(resolveToken('display.lit', designed), resolveToken('display.screen', designed)) >= 4.5);
});
