/**
 * Which profile parameter an incoming NRPN or RPN set, and to what.
 *
 * inboundParameterIndex.js reads one message at a time, and an NRPN is not one message: it is CC 99
 * and 98 choosing a number, then CC 6 (and 38) carrying the value, and a MIDI input delivers them one
 * by one. So the index named no NRPN at all, and a synth's NRPN knob moved nothing on a panel. This
 * remembers the selection per channel (nrpn.js) and names the parameter when the value arrives.
 *
 * Which number a recipe selects is read from the recipe (parameterMsb and parameterLsb). The value is
 * decoded by the parameter's own decoder, given as the engine sends it: an unsigned 14-bit number on
 * CC 6 and 38 whatever byte order the parameter keeps elsewhere, or the 7-bit Data Entry alone.
 *
 * What synths do that the plain machine does not know, each from a profile in CE/profiles:
 *   - Korg sends the low bits first on a controller of their own (lowBitsController): CC 63 on the
 *     minilogue family, CC 38 on the NTS-1, where the machine would take them for the fine half.
 *   - The Hydrasynth puts several parameters on one number and tells them apart by the value's range.
 *   - The MiniNova and the OB-6 use 127:127, which MIDI reserves for "nothing selected".
 *   - Two parameters can send exactly the same message (the WAVE's two layers). Then both are
 *     returned as `ambiguous`, never one guessed.
 *
 * Imports nothing of the editor's stores, so INFOrmant's page uses it too.
 */

import { applyNrpnEvents, EMPTY_NRPN_STATE } from './nrpn.js';
import { expressionEventsFromHex } from './midiNoteInput.js';
import { decodeParameterValue } from '../stores/deviceProfileLocalEngine.js';
import { decodeInbound } from './inboundParameterIndex.js';

const SELECTORS = new Set([99, 98, 101, 100]);

/** The profile's NRPN and RPN parameters, by "nrpn:msb:lsb". Built once per profile. */
export function buildNrpnTable(profile) {
  const recipes = new Map((profile?.messageRecipes ?? []).map((recipe) => [String(recipe?.id ?? ''), recipe]));
  const parameters = new Map();
  const byNumber = new Map();
  for (const parameter of profile?.parameters ?? []) {
    const recipe = recipes.get(String(parameter?.messageRecipe ?? ''));
    const kind = String(recipe?.kind ?? '');
    if (kind !== 'nrpn' && kind !== 'rpn') continue;
    const msb = Number(recipe.parameterMsb);
    const lsb = Number(recipe.parameterLsb);
    if (!Number.isInteger(msb) || !Number.isInteger(lsb)) continue;
    const id = String(parameter.id);
    parameters.set(id, parameter);
    const key = `${kind}:${msb}:${lsb}`;
    if (!byNumber.has(key)) byNumber.set(key, []);
    const low = Number.isInteger(recipe.lowBitsController) && Number.isInteger(recipe.lowBits)
      ? { controller: recipe.lowBitsController, bits: recipe.lowBits } : null;
    byNumber.get(key).push({ id, resolution: Number(recipe.valueResolution) === 14 ? 14 : 7, low });
  }
  const lowControllers = new Set([...byNumber.values()].flat().filter((e) => e.low).map((e) => e.low.controller));
  return { byNumber, parameters, lowControllers, size: parameters.size };
}

const hexOf = (bytes) => bytes.slice(0, 3).map((b) => b.toString(16).padStart(2, '0')).join(' ');

function bytesOf(message) {
  if (Array.isArray(message)) return message;
  return String(message ?? '').trim().split(/\s+/).filter(Boolean).map((b) => parseInt(b, 16));
}

/**
 * A reader with memory of its own: one per MIDI input (or device role), because a selection on one
 * input says nothing about another.
 *
 * read(message) takes one message, as bytes or hex, and returns
 *   { parameterId, value }                    an NRPN of the profile's, complete
 *   { ambiguous: [ids], value7 }              several parameters send exactly this
 *   { unknown: { kind, msb, lsb }, value7 }   an NRPN the profile does not have (the CC may still
 *                                             be one of its own: the caller asks the index)
 *   { plumbing: true, selector: boolean }     a CC that only moved the machine along
 *   null                                      not NRPN at all: read it as an ordinary message
 * A `selector` CC may still be a parameter of its own (the PRO-800 sends one on CC 100): the caller
 * asks the index about it. The selection is followed either way.
 */
export function createNrpnReader(table) {
  let machine = EMPTY_NRPN_STATE;
  const low = {};
  const nullCoarse = {};

  const number = (entry, reading, lowBits) => {
    if (entry.low) return (reading.value7 << entry.low.bits) | ((lowBits ?? 0) & ((1 << entry.low.bits) - 1));
    return entry.resolution === 14 ? reading.value14 : reading.value7;
  };

  const decode = (entry, reading, lowBits) => {
    const parameter = table.parameters.get(entry.id);
    if (!entry.low && entry.resolution !== 14) return decodeParameterValue(parameter, [reading.value7]);
    const n = number(entry, reading, lowBits);
    return decodeParameterValue({ ...parameter, encoding: { ...parameter?.encoding, type: 'u14' } }, [n >> 7, n & 0x7f]);
  };

  // The candidates whose declared range holds the number; all of them when none or several do.
  const byRange = (entries, reading, lowBits) => {
    const inRange = entries.filter((entry) => {
      const range = table.parameters.get(entry.id)?.range;
      if (!range || !Number.isFinite(range.min) || !Number.isFinite(range.max)) return false;
      const n = number(entry, reading, lowBits);
      return n >= range.min && n <= range.max;
    });
    return inRange.length === 1 ? inRange : entries;
  };

  const settle = (entries, reading, channel) => {
    const lowBits = low[channel];
    const matches = entries.length > 1 ? byRange(entries, reading, lowBits) : entries;
    if (matches.length > 1) return { ambiguous: matches.map((e) => e.id), value7: reading.value7 };
    if (matches.length === 1) {
      delete low[channel];
      const value = decode(matches[0], reading, lowBits);
      if (value !== null) return { parameterId: matches[0].id, value };
    }
    return null;
  };

  function read(message) {
    const bytes = bytesOf(message);
    if ((bytes[0] & 0xf0) !== 0xb0 || bytes.length < 3) return null;
    const channel = (bytes[0] & 0x0f) + 1;
    const [, controller, data] = bytes;
    const selected = machine.channels?.[channel];
    const selectedEntries = selected?.msb !== undefined && selected?.lsb !== undefined
      ? table.byNumber.get(`${selected.kind}:${selected.msb}:${selected.lsb}`) ?? [] : [];

    // Reset All Controllers clears the selection, and with it what was held for it. It is not NRPN
    // data, so it is still read as an ordinary CC after: the LXR-02 has a parameter on CC 121.
    // A new selection drops what was held for the old one, or a minilogue's low bits sent before a
    // reset would land on the next value.
    if (controller === 121 || SELECTORS.has(controller)) {
      delete low[channel];
      delete nullCoarse[channel];
    }
    if (controller === 121) {
      machine = applyNrpnEvents(machine, expressionEventsFromHex(hexOf(bytes))).state;
      return null;
    }

    // CC 38 is the fine half only of an NRPN that has one. After a 7-bit NRPN, or one the profile does
    // not know, it is an ordinary controller: the Peak and Summit put a parameter there.
    if (controller === 38 && !(selected?.msb === 127 && selected?.lsb === 127)
        && !selectedEntries.some((entry) => entry.resolution === 14 && !entry.low)
        && !selectedEntries.some((entry) => entry.low?.controller === 38)) {
      return null;
    }

    // Korg's low bits, when the NRPN selected on the channel takes them on this controller.
    if (table.lowControllers.has(controller)) {
      if (selectedEntries.some((entry) => entry.low?.controller === controller)) {
        low[channel] = data;
        return { plumbing: true, selector: false };
      }
    }

    // A profile's parameter on 127:127, which the machine reads as nothing selected.
    const nulled = selected?.msb === 127 && selected?.lsb === 127
      ? table.byNumber.get(`${selected.kind}:127:127`) ?? [] : [];
    if (nulled.length === 1 && (controller === 6 || controller === 38)) {
      if (controller === 6) nullCoarse[channel] = data;
      if (nulled[0].resolution === 14 && controller === 6) return { plumbing: true, selector: false };
      const coarse = controller === 6 ? data : nullCoarse[channel];
      if (coarse !== undefined) {
        const reading = { value7: coarse, value14: (coarse << 7) | (controller === 38 ? data : 0) };
        const value = decode(nulled[0], reading, low[channel]);
        if (value !== null) return { parameterId: nulled[0].id, value };
      }
    }

    const { state, assembled } = applyNrpnEvents(machine, expressionEventsFromHex(hexOf(bytes)));
    const moved = state !== machine;
    machine = state;
    for (const reading of assembled) {
      const entries = table.byNumber.get(`${reading.kind}:${reading.parameterMsb}:${reading.parameterLsb}`) ?? [];
      const settled = settle(entries, reading, reading.channel);
      if (settled) return settled;
      return { unknown: { kind: reading.kind, msb: reading.parameterMsb, lsb: reading.parameterLsb }, value7: reading.value7 };
    }
    return moved ? { plumbing: true, selector: SELECTORS.has(controller) } : null;
  }

  const forget = () => {
    machine = EMPTY_NRPN_STATE;
    for (const memory of [low, nullCoarse]) for (const key of Object.keys(memory)) delete memory[key];
  };
  return { read, forget };
}

/**
 * `indexed` is an inboundIndexCache entry ({ index, nrpn }), `reader` this input's NRPN reader.
 *
 * Which parameter an incoming message set, and to what: an NRPN's when it completes one, otherwise
 * the index's. A CC that only moved an NRPN along sets nothing, unless the profile has a parameter on
 * that controller of its own (the PRO-800 sends one on CC 100). The device session and the Player both
 * read incoming MIDI this way.
 */
export function decodeInboundWithNrpn(indexed, reader, hex, values, variables) {
  const nrpn = indexed?.nrpn?.size ? reader.read(hex) : null;
  if (nrpn?.parameterId) return { parameterId: nrpn.parameterId, value: nrpn.value };
  // A selector or an NRPN the profile does not have may be a CC of its own; anything else NRPN
  // carried sets nothing by itself.
  if (nrpn && !(nrpn.plumbing && nrpn.selector) && !nrpn.unknown) return null;
  return decodeInbound(indexed.index, hex, values, variables);
}
