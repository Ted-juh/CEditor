/**
 * What a message means to the synth that sent it: "Filter Cutoff = 90" rather than "CC 74, 90".
 *
 * Plan step 8.2. The person chooses a device profile for an input, and only that profile is loaded
 * (the whole library is some 400 MB). Nothing here is new MIDI knowledge: it is the editor's own
 * reading of incoming MIDI, which already runs in the Player and behind MIDI learn, used as it is.
 *
 *   inboundParameterIndex.js   which parameter a CC or a single-parameter SysEx came from, and its
 *                              value, worked out by compiling each parameter (so it agrees with what
 *                              the editor sends, and with DeviceProfileEngine.cpp)
 *   nrpn.js                    an NRPN or RPN put back together from the CCs it is made of
 *   deviceProfileLocalEngine   a SysEx dump read into its parameters
 *
 * None of the three imports anything of the editor's, and test/informantPage.test.js holds that:
 * they are the only editor files INFOrmant's page may use.
 *
 * Shared: INFOrmant names what an input sends with it, and CONspire's MIDI tab what a device role
 * sends (plan step 8.3, CE_Application/stores/monitorNames.js).
 */

import { buildInboundIndex, decodeInbound } from '../CE_Application/utils/inboundParameterIndex.js';
import { buildNrpnTable, createNrpnReader } from '../CE_Application/utils/inboundNrpn.js';
import { localParseDumpMessage, parseProfileJSON } from '../CE_Application/stores/deviceProfileLocalEngine.js';

/**
 * Reads a profile's text and gets it ready to name messages.
 * @returns {{ ok: true, profile, index, nrpn: Map, summary } | { ok: false, error: string }}
 */
export function loadProfile(text) {
  const parsed = parseProfileJSON(text);
  if (!parsed.ok) return { ok: false, error: parsed.error };
  const profile = parsed.profile;
  if (!Array.isArray(profile.parameters) || !profile.parameters.length) {
    return { ok: false, error: 'This file has no parameters. Choose a device profile (.json).' };
  }
  let index;
  try {
    index = buildInboundIndex(profile);
  } catch (error) {
    return { ok: false, error: `This profile could not be read: ${error?.message ?? error}` };
  }
  const nrpn = buildNrpnTable(profile);
  const known = new Set(index.entries.flatMap((entry) => entry.parameterIds));
  for (const id of nrpn.parameters.keys()) known.add(id);
  return {
    ok: true,
    profile,
    index,
    nrpn,
    summary: {
      name: profileName(profile),
      parameters: profile.parameters.length,
      recognised: known.size,
      dumps: Array.isArray(profile.dumpDefinitions) ? profile.dumpDefinitions.length : 0,
    },
  };
}

export function profileName(profile) {
  const device = profile?.device ?? {};
  const words = [device.manufacturer, device.model ?? device.name].filter(Boolean).join(' ');
  return String(profile?.name || words || profile?.id || 'Device profile');
}

/** A parameter's value as words: its choice's label, its unit, or the number. */
export function valueText(parameter, value) {
  if (value === null || value === undefined) return '';
  if (Array.isArray(parameter?.choices)) {
    const choice = parameter.choices.find((c) => c?.value === value || String(c?.value) === String(value));
    if (choice) return String(choice.label ?? choice.id ?? value);
  }
  const mode = String(parameter?.display?.mode ?? '');
  if (mode === 'boolean' || parameter?.type === 'boolean') return value ? 'On' : 'Off';
  if (typeof value === 'string') return value.trimEnd();
  const unit = String(parameter?.display?.unit ?? '').trim();
  const precision = Number(parameter?.display?.precision);
  const number = Number.isInteger(precision) && precision >= 0 && precision <= 6 && typeof value === 'number'
    ? value.toFixed(precision) : String(value);
  return unit ? `${number} ${unit}` : number;
}

const hex2 = (b) => b.toString(16).toUpperCase().padStart(2, '0');

/**
 * A namer for one profile. Each input keeps its own memory: an NRPN's selection on one input says
 * nothing about another, and the fine half of a 14-bit CC goes with the coarse half before it.
 *
 * name(bytes, input) returns { name, value, group, parameterId } for one parameter, or
 * { name, value } for a dump (its name and how many values it held), or { plumbing: true } for a
 * CC that only chose which NRPN comes next (99, 98, 101, 100), or null when the profile does not
 * know the message.
 */
export function createNamer(loaded) {
  const parameters = new Map((loaded.profile.parameters ?? []).map((p) => [String(p.id), p]));
  const inputs = new Map();
  const memory = (input) => {
    if (!inputs.has(input)) inputs.set(input, { nrpn: createNrpnReader(loaded.nrpn), values: {} });
    return inputs.get(input);
  };

  const describe = (parameterId, value) => {
    const parameter = parameters.get(parameterId);
    return {
      parameterId,
      name: String(parameter?.name ?? parameterId),
      group: String(parameter?.group ?? ''),
      value: valueText(parameter, value),
    };
  };

  // "Cutoff (Layer A) or Cutoff (Layer B)": a name alone when the names differ, with its group
  // when two are called the same.
  const alternatives = (ids) => {
    const names = ids.map((id) => String(parameters.get(id)?.name ?? id));
    const repeated = new Set(names.filter((n, i) => names.indexOf(n) !== i));
    return ids.map((id, i) => {
      const group = String(parameters.get(id)?.group ?? '');
      return repeated.has(names[i]) && group ? `${names[i]} (${group})` : names[i];
    }).join(' or ');
  };

  // `variables` are the sender's own settings, where a profile tells two parameters apart only by
  // them: the JP-08's Upper and Lower parts are the same controller on the channel each part is on.
  // INFOrmant has none to give; CONspire passes the device role's.
  const asParameter = (hex, own, variables) => {
    const hit = safe(() => decodeInbound(loaded.index, hex, own.values, variables));
    if (!hit?.parameterId) return null;
    own.values[hit.parameterId] = hit.value;
    return describe(hit.parameterId, hit.value);
  };

  function name(bytes, input = '', variables = {}) {
    if (!bytes?.length) return null;
    const own = memory(input);
    const hex = bytes.map(hex2).join(' ');

    const nrpn = own.nrpn.read(bytes);
    if (nrpn?.parameterId) return describe(nrpn.parameterId, nrpn.value);
    if (nrpn?.ambiguous) {
      return { name: alternatives(nrpn.ambiguous), value: `${nrpn.value7}: ${nrpn.ambiguous.length} parameters send the same message` };
    }
    if (nrpn?.unknown) {
      const asCc = asParameter(hex, own, variables);
      if (asCc) return asCc;
      const { kind, msb, lsb } = nrpn.unknown;
      return { name: `${kind === 'rpn' ? 'RPN' : 'NRPN'} ${msb}:${lsb}`, value: `${nrpn.value7} (not in this profile)` };
    }
    // CC 99, 98, 101 and 100 only choose which NRPN the next Data Entry is for, unless the profile
    // has a parameter on that controller of its own: the PRO-800 sends a fine VCA decay on CC 100.
    if (nrpn?.plumbing) return (nrpn.selector && asParameter(hex, own, variables)) || { plumbing: true };

    const hit = asParameter(hex, own, variables);
    if (hit) return hit;

    // A dump after a single parameter: some profiles declare a one-parameter reply as a dump too
    // (the Matriarch's global settings), and its parameter's name says more than "Dump".
    if (bytes[0] === 0xf0) {
      const dump = safe(() => localParseDumpMessage(loaded.profile, hex));
      if (dump?.ok) {
        const count = Object.keys(dump.values ?? {}).length;
        return { name: `Dump: ${dump.dumpId || 'data'}`, value: `${count} ${count === 1 ? 'value' : 'values'}`, dump: true };
      }
    }
    return null;
  }

  return { name, forget: () => inputs.clear() };
}

function safe(read) {
  try {
    return read();
  } catch {
    return null;
  }
}
