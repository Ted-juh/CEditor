// presetLibraryOpen.test.js — what the animation preset library opens on, and what it says of each row
// before anything is applied (docs/design/animation-editor-handoff.md, item 3).
//
// It opened on the Knob's 49 whatever was selected, the Tab container's 13 forty-fourth of 47, and a
// preset that would be refused said so only after Apply. Now it opens on the control's own component
// (stores/animationPresetLibrary.js presetComponentOf) and each row carries the reason Apply would give
// (utils/animationPresetModel.js presetRefusal).

import test from 'node:test';
import assert from 'node:assert/strict';

import { COMPONENT_PRESETS, presetComponentOf } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { applyPresetPatch, presetDoesNotFit, presetRefusal } from '../src/CE_Application/utils/animationPresetModel.js';
import { COMPONENT_TYPES, createControl } from '../src/CE_Application/models/componentTypes.js';

// The Curve Display came in from a branch that left main before components had presets of their
// own, and has none yet: the library opens on no component for it until some are made.
const NONE_OF_THEIR_OWN = ['Background', 'CustomComponent', 'TestBox', 'CurveDisplay'];

test('every kind of control opens the library on a component of its own, one with presets that fit it', () => {
  for (const type of Object.keys(COMPONENT_TYPES)) {
    const control = createControl(type);
    const name = presetComponentOf(control);
    if (NONE_OF_THEIR_OWN.includes(type)) {
      assert.equal(name, '', `${type} has no presets of its own`);
      continue;
    }
    const component = COMPONENT_PRESETS.find((entry) => entry.component === name);
    assert.ok(component, `${type} opens on no component`);
    const fitting = component.groups.flatMap((group) => group.entries).filter((entry) => !presetDoesNotFit(entry.preset, control));
    assert.ok(fitting.length > 0, `${type} opens on ${name}, none of whose presets go on it`);
  }
  assert.equal(presetComponentOf(createControl('TabContainer')), 'Tab container');
  assert.equal(presetComponentOf(createControl('MenuBar')), 'Menu Bar', 'the last type to come has its own');
  assert.equal(presetComponentOf(null), '');
});

test('a row\'s refusal is the reason Apply gives, said before Apply', () => {
  const tabs = createControl('TabContainer');
  tabs._children.TabContainer.pages = [{ id: 'p0', label: 'Page 1' }];
  const slide = COMPONENT_PRESETS.find((entry) => entry.component === 'Tab container').groups
    .flatMap((group) => group.entries).find((entry) => entry.id === 'ce:tab-container:slide').preset;
  const reason = presetRefusal(tabs, slide, { drawn: tabs });
  assert.match(reason, /has one page: add a page/);
  assert.equal(applyPresetPatch(tabs, slide, { drawn: tabs }).reason, reason);
  // Judged without the drawn control, only by what it has: the one page is a drawn refusal.
  assert.equal(presetRefusal(tabs, slide), '');
  tabs._children.TabContainer.pages.push({ id: 'p1', label: 'Page 2' });
  assert.equal(presetRefusal(tabs, slide, { drawn: tabs }), '');
  // A preset for another component says what this one lacks.
  const knobLift = COMPONENT_PRESETS[0].groups.flatMap((group) => group.entries).find((entry) => entry.id === 'ce:knob:lift').preset;
  assert.notEqual(presetRefusal(tabs, knobLift, { drawn: tabs }), '');
});

test('a preset goes on a panel named by id, as the Animation Designer puts one on its own', async () => {
  const { get } = await import('svelte/store');
  const { initHistory, flushHistory } = await import('../src/CE_Application/stores/history.js');
  const { panels, activePanelId, activeEditorTab, selectedComponentIds, addPanel, createPanel } = await import('../src/CE_Application/stores/panels.js');
  const { addControl } = await import('../src/CE_Application/stores/controls.js');
  const { componentWorkspaceMode } = await import('../src/CE_Application/stores/componentWorkspace.js');
  const { applyAnimationPreset, resetAnimationPresetLibraryForTesting } = await import('../src/CE_Application/stores/animationPresetLibrary.js');
  componentWorkspaceMode.set('panel'); panels.set([]); activePanelId.set(null);
  activeEditorTab.set({ type: 'panel', id: null }); selectedComponentIds.set(new Set());
  resetAnimationPresetLibraryForTesting();
  initHistory(); addPanel(createPanel('Designed')); flushHistory();
  const designed = get(panels)[0].id;
  const knob = addControl('Knob')._children.Core.id;
  addPanel(createPanel('In front')); flushHistory();   // another panel is the open one now
  const result = applyAnimationPreset([knob], 'ce:knob:pop', { panelId: designed });
  assert.deepEqual(result.refused, []);
  const panel = get(panels).find((entry) => entry.id === designed);
  const control = panel.controls.find((entry) => entry._children.Core.id === knob);
  assert.ok(Object.values(control._children.Animations._children).some((node) => node?.preset?.id === 'ce:knob:pop'));
  assert.ok(panel.animationPresets.some((preset) => preset.id === 'ce:knob:pop'), 'that panel carries it');
  assert.equal((get(panels).find((entry) => entry.id !== designed).animationPresets ?? []).length, 0, 'the open one does not');
});

test('the Designer lists off the timeline what has no place on it: transitions and a component\'s own motion', async () => {
  const { controlsOffTimeline } = await import('../src/CE_Application/models/componentMotion.js');
  const knob = createControl('Knob', { name: 'Cutoff' });
  knob._children.Animations._children.lift = { _type: 'Animation', name: 'lift', kind: 'transition', trigger: { type: 'stateChange', to: ['hover'] }, targets: [] };
  knob._children.Animations._children.glow = { _type: 'Animation', name: 'glow', kind: 'keyframes', trigger: { type: 'always' }, targets: [], frames: [] };
  const tabs = createControl('TabContainer', { name: 'Pages' });
  tabs._children.TabContainer.indicator = true;
  const plain = createControl('Label', { name: 'Still' });
  const list = controlsOffTimeline([knob, tabs, plain]);
  const byName = Object.fromEntries(list.map((entry) => [entry.name, entry]));
  assert.ok(byName.Cutoff.transitions.includes('lift'));
  assert.ok(!byName.Cutoff.transitions.includes('glow'), 'keyframes are a scene of their own, on the timeline');
  assert.deepEqual(byName.Pages.motion, ['Slide']);
  assert.equal(byName.Still, undefined, 'a control with neither is not listed');
});

test('a preset put on again is not doubled: an unchanged linked copy is put back in its place; a changed one keeps its change beside a fresh copy', () => {
  const glow = COMPONENT_PRESETS.find((entry) => entry.component === 'Knob').groups
    .flatMap((group) => group.entries).find((entry) => entry.id === 'ce:knob:glow').preset;
  const knob = createControl('Knob');
  const linked = (control) => Object.entries(control._children.Animations._children).filter(([, node]) => node?.preset?.id === glow.id).map(([name]) => name);
  const put = (control) => {
    const result = applyPresetPatch(control, glow, { drawn: control });
    assert.ok(result.patch, result.reason);
    const next = JSON.parse(JSON.stringify(control));
    Object.assign(next._children.Animations._children, result.patch['Animations']?._children ?? {});
    for (const [path, value] of Object.entries(result.patch)) {
      if (path.startsWith('Animations.')) next._children.Animations._children[path.split('.')[1]] = value;
    }
    return { next, result };
  };
  const once = put(knob);
  assert.deepEqual(once.result.worn, []);
  const names = linked(once.next);
  assert.ok(names.length >= 1);
  const twice = put(once.next);
  assert.deepEqual(twice.result.worn.sort(), [...names].sort(), 'put back where it was');
  assert.deepEqual(linked(twice.next).sort(), [...names].sort(), 'not doubled');
  // Changed here: kept, and a fresh copy goes beside it.
  const changed = JSON.parse(JSON.stringify(twice.next));
  changed._children.Animations._children[names[0]].duration = 4321;
  const third = put(changed);
  assert.equal(third.next._children.Animations._children[names[0]].duration, 4321, 'the change is kept');
  assert.equal(linked(third.next).length, names.length + 1, 'and a fresh copy is beside it');
});
