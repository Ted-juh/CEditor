// presetSettings.test.js — a preset's settings, followed (utils/presetSettings.js).
//
// 519 of the components' 964 built-in presets only switch on a component's own settings. Applied, they
// used to leave nothing behind: no record of which preset, nothing This panel counted, no Remove, and no
// way for a newer version to reach the controls that wear one. The control now keeps a link beside its
// animations; these hold what it does and what it must not disturb.

import test from 'node:test';
import assert from 'node:assert/strict';
import { get } from 'svelte/store';

import { initHistory, flushHistory, undo } from '../src/CE_Application/stores/history.js';
import { panels, activePanelId, activeEditorTab, selectedComponentIds, addPanel, createPanel, serializePanelForExport } from '../src/CE_Application/stores/panels.js';
import { addControl, updateControlProperty } from '../src/CE_Application/stores/controls.js';
import { serializePanel, deserializePanel, exportFormDocument } from '../src/CE_Application/stores/panelModel.js';
import { componentWorkspaceMode } from '../src/CE_Application/stores/componentWorkspace.js';
import { unknownKeys } from '../src/CE_Application/stores/documentShape.js';
import {
  applyAnimationPreset, applySettingsToPreset, builtInPreset, clearSettingsOverrides, detachSettings, importPresetText,
  panelAnimationPresets, panelPresetsInUse, presetTitle, removeFromPanel, removePresetSettings, resetAnimationPresetLibraryForTesting,
  revertSettingOverride, settingsFollowedBy, updatePanelPreset, updateSettingsFollower,
} from '../src/CE_Application/stores/animationPresetLibrary.js';
import { presetFileText, presetFollowerCounts } from '../src/CE_Application/utils/animationPresetModel.js';
import { SETTINGS_LINK_KEY, settingsLinks } from '../src/CE_Application/utils/presetSettings.js';
import { uniqueAnimationName, readAnimations } from '../src/CE_Application/utils/animationModel.js';
import { effectNames } from '../src/CE_Application/utils/sceneScript.js';
import { flatControls } from '../src/CE_Application/utils/containment.js';
import { valueAtPath } from '../src/CE_Application/stores/controlTreeUtils.js';

const UNDERLINE = 'ce:label:underline';
const CARET = 'ce:label:caret';
const TYPE = 'ce:label:type';          // Label.demo 'type' and Label.caret, as Caret has it
const MARQUEE = 'ce:label:marquee';    // and Text.Multiline.wrapMode, outside the Label's own section

function setUp() {
  componentWorkspaceMode.set('panel'); panels.set([]); activePanelId.set(null);
  activeEditorTab.set({ type: 'panel', id: null }); selectedComponentIds.set(new Set());
  resetAnimationPresetLibraryForTesting();
  initHistory(); addPanel(createPanel('Settings')); flushHistory();
  const [a, b] = ['Label', 'Label'].map((type) => addControl(type)._children.Core.id);
  flushHistory();
  return { a, b };
}
const panel = () => get(panels)[0];
const control = (id) => panel().controls.find((entry) => entry._children.Core.id === id);
const label = (id) => control(id)._children.Label;
const wrapMode = (id) => valueAtPath(control(id), 'Text.Multiline.wrapMode');
const apply = (ids, id) => {
  const result = applyAnimationPreset(ids, id);
  assert.deepEqual(result.refused, [], `${id} refused: ${result.refused[0]?.reason}`);
  flushHistory();
  return result;
};

test('applied, a preset of settings leaves a link: which preset, which version, what it set', () => {
  const { a } = setUp();
  apply([a], TYPE);
  assert.equal(label(a).demo, 'type');
  assert.equal(label(a).caret, true);
  assert.deepEqual(settingsLinks(control(a)), { [TYPE]: { revision: 1, fields: { 'Label.demo': 'type', 'Label.caret': true } } });
  // Beside the animations, not among them: nothing that walks them meets it.
  assert.deepEqual(Object.keys(control(a)._children.Animations._children), []);
  assert.deepEqual(readAnimations(control(a)), []);
  // Applied again, the one link is replaced, not doubled.
  apply([a], TYPE);
  assert.deepEqual(Object.keys(settingsLinks(control(a))), [TYPE]);
  // Unlinked, it leaves none, as an unlinked animation preset does.
  const { b } = setUp();
  applyAnimationPreset([b], UNDERLINE, { link: false });
  assert.equal(label(b).inkUnderline, true);
  assert.deepEqual(settingsLinks(control(b)), {});
});

test('This panel carries it and counts what follows it, and will not let it go while anything does', () => {
  const { a, b } = setUp();
  assert.equal(get(panelAnimationPresets).length, 0);
  apply([a, b], UNDERLINE);
  assert.deepEqual(get(panelAnimationPresets).map((preset) => preset.id), [UNDERLINE]);
  assert.ok(get(panelPresetsInUse).has(UNDERLINE));
  assert.equal(presetFollowerCounts(flatControls(panel().controls)).get(UNDERLINE), 2);
  assert.match(removeFromPanel(UNDERLINE).reason, /the settings of 2 controls follow it here/);
  detachSettings(a, UNDERLINE); detachSettings(b, UNDERLINE); flushHistory();
  assert.equal(label(a).inkUnderline, true, 'detached, the setting stays');
  assert.equal(removeFromPanel(UNDERLINE).removed, true);
  assert.equal(presetTitle(builtInPreset(UNDERLINE)), 'Label › Underline');
});

test('Remove puts back what the preset set, keeps what the author changed, and is one undo step', () => {
  const { a } = setUp();
  apply([a], MARQUEE);
  assert.equal(label(a).marquee, true);
  assert.equal(wrapMode(a), 'none');
  updateControlProperty(a, 'Text.Multiline.wrapMode', 'word'); flushHistory();   // the author's now
  assert.deepEqual(settingsFollowedBy(a, MARQUEE).overrides, ['Text.Multiline.wrapMode']);
  assert.deepEqual(removePresetSettings(a, MARQUEE), { reset: 1 }); flushHistory();
  assert.equal(label(a).marquee, false, 'back to the default');
  assert.equal(wrapMode(a), 'word', 'the author\'s change stays');
  assert.deepEqual(settingsLinks(control(a)), {});
  assert.equal(Object.hasOwn(control(a)._children.Animations, SETTINGS_LINK_KEY), false, 'no empty record left behind');
  undo();
  assert.equal(label(a).marquee, true);
  assert.deepEqual(Object.keys(settingsLinks(control(a))), [MARQUEE]);
});

test('Remove leaves a setting another followed preset set the same way', () => {
  const { a } = setUp();
  apply([a], CARET);
  apply([a], TYPE);
  removePresetSettings(a, TYPE); flushHistory();
  assert.equal(label(a).demo, 'off');
  assert.equal(label(a).caret, true, 'Caret still sets it');
  removePresetSettings(a, CARET); flushHistory();
  assert.equal(label(a).caret, false);
});

test('an override is reverted one at a time or all at once; the link stays', () => {
  const { a } = setUp();
  apply([a], TYPE);
  updateControlProperty(a, 'Label.demo', 'words');
  updateControlProperty(a, 'Label.caret', false);
  flushHistory();
  assert.deepEqual(settingsFollowedBy(a, TYPE).overrides, ['Label.caret', 'Label.demo']);
  revertSettingOverride(a, TYPE, 'Label.caret'); flushHistory();
  assert.deepEqual(settingsFollowedBy(a, TYPE).overrides, ['Label.demo']);
  clearSettingsOverrides(a, TYPE); flushHistory();
  assert.deepEqual(settingsFollowedBy(a, TYPE).overrides, []);
  assert.equal(label(a).demo, 'type');
});

test('Apply to preset: a version on, every follower takes it but what it changed itself', () => {
  const { a, b } = setUp();
  apply([a, b], TYPE);
  updateControlProperty(b, 'Label.caret', false); flushHistory();    // b's own
  updateControlProperty(a, 'Label.demo', 'words'); flushHistory();
  const { preset, followers } = applySettingsToPreset(a, TYPE); flushHistory();
  assert.equal(preset.revision, 2);
  assert.deepEqual(preset.fields, { 'Label.demo': 'words', 'Label.caret': true });
  assert.equal(followers, 2);
  assert.equal(label(b).demo, 'words', 'b had not changed it, so takes the new one');
  assert.equal(label(b).caret, false, 'b changed it, so keeps its own');
  assert.equal(settingsLinks(control(b))[TYPE].revision, 2);
  assert.deepEqual(settingsFollowedBy(a, TYPE).overrides, []);
  assert.equal(get(panelAnimationPresets).find((entry) => entry.id === TYPE).revision, 2);
});

test('a newer version is offered, and taken by what follows it', () => {
  const { a } = setUp();
  apply([a], UNDERLINE);
  const newer = { ...builtInPreset(UNDERLINE), revision: 2, fields: { 'Label.inkUnderline': true, 'Label.caret': true } };
  assert.equal(importPresetText(presetFileText(newer)).preset.revision, 2);
  const followed = settingsFollowedBy(a, UNDERLINE);
  assert.equal(followed.source?.revision, 2, 'your library has a newer version than the panel carries');
  assert.equal(followed.newer, false);
  assert.equal(updatePanelPreset(UNDERLINE).followers, 1); flushHistory();
  assert.equal(label(a).caret, true);
  assert.equal(settingsLinks(control(a))[UNDERLINE].revision, 2);
  assert.equal(settingsFollowedBy(a, UNDERLINE).source, null);
  // A control behind the panel's copy (pasted from an older panel, say) is offered it on its own.
  updateControlProperty(a, `Animations.${SETTINGS_LINK_KEY}`, { [UNDERLINE]: { revision: 1, fields: { 'Label.inkUnderline': true } } });
  updateControlProperty(a, 'Label.caret', false); flushHistory();
  assert.equal(settingsFollowedBy(a, UNDERLINE).newer, true);
  updateSettingsFollower(a, UNDERLINE); flushHistory();
  assert.equal(label(a).caret, true);
  assert.equal(settingsFollowedBy(a, UNDERLINE).newer, false);
});

test('saved and opened, the link is kept, and the text editor does not call it a misspelling', () => {
  const { a } = setUp();
  apply([a], TYPE);
  const text = serializePanel(panel());
  const saved = JSON.parse(text).controls.find((entry) => entry._children?.Core?.id === a);
  assert.deepEqual(saved._children.Animations[SETTINGS_LINK_KEY], { [TYPE]: { revision: 1, fields: { 'Label.demo': 'type', 'Label.caret': true } } });
  assert.deepEqual(unknownKeys(saved), []);
  const reopened = deserializePanel(text, '/tmp/settings.conspire', null);
  assert.deepEqual(settingsLinks(reopened.controls.find((entry) => entry._children.Core.id === a)), settingsLinks(control(a)));
  assert.ok(reopened.animationPresets.some((preset) => preset.id === TYPE));
  // A control that follows nothing writes no key.
  removePresetSettings(a, TYPE); flushHistory();
  const plain = JSON.parse(serializePanel(panel())).controls.find((entry) => entry._children?.Core?.id === a);
  assert.equal(Object.hasOwn(plain._children?.Animations ?? {}, SETTINGS_LINK_KEY), false);
});

test('an exported plug-in is built from the same payload whether the settings were followed or set by hand', () => {
  const linked = setUp();
  apply([linked.a, linked.b], TYPE);
  const followed = exportFormDocument(JSON.parse(serializePanelForExport(panel())));
  const byHand = setUp();
  applyAnimationPreset([byHand.a, byHand.b], TYPE, { link: false }); flushHistory();
  const plain = exportFormDocument(JSON.parse(serializePanelForExport(panel())));
  // Two panels: their own ids differ, and nothing else may.
  const comparable = (doc) => JSON.stringify({ ...doc, panelGuid: null, scriptId: null, controls: doc.controls.map((entry, index) => ({ ...entry, _children: { ...entry._children, Core: { ...entry._children.Core, id: index, name: index } } })) });
  assert.equal(comparable(followed), comparable(plain));
  assert.ok(!JSON.stringify(followed).includes(SETTINGS_LINK_KEY));
  assert.ok(!(followed.animationPresets ?? []).some((preset) => preset.id === TYPE), 'a preset of settings alone is no effect a script could play');
});

test('no animation can take the record\'s name, and a script is offered only presets that make an effect', () => {
  assert.equal(uniqueAnimationName([], SETTINGS_LINK_KEY), `${SETTINGS_LINK_KEY}2`);
  const names = effectNames({ panelPresets: [builtInPreset(UNDERLINE)] });
  assert.ok(!names.includes('Underline'));
});
