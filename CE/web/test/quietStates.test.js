/**
 * Quiet states: every control type but two starts with states, and the ones that had none start with
 * states that change nothing on their own (docs/design/hover-for-every-control.md, 2026-12-08).
 *
 * What is pinned here, and why each matters:
 *
 *   - which states each type gets, as the owner approved them from what Preview reports;
 *   - that they change nothing, so no panel looks different for having them;
 *   - that a still control carrying them still folds into the ground, and one whose state changes it
 *     does not (GAIA folds 216 of these, and a States section used to count as "can change");
 *   - that the runtime still reports them active without copying the control for a state that lays
 *     nothing on it (a meter written four times a second on a panel of hundreds);
 *   - that saving writes none of them, and an older file without them reads back with them.
 */
import { test } from 'node:test';
import assert from 'node:assert/strict';

import { COMPONENT_TYPES, QUIET_STATES_BY_TYPE, createControl } from '../src/CE_Application/models/componentTypes.js';
import { createQuietStates } from '../src/CE_Application/models/interactionDefaults.js';
import { expandControl, shrinkControl } from '../src/CE_Application/stores/documentShape.js';
import { resolveInteractiveControl } from '../src/CE_Application/utils/interactionRuntime.js';
import { hasStates, stateChangesSomething, statesChangeSomething } from '../src/CE_Application/utils/quietStates.js';
import { whyControlNotScenery } from '../src/CE_Application/utils/sceneryCompile.js';
import { isScenery } from '../src/CE_Application/utils/sceneryModel.js';

const names = (control) => Object.keys(control._children.States?._children ?? {});
const withCore = (control, core) => ({ ...control, _children: { ...control._children, Core: { ...control._children.Core, ...core } } });

test('every type starts with states but the internal TestBox; the Custom component\'s are its author\'s', () => {
  const without = Object.keys(COMPONENT_TYPES).filter((type) => !createControl(type)._children.States);
  assert.deepEqual(without, ['TestBox']);
  assert.deepEqual(names(createControl('CustomComponent')), [], 'a component starts with none: they come from its Designer and its package');
  assert.equal(Object.hasOwn(QUIET_STATES_BY_TYPE, 'CustomComponent'), false);
  // The fourteen with looks of their own keep them, and are not in the table.
  for (const type of ['Button', 'ToggleButton', 'Knob', 'Slider', 'Number', 'Range', 'Combobox']) {
    if (!COMPONENT_TYPES[type]) continue;
    assert.equal(Object.hasOwn(QUIET_STATES_BY_TYPE, type), false, type);
    assert.ok(statesChangeSomething(createControl(type)._children.States), `${type} keeps its looks`);
  }
});

test('which states each type gets: Pressed and Hover everywhere, Focused where it takes the keys, Dragging where Preview reports a drag', () => {
  const by = Object.fromEntries(Object.keys(QUIET_STATES_BY_TYPE).map((type) => [type, names(createControl(type))]));
  for (const type of ['Background', 'Label', 'Image', 'Shape', 'Meter', 'ProgressBar']) {
    assert.deepEqual(by[type], ['Hover', 'Pressed', 'Disabled'], `${type}: still, or a display, takes no keys`);
  }
  for (const type of ['Envelope', 'Macro', 'Looper']) {
    assert.deepEqual(by[type], ['Hover', 'Pressed', 'Dragging', 'Focused', 'Disabled'], `${type}: Preview reports its drag`);
  }
  for (const type of ['Group', 'Container', 'TabContainer', 'ScrollArea', 'MenuBar', 'LcdDisplay', 'PixelDisplay', 'Keyboard', 'DrumPads', 'Matrix',
    'VectorJoystick', 'PitchWheel', 'ModWheel', 'Crossfader', 'StepSequencer', 'ChordPad', 'Arp', 'Numpad', 'Transport', 'Panic']) {
    assert.deepEqual(by[type], ['Hover', 'Pressed', 'Focused', 'Disabled'], type);
  }
  assert.equal(Object.keys(QUIET_STATES_BY_TYPE).length, 43);
});

test('a quiet state answers one signal and changes nothing; the section lists them by precedence', () => {
  const section = createQuietStates(['disabled', 'hover', 'dragging', 'pressed', 'focused']);
  assert.deepEqual(section.priority, ['hover', 'focused', 'dragging', 'pressed', 'disabled'], 'later wins, as on a Range');
  assert.deepEqual(Object.keys(section._children), ['Hover', 'Pressed', 'Dragging', 'Focused', 'Disabled'], 'listed as a Knob lists its own');
  for (const [name, state] of Object.entries(section._children)) {
    assert.deepEqual(state.patches, { component: {}, parts: {} }, name);
    assert.deepEqual(Object.values(state.when), [true], name);
    assert.equal(state.when[name.toLowerCase()], true, name);
    assert.equal(stateChangesSomething(state), false, name);
  }
  assert.equal(section._children.Disabled.group, 'system');
  assert.throws(() => createQuietStates(['hover', 'wobble']), /no quiet state called wobble/);
  for (const type of Object.keys(QUIET_STATES_BY_TYPE)) {
    assert.equal(statesChangeSomething(createControl(type)._children.States), false, `${type}'s states change nothing`);
  }
});

test('what counts as changing something: a component patch, a part patch, not a switched-off state or section', () => {
  const quiet = createQuietStates(['hover']);
  assert.equal(hasStates(quiet), true);
  assert.equal(statesChangeSomething(quiet), false);
  const coloured = structuredClone(quiet);
  coloured._children.Hover.patches.component['Background.Fill.colour'] = 'FFFF0000';
  assert.equal(statesChangeSomething(coloured), true);
  const parted = structuredClone(quiet);
  parted._children.Hover.patches.parts.pointer = { 'Layout.x': 4 };
  assert.equal(statesChangeSomething(parted), true);
  parted._children.Hover.patches.parts.pointer = {};
  assert.equal(statesChangeSomething(parted), false, 'an empty map for a part is still nothing');
  coloured._children.Hover.enabled = false;
  assert.equal(statesChangeSomething(coloured), false, 'a state switched off lays nothing');
  coloured._children.Hover.enabled = true;
  coloured.enabled = false;
  assert.equal(statesChangeSomething(coloured), false, 'nor does a section switched off');
});

test('a still control with quiet states still folds; one whose state changes it, or plays an animation on it, does not', () => {
  for (const type of ['Background', 'Label', 'Image', 'Shape']) {
    const made = createControl(type);
    assert.equal(isScenery(made), true, `${type} folds with its quiet states`);
    const lit = structuredClone(made);
    lit._children.States._children.Hover.patches.component['Transform.opacity'] = 0.5;
    assert.equal(isScenery(lit), false, `${type} with a hover that changes it stays live`);
  }
  const animated = createControl('Label');
  animated._children.Animations._children.glow = { _type: 'Animation', name: 'glow', enabled: true, kind: 'keyframes',
    trigger: { type: 'stateChange', from: ['*'], to: ['hover'] }, targets: [{ path: 'Transform' }], frames: [] };
  assert.equal(isScenery(animated), false, 'a hover loop on a Label keeps it live, so the pointer reaches it');
  // The scenery image passes quiet states over as it passes over an empty Animations section.
  assert.equal(whyControlNotScenery(createControl('Background')), null);
  const lit = createControl('Background');
  lit._children.States._children.Pressed.patches.component['Background.Fill.colour'] = 'FF000000';
  assert.equal(whyControlNotScenery(lit), 'a state changes how it looks');
});

test('the runtime reports quiet states active, from the signals, without copying the control', () => {
  for (const type of ['Group', 'Label', 'Keyboard', 'Background']) {
    const made = createControl(type);
    const hovered = resolveInteractiveControl(made, { hover: true, pressed: true });
    assert.equal(hovered.control, made, `${type}: nothing laid on it, so nothing copied`);
    assert.deepEqual(hovered.runtime.activeStates, ['Hover', 'Pressed'], type);
    assert.deepEqual(resolveInteractiveControl(made, {}).runtime.activeStates, [], type);
    // Disabled answers Core's Enabled, which every control has.
    assert.deepEqual(resolveInteractiveControl(withCore(made, { enabled: false }), {}).runtime.activeStates, ['Disabled'], type);
  }
  const envelope = resolveInteractiveControl(createControl('Envelope'), { dragging: true, focused: true });
  assert.deepEqual(envelope.runtime.activeStates, ['Focused', 'Dragging']);
  // A state with a look still takes the full path, and lays it on.
  const lit = createControl('Group');
  lit._children.States._children.Hover.patches.component['Transform.opacity'] = 0.5;
  const resolved = resolveInteractiveControl(lit, { hover: true });
  assert.notEqual(resolved.control, lit);
  assert.equal(resolved.control._children.Transform.opacity, 0.5);
  assert.deepEqual(resolved.runtime.activeStates, ['Hover']);
});

test('saving writes none of them, and a file from before them reads back with them', () => {
  for (const type of Object.keys(QUIET_STATES_BY_TYPE)) {
    const made = createControl(type);
    const sparse = shrinkControl(made);
    assert.equal(sparse._children?.States, undefined, `${type}: its quiet states equal the default, so nothing is written`);
    assert.deepEqual(names(expandControl(sparse)), names(made), type);
  }
  // An older Group: saved when the type had no States, so its file has none. It reads back with them.
  const older = shrinkControl(createControl('Group'));
  delete older._children.States;
  assert.deepEqual(names(expandControl(older)), ['Hover', 'Pressed', 'Focused', 'Disabled']);
  // An author's look on one is kept, and written as just that.
  const lit = createControl('Label');
  lit._children.States._children.Hover.patches.component['Text.Fill.colour'] = 'FFFFCC00';
  const saved = shrinkControl(lit);
  assert.deepEqual(saved._children.States, { _children: { Hover: { patches: { component: { 'Text.Fill.colour': 'FFFFCC00' } } } } });
  assert.equal(expandControl(saved)._children.States._children.Hover.patches.component['Text.Fill.colour'], 'FFFFCC00');
});
