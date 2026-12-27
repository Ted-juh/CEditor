// monitorNames.test.js — CONspire's MIDI tab names what a device sends (plan step 8.3).
//
// The tab names from each device role's own profile, through INFOrmant's namer and the shared
// inbound index, and with NRPN memory of its own: the session's reader, which follows knobs on the
// panel, must not be stepped a second time by the monitor.

import test from 'node:test';
import assert from 'node:assert/strict';
import { fileURLToPath } from 'node:url';

import { createMonitorRows } from '../src/shared/midiMonitorList.js';
import { createMonitorNamer } from '../src/CE_Application/stores/monitorNames.js';
import { clearInboundIndexCache } from '../src/CE_Application/stores/inboundIndexCache.js';
import { readText } from './support/readText.mjs';

const hydrasynth = readText(fileURLToPath(new URL('../../profiles/test/asm-hydrasynth.mo-device.json', import.meta.url)));
const hydraId = JSON.parse(hydrasynth).id;

// The JP-08 sends its Upper and Lower parts on the same CC 74, each on the channel the role sets.
const jp08 = readText(fileURLToPath(new URL('../../profiles/test/roland-jp-08.mo-device.json', import.meta.url)));
const jp08Id = JSON.parse(jp08).id;
const jp08Role = { role: 'primary', profileId: jp08Id, variables: { channel: 5, lowerChannel: 6 } };
const jp08Names = Object.fromEntries(JSON.parse(jp08).parameters.map((p) => [p.id, p.name]));

function namerFor(mappings, sources) {
  clearInboundIndexCache();
  return createMonitorNamer({ mappings: () => mappings, sources: () => sources });
}

const bytes = (hex) => hex.trim().split(/\s+/).map((b) => parseInt(b, 16));
const event = (eventId, hex, deviceRole = 'primary', direction = 'in') => ({
  eventId, monitorKey: `id:${eventId}`, timestamp: '2026-12-27T10:00:00.000Z', direction, deviceRole, messageType: 'cc', hex,
});

test("a CC is named from the role's profile, on the channels the role sets", () => {
  const { nameOf } = namerFor({ primary: jp08Role }, { [jp08Id]: { source: jp08 } });
  const lower = nameOf(bytes('B5 4A 40'), 'primary');
  assert.equal(lower?.parameterId, 'lower.vcf.cutoff');
  assert.equal(lower?.name, jp08Names['lower.vcf.cutoff']);
  assert.equal(nameOf(bytes('B4 4A 20'), 'primary')?.parameterId, 'upper.vcf.cutoff');
});

test('a role without a profile, or whose profile has not arrived, names nothing', () => {
  assert.equal(namerFor({ primary: { role: 'primary' } }, {}).nameOf(bytes('B5 4A 40'), 'primary'), null);
  assert.equal(namerFor({ primary: jp08Role }, {}).nameOf(bytes('B5 4A 40'), 'primary'), null);
});

test("an NRPN is named when its value arrives, and its selector CCs are plumbing", async () => {
  const { localCompileParameter } = await import('../src/CE_Application/stores/deviceProfileLocalEngine.js');
  const { nameOf } = namerFor(
    { primary: { role: 'primary', profileId: hydraId } },
    { [hydraId]: { source: hydrasynth } });
  const parts = localCompileParameter(JSON.parse(hydrasynth), { parameterId: 'osc.allOscCent', value: 64 })
    .hex.match(/(?:[0-9A-F]{2} ?){3}/g).map((m) => m.trim());
  const named = parts.map((hex) => nameOf(bytes(hex), 'primary'));
  assert.deepEqual(named.slice(0, 2).map((n) => n?.plumbing), [true, true]);
  assert.equal(named.at(-1)?.parameterId, 'osc.allOscCent');
});

test("two roles keep their own NRPN memory", async () => {
  const { localCompileParameter } = await import('../src/CE_Application/stores/deviceProfileLocalEngine.js');
  const { nameOf } = namerFor(
    { a: { role: 'a', profileId: hydraId }, b: { role: 'b', profileId: hydraId } },
    { [hydraId]: { source: hydrasynth } });
  const [s99, s98, ...value] = localCompileParameter(JSON.parse(hydrasynth), { parameterId: 'osc.allOscCent', value: 64 })
    .hex.match(/(?:[0-9A-F]{2} ?){3}/g).map((m) => m.trim());
  nameOf(bytes(s99), 'a');
  nameOf(bytes(s98), 'a');
  // b never selected that NRPN, so its Data Entry is not osc.allOscCent.
  assert.notEqual(value.map((hex) => nameOf(bytes(hex), 'b')).at(-1)?.parameterId, 'osc.allOscCent');
  assert.equal(value.map((hex) => nameOf(bytes(hex), 'a')).at(-1)?.parameterId, 'osc.allOscCent');
});

test('a remapped role starts its NRPN memory afresh', async () => {
  const { localCompileParameter } = await import('../src/CE_Application/stores/deviceProfileLocalEngine.js');
  const mappings = { primary: { role: 'primary', profileId: hydraId, midiInput: { id: 'a' } } };
  clearInboundIndexCache();
  const { nameOf } = createMonitorNamer({ mappings: () => mappings, sources: () => ({ [hydraId]: { source: hydrasynth } }) });
  const [s99, s98, ...value] = localCompileParameter(JSON.parse(hydrasynth), { parameterId: 'osc.allOscCent', value: 64 })
    .hex.match(/(?:[0-9A-F]{2} ?){3}/g).map((m) => m.trim());
  nameOf(bytes(s99), 'primary');
  nameOf(bytes(s98), 'primary');
  mappings.primary = { ...mappings.primary, midiInput: { id: 'b' } };
  assert.notEqual(value.map((hex) => nameOf(bytes(hex), 'primary')).at(-1)?.parameterId, 'osc.allOscCent');
});

test('the tab names each event once: a log pushed again is not read again', async () => {
  const { localCompileParameter } = await import('../src/CE_Application/stores/deviceProfileLocalEngine.js');
  let calls = 0;
  const { nameOf } = namerFor(
    { primary: { role: 'primary', profileId: hydraId } },
    { [hydraId]: { source: hydrasynth } });
  const rows = createMonitorRows((...args) => { calls += 1; return nameOf(...args); });
  const parts = localCompileParameter(JSON.parse(hydrasynth), { parameterId: 'osc.allOscCent', value: 64 })
    .hex.match(/(?:[0-9A-F]{2} ?){3}/g).map((m) => m.trim());
  const log = parts.map((hex, i) => event(i + 1, hex));
  const first = rows(log);
  assert.equal(calls, parts.length);
  // The engine pushes its whole log on every message.
  const again = rows([...log, event(parts.length + 1, 'B0 66 5A', 'primary', 'out')]);
  assert.equal(calls, parts.length, 'old events are not named again, and a sent one is not named at all');
  assert.match(first.at(-1).parameter, /osc|Cent|Osc/i);
  assert.equal(again.at(-2).parameter, first.at(-1).parameter);
});

test("a parameter's name is searched and copied with the rest of the line", async () => {
  const { monitorEventLine, filterMonitorEvents } = await import('../src/CE_Application/utils/midiMonitor.js');
  const row = { ...event(1, 'B0 66 5A'), parameter: 'FILTER Cutoff = 90' };
  assert.match(monitorEventLine(row), /FILTER Cutoff = 90/);
  assert.equal(filterMonitorEvents([row], { search: 'filter cutoff' }).length, 1);
});

test("the editor takes nothing of INFOrmant's but its namer", async () => {
  // INFOrmant is a program of its own; the editor borrows its pure naming module (which reaches only
  // the editor's own MIDI readers, as informantPage.test.js holds) and none of its page.
  const { readdirSync, readFileSync } = await import('node:fs');
  const path = await import('node:path');
  const root = fileURLToPath(new URL('../src/CE_Application/', import.meta.url));
  const offenders = [];
  const walk = (dir) => {
    for (const entry of readdirSync(dir, { withFileTypes: true })) {
      const file = path.join(dir, entry.name);
      if (entry.isDirectory()) { walk(file); continue; }
      if (!/\.(js|svelte)$/.test(entry.name)) continue;
      for (const m of readFileSync(file, 'utf8').matchAll(/^\s*import\s+(?:[^;'"]*?\sfrom\s+)?['"]([^'"]*Informant\/[^'"]+)['"]/gm)) {
        if (!m[1].endsWith('/Informant/profileNames.js')) offenders.push(`${path.relative(root, file)} imports ${m[1]}`);
      }
    }
  };
  walk(root);
  assert.deepEqual(offenders, []);
});
