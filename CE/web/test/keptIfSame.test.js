// keptIfSame.test.js — the props the preview surface hands a control again, when they say what they
// said before (utils/keptIfSame.js). Every write to any control replaces the panel, and every
// control's props were worked out afresh from it: new objects, so every control on the panel redrew.
// Storm's 380 controls made one meter's reading 300 ms of work, 2026-12-03.

import test from 'node:test';
import assert from 'node:assert/strict';
import { samePlain, keptIfSame } from '../src/CE_Application/utils/keptIfSame.js';

test('plain objects and arrays are the same when they hold the same, key for key and in order', () => {
  assert.ok(samePlain({ a: 1, b: [1, { c: 'x' }] }, { a: 1, b: [1, { c: 'x' }] }));
  assert.ok(samePlain(Object.assign(Object.create(null), { a: 1 }), { a: 1 }), 'with no prototype too');
  assert.ok(!samePlain({ a: 1, b: 2 }, { b: 2, a: 1 }), 'the order a control\'s sections come in is part of it');
  assert.ok(!samePlain({ a: 1 }, { a: 1, b: undefined }));
  assert.ok(!samePlain([1, 2], { 0: 1, 1: 2 }));
  assert.ok(!samePlain({ a: [1, 2] }, { a: [1, 3] }));
  assert.ok(samePlain(NaN, NaN));
  assert.ok(!samePlain(null, {}));
});

test('Maps and Sets are the same when they hold the same in the same order: a runtime keeps its transitions in Maps', () => {
  assert.ok(samePlain(new Map([['a', { x: 1 }]]), new Map([['a', { x: 1 }]])));
  assert.ok(!samePlain(new Map([['a', { x: 1 }]]), new Map([['a', { x: 2 }]])));
  assert.ok(!samePlain(new Map([['a', 1], ['b', 2]]), new Map([['b', 2], ['a', 1]])));
  assert.ok(samePlain(new Set(['a', 'b']), new Set(['a', 'b'])));
  assert.ok(!samePlain(new Set(['a']), new Map([['a', 'a']])), 'a Set is not a Map');
  assert.ok(!samePlain(new Set(['a']), new Set(['a', 'b'])));
});

test('anything else is the same only as itself: nothing is called unchanged that might not be', () => {
  class Box { constructor(v) { this.v = v; } }
  const box = new Box(1);
  assert.ok(samePlain(box, box));
  assert.ok(!samePlain(new Box(1), new Box(1)));
  assert.ok(!samePlain(new Date(0), new Date(0)));
  assert.ok(!samePlain({ when: new Date(0) }, { when: new Date(0) }));
});

test('the props from before are handed back when nothing in them changed, and a handler is any handler', () => {
  const before = { control: { id: 'k', value: 0.5 }, runtime: { transitions: new Map() }, onPick: () => 1 };
  const again = { control: { id: 'k', value: 0.5 }, runtime: { transitions: new Map() }, onPick: () => 2 };
  assert.equal(keptIfSame(before, again), before);
  const moved = { ...again, control: { id: 'k', value: 0.6 } };
  assert.equal(keptIfSame(before, moved), moved, 'a value written is a change');
  const fewer = { control: again.control, runtime: again.runtime };
  assert.equal(keptIfSame(before, fewer), fewer, 'a prop gone is a change');
  const renamed = { control: again.control, runtime: again.runtime, onDrop: again.onPick };
  assert.equal(keptIfSame(before, renamed), renamed, 'and so is one named differently');
  const notAFunction = { ...again, onPick: null };
  assert.equal(keptIfSame(before, notAFunction), notAFunction, 'a handler taken away is a change');
  assert.equal(keptIfSame(null, again), again, 'nothing from before: the new');
  assert.equal(keptIfSame(before, null), null);
});
