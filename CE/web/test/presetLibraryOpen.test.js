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

const NONE_OF_THEIR_OWN = ['Background', 'CustomComponent', 'TestBox'];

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
