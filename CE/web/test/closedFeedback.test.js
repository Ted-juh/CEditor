import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { createFeedback } from '../src/CE_Application/closedFeedback.js';

const read = file => JSON.parse(readFileSync(new URL(file, import.meta.url), 'utf8'));

test('closed GAIA follows CC and DT1 using the exported cutoff index', () => {
  const panel = read('../../panels/Roland GAIA SH-01.conspire');
  const receive = createFeedback(panel, {
    'Roland GAIA SH-01': read('../../profiles/test/roland-gaia-sh01.mo-device.json'),
  });
  assert.deepEqual(receive('90 30 7F'), {});
  // OSC wave is the profile choice 'tri', exported as index 3.
  assert.deepEqual(receive('F0 41 10 00 00 41 12 10 00 01 00 03 6C F7'), { 13: 3 });
  for (const value of [100, 20, 0]) {
    assert.deepEqual(receive('B0 66 ' + value.toString(16).padStart(2, '0')), { 28: value });
  }
  assert.deepEqual(receive('F0 41 10 00 00 41 12 10 00 01 0C 7F 64 F7'), { 28: 127 });
  assert.deepEqual(receive('F0 41 10 00 00 41 12 10 00 01 0C 34 3B F7'), {}); // stale checksum
  assert.deepEqual(receive('F0 41 10 00 00 41 12 10 00 01 0C 28 3B'), {}); // no end
  // Native dump handling declined the packet. A longer payload must never
  // turn into a single edit at its first address, even with a valid checksum.
  assert.deepEqual(receive('F0 41 10 00 00 41 12 10 00 01 0C 28 01 3A F7'), {});
  assert.deepEqual(receive('F0 41 11 00 00 41 12 10 00 01 0C 28 3B F7'), { 28: 40 });
});

test('raw feedback respects channel, controller and receive switches without a profile', () => {
  const binding = { kind: 'midiControl', message: 'cc', controller: 7, channel: 2 };
  const section = { bindings: [binding] };
  const make = () => createFeedback({
    controls: [{ _children: { Core: { name: 'level' }, DeviceBindings: section } }],
    exportParameters: [{ path: 'level.value' }],
  }, {});
  const receive = make();
  assert.deepEqual(receive('B0 07 50'), {});
  assert.deepEqual(receive('B1 08 50'), {});
  assert.deepEqual(receive('B1 07 50'), { 0: 80 });
  binding.feedback = { receiveUpdates: false };
  assert.deepEqual(make()('B1 07 50'), {});
  delete binding.feedback;
  section.enabled = false;
  assert.deepEqual(make()('B1 07 50'), {});
});
