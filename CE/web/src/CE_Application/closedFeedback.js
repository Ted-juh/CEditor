import { inboundIndexFor } from './stores/inboundIndexCache.js';
import { createNrpnReader, decodeInboundWithNrpn } from './utils/inboundNrpn.js';
import { activeMidiControlBindings, matchesMidiControl, midiControlValue } from './utils/midiControlBindings.js';
import { EMPTY_NRPN_STATE, applyNrpnEvents } from './utils/nrpn.js';
import { expressionEventsFromHex } from './utils/midiNoteInput.js';
import { playerDeviceTarget } from './utils/playerStartup.js';
import { flatControls } from './utils/containment.js';

export function createFeedback(panel, profiles) {
  const { deviceRole } = playerDeviceTarget(panel);
  const profile = profiles[deviceRole];
  const entry = profile && inboundIndexFor(profile.id, JSON.stringify(profile));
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
      if (hit) {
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
