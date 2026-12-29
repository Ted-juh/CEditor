import { checksumBytes } from './utils/checksums.js';
import { bytesFromHex } from './utils/inboundParameterIndex.js';
import { inboundIndexFor } from './stores/inboundIndexCache.js';
import { createNrpnReader, decodeInboundWithNrpn } from './utils/inboundNrpn.js';
import { activeMidiControlBindings, matchesMidiControl, midiControlValue } from './utils/midiControlBindings.js';
import { EMPTY_NRPN_STATE, applyNrpnEvents } from './utils/nrpn.js';
import { expressionEventsFromHex } from './utils/midiNoteInput.js';
import { playerDeviceTarget } from './utils/playerStartup.js';
import { flatControls } from './utils/containment.js';

// The shared index matches prefixes for MIDI learn. Before recording a
// Roland edit, also check its complete wire length and address/data checksum.
// Otherwise a rejected bulk dump could edit the first parameter in the dump.
function rolandEdits(entry) {
  const edits = new Map();
  if (!entry) return edits;
  const recipes = new Map();
  for (const recipe of entry.profile.messageRecipes ?? []) {
    const check = recipe.checksum;
    if (check?.type !== 'roland-7bit' || check.from !== '$address' || check.to !== '$encodedValue') continue;
    const template = recipe.template;
    if (Array.isArray(template) && template.slice(-4).join() === '$address,$encodedValue,$checksum,F7')
      recipes.set(recipe.id, template.length - 4);
  }
  if (!recipes.size) return edits;
  for (const { members } of entry.index.entries) {
    for (const member of members) {
      if (member.prefix[0] !== 0xf0) continue;
      const start = recipes.get(entry.parameterById[member.parameterId]?.messageRecipe);
      if (start !== undefined) edits.set(member.parameterId, { start, length: member.messageLength });
    }
  }
  return edits;
}

function validEdit(rule, hex) {
  if (!rule || !/^f0/i.test(hex)) return true;
  const bytes = bytesFromHex(hex);
  if (bytes.length !== rule.length || bytes.at(-1) !== 0xf7) return false;
  const data = bytes.slice(rule.start, -2);
  return data.every(byte => byte < 128) && checksumBytes('roland-7bit', data)[0] === bytes.at(-2);
}

export function createFeedback(panel, profiles) {
  const { deviceRole } = playerDeviceTarget(panel);
  const profile = profiles[deviceRole];
  const entry = profile && inboundIndexFor(profile.id, JSON.stringify(profile));
  const checks = rolandEdits(entry);
  let reader = entry && createNrpnReader(entry.nrpn);
  let values = Object.create(null);
  const exported = panel.exportParameters ?? [];
  const params = new Map(exported.map((p, i) => [p.path ?? p.id, i]));
  const targets = new Map();
  const raw = [];
  for (const control of flatControls(panel.controls ?? [])) {
    const kids = control?._children;
    if (kids?.DeviceBindings?.enabled === false) continue;
    const target = b => params.get(kids?.Core?.name + '.' + (b.port ?? 'value'));
    for (const b of kids?.DeviceBindings?.bindings ?? []) {
      if (b.deviceRole && b.deviceRole !== deviceRole) continue;
      if ((b.kind ?? 'deviceParameter') !== 'deviceParameter' || !b.parameterId || b.feedback?.receiveUpdates === false) continue;
      const index = target(b);
      if (index !== undefined) targets.set(b.parameterId, { index, rows: kids.Value?.rows });
    }
    for (const b of activeMidiControlBindings(control)) {
      const index = target(b);
      if (index !== undefined && b.feedback?.receiveUpdates !== false) raw.push({ index, b });
    }
  }
  let state = EMPTY_NRPN_STATE;
  return hex => {
    const result = {};
    // Opening the page hands the input stream over to its own reader.
    if (!hex) {
      state = EMPTY_NRPN_STATE;
      reader = entry && createNrpnReader(entry.nrpn);
      values = Object.create(null);
      return result;
    }
    if (raw.length) {
      const assembly = applyNrpnEvents(state, expressionEventsFromHex(hex));
      state = assembly.state;
      for (const event of [...assembly.passthrough, ...assembly.assembled]) {
        for (const { index, b } of raw) {
          if (matchesMidiControl(b, event)) result[index] = midiControlValue(b, event);
        }
      }
    }
    if (reader) {
      const hit = decodeInboundWithNrpn(entry, reader, hex, values, profile.variables ?? {});
      if (hit && validEdit(checks.get(hit.parameterId), hex)) {
        values[hit.parameterId] = hit.value;
        const target = targets.get(hit.parameterId) ?? targets.get(hit.parameterId.replace(/^tone1\./, ''));
        if (target) {
          const { index, rows } = target;
          let v = hit.value;
          if (rows?.length) {
            const choices = rows.filter(row => !row.isHeader);
            const row = choices.find(r => Number(r.sendValue) === Number(v)) ?? choices.find(r => String(r.receiveValue) === String(v));
            if (!row) return result;
            const p = exported[index];
            v = p.choiceMode === 'value' ? p.choiceValues.indexOf(String(row.internalValue ?? row.id)) : choices.indexOf(row);
            if (v < 0) return result;
          }
          if (Number.isFinite(v)) result[index] = v;
        }
      }
    }
    return result;
  };
}
