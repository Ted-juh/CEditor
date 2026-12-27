// captureSession.js — the state machine of a capture, and the trap it is built around.
//
// A session is a conversation with three states and the screen should never show more than one:
// SETUP (which mode is even available, and the volatile baseline), CAPTURE (one prompt, one move,
// the hypothesis in plain language) and CONFIRM (name it, test it, keep it).
//
// ECHO IS THE TRAP, and it is worth stating at the top of the file rather than in a function.
// The panel sends, the device echoes, the session learns its own transmission and is delighted with
// itself. That is the single most likely way to ship something that demos beautifully and is wrong.
// The defence here is blunt on purpose: during a capture the panel sends NOTHING except explicit
// dump requests, and any inbound message inside the suppression window of an outbound one is
// discarded rather than attributed. `sendsDuringCapture` is a constant that is false, so the rule
// is visible rather than implied by the absence of code.
//
// PURE. The store drives it and the screen renders it; nothing here touches MIDI, a bridge or a
// clock — times are passed in, so a session can be replayed in a test at whatever speed it likes.

import {
  CONFIDENCE, analyseSweep, attributeLiveMovement, classifyDiff, diffPayloads, fitChecksum,
  learnProvenance, volatileMask,
} from './captureInference.js';

/** The three states, in order. */
export const CAPTURE_STATE = {
  setup: 'setup',
  capture: 'capture',
  confirm: 'confirm',
};

/** Which of the plan's three modes a session is running in. */
export const CAPTURE_MODE = {
  /** The device transmits on edit. */
  live: 'live',
  /** The device answers dump requests but says nothing on edit. */
  dump: 'dump',
  /** A profile exists and is being verified rather than discovered. */
  verify: 'verify',
  /** Neither. Said on the first screen rather than after twenty minutes. */
  none: 'none',
};

/**
 * The panel sends nothing during a capture except explicit dump requests.
 *
 * A constant rather than an absence, so the rule can be read, asserted, and noticed if somebody
 * ever wants to change it.
 */
export const SENDS_DURING_CAPTURE = false;

/** How long after our own outbound message an inbound one is assumed to be its echo. */
export const ECHO_WINDOW_MS = 120;

/** Baselines taken at setup, to find the offsets that move on their own. */
export const BASELINE_COUNT = 3;

/**
 * Which mode this device supports.
 *
 * A synth that transmits nothing and dumps nothing cannot be learned, and the honest answer is on
 * the first screen. Twenty minutes of an unlearnable device is the worst outcome available.
 */
export function chooseMode({ transmitsOnEdit = false, answersDumpRequest = false, hasProfile = false } = {}) {
  if (hasProfile && (transmitsOnEdit || answersDumpRequest)) {
    return { mode: CAPTURE_MODE.verify, why: 'a profile already exists — verifying it is cheaper than rediscovering it' };
  }
  if (transmitsOnEdit) {
    return { mode: CAPTURE_MODE.live, why: 'the device transmits when its front panel moves' };
  }
  if (answersDumpRequest) {
    return { mode: CAPTURE_MODE.dump, why: 'the device says nothing on edit but answers a dump request' };
  }
  return {
    mode: CAPTURE_MODE.none,
    why: 'this device neither transmits on edit nor answers a dump request, so there is nothing to learn from. '
      + 'A profile for it has to be written by hand.',
  };
}

/** A new session. `now` is injected so a replayed session is deterministic. */
export function newSession({ mode = CAPTURE_MODE.dump, profileId = '', now = null, dumpId = null } = {}) {
  return {
    id: `capture_${String(now ?? '')}`.replace(/\W+/g, '_'),
    profileId: String(profileId || ''),
    mode,
    /** The profile dump every baseline and observation is (utils/captureDumpSource.js), when known.
     *  Fixed for the session: two dumps' offsets are two different maps. */
    dumpId: dumpId ? String(dumpId) : null,
    state: CAPTURE_STATE.setup,
    baselines: [],
    mask: [],
    // A profile dump's data comes without its checksum (utils/captureDumpSource.js), so there is
    // none to find: false, not null, keeps beginCapture from fitting one. Over baselines that are
    // all the same bytes a "checksum" fits the last data byte by coincidence, and that byte's
    // parameter would then never be learned.
    checksum: dumpId ? false : null,
    /** Observations of the control currently being learned. */
    observations: [],
    /** Live-transmit messages seen since the capture started. */
    messages: [],
    /** What has been learned and kept. */
    learned: [],
    hypothesis: null,
    startedAt: now ?? null,
  };
}

/**
 * The session with its perishable half dropped — baselines, mask, checksum, what was being
 * learned — and what was learned kept, back at setup. A dump session's checksum stays false: its
 * data never carries one, and a null would let the next setup fit one to a data byte (newSession).
 */
export function retakeBaselines(session) {
  return {
    ...session,
    state: CAPTURE_STATE.setup,
    baselines: [],
    mask: [],
    checksum: session?.dumpId ? false : null,
    observations: [],
    messages: [],
    hypothesis: null,
  };
}

/**
 * Coerce whatever a panel file carried into a usable session, or null.
 *
 * S5's save/resume, and the panel document is where it lives — beside `deviceSession`, so a session
 * survives whatever the panel survives and moves between machines with the file.
 *
 * DEFENSIVE, because this reads a document. A .conspire can be hand-edited, written by an older
 * build, or produced by a converter, and everything downstream indexes into `baselines` and
 * `observations` as arrays of byte arrays. One string where an array belongs and the diff engine
 * produces confident nonsense, which is the failure this whole subsystem is written around.
 *
 * A session with nothing learned and no baselines is dropped rather than restored: an empty session
 * is indistinguishable from a fresh one and restoring it means the screen opens mid-conversation
 * with nothing to show for it.
 */
export function normalizeCaptureSession(raw) {
  if (!raw || typeof raw !== 'object' || Array.isArray(raw)) return null;

  const bytes = (list) => (Array.isArray(list) ? list : [])
    .filter((entry) => Array.isArray(entry))
    .map((entry) => entry.map((b) => Math.max(0, Math.min(255, Math.round(Number(b) || 0)))));

  const learned = (Array.isArray(raw.learned) ? raw.learned : [])
    .filter((entry) => entry && typeof entry === 'object' && !Array.isArray(entry))
    .map((entry) => ({
      ...entry,
      id: String(entry.id ?? ''),
      label: String(entry.label ?? entry.id ?? 'Unnamed'),
      offsets: (Array.isArray(entry.offsets) ? entry.offsets : []).map((o) => Math.round(Number(o) || 0)),
    }));

  const baselines = bytes(raw.baselines);
  if (!learned.length && !baselines.length) return null;

  return {
    ...newSession({ mode: raw.mode, profileId: raw.profileId }),
    ...raw,
    id: String(raw.id ?? ''),
    mode: Object.values(CAPTURE_MODE).includes(raw.mode) ? raw.mode : CAPTURE_MODE.dump,
    state: Object.values(CAPTURE_STATE).includes(raw.state) ? raw.state : CAPTURE_STATE.setup,
    baselines,
    mask: (Array.isArray(raw.mask) ? raw.mask : []).map((o) => Math.round(Number(o) || 0)),
    // The observations of a control half-way through being learned. Dropped on the way in: they are
    // scratch for one hypothesis, they are the largest thing in the session, and a hypothesis
    // resumed without the prompt that produced it is a question nobody remembers being asked.
    observations: [],
    messages: [],
    hypothesis: null,
    learned,
    touchedAt: String(raw.touchedAt ?? raw.startedAt ?? ''),
  };
}

/** Stamp a session as of now. Called at the persistence boundary so the mutators stay pure. */
export function touchCaptureSession(session, now) {
  return session ? { ...session, touchedAt: String(now ?? '') } : session;
}

/**
 * How stale a resumed session's baseline is, in whole hours, or null when it cannot be told.
 *
 * The baseline is the perishable half. `recordDump` diffs every new dump against
 * `baselines.at(-1)` through the stored `mask`, so a session resumed after the synth was
 * power-cycled, a different patch was loaded, or a different unit was plugged into the same port is
 * measuring against a description of the device that no longer holds.
 *
 * When the state has moved a lot that surfaces honestly, as `packed` or `inconsistent`. The case
 * worth the warning is when it has moved a LITTLE: a handful of offsets differ, the diff looks like
 * a parameter, and it is wrong. Restoring the baselines is the owner's call; the age is what makes
 * the banner something to act on rather than something to dismiss.
 */
export function baselineAgeHours(session, now) {
  const then = Date.parse(String(session?.touchedAt ?? ''));
  const at = Date.parse(String(now ?? ''));
  if (!Number.isFinite(then) || !Number.isFinite(at) || at < then) return null;
  return Math.floor((at - then) / 3600000);
}

/** Add a setup baseline. Once there are enough, the volatile mask falls out. */
export function addBaseline(session, payload) {
  const baselines = [...(session.baselines ?? []), payload];
  const mask = baselines.length >= 2 ? [...volatileMask(baselines)] : [];
  return { ...session, baselines, mask };
}

/** Setup is done when the baselines are in and, if the dump has one, the checksum is fitted. */
export function readyToCapture(session) {
  if (session.mode === CAPTURE_MODE.live) return true;
  return (session.baselines?.length ?? 0) >= BASELINE_COUNT;
}

/**
 * Move to capture.
 *
 * The checksum is fitted here, once, from the setup baselines plus whatever else is to hand — and
 * it has to be, because without it every diff carries a spurious trailing byte and every
 * classification is one offset too wide.
 */
export function beginCapture(session, { extraPayloads = [] } = {}) {
  const payloads = [...(session.baselines ?? []), ...extraPayloads];
  return {
    ...session,
    state: CAPTURE_STATE.capture,
    checksum: session.checksum ?? fitChecksum(payloads),
    observations: [],
    messages: [],
    hypothesis: null,
  };
}

/**
 * Record a dump taken after the human moved something.
 *
 * The previous payload is the last observation's, or the final baseline — so the first move is
 * measured against a real starting state rather than against nothing.
 */
export function recordDump(session, payload) {
  const previous = session.observations?.at(-1)?.payload
    ?? session.baselines?.at(-1)
    ?? null;
  if (!previous) return session;

  const mask = new Set(session.mask ?? []);
  const observations = [...(session.observations ?? []), {
    changed: diffPayloads(previous, payload, mask),
    payload,
  }];
  const hypothesis = classifyDiff(observations, {
    checksum: session.checksum,
    payloadLength: payload.length,
  });
  return { ...session, observations, hypothesis };
}

/**
 * Record inbound live messages, discarding anything that could be our own echo.
 *
 * `sentAt` is when the panel last transmitted. Inside the window the message is dropped without
 * being counted — the alternative is a session that learns the panel's own output, which looks
 * exactly like success.
 */
export function recordMessages(session, messages, { at = 0, sentAt = null } = {}) {
  const suppressed = sentAt !== null && at - sentAt < ECHO_WINDOW_MS;
  if (suppressed) return { ...session, lastSuppressed: messages.length };

  const all = [...(session.messages ?? []), ...(Array.isArray(messages) ? messages : [])];
  const attribution = attributeLiveMovement(all);
  const sweep = attribution.hit ? analyseSweep(attribution.hit.values) : null;

  return {
    ...session,
    messages: all,
    lastSuppressed: 0,
    hypothesis: attribution.hit
      ? {
        kind: attribution.hit.kind,
        controller: attribution.hit.controller,
        channel: attribution.hit.channel,
        confidence: attribution.ambiguous ? CONFIDENCE.candidate : (sweep?.confidence ?? CONFIDENCE.candidate),
        why: `${attribution.why}; ${sweep?.why ?? ''}`.trim(),
        range: sweep ? { min: sweep.min, max: sweep.max } : null,
        valueType: sweep?.valueType ?? 'continuous',
        signed: sweep?.signed === true,
        ambiguous: attribution.ambiguous === true,
      }
      : { kind: 'none', confidence: CONFIDENCE.candidate, why: attribution.why },
  };
}

/** Move to the naming step. Only worth doing when there is something to name. */
export function toConfirm(session) {
  if (!session.hypothesis || session.hypothesis.kind === 'none') return session;
  return { ...session, state: CAPTURE_STATE.confirm };
}

/**
 * Keep what was learned and go round again.
 *
 * `verified` is the human's answer to "did the synth do the thing" — the ground truth no amount of
 * byte analysis substitutes for. It is what promotes a probable hypothesis to confirmed, and
 * nothing else does.
 */
export function acceptHypothesis(session, { id = '', label = '', group = '', verified = false, now = null } = {}) {
  const hypothesis = session.hypothesis;
  if (!hypothesis) return session;

  const confidence = verified ? CONFIDENCE.confirmed : hypothesis.confidence;
  const learned = [...(session.learned ?? []), {
    id: String(id || label || `learned_${session.learned?.length ?? 0}`).trim(),
    label: String(label || id || 'Unnamed'),
    group: String(group || ''),
    kind: hypothesis.kind,
    // An offset is an offset in this dump's data, the number its layout writes down.
    dump: session.dumpId ?? null,
    encoding: hypothesis.encoding ?? null,
    offsets: hypothesis.offsets ?? [],
    size: hypothesis.size ?? null,
    controller: hypothesis.controller ?? null,
    // The channel it was heard on, 1-16: a part on a channel of its own is not the device's.
    channel: hypothesis.channel ?? null,
    range: hypothesis.range ?? null,
    valueType: hypothesis.valueType ?? null,
    signed: hypothesis.signed === true,
    confidence,
    provenance: learnProvenance({ ...hypothesis, confidence }, { at: now, sessionId: session.id }),
  }];

  return {
    ...session,
    learned,
    state: CAPTURE_STATE.capture,
    observations: [],
    messages: [],
    hypothesis: null,
  };
}

/** Throw the current hypothesis away and try the same control again. */
export function discardHypothesis(session) {
  return { ...session, observations: [], messages: [], hypothesis: null };
}

/**
 * Undo the last thing kept.
 *
 * S5 calls session ergonomics "not optional", and this is the smallest piece of it that matters:
 * naming twenty parameters and being unable to fix the third is what makes somebody stop.
 */
export function undoLast(session) {
  if (!(session.learned?.length)) return session;
  return { ...session, learned: session.learned.slice(0, -1) };
}

/**
 * What the session would write into the profile.
 *
 * Split by confidence, because they land differently: confirmed and probable become parameters,
 * candidates become draft rows with their alternatives, and conflicts are a question rather than a
 * write. "High confidence writes a parameter. Low confidence writes a candidate. Nothing writes
 * silence."
 */
export function sessionHarvest(session) {
  const learned = session.learned ?? [];
  const parameters = learned.filter((entry) => entry.confidence === CONFIDENCE.confirmed
    || entry.confidence === CONFIDENCE.probable);
  return {
    parameters,
    // Both land as parameters, and they are not the same thing. `confirmed` means a person moved
    // the control and said the synth did what it should; `probable` means the bytes looked right
    // and nobody checked. Kept apart here because the summary below is the only place anybody sees
    // the shape of a session, and a run where two of thirty were verified read exactly like a run
    // where all thirty were — which is the failure this function's own comment warns about, one
    // level up.
    verified: parameters.filter((entry) => entry.confidence === CONFIDENCE.confirmed),
    unverified: parameters.filter((entry) => entry.confidence === CONFIDENCE.probable),
    candidates: learned.filter((entry) => entry.confidence === CONFIDENCE.candidate),
    conflicts: learned.filter((entry) => entry.confidence === CONFIDENCE.conflict),
    total: learned.length,
  };
}

/**
 * Match a list of names pasted out of a manual against what the session has learned.
 *
 * S5 asks for this and the plan says why in one line: the manual is still useful — as NAMES, which
 * it gets right, and not as BYTES, which is where it lies. Nobody wants to type "Filter Envelope
 * Attack" thirty times when the page they are reading already has all thirty in order.
 *
 * POSITIONAL, and it says so rather than trying to be clever. The nth non-empty line names the nth
 * parameter learned, because that is the order somebody sweeps a panel in and any attempt to match
 * by similarity would silently pair "Cutoff" with "Cutoff Env Amount" on a page that has both. What
 * it does instead is report the mismatch: more names than parameters, or fewer, is something the
 * author has to look at, and a paste that is off by one at the top would otherwise rename
 * everything below it.
 *
 * `id` is derived from the label rather than taken from a second column. A manual page is one
 * column of names, and asking somebody to build a two-column paste is asking them to do the typing
 * this exists to avoid.
 */
export function namesFromPaste(text, session) {
  const learned = session?.learned ?? [];
  const lines = String(text ?? '')
    .split(/\r?\n/)
    .map((line) => line.replace(/^\s*[-*\u2022]?\s*/, '').trim())
    .filter(Boolean);

  const pairs = lines.slice(0, learned.length).map((label, index) => ({
    index,
    label,
    id: label.toLowerCase().replace(/[^a-z0-9]+/g, '_').replace(/^_+|_+$/g, '') || `learned_${index}`,
    was: String(learned[index]?.label ?? ''),
  }));

  return {
    pairs,
    // Both directions are worth reporting. Too few names leaves parameters unnamed at the bottom;
    // too many means the paste includes rows the session never captured, which usually means it
    // started one line too high.
    unnamed: Math.max(0, learned.length - lines.length),
    extra: Math.max(0, lines.length - learned.length),
  };
}

/** Apply a `namesFromPaste` result. Separate, so the screen can show the pairing before it lands. */
export function applyPastedNames(session, pairs) {
  const learned = [...(session?.learned ?? [])];
  for (const pair of pairs ?? []) {
    const entry = learned[pair.index];
    if (!entry) continue;
    learned[pair.index] = { ...entry, id: String(pair.id), label: String(pair.label) };
  }
  return { ...session, learned };
}

/**
 * The session report S5 asks for.
 *
 * The summary line says how many; this says WHICH, and carries each parameter's evidence with it.
 * That is the part worth keeping after the session is closed: six months later "u7 at offset 0x2C,
 * values 0-127, checksum moved with it" is the difference between trusting a row and re-capturing
 * it.
 *
 * Grouped by how much the row is worth trusting, hardest first, because a report that lists thirty
 * parameters in capture order buries the four that need attention. Plain text rather than a
 * structure: it goes in a bug report, an email to somebody with the same synth, or a comment in a
 * profile, and all three take text.
 */
export function sessionReport(session) {
  const harvest = sessionHarvest(session);
  const lines = [`Capture session ${session?.id ?? ''}`.trim(), sessionSummary(session), ''];

  const section = (title, rows, note) => {
    if (!rows.length) return;
    lines.push(`## ${title} (${rows.length})`);
    if (note) lines.push(note);
    for (const row of rows) {
      lines.push(`- ${row.label || row.id || 'Unnamed'} — ${row.kind}`
        + `${row.offsets?.length ? ` at ${row.offsets.join(', ')}` : ''}`);
      const why = row.provenance?.evidence;
      if (why) lines.push(`    ${why}`);
    }
    lines.push('');
  };

  section('Verified on the synth', harvest.verified,
    'Somebody moved the control and confirmed the device did what it should.');
  section('Probable', harvest.unverified,
    'The bytes look right and nobody checked. These export as parameters anyway.');
  section('Still a guess', harvest.candidates,
    'Not enough evidence to call. These export as candidates, not parameters.');
  section('In conflict', harvest.conflicts,
    'Two readings that disagree. A question rather than a write.');

  return lines.join('\n').trim();
}

/**
 * A one-line summary of the session, for the report S5 asks for.
 *
 * Says what was NOT settled as prominently as what was: a session that learned thirty parameters
 * and left four as candidates has done well, and hiding the four is how a 95%-right profile gets
 * shipped as a finished one.
 */
export function sessionSummary(session) {
  const harvest = sessionHarvest(session);
  const parts = [`${harvest.parameters.length} parameter${harvest.parameters.length === 1 ? '' : 's'}`];
  // Only when some were and some were not. "30 parameters, 30 verified" is noise, and "30
  // parameters" alone when none were verified is the thing worth not saying quietly.
  if (harvest.unverified.length) {
    parts.push(harvest.verified.length
      ? `${harvest.verified.length} verified on the synth`
      : 'none verified on the synth');
  }
  if (harvest.candidates.length) parts.push(`${harvest.candidates.length} still a guess`);
  if (harvest.conflicts.length) parts.push(`${harvest.conflicts.length} in conflict`);
  const shared = (session.learned ?? []).filter((entry) => entry.kind === 'bitslice');
  if (shared.length) parts.push(`${shared.length} sharing a byte with something else`);
  return parts.join(' · ');
}
