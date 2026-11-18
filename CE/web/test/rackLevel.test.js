import test from 'node:test';
import assert from 'node:assert/strict';
import { evenLevel } from '../src/CE_Application/utils/rackLevel.js';
test('gain matching uses the other measured parts and respects fader limits', () => {
  const a = {partId:'a',volume:1,measuredPeak:0.1,enabled:true};
  const b = {...a,partId:'b',measuredPeak:0.8};
  assert.equal(evenLevel(a,[a,b]).gain,2);
  assert.ok(Math.abs(evenLevel(b,[a,b]).gain - 0.125) < 0.00001);
  assert.equal(evenLevel(a,[a,{...b,mute:true}]),null);
  assert.equal(evenLevel(a,[a,{...b,measuredPeak:0.13}]),null);
  assert.equal(evenLevel({...a,volume:0},[a,b]),null);
});
