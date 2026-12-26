<script>
  // Capture — learn a synth from the synth.
  //
  // One guided surface, not a table. The session is a conversation with three states and this shows
  // exactly one of them at a time: Setup (which mode is available and why, and the volatile
  // baseline), Capture (one prompt, the live diff, the hypothesis in plain language) and Confirm
  // (name it, and the Test button whose answer is the ground truth).
  //
  // THE INFERENCE IS NOT HERE. `utils/captureInference.js` reads the bytes and
  // `utils/captureSession.js` is the state machine; both are pure and both are tested against a
  // simulated synth with a known map, a checksum over a range that excludes the header, a
  // deliberate bit-field and a volatile counter. This file is the conversation.
  //
  // THE PANEL SENDS NOTHING WHILE A CAPTURE IS RUNNING except an explicit dump request. The panel
  // sends, the device echoes, the session learns its own transmission and is delighted with itself
  // — that is the likeliest way to ship something that demos beautifully and is wrong.

  import Radio from 'lucide-svelte/icons/radio';
  import Undo2 from 'lucide-svelte/icons/undo-2';
  import CircleCheck from 'lucide-svelte/icons/circle-check';
  import TriangleAlert from 'lucide-svelte/icons/triangle-alert';

  import {
    CAPTURE_MODE, CAPTURE_STATE, SENDS_DURING_CAPTURE, acceptHypothesis, addBaseline, beginCapture,
    chooseMode, discardHypothesis, newSession, readyToCapture, recordDump, sessionHarvest,
    sessionSummary, toConfirm, undoLast, BASELINE_COUNT, ECHO_WINDOW_MS,
    applyPastedNames, namesFromPaste, sessionReport, recordMessages,
    baselineAgeHours, normalizeCaptureSession, touchCaptureSession, retakeBaselines as retakenBaselines,
  } from '../../utils/captureSession.js';
  import { fromDevice } from '../../utils/captureDumpSource.js';
  import { onDestroy, untrack } from 'svelte';
  import { get } from 'svelte/store';
  import { latestMidiInputMessage } from '../../stores/deviceProfileStores.js';
  import { isJuceAvailable } from '../../bridge/bridge.js';
  import {
    EMPTY_LISTEN, VERDICT, controllerLabel, judge, listenTo, verifiedParameter, verifyList, verifyProgress,
  } from '../../utils/manualVerify.js';
  import { activePanel, updatePanel } from '../../stores/panels.js';
  import { CONFIDENCE } from '../../utils/captureInference.js';
  import {
    ADDRESS, OUTCOME, harvestIntoModel, harvestSummary, harvestable, manualAtOffset, markWritten, stillWritten,
  } from '../../utils/captureHarvest.js';
  import { cinfo, cwarn } from '../../stores/console.js';
  import {
    addressWidth, askSynth, confirmShapes, fixShape, hexOf, keepRoundTrip, nearestShape, readMessage, requestNeeds, requestShapes,
    requestTrials, roundTrip, roundTripParameters, packingProof, keepPacking,
  } from '../../utils/formatCheck.js';
  import { resolveParams } from '../../generated/dpd/resolve.mjs';
  import { PRODUCT_NAME } from '../../product.js';

  // `dumps` are the profile's own (utils/captureDumpSource.js dumpSources), and `requestDump(id)` gets
  // one of them from the synth: the payload, or null when nothing whole arrived. The Designer
  // supplies both; `deviceDumps` says a dump can be had at all (a port to ask on).
  // `merged` is the profile with its family's shapes; `sendRequest(hex)` puts a message on the device
  // role's port and says false when it could not; `deviceId` is the role's own, when it sets one.
  let { model, merged = null, profileId = '', role = null, deviceChannel = 1, deviceId = null, requestDump = null, sendRequest = null, deviceTransmits = false, deviceDumps = false, dumps = [] } = $props();

  // SAVE AND RESUME (S5), and the panel document is where a session lives — beside `deviceSession`,
  // so it survives whatever the panel survives and travels between machines with the file.
  //
  // Adopted once per panel rather than on every change to `$activePanel`: the panel object is
  // rewritten every time this screen writes back, and re-adopting from it would fight whatever the
  // author is doing right now.
  let session = $state(null);
  let adoptedFrom = $state(null);
  // Set when this session came off disk rather than being started here. Drives the banner, and
  // cleared the moment the baselines are retaken.
  let resumed = $state(false);

  // Which dump a session compares. Every baseline and observation must be the same one: two dumps'
  // offsets are two different maps. Asked-for dumps first, since nobody has to find a menu for them.
  let dumpChoice = $state('');
  let chosenDump = $derived(dumps.find((d) => d.id === dumpChoice)
    ?? dumps.find((d) => d.askable) ?? dumps[0] ?? null);
  let sessionDump = $derived(session?.dumpId ? (dumps.find((d) => d.id === session.dumpId) ?? null) : null);

  $effect(() => {
    const panel = $activePanel;
    if (!panel || adoptedFrom === panel.id) return;
    adoptedFrom = panel.id;
    const stored = normalizeCaptureSession(panel.captureSession);
    session = stored;
    resumed = !!stored;
  });

  /** Write the session back to the panel. Stamped here so the state machine stays pure. */
  function persist(next) {
    session = next;
    const panel = $activePanel;
    if (!panel) return;
    updatePanel(panel.id, {
      captureSession: next ? touchCaptureSession(next, new Date().toISOString()) : null,
    });
  }

  /**
   * Throw away the restored baselines and take three fresh ones.
   *
   * What the banner is FOR. `recordDump` diffs every dump against `baselines.at(-1)` through the
   * stored `mask`, so a session resumed after a power-cycle, a patch change, or a different unit on
   * the same port is measuring against a description of the device that no longer holds. A big
   * change surfaces honestly as `packed` or `inconsistent`; a small one looks like a parameter and
   * is wrong. What is learned is kept — it is the hour of work — and only the perishable half goes.
   */
  function retakeBaselines() {
    resumed = false;
    persist(retakenBaselines(session));
  }

  let name = $state('');
  let group = $state('');
  let verified = $state(false);

  // A synth that has sent a controller since this screen opened transmits on edit: that is the
  // evidence live capture needs, and it is better evidence than a checkbox.
  let heardLive = $state(false);
  let passive = EMPTY_LISTEN;

  // Verify mode is the round trip — write a value, dump it back — so it needs a dump source. Without
  // one, a profile's names are checked by the card above (from the manual) and a session discovers
  // the rest live.
  let modeChoice = $derived(chooseMode({
    transmitsOnEdit: deviceTransmits || heardLive,
    answersDumpRequest: deviceDumps && typeof requestDump === 'function',
    hasProfile: typeof requestDump === 'function' && (model?.parameters?.length ?? 0) > 0,
  }));

  // Every controller the synth sends while this screen is open. It says the synth transmits, and in
  // a live session's capture step it is what the session reads (captureSession.recordMessages). Kept
  // in memory as it arrives and written to the panel at the next step, not once per message: a sweep
  // is a hundred of them.
  $effect(() => {
    let last = untrack(() => get(latestMidiInputMessage));
    return latestMidiInputMessage.subscribe((payload) => {
      if (!payload?.hex || payload === last || !fromDevice(payload, role)) return;
      last = payload;
      const next = listenTo(passive, payload.hex);
      passive = { nrpn: next.nrpn, messages: [] };
      if (!next.messages.length) return;
      heardLive = true;
      const current = untrack(() => session);
      if (current?.mode === CAPTURE_MODE.live && current.state === CAPTURE_STATE.capture) {
        session = recordMessages(current, next.messages, { at: Date.now() });
      }
    });
  });

  let harvest = $derived(session ? sessionHarvest(session) : null);

  // --- Into the profile (utils/captureHarvest.js) ------------------------------------------------
  // What the session learned, written into the model this Designer edits: a controller as a
  // parameter's wires, dump bytes as a parameter and its place in that dump's layout. The model is
  // the Designer's, so Undo takes it back out and Save to engine keeps it. What is not written says
  // why, under the button, until the next time.
  // In a dump session, what a manual's address table printed at the byte that moved.
  let fromManual = $derived(session?.dumpId && session?.state === CAPTURE_STATE.confirm && session?.hypothesis?.offsets?.length
    ? manualAtOffset(model, session.hypothesis.offsets[0], { dumpId: session.dumpId, learned: session.learned }) : []);
  let toWrite = $derived((session?.learned ?? []).filter((entry) => harvestable(entry, model, { deviceChannel })).length);
  let lastHarvest = $state(null);
  function writeIntoProfile() {
    if (!model || !session || !toWrite) return;
    const { model: next, results } = harvestIntoModel($state.snapshot(model), session, { deviceChannel });
    model.scopes = next.scopes;
    if (next.dumps) model.dumps = next.dumps;
    persist(markWritten(session, results, { now: new Date().toISOString() }));
    lastHarvest = results.filter((r) => r.outcome !== OUTCOME.written)
      .map((r) => ({ ...r, label: session.learned[r.index]?.label ?? '' }));
    cinfo(`[capture] Into the profile: ${harvestSummary(results.filter((r) => r.outcome !== OUTCOME.written))}.`);
  }
  let baselineAge = $derived(session ? baselineAgeHours(session, new Date().toISOString()) : null);
  let baselineAgeLabel = $derived(
    baselineAge === null ? ''
      : baselineAge < 1 ? 'less than an hour ago'
        : baselineAge < 24 ? `${baselineAge} hour${baselineAge === 1 ? '' : 's'} ago`
          : `${Math.floor(baselineAge / 24)} day${Math.floor(baselineAge / 24) === 1 ? '' : 's'} ago`,
  );

  // Bulk naming and the report — the two pieces of S5 that are pure functions over what the session
  // already holds. Save/resume is the third and is not built; it needs somewhere to put a session.
  let pasting = $state(false);
  let pasteText = $state('');
  let reportCopied = $state(false);
  let reportTimer = null;
  let destroyed = false;
  let pastePlan = $derived(session && pasteText.trim() ? namesFromPaste(pasteText, session) : null);

  function applyPaste() {
    if (!pastePlan) return;
    persist(applyPastedNames(session, pastePlan.pairs));
    pasteText = '';
    pasting = false;
  }
  async function copyReport() {
    if (!session) return;
    const text = sessionReport(session);
    try {
      await navigator.clipboard?.writeText(text);
      if (destroyed) return;
      reportCopied = true;
      clearTimeout(reportTimer);
      reportTimer = setTimeout(() => { reportCopied = false; reportTimer = null; }, 1500);
    } catch {
      // No clipboard (a locked-down webview, a denied permission). The report is still worth
      // producing, so it goes to the console rather than nowhere.
      cinfo(text);
    }
  }

  /**
   * A dump, from the device or — with no device attached — refused rather than faked.
   *
   * A capture screen that invents a payload would produce a profile with high confidence and no
   * relationship to any instrument, which is worse than one that says it cannot run.
   */
  let dumpPending = $state(false);
  let dumpGeneration = 0;
  onDestroy(() => {
    destroyed = true;
    dumpGeneration += 1;
    clearTimeout(reportTimer);
  });

  async function takeDump() {
    if (dumpPending) return null;
    if (typeof requestDump !== 'function') {
      cwarn('[capture] No dump source. Connect the device on the MIDI tab first.');
      return null;
    }
    const generation = ++dumpGeneration;
    dumpPending = true;
    try {
      const payload = await requestDump(session?.dumpId ?? chosenDump?.id ?? null);
      if (generation !== dumpGeneration) return null;
      if (!Array.isArray(payload) || payload.length === 0) {
        cwarn(sessionDump && !sessionDump.askable
          ? `[capture] No "${sessionDump.name}" dump arrived. Send it from the synth's own menu while Capture waits.`
          : '[capture] The device did not answer the dump request.');
        return null;
      }
      return payload;
    } finally {
      if (generation === dumpGeneration) dumpPending = false;
    }
  }

  function stillCurrent(expected) {
    if (session === expected) return true;
    cwarn('[capture] Ignored a dump returned for an older capture step.');
    return false;
  }

  function start() {
    resumed = false;
    const dumpId = modeChoice.mode === CAPTURE_MODE.live ? null : (chosenDump?.id ?? null);
    persist(newSession({ mode: modeChoice.mode, profileId, now: new Date().toISOString(), dumpId }));
    cinfo(`[capture] ${modeChoice.why}`);
  }

  async function baseline() {
    const expected = session;
    const payload = await takeDump();
    if (payload && stillCurrent(expected)) persist(addBaseline(expected, payload));
  }

  function go() {
    persist(beginCapture(session));
  }

  async function captured() {
    const expected = session;
    const payload = await takeDump();
    if (payload && stillCurrent(expected)) persist(recordDump(expected, payload));
  }

  function keep() {
    persist(acceptHypothesis(session, { id: name.trim(), label: name.trim(), group: group.trim(), verified, now: new Date().toISOString() }));
    name = '';
    group = '';
    verified = false;
  }

  // --- From the manual: each name checked on the synth (utils/manualVerify.js) ------------------
  // The manual's half is the names; the synth's is the controller each one sends. One parameter at a
  // time: the person moves it end to end, what arrives says whether the chart was right, and Keep is
  // the person saying "that was the control I moved" — the only thing that marks it verified.
  let skipped = $state([]);
  let toCheck = $derived(verifyList(model).filter((entry) => !skipped.includes(entry.id)));
  let checking = $derived(toCheck[0] ?? null);
  let checked = $derived(verifyProgress(model));
  let listening = $state(false);
  let heard = $state(EMPTY_LISTEN);
  let outcome = $derived(checking && listening ? judge(checking, heard.messages) : null);
  const bridged = isJuceAvailable();

  // Only while listening, and only what arrives after Listen: the store replays its last value on
  // subscribing, and that message moved before anybody was asked to move anything.
  $effect(() => {
    if (!listening) return;
    let last = untrack(() => get(latestMidiInputMessage));
    return latestMidiInputMessage.subscribe((payload) => {
      if (!payload?.hex || payload === last || !fromDevice(payload, role)) return;
      last = payload;
      heard = listenTo(untrack(() => heard), payload.hex);
    });
  });

  function listen() {
    heard = EMPTY_LISTEN;
    listening = true;
  }
  function stopListening() {
    listening = false;
    heard = EMPTY_LISTEN;
  }
  function keepVerdict() {
    if (!checking || !outcome?.heard) return;
    const list = model.scopes[checking.scope].parameters;
    list[checking.index] = verifiedParameter(list[checking.index], outcome, { deviceChannel });
    stopListening();
  }
  function skipThis() {
    if (!checking) return;
    skipped = [...skipped, checking.id];
    stopListening();
  }
  // The names in the manual's order, for "Name from a list" on a session that learned them blind.
  let manualNames = $derived(Object.values(model?.scopes ?? {})
    .flatMap((scope) => scope?.parameters ?? [])
    .filter((p) => p?.provenance?.importedFrom === 'manual')
    .map((p) => p.name ?? p.id));

  // --- The message format, checked on the synth (step 2 of reading it from the manual) ----------
  //
  // A request built from the profile's own shapes, sent; the answer, and whatever else the synth sends
  // while this listens, read against those shapes (utils/formatCheck.js). What fits, checksum and all,
  // is the evidence; nothing is written to the profile until it is kept.

  let formatShapes = $derived((merged?.messageShapes ?? []).filter((s) => s.kind === 'sysex'));
  let ownShapeIds = $derived(new Set((model?.messageShapes ?? []).map((s) => s.id)));
  let unconfirmedShapes = $derived((model?.messageShapes ?? []).filter((s) => s.kind === 'sysex' && s.provenance?.source === 'imported' && !s.provenance.verifiedOnHardware));
  let askable = $derived(requestShapes(merged));
  let askChoice = $state('');
  let asking = $derived(askable.find((s) => s.id === askChoice) ?? askable.find((s) => unconfirmedShapes.some((u) => u.id === s.id)) ?? askable[0] ?? null);
  let askNeeds = $derived(requestNeeds(asking));
  let modelWidth = $derived(addressWidth(model));
  // The first parameter's address on the device: its scope's start added, as a request needs it.
  const firstAddress = (m) => {
    try { return resolveParams(m ?? {}).find((p) => p.absAddress)?.absAddress ?? ''; } catch { return ''; }
  };
  let askAddress = $state(null);
  let askSize = $state(null);
  let askSlot = $state(0);
  let askBank = $state(0);
  let addressText = $derived(askAddress ?? (firstAddress(merged) || hexOf(Array(modelWidth).fill(0))));
  const bytesIn = (text) => String(text ?? '').trim().split(/[\s,]+/).filter(Boolean).map((h) => parseInt(h, 16));
  // An address is as wide as the one asked with, which is how the answer's is told from its data.
  let width = $derived(askNeeds.address && bytesIn(addressText).length ? bytesIn(addressText).length : modelWidth);
  let sizeText = $derived(askSize ?? hexOf([...Array(Math.max(0, width - 1)).fill(0), 1]));
  let formatHeard = $state([]);
  let formatAsking = $state(false);
  let formatNote = $state('');
  let formatListening = $state(false);
  let formatKept = $state('');
  let answeredId = $state(null);

  // Read again whenever the profile changes: a byte put right makes what was heard fit.
  let formatReadings = $derived(formatHeard.map((h) => {
    const reading = readMessage(merged, h.bytes, { width: h.width });
    return { ...h, reading, near: reading.match || !reading.manufacturer ? null : nearestShape(merged, h.bytes, { width: h.width }) };
  }));

  /** Each shape's evidence: how many messages fitted it, and the checksums every wrong one fits. */
  let shapeEvidence = $derived.by(() => {
    const out = new Map();
    for (const h of formatReadings) {
      const m = h.reading.match;
      if (!m) continue;
      const e = out.get(m.shape.id) ?? { ok: 0, wrong: 0, fits: null, via: new Set() };
      if (m.checksum === 'wrong') {
        e.wrong += 1;
        const keys = m.fits.map((f) => `${f.type}|${f.from}`);
        e.fits = e.fits ? e.fits.filter((k) => keys.includes(k)) : keys;
      } else e.ok += 1;
      if (h.via) e.via.add(h.via);
      out.set(m.shape.id, e);
    }
    // A request the synth answered in a shape that fits is proven as well.
    for (const h of formatReadings) {
      if (!h.via || !h.reading.match || h.reading.match.checksum === 'wrong') continue;
      const e = out.get(h.via) ?? { ok: 0, wrong: 0, fits: null, via: new Set() };
      if (!out.has(h.via)) { e.ok += 1; out.set(h.via, e); }
    }
    // A round trip proves the shapes it went through.
    for (const id of tripShapes) {
      if (!out.has(id)) out.set(id, { ok: 1, wrong: 0, fits: null, via: new Set() });
    }
    return out;
  });
  /** What keeping would write: own shapes that fitted with their checksum, or with one other fitting. */
  let formatProved = $derived([...shapeEvidence.entries()].filter(([id]) => ownShapeIds.has(id)).flatMap(([id, e]) => {
    const shape = model.messageShapes.find((s) => s.id === id);
    if (shape?.provenance?.verifiedOnHardware && !e.wrong) return [];
    if (!e.wrong) return [{ id }];
    if (e.ok === 0 && e.fits?.length === 1) {
      const [type, from] = e.fits[0].split('|');
      return [{ id, fix: { type, from } }];
    }
    return [];
  }));

  // A packed dump from the synth, read both ways round: the order that holds every value is the one.
  const ORDER_WORDS = { 'msb-low-first': 'top bits lowest first', 'msb-high-first': 'top bits highest first' };
  let packProofs = $derived.by(() => {
    const latest = new Map();
    for (const h of formatHeard) for (const p of packingProof(merged, h.bytes)) if (!latest.has(p.dump)) latest.set(p.dump, p);
    return [...latest.values()];
  });
  let ownDumpIds = $derived(new Set((model?.dumps ?? []).map((d) => d.id)));
  let packKept = $state(new Set());
  const outsideText = (o) => o.outside.slice(0, 3).map((x) => `${x.name} at ${x.value}${x.range ? ` (${x.range.min} to ${x.range.max})` : ''}`).join(', ')
    + (o.outside.length > 3 ? ` and ${o.outside.length - 3} more` : '');
  function packText(p) {
    const right = p.orders.find((o) => o.order === p.proved);
    const wrong = p.orders.find((o) => o.order !== p.proved);
    switch (p.verdict) {
      case 'proved': return `${p.name}: read with ${ORDER_WORDS[p.proved]}, all ${right.checked} values are in range. Read the other way, ${outsideText(wrong)}.${p.current === p.proved ? ' The profile already packs it this way.' : ''}`;
      case 'same': return `${p.name}: no value in this dump has its top bit set, so both ways read alike. Set a value above 127, or a negative one, on the synth and send the dump again.`;
      case 'both': return `${p.name}: both ways put every value in range. Set a value above 127, or a negative one, on the synth and send the dump again.`;
      default: return `${p.name}: neither way puts every value in range (${outsideText(p.orders.find((o) => o.order === p.current) ?? p.orders[0])}). The layout's offsets or ranges may be wrong.`;
    }
  }
  function keepPackingProof(p) {
    model.dumps = keepPacking($state.snapshot(model), p.dump, p.proved).dumps;
    packKept = new Set([...packKept, p.dump]);
    formatKept = `${p.name} packed with ${ORDER_WORDS[p.proved]}, and marked confirmed on the synth. Ctrl+Z undoes it.`;
    cinfo(`[capture] ${formatKept}`);
  }

  function heardFormat(bytes, via = null, deviceId = null) {
    formatHeard = [{ key: formatHeard.length + 1, bytes, via, deviceId, width }, ...formatHeard].slice(0, 30);
  }

  /** The synth's bytes put into the profile where a message came near a shape: a model ID, a command byte. */
  function useSynthBytes(near) {
    const next = fixShape($state.snapshot(model), $state.snapshot(merged), $state.snapshot(near));
    if (next.modelId !== model.modelId) model.modelId = next.modelId;
    if (next.messageShapes && JSON.stringify(next.messageShapes) !== JSON.stringify($state.snapshot(model.messageShapes))) model.messageShapes = next.messageShapes;
    formatKept = `${nearText(near)} Put right from the synth's message. Ctrl+Z undoes it.`;
    cinfo(`[capture] ${formatKept}`);
  }
  const nearText = (near) => near.diffs.map((d) => (d.token === '$modelId'
    ? `Model ID ${hexOf(d.expected)} in the profile, ${hexOf(d.got)} from the synth.`
    : `${near.match.shape.id} has ${hexOf(d.expected)} where the synth sent ${hexOf(d.got)} (byte ${d.start + 1}).`)).join(' ');

  // --- Write and read back: the change message proved by the synth taking it ---------------------
  let tripChoices = $derived(roundTripParameters(merged));
  let tripChoice = $state('');
  let tripParam = $derived(tripChoices.find((p) => p.resolvedId === tripChoice) ?? tripChoices[0] ?? null);
  let tripRunning = $state(false);
  let tripResult = $state(null);
  let tripKept = $state(new Set());
  /** The profile's shapes a successful round trip went through. */
  let tripShapes = $derived(tripResult?.outcome === 'written' ? [tripResult.write, tripResult.read, tripResult.answer].filter(Boolean) : []);

  async function writeAndReadBack() {
    if (!tripParam || !sendRequest) return;
    tripRunning = true;
    tripResult = null;
    const param = $state.snapshot(tripParam);
    const result = await roundTrip($state.snapshot(merged), param, {
      send: sendRequest, inbound: latestMidiInputMessage, accept: (message) => fromDevice(message, role), deviceId,
    });
    tripRunning = false;
    tripResult = { ...result, param };
    if (result.deviceId != null) answeredId = result.deviceId;
    cinfo(`[capture] Write and read back ${param.name ?? param.paramId}: ${tripText(tripResult)}`);
  }
  function tripText(r) {
    const name = r.param?.name ?? r.param?.paramId;
    switch (r.outcome) {
      case 'written': return `Read ${r.before}, wrote ${r.target} with ${r.write}, read back ${r.target}${r.restored ? `, put ${r.before} back` : `; putting ${r.before} back was not confirmed`}. The change message works, and ${name} is at ${r.param?.absAddress}.`;
      case 'unchanged': return `Read ${r.before}, wrote ${r.target} with ${r.write}, read back ${r.before}: the synth did not take the change. Check ${r.write}'s command byte, and that the synth receives SysEx (some need it switched on, or "protect" off).`;
      case 'other': return `Read ${r.before}, wrote ${r.target}, read back ${r.after}. The address may hold something else, or the value is stored another way.`;
      case 'no-answer': return `No answer to ${r.read ?? 'the request'} for ${r.param?.absAddress}. Ask the synth above first; nothing was written.`;
      case 'unreadable': return `The synth answered, but not with ${r.param?.absAddress}'s value in a shape the profile reads. Nothing was written.`;
      case 'unsent': return 'The message could not be sent. Map the synth\'s MIDI output under its device role.';
      default: return `${name}'s range leaves no other value to write, or the profile has no change message.`;
    }
  }
  function keepTrip() {
    if (tripResult?.outcome !== 'written') return;
    const own = tripShapes.filter((id) => ownShapeIds.has(id) && !model.messageShapes.find((s) => s.id === id)?.provenance?.verifiedOnHardware);
    const next = keepRoundTrip($state.snapshot(model), tripResult.param, own);
    model.messageShapes = next.messageShapes;
    if (next.scopes) model.scopes = next.scopes;
    tripKept = new Set([...tripKept, tripResult.param.resolvedId]);
    formatKept = `${tripResult.param.name ?? tripResult.param.paramId} marked confirmed by a round trip${own.length ? `, and ${own.join(', ')}` : ''}. Ctrl+Z undoes it.`;
    cinfo(`[capture] ${formatKept}`);
  }

  async function askTheSynth() {
    if (!asking || !sendRequest) return;
    const values = {
      ...(askNeeds.address ? { address: bytesIn(addressText) } : {}),
      ...(askNeeds.size ? { size: bytesIn(sizeText) } : {}),
      slot: Number(askSlot) || 0,
      bank: Number(askBank) || 0,
    };
    const trials = requestTrials(asking, merged, values, { deviceId });
    if (!trials.length) { formatNote = `The ${asking.id} request needs an address and a size to ask for.`; return; }
    formatAsking = true;
    formatNote = '';
    const got = await askSynth(trials, {
      send: sendRequest,
      inbound: latestMidiInputMessage,
      accept: (message) => fromDevice(message, role),
    });
    formatAsking = false;
    if (got.unsent) { formatNote = 'The request could not be sent. Map the synth\'s MIDI output under its device role.'; return; }
    if (!got.trial) {
      const ids = trials.map((t) => (t.deviceId == null ? null : hexOf([t.deviceId]))).filter(Boolean);
      formatNote = `No answer to ${asking.id}${ids.length ? ` with device ID ${ids.join(', ')}` : ''}. Check the address and size, the synth's device ID, and that it receives SysEx.`;
      return;
    }
    answeredId = got.trial.deviceId;
    heardFormat(got.bytes, asking.id, got.trial.deviceId);
  }

  // While listening, every SysEx the synth sends: a knob turned, a dump sent from its menu.
  $effect(() => {
    if (!formatListening) return;
    let last = untrack(() => get(latestMidiInputMessage));
    return latestMidiInputMessage.subscribe((payload) => {
      if (!payload?.hex || payload === last || !fromDevice(payload, role)) return;
      last = payload;
      const bytes = String(payload.hex).replace(/[^0-9a-f]/gi, '').match(/../g)?.map((h) => parseInt(h, 16)) ?? [];
      if (bytes[0] === 0xf0 && !untrack(() => formatAsking)) heardFormat(bytes);
    });
  });

  function keepFormat() {
    // Counted before the profile changes: once marked, they are no longer to be marked.
    const proved = $state.snapshot(formatProved);
    const next = confirmShapes($state.snapshot(model), proved);
    model.messageShapes = next.messageShapes;
    formatKept = `Marked ${proved.length} message ${proved.length === 1 ? 'shape' : 'shapes'} confirmed on the synth${proved.some((p) => p.fix) ? ', a checksum put right' : ''}. Ctrl+Z undoes it.`;
    cinfo(`[capture] ${formatKept}`);
  }
  function useAnsweredDevice() {
    if (answeredId == null) return;
    model.deviceId = hexOf([answeredId]);
  }
  const shortHex = (bytes) => (bytes.length > 24 ? `${hexOf(bytes.slice(0, 20))} … ${hexOf(bytes.slice(-3))} (${bytes.length} bytes)` : hexOf(bytes));

  const CONFIDENCE_LABEL = {
    [CONFIDENCE.confirmed]: 'confirmed',
    [CONFIDENCE.probable]: 'probable',
    [CONFIDENCE.candidate]: 'a guess',
    [CONFIDENCE.conflict]: 'in conflict',
  };
</script>

<div class="dpd-screen">
  <h2>Capture</h2>

  {#if checked.of > 0}
    <!-- S3 of the manual importer: names from the page, controllers from the synth. -->
    <section class="card verify">
      <div class="card-head">
        <h3>From the manual: check each name on the synth</h3>
        <span class="pill">{checked.done} of {checked.of} confirmed</span>
      </div>
      {#if !checking}
        <p class="lead">{checked.done === checked.of
          ? 'Every parameter read from the manual has been confirmed on the synth.'
          : `${checked.of - checked.done} left unconfirmed (skipped). They stay marked as read from the manual, not verified.`}</p>
        {#if skipped.length}<button class="btn small" onclick={() => (skipped = [])}>Go through the skipped ones again</button>{/if}
      {:else}
        <p class="lead">Move <b class="vname">{checking.group ? `${checking.group} · ` : ''}{checking.name}</b> on the synth,
          from one end to the other.
          {#if checking.wire}The manual says <b>{controllerLabel(checking.wire)}</b>.{:else if checking.address}The
            manual printed no controller for it, but an address, <b>{checking.address}</b>: if the synth sends
            nothing when it moves, skip it and learn it from a dump below, naming it {checking.name}.{:else}The manual printed no
            controller for it: the synth will say which.{/if}
          {#if checking.page}<span class="vmeta">(page {checking.page})</span>{/if}</p>
        {#if !bridged}
          <p class="note warn"><TriangleAlert size={11} /> Nothing arrives here outside the app. In {PRODUCT_NAME}, map the
            synth's MIDI input under its device role, and what it sends shows here.</p>
        {/if}
        <div class="row">
          {#if !listening}
            <button class="btn primary" onclick={listen}><Radio size={12} /> Listen</button>
          {:else}
            <button class="btn" onclick={stopListening}>Stop listening</button>
          {/if}
          <button class="btn" onclick={skipThis}>Skip this one</button>
          <span class="vmeta">{toCheck.length} to go</span>
        </div>
        {#if outcome}
          <div class={['hypothesis', 'verdict', outcome.verdict]} data-verdict={outcome.verdict}>
            <b>{outcome.verdict === VERDICT.agrees ? 'The manual is right'
              : outcome.verdict === VERDICT.differs ? 'The synth disagrees with the manual'
                : outcome.verdict === VERDICT.found ? 'The synth says which'
                  : outcome.verdict === VERDICT.unclear ? 'Not clear yet' : 'Waiting for the synth'}</b>
            <p>{outcome.why}.{#if outcome.verdict === VERDICT.differs}{' '}The synth is what the profile will
              talk to, so its number is the one kept; the page may be misread, misprinted or for another
              firmware.{/if}{#if outcome.verdict === VERDICT.unclear}{' '}Move only this control, the whole way.{/if}</p>
          </div>
          {#if outcome.heard && outcome.verdict !== VERDICT.unclear}
            <div class="row">
              <button class="btn primary" onclick={keepVerdict}><CircleCheck size={12} />
                That was {checking.name}: keep {controllerLabel(outcome.heard)}</button>
              <button class="btn" onclick={listen}>Again</button>
            </div>
          {/if}
        {/if}
      {/if}
      <p class="vmeta">Nothing is sent to the synth while this listens. A parameter you keep is marked
        confirmed on the hardware today; the rest stay marked as read from the manual.</p>
    </section>
  {/if}

  {#if formatShapes.length}
    <!-- Step 2 of reading the manual's format: the synth answers a message built from it. -->
    <section class="card format-check">
      <div class="card-head">
        <h3>The message format</h3>
        {#if unconfirmedShapes.length}<span class="pill">{unconfirmedShapes.length} from the manual, unconfirmed</span>{/if}
      </div>
      <p class="lead">Ask the synth with one of the profile's requests: an answer that fits the profile's
        message shapes, checksum and all, confirms them. Or listen, and send a dump from the synth's menu
        or turn a knob on a synth that sends SysEx when edited.</p>
      {#if askable.length}
        <div class="row">
          <select class="field short" value={asking?.id} onchange={(e) => (askChoice = e.currentTarget.value)} aria-label="Request">
            {#each askable as s (s.id)}<option value={s.id}>{s.id}</option>{/each}
          </select>
          {#if askNeeds.address}<label class="fmt-in">Address <input class="field" value={addressText} onchange={(e) => (askAddress = e.currentTarget.value)} aria-label="Address" /></label>{/if}
          {#if askNeeds.size}<label class="fmt-in">Size <input class="field" value={sizeText} onchange={(e) => (askSize = e.currentTarget.value)} aria-label="Size" /></label>{/if}
          {#if askNeeds.bank}<label class="fmt-in">Bank <input class="field" type="number" min="0" max="127" bind:value={askBank} aria-label="Bank" /></label>{/if}
          {#if askNeeds.slot}<label class="fmt-in">{askNeeds.bank ? 'Program' : 'Slot'} <input class="field" type="number" min="0" max="127" bind:value={askSlot} aria-label={askNeeds.bank ? 'Program' : 'Slot'} /></label>{/if}
          <button class="btn primary fmt-ask" data-tour="capture-ask" onclick={askTheSynth} disabled={formatAsking || !sendRequest}>{formatAsking ? 'Waiting for the synth…' : 'Ask the synth'}</button>
          {#if !formatListening}<button class="btn fmt-listen" onclick={() => (formatListening = true)}><Radio size={12} /> Listen</button>
          {:else}<button class="btn" onclick={() => (formatListening = false)}>Stop listening</button>{/if}
        </div>
      {:else}
        <div class="row">
          <span class="vmeta">The profile has no request to ask with.</span>
          {#if !formatListening}<button class="btn primary fmt-listen" onclick={() => (formatListening = true)}><Radio size={12} /> Listen</button>
          {:else}<button class="btn" onclick={() => (formatListening = false)}>Stop listening</button>{/if}
        </div>
      {/if}
      {#if tripChoices.length}
        <div class="row fmt-trip">
          <span class="vmeta">Write one value and read it back:</span>
          <select class="field" value={tripParam?.resolvedId} onchange={(e) => { tripChoice = e.currentTarget.value; tripResult = null; }} aria-label="Parameter to write">
            {#each tripChoices as p (p.resolvedId)}<option value={p.resolvedId}>{p.name ?? p.paramId} ({p.absAddress})</option>{/each}
          </select>
          <button class="btn fmt-trip-go" onclick={writeAndReadBack} disabled={tripRunning || formatAsking || !sendRequest}>{tripRunning ? 'Writing and reading…' : 'Write and read back'}</button>
        </div>
        {#if tripResult}
          <p class={['note', 'fmt-trip-result', tripResult.outcome === 'written' ? '' : 'warn']} data-outcome={tripResult.outcome}>
            {#if tripResult.outcome !== 'written'}<TriangleAlert size={11} />{/if} {tripText(tripResult)}</p>
          {#if tripResult.outcome === 'written' && !tripKept.has(tripResult.param.resolvedId)}
            <div class="row"><button class="btn primary fmt-trip-keep" onclick={keepTrip}><CircleCheck size={12} />
              Mark {tripResult.param.name ?? tripResult.param.paramId} and {tripShapes.join(', ')} confirmed</button></div>
          {/if}
        {/if}
        <p class="vmeta">The value is put back afterwards. The patch's parameters are listed before the synth's own settings.</p>
      {/if}
      {#if !bridged && !sendRequest}
        <p class="note warn"><TriangleAlert size={11} /> Nothing is sent or heard outside the app. In {PRODUCT_NAME}, map the
          synth's MIDI ports under its device role.</p>
      {/if}
      {#if formatNote}<p class="note warn fmt-note"><TriangleAlert size={11} /> {formatNote}</p>{/if}

      {#if formatReadings.length}
        <ul class="fmt-heard">
          {#each formatReadings as h (h.key)}
            {@const m = h.reading.match}
            <li class={['fmt-msg', m ? (m.checksum === 'wrong' ? 'wrong' : 'fits') : 'none']}>
              <span class="fmt-what">{#if m}{m.checksum === 'wrong' ? '✗' : '✓'} <b>{m.shape.id}</b>{:else}? <b>no shape</b>{/if}</span>
              <span class="fmt-why">
                {#if h.via}Answer to {h.via}{h.deviceId != null ? ` (device ID ${hexOf([h.deviceId])})` : ''}. {/if}
                {#if m}
                  {m.checksum === 'ok' ? 'Fits, checksum right.' : m.checksum === null ? 'Fits; it has no checksum.' : m.fits.length
                    ? `Fits, but the checksum is not ${m.shape.checksum?.type} from ${m.shape.checksum?.from}: it is ${m.fits.map((f) => `${f.type} from ${f.from}`).join(' or ')}.`
                    : `Fits, but the checksum is none the engine computes from any part of it.`}
                  {#if m.deviceId != null}Device byte {hexOf([m.deviceId])}.{/if}
                {:else if h.near}Near <b>{h.near.match.shape.id}</b>: {nearText(h.near)}
                  <button class="btn fmt-fix" onclick={() => useSynthBytes(h.near)}>Use the synth's {h.near.diffs.length === 1 ? 'byte' : 'bytes'}</button>
                {:else if h.reading.manufacturer}The maker's, in a shape the profile does not have: compare it with the shapes (a model ID or a command misread).
                {:else}Not the maker's: another device on the port, or a universal message.{/if}
              </span>
              <code class="fmt-hex">{shortHex(h.bytes)}</code>
            </li>
          {/each}
        </ul>
        <div class="row">
          {#if formatProved.length}
            <button class="btn primary fmt-keep" onclick={keepFormat}><CircleCheck size={12} />
              Mark {formatProved.map((p) => p.id).join(', ')} confirmed{formatProved.some((p) => p.fix) ? ' and put the checksum right' : ''}</button>
          {/if}
          {#if answeredId != null && hexOf([answeredId]) !== String(merged?.deviceId ?? '').toUpperCase()}
            <button class="btn" onclick={useAnsweredDevice}>Use device ID {hexOf([answeredId])}, which the synth answered to</button>
          {/if}
          {#each [...shapeEvidence.entries()].filter(([id, e]) => e.wrong && e.fits?.length > 1 && ownShapeIds.has(id)) as [id] (id)}
            <span class="vmeta">{id}: more than one checksum fits; another message tells them apart.</span>
          {/each}
          {#each [...shapeEvidence.keys()].filter((id) => !ownShapeIds.has(id)) as id (id)}
            <span class="vmeta">{id} is the family's: it fits, and there is nothing to mark.</span>
          {/each}
        </div>
      {/if}
      {#each packProofs as p (p.dump)}
        <p class={['note', 'fmt-pack', p.verdict === 'proved' ? '' : 'warn']} data-verdict={p.verdict}>
          {#if p.verdict !== 'proved'}<TriangleAlert size={11} />{/if} {packText(p)}</p>
        {#if p.verdict === 'proved' && ownDumpIds.has(p.dump) && !packKept.has(p.dump)}
          <div class="row"><button class="btn primary fmt-pack-keep" onclick={() => keepPackingProof(p)}><CircleCheck size={12} />
            {p.current === p.proved ? `Mark ${p.name}'s packing confirmed` : `Pack ${p.name} with ${ORDER_WORDS[p.proved]} and mark it confirmed`}</button></div>
        {/if}
      {/each}
      {#if formatKept}<p class="note fmt-kept">{formatKept}</p>{/if}
    </section>
  {/if}

  <!-- RESUMED, with the age of the baseline in it. The baselines were restored along with
       everything else, which is the fast path and the one where a stale baseline can still produce
       a plausible wrong parameter — so the banner has to be actionable rather than decorative. The
       age is what makes it so: "four minutes ago" is fine, "nine days ago" is a different synth. -->
  {#if session && resumed}
    <div class="notice resumed">
      <TriangleAlert size={12} />
      <div>
        <b>Resumed from this panel</b> — {session.learned?.length ?? 0} parameter{(session.learned?.length ?? 0) === 1 ? '' : 's'} already learned{#if baselineAge !== null}, baseline taken <b>{baselineAgeLabel}</b>{/if}.
        <p>Every new dump is measured against that baseline. If the synth has been power-cycled,
          had a different patch loaded, or is a different unit on the same port, the comparison is
          against a device that no longer exists — and a small difference reads as a parameter
          rather than as a mismatch.</p>
      </div>
      <button class="btn small" onclick={retakeBaselines}>Retake baselines</button>
    </div>
  {/if}

  {#if !session}
    <section class="card">
      <div class="card-head"><h3>Before you start</h3></div>
      <p class="lead">Put the device in the room, press Learn, and turn a knob <b>on the hardware</b>.
        A synth already describes itself — it just does so in bytes rather than in prose.</p>

      <div class="mode" class:bad={modeChoice.mode === CAPTURE_MODE.none}>
        <b>{modeChoice.mode === CAPTURE_MODE.none ? 'This device cannot be learned' : `Mode: ${modeChoice.mode}`}</b>
        <span>{modeChoice.why}</span>
      </div>
      {#if modeChoice.mode === CAPTURE_MODE.none}
        <p class="note">Turn a knob on the synth first: one that sends a controller when it moves makes
          live capture available here, without a dump.</p>
      {/if}

      <!-- The sentence reads the constant rather than restating it. It used to say "nothing" and
           then evaluate `SENDS_DURING_CAPTURE ? '' : ''`, which renders the same either way — a
           reference that looks like a check and is not one, so flipping the rule would have left
           this screen confidently describing the opposite behaviour. That is precisely the failure
           the constant was made a constant to prevent. -->
      {#if SENDS_DURING_CAPTURE}
        <p class="note">While a capture is running this panel <b>does</b> send. Anything inbound
          within {ECHO_WINDOW_MS}ms of one of our own messages is treated as its echo and dropped —
          without that the session learns its own transmission, which looks exactly like success.</p>
      {:else}
        <p class="note">While a capture is running this panel sends <b>nothing</b> except explicit
          dump requests. Otherwise the device echoes what we sent and the session learns its own
          transmission, which looks exactly like success.</p>
      {/if}

      {#if modeChoice.mode !== CAPTURE_MODE.live && modeChoice.mode !== CAPTURE_MODE.none && dumps.length}
        <label class="dump-choice">
          <span>Compare</span>
          <select class="field" value={chosenDump?.id ?? ''} onchange={(e) => (dumpChoice = e.currentTarget.value)}>
            {#each dumps as d (d.id)}
              <option value={d.id}>{d.name}{d.askable ? '' : ' (sent from the synth)'}</option>
            {/each}
          </select>
        </label>
        <p class="note">{chosenDump?.askable
          ? `Capture asks the synth for its ${chosenDump.name} dump each time, and compares one with the next.`
          : `${chosenDump?.name}: ${chosenDump?.why}. Capture waits for it each time.`}
          Learn the controls that live in this dump; another dump is another session.</p>
      {/if}

      <button class="btn primary" disabled={modeChoice.mode === CAPTURE_MODE.none} onclick={start}>
        <Radio size={12} /> Start a session
      </button>
    </section>

  {:else if session.state === CAPTURE_STATE.setup}
    <section class="card">
      <div class="card-head">
        <h3>Setup — the baseline</h3>
        <span class="pill">{session.baselines.length}/{BASELINE_COUNT}</span>
      </div>
      <p class="lead">Take a few dumps with <b>nothing changed in between</b>. Anything that moves on
        its own — a counter, a live LFO value — goes on a mask and is excluded from every later
        attribution. Do it once and the whole rest of the session gets quieter.</p>

      {#if session.mode === CAPTURE_MODE.live}
        <p class="note">This synth sends when its controls move, so there is nothing to baseline.</p>
      {:else}
        {#if sessionDump}<p class="note">Comparing the <b>{sessionDump.name}</b> dump.</p>{/if}
        <button class="btn" disabled={dumpPending} onclick={baseline}>{dumpPending ? (sessionDump && !sessionDump.askable ? 'Send the dump from the synth…' : 'Waiting for dump…') : 'Take a baseline dump'}</button>
      {/if}

      {#if session.mask.length}
        <p class="note">Masked: {session.mask.length} offset{session.mask.length === 1 ? '' : 's'}
          ({session.mask.join(', ')}) move without being asked to.</p>
      {/if}

      {#if readyToCapture(session)}
        <button class="btn primary" onclick={go}>Start capturing</button>
      {/if}
    </section>

  {:else if session.state === CAPTURE_STATE.capture}
    <section class="card">
      <div class="card-head">
        <h3>Change one thing on the synth</h3>
        {#if session.checksum}
          <span class="pill">checksum: {session.checksum.algorithm} @ {session.checksum.offset}</span>
        {/if}
      </div>
      {#if session.mode === CAPTURE_MODE.live}
        <p class="lead">Move one control on the synth, from one end to the other. What it sends shows
          here as it arrives.</p>
      {:else}
        <p class="lead">Move one control, then press Captured. Do it three times at different positions
          — one observation is a guess, three is a reading.</p>
      {/if}

      <div class="row">
        {#if session.mode === CAPTURE_MODE.live}
          <span class="note inline">{session.messages?.length ?? 0} message{(session.messages?.length ?? 0) === 1 ? '' : 's'} heard</span>
        {:else}
          <button class="btn primary" disabled={dumpPending} onclick={captured}>{dumpPending ? (sessionDump && !sessionDump.askable ? 'Send the dump from the synth…' : 'Waiting for dump…') : 'Captured'}</button>
          <span class="note inline">{session.observations.length} observation{session.observations.length === 1 ? '' : 's'}</span>
        {/if}
        {#if session.observations.length || session.messages?.length}
          <button class="btn" onclick={() => persist(discardHypothesis(session))}>Start this one again</button>
        {/if}
      </div>

      {#if session.hypothesis}
        <div class="hypothesis" class:weak={session.hypothesis.confidence === CONFIDENCE.candidate}>
          <b>{session.hypothesis.kind}</b>
          <span class="pill">{CONFIDENCE_LABEL[session.hypothesis.confidence] ?? session.hypothesis.confidence}</span>
          <p>{session.hypothesis.why}</p>
          {#if session.hypothesis.freeBits}
            <p class="note">Bits {session.hypothesis.freeBits.join(', ')} of that byte are still
              free — something else lives there, and only you can say what.</p>
          {/if}
        </div>
        {#if session.hypothesis.kind !== 'none'}
          <button class="btn primary" onclick={() => persist(toConfirm(session))}>Name it</button>
        {/if}
      {/if}
    </section>

  {:else}
    <section class="card">
      <div class="card-head"><h3>Confirm</h3></div>
      <p class="lead">{session.hypothesis?.why}</p>

      {#if fromManual.length}
        <!-- The manual's address table, asked the other way round: what does it put at the byte that
             moved? Usually one name per block (every block counts from 00 00); the group says which. -->
        <div class="from-manual">
          <p class="note">The manual's address table puts {fromManual.length === 1 ? 'this' : 'these'} at
            {fromManual[0].address}, offset {session.hypothesis.offsets[0]} of the dump:</p>
          <div class="row">
            {#each fromManual as m (m.scope + m.id)}
              <button class="btn small" onclick={() => { name = m.name; group = m.group; }}>{m.group ? `${m.group} · ` : ''}{m.name}</button>
            {/each}
          </div>
        </div>
      {/if}

      <div class="row">
        <input class="field" placeholder="Name — e.g. Filter Cutoff" bind:value={name} />
        <input class="field short" placeholder="Group" bind:value={group} />
      </div>

      <label class="check">
        <input type="checkbox" bind:checked={verified} />
        <span>I wrote the value back and the synth did the thing.
          <b>This is the ground truth</b> — no amount of byte analysis substitutes for it, and it is
          the only thing that promotes a guess to confirmed.</span>
      </label>

      <div class="row">
        <button class="btn primary" disabled={!name.trim()} onclick={keep}>
          <CircleCheck size={12} /> Keep it
        </button>
        <button class="btn" onclick={() => persist(discardHypothesis({ ...session, state: CAPTURE_STATE.capture }))}>
          Discard
        </button>
      </div>
    </section>
  {/if}

  {#if session && harvest.total > 0}
    <section class="card">
      <div class="card-head">
        <h3>Learned</h3>
        <span class="pill">{sessionSummary(session)}</span>
        <button class="btn small" onclick={() => persist(undoLast(session))}><Undo2 size={11} /> Undo last</button>
        <button class="btn small" onclick={() => (pasting = !pasting)}>Name from a list</button>
        <button class="btn small" onclick={copyReport}>{reportCopied ? 'Copied' : 'Copy report'}</button>
        <button class="btn small primary add-to-profile" disabled={!model || !toWrite} onclick={writeIntoProfile}>
          {toWrite ? `Add ${toWrite} to the profile` : 'Nothing new to add'}</button>
      </div>
      <ul class="learned">
        {#each session.learned as entry, index (entry.id + index)}
          <li class:weak={entry.confidence === CONFIDENCE.candidate}>
            <span class="mark">{entry.confidence === CONFIDENCE.confirmed ? '✓' : '·'}</span>
            <b>{entry.label}</b>
            <code>{entry.kind}{entry.offsets?.length ? ` @ ${entry.offsets.join(',')}` : ''}</code>
            <span class="pill">{CONFIDENCE_LABEL[entry.confidence] ?? entry.confidence}</span>
            {#if stillWritten(entry, model, { deviceChannel })}<span class="pill in-profile" title={entry.written.id}>in the profile</span>{/if}
          </li>
        {/each}
      </ul>
      {#if pasting}
        <!-- POSITIONAL, and it says so before it lands. The manual is right about names and wrong
             about bytes, so this takes the names — but matching them by similarity would pair
             "Cutoff" with "Cutoff Env Amount" on a page that has both, and a paste that starts one
             line too high would rename everything below it. So the pairing is shown first. -->
        <div class="paste">
          <p class="note">One name per line, in the order you captured them. The manual's parameter
            list pastes straight in — it is reliable about names, which is all this uses.</p>
          {#if manualNames.length}
            <button class="btn small" onclick={() => (pasteText = manualNames.join('\n'))}>Use the {manualNames.length} names read from the manual</button>
          {/if}
          <textarea rows="5" bind:value={pasteText} placeholder={'Filter Cutoff\nFilter Resonance\n…'}></textarea>
          {#if pastePlan}
            <ul class="pairs">
              {#each pastePlan.pairs as pair (pair.index)}
                <li><span class="was">{pair.was || 'Unnamed'}</span> → <b>{pair.label}</b></li>
              {/each}
            </ul>
            {#if pastePlan.unnamed}
              <p class="note warn"><TriangleAlert size={11} />
                {pastePlan.unnamed} captured parameter{pastePlan.unnamed === 1 ? '' : 's'} past the
                end of the list would keep their current names.</p>
            {/if}
            {#if pastePlan.extra}
              <p class="note warn"><TriangleAlert size={11} />
                {pastePlan.extra} more name{pastePlan.extra === 1 ? '' : 's'} than parameters — the
                list usually starts a line too high when that happens, which would shift every name
                below it.</p>
            {/if}
            <button class="btn small primary" onclick={applyPaste}>Apply {pastePlan.pairs.length} name{pastePlan.pairs.length === 1 ? '' : 's'}</button>
          {/if}
        </div>
      {/if}
      {#if lastHarvest}
        <div class="harvested">
          <p class="note">Into the profile: {harvestSummary(lastHarvest)}. Undo takes it back out;
            Save to engine keeps it.</p>
          <ul>
            {#each lastHarvest as r (r.index)}
              <li data-outcome={r.outcome}>
                <b>{r.label}</b>
                <span>{r.outcome === OUTCOME.added ? 'added' : r.outcome === OUTCOME.extended ? 'added to the parameter already there'
                  : r.outcome === OUTCOME.confirmed ? 'confirms the profile' : 'not added'}: {r.why}</span>
                {#if r.address}<span class="pill" data-address={r.address}>{r.address === ADDRESS.agrees ? 'the manual\'s address agrees' : 'the manual\'s address was wrong'}</span>{/if}
              </li>
            {/each}
          </ul>
        </div>
      {/if}
      {#if harvest.candidates.length}
        <p class="note warn"><TriangleAlert size={11} />
          {harvest.candidates.length} of these are still guesses, and are not added to the profile:
          capture them again until they are probable, or confirm them on the synth. A profile that is
          95% right and does not say which 5% is worse than no profile, because you debug your
          <i>synth</i> for an evening before suspecting the tool.</p>
      {/if}
    </section>
  {/if}
</div>

<style>
  .dpd-screen { padding: 16px 18px; overflow-y: auto; height: 100%; }
  .notice.resumed { display: flex; align-items: flex-start; gap: 8px; margin-bottom: 12px;
    padding: 8px 10px; border: 1px solid #4A3F1E; background: rgba(242, 201, 76, 0.08);
    border-radius: 5px; font-size: 11px; line-height: 1.45; }
  .notice.resumed > div { flex: 1; min-width: 0; }
  .notice.resumed p { margin: 3px 0 0; color: #9A9A9A; }
  .paste { margin-top: 8px; display: grid; gap: 6px; }
  .paste textarea { width: 100%; resize: vertical; font: inherit; font-size: 11px;
    background: #1A1A1A; color: #C8C8C8; border: 1px solid #2E2E2E; border-radius: 4px; padding: 6px; }
  .pairs { list-style: none; margin: 0; padding: 0; font-size: 11px; display: grid; gap: 2px; }
  .pairs .was { color: #777; }
  h2 { font-size: 15px; margin: 0 0 14px; font-weight: 600; }
  h3 { font-size: 12px; margin: 0; font-weight: 600; text-transform: uppercase; letter-spacing: 0.5px; }

  .card {
    border: 1px solid var(--line, #333); border-radius: 7px; padding: 12px 14px;
    margin-bottom: 12px; background: var(--panel2, #232323);
  }
  .card-head { display: flex; align-items: center; gap: 8px; margin-bottom: 9px; }
  .card-head h3 { flex: 1; }

  .lead { color: #BBB; font-size: 12px; line-height: 1.6; margin: 0 0 10px; }
  .note { color: #888; font-size: 11px; line-height: 1.55; margin: 8px 0; }
  /* The Designer's notes are boxes (dpdScreens.css); a count beside a button is not one. */
  .dpd-screen .note.inline { margin: 0; padding: 0; border: 0; background: none; }
  /* The Designer's shared note is a flex row of an icon and a text block (dpdScreens.css); these are
     sentences, and as flex items each run of text and each <b> stood in a column of its own. */
  .dpd-screen p.note:not(.warn) { display: block; }
  .note.warn { color: #F2C94C; display: flex; align-items: flex-start; gap: 5px; }

  .mode {
    border: 1px solid #2A4A38; border-radius: 6px; background: #17211B; padding: 8px 10px;
    display: flex; flex-direction: column; gap: 3px; font-size: 11px; margin-bottom: 8px;
  }
  .mode.bad { border-color: #4A2A2A; background: #211717; }
  .mode span { color: #999; line-height: 1.5; }

  .row { display: flex; align-items: center; gap: 8px; flex-wrap: wrap; margin: 8px 0; }
  .fmt-in { display: flex; align-items: center; gap: 5px; font-size: 11px; color: #999; }
  .fmt-in .field { flex: 0 0 120px; font-family: 'JetBrains Mono', monospace; font-size: 11px; }
  .fmt-trip select.field { flex: 0 1 260px; }
  .fmt-fix { margin-left: 6px; padding: 1px 8px; font-size: 10.5px; }
  .fmt-heard { list-style: none; margin: 8px 0 0; padding: 0; display: grid; gap: 4px; }
  .fmt-msg { display: grid; grid-template-columns: 110px 1fr; gap: 2px 10px; font-size: 11px; padding: 6px 8px;
    border: 1px solid #2E2E2E; border-radius: 5px; background: #1C1C1C; }
  .fmt-msg.fits { border-color: #2A4A38; }
  .fmt-msg.wrong { border-color: #4A3F1E; }
  .fmt-msg.fits .fmt-what { color: #6FD3A0; }
  .fmt-msg.wrong .fmt-what { color: #F2C94C; }
  .fmt-msg.none .fmt-what { color: #888; }
  .fmt-why { color: #BBB; line-height: 1.5; }
  .fmt-hex { grid-column: 2; color: #888; font-family: 'JetBrains Mono', monospace; font-size: 10.5px; word-break: break-all; }

  .field {
    background: #1A1A1A; border: 1px solid #3A3A3A; border-radius: 4px; color: #DDD;
    font-family: inherit; font-size: 12px; padding: 4px 8px; flex: 1; min-width: 0;
  }
  .field.short { flex: 0 0 120px; }
  .dump-choice { display: flex; align-items: center; gap: 8px; margin: 10px 0 0; font-size: 11px; color: #999; }
  .dump-choice select { flex: 0 1 280px; }
  .field:focus { outline: none; border-color: #5B9BD5; }

  .btn {
    display: inline-flex; align-items: center; gap: 5px;
    background: #383F47; border: 1px solid #4C555E; border-radius: 4px; color: #DDD;
    font-family: inherit; font-size: 11px; padding: 4px 10px; cursor: pointer; white-space: nowrap;
  }
  .btn:hover { background: #454E57; color: #FFF; }
  .btn:disabled { opacity: 0.45; cursor: default; }
  .btn.primary { background: #3A5A80; border-color: #4A72A0; color: #FFF; }
  .btn.small { font-size: 10px; padding: 2px 7px; }

  .pill {
    border: 1px solid #3A3A44; border-radius: 10px; background: #1D1D22;
    color: #999; font-size: 10px; padding: 2px 8px; white-space: nowrap;
  }

  .hypothesis {
    border: 1px solid #2E3A46; border-radius: 6px; background: #191E23; padding: 9px 11px;
    display: flex; flex-direction: column; gap: 5px; margin: 8px 0;
  }
  .hypothesis.weak { border-color: #4A3A24; background: #201C14; }
  .hypothesis .pill { align-self: flex-start; }
  .pill.in-profile { color: #6FCF97; border-color: #2F5E44; }
  .pill[data-address='agrees'] { color: #6FCF97; border-color: #2F5E44; margin-left: 6px; }
  .pill[data-address='differs'] { color: #F2C94C; border-color: #6A5520; margin-left: 6px; }
  .from-manual { margin: 4px 0 8px; }
  .harvested ul { list-style: none; margin: 0; padding: 0; display: grid; gap: 3px; font-size: 11px; }
  .harvested li span { color: #999; margin-left: 6px; }
  .harvested li[data-outcome='skipped'] b { color: #F2C94C; }
  .hypothesis b { font-size: 13px; color: #7BB3E5; }
  .hypothesis p { margin: 0; font-size: 11px; line-height: 1.55; color: #AAA; }

  .check { display: flex; gap: 7px; align-items: flex-start; font-size: 11px; line-height: 1.55; color: #AAA; margin: 6px 0; }
  .check input { margin-top: 2px; }

  .verdict.agrees { border-color: #2A4A38; background: #17211B; }
  .verdict.agrees b, .verdict.found b { color: #39D98A; }
  .verdict.differs { border-color: #4A3A24; background: #201C14; }
  .verdict.differs b { color: #F2C94C; }
  .vname { color: #FFF; }
  .vmeta { color: #888; font-size: 11px; line-height: 1.55; margin: 0; }
  p.vmeta { margin-top: 8px; }
  .learned { list-style: none; margin: 0; padding: 0; font-size: 11px; }
  .learned li { display: flex; align-items: center; gap: 7px; padding: 3px 0; }
  .learned li.weak { color: #A89A78; }
  .mark { color: #39D98A; width: 10px; }
  .learned li.weak .mark { color: #F2C94C; }
  code { font-family: ui-monospace, Menlo, Consolas, monospace; font-size: 10.5px; color: #888; }
</style>
