// menuLearn.test.js — MIDI learn from a control's own menu (utils/menuLearn.js).
//
// The person at the panel picks the row and moves a controller; that controller then moves the
// control, for as long as the panel is open. Nothing here touches the document.

import test from 'node:test';
import assert from 'node:assert/strict';

import { ccFromHex, learnedValue, learnedLabel, createMenuLearn } from '../src/CE_Application/utils/menuLearn.js';
import { buildMenu, performMenuRow, MENU_ACTIONS } from '../src/CE_Application/utils/menuModel.js';

test('a controller message is read from its hex, and nothing else is one', () => {
  assert.deepEqual(ccFromHex('B0 4A 40'), { channel: 0, cc: 74, value: 64 });
  assert.deepEqual(ccFromHex('b3 07 7f'), { channel: 3, cc: 7, value: 127 });
  assert.equal(ccFromHex('90 3C 64'), null, 'a note is not a controller');
  assert.equal(ccFromHex('B0 4A'), null);
  assert.equal(ccFromHex('B0 4A 80'), null, 'a data byte above 127 is not one');
  assert.equal(ccFromHex(''), null);
});

test('0 to 127 is a place in a range, a value row, or off and on', () => {
  assert.equal(learnedValue(0, { range: { min: 0, max: 1, step: 0 } }), 0);
  assert.equal(learnedValue(127, { range: { min: 0, max: 1, step: 0 } }), 1);
  assert.equal(learnedValue(127, { range: { min: -24, max: 24, step: 1 } }), 24);
  assert.equal(learnedValue(64, { range: { min: 0, max: 127, step: 1 } }), 64);
  assert.equal(learnedValue(63, { range: { min: 0, max: 10, step: 0.1 } }), 5, 'snapped to the step, with no binary dust');
  const rows = [{ value: 'saw' }, { value: 'square' }, { value: 'sine' }, { value: 'off', enabled: false }];
  assert.equal(learnedValue(0, { choices: rows }), 'saw');
  assert.equal(learnedValue(64, { choices: rows }), 'square');
  assert.equal(learnedValue(127, { choices: rows }), 'sine', 'a greyed row is never chosen');
  assert.equal(learnedValue(63, {}), 0);
  assert.equal(learnedValue(64, {}), 1);
});

test('the next controller is learned, and from then on moves the control', () => {
  const learn = createMenuLearn();
  assert.deepEqual(learn.hear({ channel: 0, cc: 74, value: 1 }), { moves: [] }, 'nothing follows anything yet');
  learn.learn('Cutoff');
  assert.equal(learn.learning(), 'Cutoff');
  const first = learn.hear({ channel: 0, cc: 74, value: 9 });
  assert.equal(first.learned, 'Cutoff');
  assert.equal(learn.learning(), '', 'one controller, and the waiting is over');
  assert.equal(learnedLabel(learn.learnedOf('Cutoff')), 'CC 74');
  assert.deepEqual(learn.hear({ channel: 0, cc: 74, value: 100 }).moves, ['Cutoff']);
  assert.deepEqual(learn.hear({ channel: 0, cc: 75, value: 100 }).moves, []);
  assert.deepEqual(learn.hear({ channel: 1, cc: 74, value: 100 }).moves, [], 'the same number on another channel is another controller');
  learn.learn('Resonance');
  learn.hear({ channel: 0, cc: 74, value: 1 });
  assert.deepEqual(learn.hear({ channel: 0, cc: 74, value: 2 }).moves.sort(), ['Cutoff', 'Resonance'], 'one controller may move two controls');
  assert.equal(learn.forget('Cutoff'), true);
  assert.deepEqual(learn.hear({ channel: 0, cc: 74, value: 2 }).moves, ['Resonance']);
  assert.equal(learnedLabel({ cc: 7, channel: 3 }), 'CC 7 ch 4');
  assert.equal(learnedLabel(null), '');
});

test('waiting can be called off', () => {
  const learn = createMenuLearn();
  learn.learn('Cutoff');
  assert.equal(learn.cancel(), 'Cutoff');
  assert.deepEqual(learn.hear({ channel: 0, cc: 74, value: 9 }), { moves: [] });
  assert.equal(learn.learnedOf('Cutoff'), null);
});

test('a MIDI learn row is ticked and names its controller, and picking it learns or lets go', () => {
  assert.ok(MENU_ACTIONS.includes('learn'));
  const learn = createMenuLearn();
  const calls = [];
  const world = {
    self: 'Cutoff',
    exists: (name) => name === 'Cutoff',
    valueOf: () => 0, defaultOf: () => 0, choicesOf: () => [], rangeOf: () => ({ min: 0, max: 1, step: 0 }),
    setValue: () => {}, runAction: () => {},
    learnedOf: (name) => learnedLabel(learn.learnedOf(name)),
    learning: () => learn.learning(),
    learn: (name) => { calls.push(`learn ${name}`); learn.learn(name); },
    forget: (name) => { calls.push(`forget ${name}`); learn.forget(name); },
  };
  const menu = { opens: 'right-click', rows: [
    { id: 'learn', label: 'MIDI learn', action: 'learn' },
    { id: 'gone', label: 'Learn the other', action: 'learn', target: 'Nothing' },
  ] };
  let built = buildMenu(menu, world);
  assert.deepEqual(built.items.map((item) => [item.checked, item.hint, item.enabled]), [[false, '', true], [false, '', false]]);
  assert.equal(performMenuRow(built.runs.get('learn'), {}, world), true);
  assert.equal(buildMenu(menu, world).items[0].hint, 'waiting');
  learn.hear({ channel: 0, cc: 74, value: 5 });
  built = buildMenu(menu, world);
  assert.deepEqual([built.items[0].checked, built.items[0].hint], [true, 'CC 74']);
  performMenuRow(built.runs.get('learn'), {}, world);
  assert.deepEqual(calls, ['learn Cutoff', 'forget Cutoff']);
  assert.equal(buildMenu(menu, world).items[0].checked, false);
  // A world that knows nothing of learning (an older caller) greys nothing and breaks nothing.
  const plain = { ...world, learnedOf: undefined, learning: undefined, learn: undefined, forget: undefined };
  assert.equal(buildMenu(menu, plain).items[0].enabled, true);
  assert.equal(performMenuRow(buildMenu(menu, plain).runs.get('learn'), {}, plain), true);
});
