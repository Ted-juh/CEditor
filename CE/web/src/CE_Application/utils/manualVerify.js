// manualVerify.js — the manual's names checked on the hardware: S3 of the manual importer
// (docs/design/tier-3-moonshots.md §1), and the Capture Session's verify mode for a device that
// transmits when its front panel moves (docs/design/capture-session-plan.md, Mode C).
//
// The flow it makes is "import -> verify -> done" rather than "import -> hope". What came off the
// page is a list of names, some with a CC the chart printed beside them; none of it is verified
// (manualImport.js marks every row so). Here each is taken in turn: the screen names it, the person
// moves that control on the synth end to end, and what the synth sent says whether the chart was
// right.
//
//   agrees  the controller that moved is the one the chart printed.
//   differs the chart printed one number and the synth sent another. The SYNTH is believed: the page
//           can be misread, misprinted or for another firmware, and the wire cannot. Shown, with both
//           numbers, before anything is kept.
//   found   the chart printed none (a name alone, or a number left out as unreadable), and the synth
//           sent one: the half the hardware is good at, given to the name the manual is good at.
//   unclear two controllers moved together, or nothing travelled far enough to be a sweep. Nothing
//           is kept; the person moves it again.
//   nothing nothing arrived.
//
// Live attribution is the Capture Session's own (captureInference.attributeLiveMovement): the
// controller that travelled furthest, with a close second reported as ambiguity rather than resolved.
// NRPNs are reassembled first (nrpn.js), as the MIDI tab's learn chips do, so a synth that sends its
// edits as NRPNs is read as the parameter that moved, not as four meaningless controllers.
//
// THE PERSON CONFIRMS. A verdict is a reading; keeping it is the person saying "that was the control
// I moved", which is what promotes a parameter to verified. `verifiedParameter` is the only thing
// here that sets `verifiedOnHardware`, and it is only called from the screen's Keep.

import { attributeLiveMovement, analyseSweep } from './captureInference.js';
import { expressionEventsFromHex } from './midiNoteInput.js';
import { learnedWire } from './captureHarvest.js';
import { EMPTY_NRPN_STATE, applyNrpnEvents } from './nrpn.js';

/** What a verdict is called. */
export const VERDICT = {
  agrees: 'agrees',
  differs: 'differs',
  found: 'found',
  unclear: 'unclear',
  nothing: 'nothing',
};

const hex2 = (n) => Number(n).toString(16).toUpperCase().padStart(2, '0');

/** The controller a parameter's write wire names: `{ kind: 'cc'|'nrpn', number }` or null. */
export function wireController(parameter) {
  for (const wire of parameter?.wires ?? []) {
    if (wire?.msg === 'cc' && Number.isInteger(wire.cc)) return { kind: 'cc', number: wire.cc };
    if (wire?.msg === 'nrpn' && typeof wire.nrpn === 'string') {
      const [msb, lsb] = wire.nrpn.trim().split(/\s+/).map((b) => parseInt(b, 16));
      if (Number.isInteger(msb) && Number.isInteger(lsb)) return { kind: 'nrpn', number: msb * 128 + lsb };
    }
  }
  return null;
}

/** Was this parameter read off a manual and not yet confirmed on a device? */
export function awaitsHardware(parameter) {
  const p = parameter?.provenance;
  return p?.source === 'imported' && p?.importedFrom === 'manual' && !p?.verifiedOnHardware;
}

/**
 * How far the parameter's value can travel, by what the manual printed: a three-way switch sends
 * 0, 1 and 2, and a sweep's usual bar of 8 would call that a nudge. Null when the manual gave none.
 */
function spanOf(parameter) {
  const wires = (parameter?.enum ?? []).map((option) => Number(option.wire)).filter(Number.isFinite);
  if (wires.length >= 2) return Math.max(...wires) - Math.min(...wires);
  const { min, max } = parameter?.range ?? {};
  return Number.isFinite(min) && Number.isFinite(max) ? max - min : null;
}

/**
 * The parameters still to be checked on the hardware, in the order the manual gave them:
 * `[{ scope, index, id, name, group, wire, page, span, address }]`.
 */
export function verifyList(model) {
  const out = [];
  for (const [scope, entry] of Object.entries(model?.scopes ?? {})) {
    (entry?.parameters ?? []).forEach((parameter, index) => {
      if (!awaitsHardware(parameter)) return;
      out.push({
        scope, index, id: parameter.id, name: parameter.name ?? parameter.id, group: parameter.group ?? '',
        wire: wireController(parameter), page: parameter.source?.page ?? null, span: spanOf(parameter),
        address: parameter.address ?? null,
      });
    });
  }
  return out;
}

/** How many of a model's manual parameters have been confirmed on the hardware, and of how many. */
export function verifyProgress(model) {
  let of = 0;
  let done = 0;
  for (const entry of Object.values(model?.scopes ?? {})) {
    for (const p of entry?.parameters ?? []) {
      if (p?.provenance?.source !== 'imported' || p?.provenance?.importedFrom !== 'manual') continue;
      of += 1;
      if (p.provenance.verifiedOnHardware) done += 1;
    }
  }
  return { done, of };
}

/** A fresh reader of inbound MIDI. */
export const EMPTY_LISTEN = Object.freeze({ nrpn: EMPTY_NRPN_STATE, messages: [] });

/**
 * One inbound message folded into what has been heard: controllers and reassembled NRPNs, as the
 * capture session's live messages (`{ kind, channel, controller, value }`). SysEx, notes and the
 * rest are not a front-panel control's travel and are passed over.
 */
export function listenTo(state, hex) {
  const current = state ?? EMPTY_LISTEN;
  if (!hex || /^\s*f0/i.test(String(hex))) return current;
  const { state: nrpn, assembled, passthrough } = applyNrpnEvents(current.nrpn, expressionEventsFromHex(hex));
  const heard = [
    ...passthrough.filter((e) => e.kind === 'cc').map((e) => ({ kind: 'cc', channel: e.channel, controller: e.cc, value: e.value })),
    ...assembled.filter((e) => e.kind === 'nrpn').map((e) => ({
      kind: 'nrpn', channel: e.channel, controller: e.parameterMsb * 128 + e.parameterLsb, value: e.value7,
    })),
  ];
  if (!heard.length && nrpn === current.nrpn) return current;
  return { nrpn, messages: [...current.messages, ...heard] };
}

/** "CC 74" or "NRPN 01 20". */
export function controllerLabel({ kind, number }) {
  return kind === 'nrpn' ? `NRPN ${hex2(Math.floor(number / 128))} ${hex2(number % 128)}` : `CC ${number}`;
}

/**
 * What the synth said about `item` (a `verifyList` entry), from the messages heard while the person
 * moved it: `{ verdict, heard: { kind, number, channel } | null, range, why }`.
 */
export function judge(item, messages) {
  // A sweep has to travel; a switch only as far as its positions go. The capture session's bar of 8
  // stands where the manual gave no range.
  const minTravel = Number.isFinite(item?.span) && item.span > 0 ? Math.min(8, item.span) : 8;
  const attribution = attributeLiveMovement(messages, { minTravel });
  if (!attribution.hit) {
    return {
      verdict: (messages?.length ?? 0) ? VERDICT.unclear : VERDICT.nothing,
      heard: null,
      why: (messages?.length ?? 0) ? attribution.why : 'nothing arrived from the synth yet',
    };
  }
  const heard = { kind: attribution.hit.kind, number: attribution.hit.controller, channel: attribution.hit.channel ?? null };
  const sweep = analyseSweep(attribution.hit.values);
  const range = { min: sweep.min, max: sweep.max };
  if (attribution.ambiguous) return { verdict: VERDICT.unclear, heard, range, why: attribution.why };
  const said = item?.wire;
  const verdict = !said ? VERDICT.found
    : said.kind === heard.kind && said.number === heard.number ? VERDICT.agrees : VERDICT.differs;
  const sent = `the synth sent ${controllerLabel(heard)}, from ${range.min} to ${range.max}`;
  return {
    verdict,
    heard,
    range,
    why: verdict === VERDICT.agrees ? `${sent}, as the manual says`
      : verdict === VERDICT.differs ? `${sent}; the manual says ${controllerLabel(said)}`
        : `${sent}; the manual printed no controller for it`,
  };
}

/**
 * The parameter as the hardware showed it: its wire the controller the synth sent, written and
 * received live, and its provenance stamped with the day it was confirmed. A copy; the screen puts
 * it in the model. Only for a verdict the person kept.
 */
export function verifiedParameter(parameter, outcome, { today = new Date().toISOString().slice(0, 10), deviceChannel = 1 } = {}) {
  if (!outcome?.heard || ![VERDICT.agrees, VERDICT.differs, VERDICT.found].includes(outcome.verdict)) return parameter;
  const { kind, number, channel } = outcome.heard;
  // Heard on a channel other than the device's, the wire keeps that channel (captureHarvest.wireChannel).
  const wire = learnedWire({ kind, controller: number, channel }, { deviceChannel });
  if (!wire) return parameter;
  const next = JSON.parse(JSON.stringify(parameter));
  next.wires = [{ dir: 'write', ...wire }, { dir: 'rxLive', ...wire }];
  delete next.rxLive;
  next.encoding ??= { type: 'u7' };
  next.access = { ...(next.access ?? {}), write: true };
  if (!next.range && next.valueType !== 'enum') next.range = { min: 0, max: 127 };
  next.provenance = {
    ...(next.provenance ?? {}),
    verifiedOnHardware: today,
    confirmations: (next.provenance?.confirmations ?? 0) + 1,
  };
  return next;
}
