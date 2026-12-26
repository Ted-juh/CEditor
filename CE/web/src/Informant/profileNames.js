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
 */

import { buildInboundIndex, decodeInbound } from '../CE_Application/utils/inboundParameterIndex.js';
import { applyNrpnEvents, EMPTY_NRPN_STATE } from '../CE_Application/utils/nrpn.js';
import { expressionEventsFromHex } from '../CE_Application/utils/midiNoteInput.js';
import {
  decodeParameterValue,
  localParseDumpMessage,
  parseProfileJSON,
} from '../CE_Application/stores/deviceProfileLocalEngine.js';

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
  const nrpn = nrpnParameters(profile);
  const known = new Set(index.entries.flatMap((entry) => entry.parameterIds));
  for (const list of nrpn.values()) for (const entry of list) known.add(entry.id);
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

/**
 * The parameters an NRPN or RPN selects, by "nrpn:msb:lsb". The index cannot hold these: an NRPN is
 * four messages, and the index matches one. Which number a recipe selects is read from the recipe
 * (the two numbers it puts on CC 99 and 98, or 101 and 100); the value is still decoded by the
 * parameter's own encoder.
 */
function nrpnParameters(profile) {
  const recipes = new Map((profile.messageRecipes ?? []).map((recipe) => [String(recipe?.id ?? ''), recipe]));
  const byNumber = new Map();
  for (const parameter of profile.parameters ?? []) {
    const recipe = recipes.get(String(parameter?.messageRecipe ?? ''));
    const kind = String(recipe?.kind ?? '');
    if (kind !== 'nrpn' && kind !== 'rpn') continue;
    const msb = Number(recipe.parameterMsb);
    const lsb = Number(recipe.parameterLsb);
    if (!Number.isInteger(msb) || !Number.isInteger(lsb)) continue;
    const key = `${kind}:${msb}:${lsb}`;
    if (!byNumber.has(key)) byNumber.set(key, []);
    // Korg's data entry: the low `lowBits` bits first, on a controller of their own (CC 63 on the
    // minilogue family), then the rest on CC 6, as deviceProfileLocalEngine builds it.
    const low = Number.isInteger(recipe.lowBitsController) && Number.isInteger(recipe.lowBits)
      ? { controller: recipe.lowBitsController, bits: recipe.lowBits } : null;
    byNumber.get(key).push({ id: String(parameter.id), resolution: Number(recipe.valueResolution) === 14 ? 14 : 7, low });
  }
  return byNumber;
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
  const lowControllers = new Set([...loaded.nrpn.values()].flat().filter((e) => e.low).map((e) => e.low.controller));
  const inputs = new Map();
  const memory = (input) => {
    if (!inputs.has(input)) inputs.set(input, { nrpn: EMPTY_NRPN_STATE, values: {}, low: {} });
    return inputs.get(input);
  };

  // The number an NRPN carried, read by the parameter's own decoder. The wire is given as an
  // unsigned 14-bit pair whatever order the parameter keeps its bytes in elsewhere, because that is
  // how the engine puts a 14-bit value on CC 6 and 38.
  const nrpnValue = (entry, reading, low) => {
    const parameter = parameters.get(entry.id);
    if (entry.low) {
      const number = (reading.value7 << entry.low.bits) | ((low ?? 0) & ((1 << entry.low.bits) - 1));
      return decodeParameterValue({ ...parameter, encoding: { ...parameter?.encoding, type: 'u14' } }, [number >> 7, number & 0x7f]);
    }
    if (entry.resolution === 14) {
      return decodeParameterValue({ ...parameter, encoding: { ...parameter?.encoding, type: 'u14' } }, [reading.value14 >> 7, reading.value14 & 0x7f]);
    }
    return decodeParameterValue(parameter, [reading.value7]);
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

  // The candidates whose declared range holds the number this NRPN carried; all of them when
  // none or several do.
  const byRange = (entries, reading, low) => {
    const inRange = entries.filter((entry) => {
      const range = parameters.get(entry.id)?.range;
      if (!range || !Number.isFinite(range.min) || !Number.isFinite(range.max)) return false;
      const number = entry.low ? (reading.value7 << entry.low.bits) | ((low ?? 0) & ((1 << entry.low.bits) - 1))
        : entry.resolution === 14 ? reading.value14 : reading.value7;
      return number >= range.min && number <= range.max;
    });
    return inRange.length === 1 ? inRange : entries;
  };

  function name(bytes, input = '') {
    if (!bytes?.length) return null;
    const own = memory(input);
    const hex = bytes.map(hex2).join(' ');
    const status = bytes[0];

    if ((status & 0xf0) === 0xb0) {
      // Korg's low bits, for the Data Entry that follows, when the NRPN selected on the channel is
      // one that takes them. Taken before the assembler sees the CC: the NTS-1 sends them on CC 38,
      // which would otherwise read as the Data Entry's fine half.
      const channel = (status & 0x0f) + 1;
      const selected = own.nrpn.channels?.[channel];
      if (lowControllers.has(bytes[1]) && selected?.msb !== undefined && selected?.lsb !== undefined) {
        const entries = loaded.nrpn.get(`${selected.kind}:${selected.msb}:${selected.lsb}`) ?? [];
        if (entries.some((entry) => entry.low?.controller === bytes[1])) {
          own.low[channel] = bytes[2] ?? 0;
          return { plumbing: true };
        }
      }
      // 127:127 is MIDI's "nothing selected", and the assembler reads no Data Entry after it. The
      // MiniNova puts its arpeggiator switch there all the same; a profile that says so is believed.
      // The OB-6 does the same with a 14-bit value, whose fine half follows on CC 38.
      const nulled = selected?.msb === 127 && selected?.lsb === 127
        ? loaded.nrpn.get(`${selected.kind}:127:127`) ?? [] : [];
      if (nulled.length === 1 && (bytes[1] === 6 || bytes[1] === 38)) {
        const [entry] = nulled;
        const data = bytes[2] ?? 0;
        if (bytes[1] === 6) own.nullCoarse = { ...own.nullCoarse, [channel]: data };
        if (entry.resolution === 14 && bytes[1] === 6) return { plumbing: true };
        const coarse = bytes[1] === 6 ? data : own.nullCoarse?.[channel];
        if (coarse !== undefined) {
          const reading = { value7: coarse, value14: (coarse << 7) | (bytes[1] === 38 ? data : 0) };
          const value = nrpnValue(entry, reading, own.low[channel]);
          if (value !== null) return describe(entry.id, value);
        }
      }
      const { state, assembled } = applyNrpnEvents(own.nrpn, expressionEventsFromHex(hex));
      const moved = state !== own.nrpn;
      own.nrpn = state;
      for (const reading of assembled) {
        const kind = reading.kind === 'rpn' ? 'RPN' : 'NRPN';
        const sharing = loaded.nrpn.get(`${reading.kind}:${reading.parameterMsb}:${reading.parameterLsb}`) ?? [];
        // Some synths put several parameters on one number and tell them apart by the value: the
        // Hydrasynth's envelope delay is 3072-3199 on the NRPN that also carries its LFO waves.
        const matches = sharing.length > 1 ? byRange(sharing, reading, own.low[reading.channel]) : sharing;
        if (matches.length > 1) {
          return {
            name: alternatives(matches.map((entry) => entry.id)),
            value: `${reading.value7}: ${matches.length} parameters send the same message`,
          };
        }
        if (matches.length === 1) {
          const value = nrpnValue(matches[0], reading, own.low[reading.channel]);
          delete own.low[reading.channel];
          if (value !== null) return describe(matches[0].id, value);
        }
        return { name: `${kind} ${reading.parameterMsb}:${reading.parameterLsb}`, value: `${reading.value7} (not in this profile)` };
      }
      // CC 99, 98, 101 and 100 only choose which NRPN the next Data Entry is for, unless the
      // profile has a parameter on that controller of its own: the PRO-800 sends a fine VCA decay
      // on CC 100. Then it is that parameter, and the selection is still followed.
      if (moved) {
        const asCc = safe(() => decodeInbound(loaded.index, hex, own.values));
        if (asCc?.parameterId) {
          own.values[asCc.parameterId] = asCc.value;
          return describe(asCc.parameterId, asCc.value);
        }
        return { plumbing: true };
      }
    }

    const hit = safe(() => decodeInbound(loaded.index, hex, own.values));
    if (hit?.parameterId) {
      own.values[hit.parameterId] = hit.value;
      return describe(hit.parameterId, hit.value);
    }

    // A dump after a single parameter: some profiles declare a one-parameter reply as a dump too
    // (the Matriarch's global settings), and its parameter's name says more than "Dump".
    if (status === 0xf0) {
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
