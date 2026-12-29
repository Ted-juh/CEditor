import test from 'node:test';
import assert from 'node:assert/strict';
import { controlItem, mountedRenderItems } from '../src/CE_Application/utils/sceneryRenderPlan.js';
import { FIRST_SLICE, initialMountCount } from '../src/CE_Application/utils/progressiveMount.js';

test('a ground hold cannot push the mounted tail into a later frame', () => {
  const ground = { type: 'ground', layer: 'front' };
  const tail = controlItem({});
  const items = [ground, tail];
  const held = Array.from({ length: 200 }, () => ({}));
  const holds = new Map([['front', { held }]]);
  const count = initialMountCount(items.length);
  assert.deepEqual(mountedRenderItems(items, count, holds), [ground, ...held.map(controlItem), tail]);
  assert.equal(mountedRenderItems(items, count, new Map()), items);
});

test('the first slice expands only its own grounds in paint order', () => {
  const items = Array.from({ length: 300 }, () => controlItem({}));
  items[FIRST_SLICE - 1] = { type: 'ground', layer: 'back' };
  items[FIRST_SLICE] = { type: 'ground', layer: 'front' };
  const back = {}, front = {};
  const holds = new Map([['back', { held: [back] }], ['front', { held: [front] }]]);
  const count = initialMountCount(items.length);
  assert.equal(count, FIRST_SLICE);
  assert.deepEqual(mountedRenderItems(items, count, holds), [
    ...items.slice(0, FIRST_SLICE), controlItem(back),
  ]);
  assert.deepEqual(mountedRenderItems(items, count + 2, holds).slice(-5), [
    items[count - 1], controlItem(back), items[count], controlItem(front), items[count + 1],
  ]);
});
