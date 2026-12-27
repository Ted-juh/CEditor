import test from 'node:test';
import assert from 'node:assert/strict';
import {
  createMonitorRows, filterMonitorRows, monitorCopyText, atFollowEdge, monitorRange,
} from '../src/shared/midiMonitorList.js';

const log = (eventId, hex, extra = {}) => ({
  eventId, monitorKey: 'id:' + eventId, timestamp: '2026-12-26T10:11:12.34Z',
  direction: 'in', deviceRole: 'Keys', messageType: 'cc', hex, status: 'ok', ...extra,
});
const input = (number, hex, extra = {}) => ({
  number, port: 4, portName: 'Synth', t: 1234, channel: 1, kind: 'CC', hex, ...extra,
});

test('a replaced window names only new keys, in arrival order, even across a scroll or search', () => {
  const calls = [];
  const read = createMonitorRows((bytes, role) => {
    calls.push([role, ...bytes]);
    return bytes[1] === 6 ? { name: 'Noise', value: 0 } : { plumbing: true };
  });
  const a = log(8, 'B0 63 00'), b = log(9, 'B0 62 14'), c = log(10, 'B0 06 00');
  const first = read([a, b]);
  const second = read([{ ...b }, c, { ...c }]);
  assert.equal(first[1], second[0]);
  assert.equal(second[0].plumbing, true);
  assert.equal(second[1].timestamp, c.timestamp);
  assert.equal(second[1].key, 'id:10');
  assert.deepEqual(filterMonitorRows(second, { search: ' noise ', newestFirst: true }), [second[1]]);
  assert.equal(second[1].parameter, 'Noise = 0');
  read([a, b, c]);
  read([]);
  read([a, b, c]);
  assert.deepEqual(calls, [['Keys', 176, 99, 0], ['Keys', 176, 98, 20], ['Keys', 176, 6, 0]]);
});

test('equal messages with different keys are separate, including legacy occurrence keys', () => {
  let calls = 0;
  const read = createMonitorRows(() => { calls++; });
  const a = { monitorKey: 'same:0', hex: '90 34 56' };
  const b = { ...a, monitorKey: 'same:1' };
  assert.equal(read([a, b]).length, 2);
  read([{ ...a }, { ...b }]);
  read([]);
  read([a, b]);
  assert.equal(calls, 2);
  assert.throws(() => read([{}]), /stable key/);
});

test('input port identity and time survive, and incomplete or previously named data stays out of the reader', () => {
  const calls = [];
  const read = createMonitorRows((bytes, port) => {
    calls.push([port, bytes]);
    return { name: 'Filter', value: 'open' };
  });
  const rows = read([
    input(1, 'b0 4a 00'), input(2, 'F0 42 00', { length: 9 }), input(3, 'F0 42'),
    input(4, 'B0 xx 00'), input(5, 'B0 63 00', { plumbing: true }),
    input(6, 'B0 4A 00', { parameter: 'Already named' }),
  ]);
  assert.deepEqual(calls, [[4, [176, 74, 0]]]);
  assert.equal(rows[0].timestamp, 1234);
  assert.equal(rows[0].key, 1);
  assert.equal(rows[5].parameter, 'Already named');
  assert.equal(monitorCopyText(rows.slice(0, 1)), '1.234 s  in  Synth  1  CC  Filter = open  b0 4a 00');
});

test('outgoing meaning is retained, filters and copy cover the whole result in display order', () => {
  let calls = 0;
  const rows = createMonitorRows(() => { calls++; })([
    log(1, 'B0 01 02'), log(2, 'B0 01 03', { direction: 'out', semantic: 'Pitch', status: 'Not sent' }),
    log(3, 'B0 01 04', { direction: 'out', semantic: 'Pitch', status: 'ERROR' }),
    log(4, 'B0 01 05', { direction: 'out', semantic: 'Pitch', status: 'ok' }),
  ]);
  assert.equal(calls, 1);
  const filtered = filterMonitorRows(rows, {
    direction: 'out', device: 'Keys', type: 'cc', failuresOnly: true, search: 'pitch', newestFirst: true,
  });
  assert.deepEqual(filtered, [rows[2], rows[1]]);
  assert.equal(monitorCopyText(filtered),
    '10:11:12.340  out  Keys  cc  Pitch  B0 01 04  ERROR\n10:11:12.340  out  Keys  cc  Pitch  B0 01 03  Not sent');
  assert.equal(monitorCopyText([]), '');
  assert.equal(rows[0].eventId, 1);
});

test('follow tracks the correct edge and pauses when the reader scrolls away', () => {
  const viewport = { scrollTop: 792, clientHeight: 200, scrollHeight: 1000 };
  assert.ok(atFollowEdge(viewport));
  assert.ok(!atFollowEdge(viewport, true));
  assert.ok(!atFollowEdge({ ...viewport, scrollTop: 791 }));
  assert.ok(atFollowEdge({ ...viewport, scrollTop: 0 }, true));
});

test('virtual range includes partial rows and clamps after the list shrinks', () => {
  const view = { scrollTop: 205, clientHeight: 60 };
  assert.deepEqual(monitorRange(5000, view, 20, 1), { start: 9, end: 15, before: 180, after: 99700 });
  assert.deepEqual(monitorRange(5, view, 20, 0), { start: 2, end: 5, before: 40, after: 0 });
  assert.deepEqual(monitorRange(0, view, 20), { start: 0, end: 0, before: 0, after: 0 });
  assert.throws(() => monitorRange(5, view, 0), RangeError);
});
