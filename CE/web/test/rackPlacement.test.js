import test from 'node:test';
import assert from 'node:assert/strict';
import {rackPlacement, applyRackPlacement} from '../src/CE_Application/utils/rackPlacement.js';

const full = {partId:'a', keyLow:0, keyHigh:127};
test('a bass takes the keys below the split, and flipping it reverses both zones', () => {
  for (const [flip, expected] of [[false,[0,47,48,127]], [true,[48,127,0,47]]]) {
    const existing = {...full}, target = {};
    const plan = rackPlacement([existing],48,'Bass', '', flip);
    applyRackPlacement([existing],target,plan);
    assert.deepEqual([target.keyLow,target.keyHigh,existing.keyLow,existing.keyHigh],expected);
  }
});
test('a pad layers on the sounding zone and dropping on a band selects the exact zone', () => {
  const narrower = {partId:'b',keyLow:40,keyHigh:72};
  assert.deepEqual(rackPlacement([narrower,full],48,'Pads'),{low:40,high:72,layerId:'b',changes:[]});
  assert.equal(rackPlacement([narrower,full],48,'Bass','a').layerId,'a');
  assert.ok(rackPlacement([narrower,full],48,'Pad','',true).changes.length === 2);
});
test('a split cannot remove the entire playable range of a previous part', () => {
  assert.equal(rackPlacement([full],0,'Keys'),null);
  assert.equal(rackPlacement([{partId:'b',keyLow:0,keyHigh:20}],48,'Bass'),null);
});
