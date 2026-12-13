import assert from 'node:assert/strict';
import test from 'node:test';
import { rackNoteStatus } from '../src/CE_Application/utils/rackNote.js';

const part = {enabled:true, channel:0, keyLow:40, keyHigh:60, velocityLow:10, velocityHigh:100, hasInstrument:true};
const hit = {note:60, channel:2, velocity:100};
test('rack diagnostics follow the MIDI path and include the range boundaries', () => {
  assert.equal(rackNoteStatus(part, hit), 'Sounding');
  assert.equal(rackNoteStatus({...part, enabled:false, channel:3}, hit), 'Off');
  assert.equal(rackNoteStatus({...part, channel:3, mute:true}, hit), 'Other channel');
  assert.equal(rackNoteStatus({...part, mute:true}, {...hit, note:61}), 'Outside key range');
  assert.equal(rackNoteStatus(part, {...hit, velocity:9}), 'Too soft');
  assert.equal(rackNoteStatus(part, {...hit, velocity:101}), 'Too hard');
  assert.equal(rackNoteStatus({...part, mute:true}, hit), 'Muted');
  assert.equal(rackNoteStatus(part, hit, true), 'Another part is solo');
});
