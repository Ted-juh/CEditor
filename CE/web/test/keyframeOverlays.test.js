import test from 'node:test';
import assert from 'node:assert/strict';
import { keyframeOverlays, setKeyframeOverlay } from '../src/CE_Application/stores/keyframeOverlays.js';

test('only clearing an existing keyframe overlay notifies subscribers', (t) => {
  const updates = [];
  t.after(keyframeOverlays.subscribe((value) => updates.push(value)));
  updates.length = 0; // Ignore the initial subscription value.

  setKeyframeOverlay('cutoff', null);
  setKeyframeOverlay('cutoff', {});
  assert.equal(updates.length, 0);

  const pose = { rotation: 45 };
  setKeyframeOverlay('cutoff', pose);
  setKeyframeOverlay('cutoff', null);
  assert.deepEqual(updates, [{ cutoff: pose }, {}]);
});
