<script>
  import { hostBackend } from './shared/hostBridge.js';
  // Player mode (Phase B2): renders ONE panel read-only/interactive with no editor chrome.
  // Reuses the editor's PanelPreviewSurface so interaction -> device-binding MIDI works
  // identically. Boots from a panel document injected by the host (C++) or a test caller.
  import { onMount, setContext } from 'svelte';
  import { get } from 'svelte/store';
  import PanelPreviewSurface from './CE_Application/editor/PanelPreviewSurface.svelte';
  // What a script says to and asks of the person at the panel. In the editor these belong to the
  // shell (App.svelte) and its status bar, neither of which the plug-in has: without them here a
  // ce.ui.prompt() opened where nobody could see it, never answered, and held every later
  // question off for good.
  import ScriptNotifications from './CE_Application/layout/ScriptNotifications.svelte';
  import ScriptDialog from './CE_Application/layout/ScriptDialog.svelte';
  import { scriptStatus } from './CE_Application/stores/scriptUi.js';
  import { deserializePanel } from './CE_Application/stores/panelModel.js';
  import { loadBakedRenderedLooks } from './CE_Application/utils/renderedLook.js';
  import { registerDocumentFonts } from './CE_Application/utils/documentFonts.js';
  import { patternFrameCap, frameCapFor } from './CE_Application/stores/patternFrameCap.js';
  import { setDocumentIcons } from './CE_Application/utils/documentIcons.js';
  import { updatePanelPreviewSession, updatePanelPreviewSessions, panelPreviewSessions, setPreviewModeEnabled, setInteractionPreviewPanelProvider } from './CE_Application/stores/interactionPreview.js';
  import { hostWindowShown } from './CE_Application/stores/hostWindow.js';
  import { installHostKeyForwarding } from './CE_Application/utils/hostKeys.js';
  import { paramEvents, endOpenGestures } from './CE_Application/utils/playerParamEvents.js';
  import { DEFAULT_PANIC_SHORTCUT, isPanicShortcut } from './CE_Application/utils/panicLayout.js';
  import { initPanelRuntime, setRuntimeHost, setDawStateSink, setDawRestoreForNextStart, raiseDawRestoreState,
    previewStartup, setDawInfo, setDawCommandSink, setDawParamSink, noteHostValue, raiseAutomationIn, raiseDawProgramIn, dawSpareMoved } from './CE_Application/scripting/panelRuntime.js';
  import { createInstanceStorage, createPlayerHost } from './CE_Application/scripting/playerScriptHost.js';
  import { buildSolidStyle, buildGradientStyle, buildLayerStyle } from './CE_Application/utils/backgroundCSS.js';
  import { choiceValueAt } from './CE_Application/utils/exportParameters.js';
  import { choiceParameterForControl, controlParamValue, hostValuePatch, hostParameterLeaf, isValueChannel } from './CE_Application/utils/playerParameterSession.js';
  import { fileCache, loadFile } from './CE_Application/stores/fileCache.js';
  import { midiDestinations, midiInputs, mapDeviceRole, initDeviceProfileBridge, commitDeviceParameter, deviceSessionState, requestProfileSource, startDeviceSync } from './CE_Application/stores/deviceProfiles.js';
  import { playerDeviceTarget, startupReadPlan, createHostSeedTracker, sendFromBoundControls } from './CE_Application/utils/playerStartup.js';
  import { profileSources, latestPresetListScan, deviceRoleMappings } from './CE_Application/stores/deviceProfileStores.js';
  import { injectPresetRowsIntoPanel } from './CE_Application/utils/presetChoiceRows.js';
  import { decodeInbound, inboundReadTargets } from './CE_Application/utils/inboundParameterIndex.js';
  import { inboundIndexFor } from './CE_Application/stores/inboundIndexCache.js';
  import { createNrpnReader, decodeInboundWithNrpn } from './CE_Application/utils/inboundNrpn.js';
  import { activeMidiControlBindings, matchesMidiControl, midiControlValue } from './CE_Application/utils/midiControlBindings.js';
  import { EMPTY_NRPN_STATE, applyNrpnEvents } from './CE_Application/utils/nrpn.js';
  import { expressionEventsFromHex } from './CE_Application/utils/midiNoteInput.js';
  import { getDeviceSessionState, onDeviceRoleMappingSet } from './CE_Application/bridge/bridge.js';
  import { listMidiDestinations, listMidiInputs, listDeviceProfiles, listProfileParameters, onMidiInputMessage, onSysexInputMessage, triggerRawMidiAction } from './CE_Application/bridge/bridge.js';
  // The GAIA-specific inbound maps this used to decode with. Now only a fallback for the window
  // before the profile source arrives — see the index below, which covers any profile.
  import deviceRuntime from './CE_Application/generated/roland.gaia.runtime.json';
  import { DEFAULT_DEVICE_ROLE } from './CE_Application/stores/deviceConstants.js';
  import { flatControls } from './CE_Application/utils/containment.js';
  import { queueIncomingFeedback, incomingFeedbackEntries, incomingFeedbackPatch } from './CE_Application/utils/incomingFeedback.js';
  import { wireDevicePanelPreview } from './CE_Application/utils/wireDevicePanelPreview.js';

  wireDevicePanelPreview();

  // $state.raw keeps the document cloneable by PanelPreviewSurface. Loads replace it wholesale;
  // script-driven visual writes replace its shallow shell after mutating the addressed field.
  let panel = $state.raw(null);
  let panelLoadGeneration = $state(0);
  let waitingForParams = $state(false);
  let waitingForScripts = $state(false);
  let startupTimer;
  // A hidden knob still animates. Seed its pointer from the restored value
  // before allowing later automation to glide as the panel specifies.
  let settling = $state(false);
  setContext('playerSettling', () => settling);
  $effect(() => {
    if (!settling || waitingForParams || waitingForScripts) return;
    const frame = requestAnimationFrame(() => { settling = false; });
    return () => cancelAnimationFrame(frame);
  });
  // A panel exported from CONspire's Free edition says so each time it opens: "Made with CONspire"
  // over the panel for a few seconds (Michael, 2026-12-29). A Pro export shows nothing. The stamp
  // is CONspire's (exportEdition, src/Licence.h); a panel without one is not an export of a licensed
  // CONspire (a checkout, a test) and shows nothing either.
  const MADE_WITH_SECONDS = 4;
  let freeExport = $state(false);
  let madeWithShown = false;
  let madeWith = $state(false);
  // GAIA can take longer to load than the whole splash. Start the four seconds
  // once the player reveals its controls, and only once per page.
  $effect(() => {
    if (!freeExport || settling || madeWithShown) return;
    madeWithShown = true;
    madeWith = true;
    setTimeout(() => { madeWith = false; }, MADE_WITH_SECONDS * 1000);
  });
  // The instance storage for the current processor session (see loadPanel).
  let instanceStorage = null;
  let instanceStorageSession = null;

  // --- Live device output (step 1): pick a MIDI port and send for real ---
  let hasBridge = $state(false);
  let ports = $state([{ type: 'previewOnly', id: 'previewOnly', name: 'Preview Only' }]);
  let inPorts = $state([{ type: 'none', id: 'none', name: 'No MIDI Input' }]);
  let selectedOut = $state('previewOnly');
  let profileId = $state('roland-gaia');
  // The role this panel's controls are bound to — see playerDeviceTarget. The GAIA SH-01 panel binds
  // "Roland GAIA SH-01", not the generic mainSynth, and connecting the wrong one left every edit and
  // the whole restore addressed to a role nothing had mapped.
  let deviceRole = $state(DEFAULT_DEVICE_ROLE);
  // Whether the plugin loaded saved state (a reopened DAW project) before this window opened. The
  // processor says so in window.__CE_PLAYER_SESSION__ and again with a 'sessionRestored' event if a
  // host restores state into an already-open window. A restored project is never read over.
  let sessionRestored = $state(false);
  // When the plugin reloads, the processor restores the role→port mapping into its DeviceProfileService
  // BEFORE the window opens. On open we ADOPT that restored port (show it in the dropdown, don't
  // re-map) so the SH-01 selection survives a project reload instead of resetting to Preview Only.
  let mappingAdopted = false;
  let liveOutput = null;  // standalone only, retained while disconnected
  let waitingForOutput = $state('');
  let outputRequest = 0;
  let pendingOutput = $state.raw(null);
  let failedOutput = $state.raw(null);
  let pendingInput = $state.raw(null);
  let failedInput = $state.raw(null);
  let availableOutputs = $derived(ports.filter((p) => p.type === 'hardwareOutput'
    && !/microsoft|wavetable|gs synth|gm |general midi/i.test(p.name ?? '')));
  let currentSession = {};

  // --- Total Recall S2: the restore question ---
  // A reopened project holds the patch; the synth holds whatever it was left on. The processor
  // knows when a restore is pending and whether the panel's policy says to ask; this is only the
  // place the question is put. Empty means no question is on screen.
  let restorePromptDevice = $state('');

  /**
   * Answer, and dismiss.
   *
   * "Not now" sends nothing on purpose: a restore the user deferred is still pending, so the
   * processor keeps it and offers it again next time the project opens. Only "always" and "never"
   * are decisions worth remembering.
   */
  function answerRestore(answer) {
    const backend = hostBackend();
    if (backend && answer) backend.emitEvent('restoreAnswer', { answer });
    restorePromptDevice = '';
    // "Load from the synth": the processor drops the pending push and remembers nothing; the patch
    // comes the other way, and what arrives becomes this project's values (emitChangedParams).
    if (answer === 'load') runStartupRead(startupReadPlan({ restored: false, profile: loadedProfile() }) ?? 'pull');
  }

  // --- Incoming MIDI (bidirectional): the panel follows the synth ---
  // Built from the loaded device profile by compiling each parameter and keeping the bytes that do
  // not move — see utils/inboundParameterIndex.js. It replaces a hand-emitted map that covered 39
  // of the GAIA's 793 parameters and named 12 the profile no longer has, so turning a knob on the
  // instrument moved the matching control for 39 of them and silently did nothing for the rest.
  let inboundIndex = $state(null);
  // The profile's index with its NRPN table, and the reader that remembers an NRPN's selection
  // until its value arrives (utils/inboundNrpn.js). Not $state: read per message, never drawn.
  let inboundEntry = null;
  let nrpnReader = null;
  let nrpnReaderFor = '';

  // Until the profile source arrives (it is fetched over the bridge, asynchronously) fall back to
  // the generated map, so inbound never goes backwards from where it was. Both are the same shape
  // of answer; the index is the one that covers the whole instrument.
  const FALLBACK_CC = Object.fromEntries(Object.entries(deviceRuntime.ccIn ?? {}).map(([cc, id]) => [Number(cc), id]));
  const FALLBACK_SYSEX = { ...(deviceRuntime.sysexIn ?? {}) };

  let paramControlMap = {};  // parameterId -> controlId, rebuilt from the loaded panel's bindings
  let paramPortMap = {};     // parameterId -> binding port (value | brightness | backlight | text | …)
  let paramRows = {};        // parameterId -> Value.rows (choice controls), for numeric -> id mapping
  let midiControlBindings = [];  // [controlId, binding] for raw MIDI bindings — no parameter to key on
  let nrpnState = EMPTY_NRPN_STATE;  // an NRPN is four CCs, so reading one needs memory

  // The generated GAIA panel binds scoped ids ('tone1.filter.cutoff'); the slim demo panel binds
  // Tone 1 flat ('filter.cutoff'). Try the id the profile gave, then the flat form, so a panel
  // written either way binds — 'tone2/3.*' simply find no control in a flat panel and are ignored.
  const flatId = (id) => String(id).replace(/^tone1\./, '');
  function panelKeyFor(parameterId) {
    if (paramControlMap[parameterId]) return parameterId;
    const flat = flatId(parameterId);
    return paramControlMap[flat] ? flat : null;
  }

  // Coalesce high-rate incoming CC to ONE DOM update per animation frame. The GAIA streams
  // CC 102/103/104 on every knob tick (hundreds/sec); applying each immediately floods
  // re-renders and makes the slider trail the knob. We keep only the latest value per control.
  let pendingIncoming = null;   // { [controlId]: { [port]: latestValue } }
  let incomingRaf = 0;

  function rebuildParamControlMap(controls) {
    const map = {};
    const rows = {};
    const ports = {};
    const raw = [];
    for (const c of flatControls(controls ?? [])) {
      const id = c?._children?.Core?.id;
      if (!id) continue;
      const valueRows = c?._children?.Value?.rows;
      for (const b of c?._children?.DeviceBindings?.bindings ?? [])
        if (b?.kind === 'deviceParameter' && b?.parameterId) {
          map[b.parameterId] = id;
          ports[b.parameterId] = String(b.port ?? 'value');
          if (Array.isArray(valueRows) && valueRows.length) rows[b.parameterId] = valueRows;
        }
      // Raw CC bindings are keyed by control, not by parameter id — they have no parameter.
      for (const b of activeMidiControlBindings(c)) {
        if (b?.feedback?.receiveUpdates === false) continue;
        raw.push([id, b]);
      }
    }
    paramControlMap = map;
    paramPortMap = ports;
    paramRows = rows;
    midiControlBindings = raw;
  }

  // --- Host parameter sync (M2): panel control <-> DAW automation parameter (two-way) ---
  // controlByParam: parameterId -> { controlId, leaf }. Built from the panel's baked
  // exportParameters (the same list the C++ APVTS is built from), matched to controls by name.
  let controlByParam = {};
  let lastParamValue = {};   // parameterId -> last value seen (dedup, both directions, no loop)
  let paramSyncReady = false; // skip emitting the initial seed (would clobber restored automation)
  const hostSeeds = createHostSeedTracker();  // first host value per parameter moves, never sends

  function rebuildHostParamMaps(p) {
    controlByParam = {};
    lastParamValue = {};
    paramSyncReady = false;
    hostSeeds.reset();
    const idByName = {};
    const controlsById = {};
    for (const c of flatControls(p?.controls ?? [])) {
      const core = c?._children?.Core;
      if (core?.id) { controlsById[core.id] = c; idByName[core.id] = core.id; }
      if (core?.name) idByName[core.name] = core.id;
    }
    for (const param of p?.exportParameters ?? []) {
      const controlId = idByName[param.controlName] ?? idByName[String(param.id).split('.')[0]];
      if (!controlId) continue;
      const leaf = hostParameterLeaf(param, controlsById[controlId]);
      if (leaf === null) continue;
      // A parameter that drives a field on the component's OWN section (an Arp's rate, a joystick's
      // x) says so, and goes through sectionValues rather than customValues. Without this it
      // reached the host, automated, saved with the session — and moved nothing.
      const sectionField = param.section && param.field
        ? { section: String(param.section), field: String(param.field) }
        : null;
      const bindings = (controlsById[controlId]?._children?.DeviceBindings?.bindings ?? [])
        .filter((b) => b?.kind === 'deviceParameter' && b?.parameterId);
      // Store-by-name selectors carry a fixed choice list; keep the param so the
      // choice name ↔ host index mapping stays stable across cascading changes.
      const choiceParam = choiceParameterForControl(param, controlsById[controlId]);
      const behavior = controlsById[controlId]?._children?.Behavior;
      const channel = !sectionField && isValueChannel(controlsById[controlId], leaf);
      controlByParam[param.id] = { controlId, leaf, channel, bindings, choiceParam, sectionField,
        valueKind: String(param?.valueKind ?? (behavior?.valueType === 'bool' ? 'bool' : 'float')) };
    }
  }

  // DAW automation moved a parameter -> move the on-screen control AND drive the synth. We route
  // through the surface's patchSession (the same path a user drag uses) so the device binding
  // actually sends MIDI on playback. The lastParamValue guard stops this from echoing back into a
  // recorded value (set BEFORE the patch, so the session watcher sees no change to re-emit).
  function applyParamSync(parameterId, value, fromHost = true) {
    const v = Number(value);
    // A spare parameter (ce.daw.assign) stands for whichever control a script put on it.
    if (/^spare\d+$/.test(String(parameterId)) && Number.isFinite(v)) {
      const seed = hostSeeds.isSeed(parameterId);
      if (lastParamValue[parameterId] === v) return;
      lastParamValue[parameterId] = v;
      if (seed || fromHost) dawSpareMoved(Number(String(parameterId).slice(5)), v, seed ? 'load' : 'host');
      return;
    }
    const m = controlByParam[parameterId];
    if (!m || !Number.isFinite(v)) return;
    // Marked before the duplicate check: a saved value equal to what the control already shows is
    // still this parameter's seed, and leaving it unmarked would swallow the first real automation.
    const seed = hostSeeds.isSeed(parameterId);
    if (lastParamValue[parameterId] === v) return;
    lastParamValue[parameterId] = v;
    // origin(): the scripts hear this move as the project's (the seed) or the DAW's, not a hand's.
    if (seed || fromHost) noteHostValue(m.controlId, seed ? 'load' : 'host');
    // Store-by-name selector: the host index maps back to a choice name to write.
    const writeValue = m.choiceParam ? choiceValueAt(m.choiceParam, v) : v;
    // 1. Move the on-screen control (silent — no echo back into the recorded value). Three
    //    destinations, one per export door: a field on the component's own section, a
    //    CustomComponent value channel, or the plain Behavior value.
    const patch = hostValuePatch(m, v, writeValue, get(panelPreviewSessions)?.[m.controlId]);
    updatePanelPreviewSession(m.controlId, patch);
    if (!seed && fromHost) raiseAutomationIn(parameterId, writeValue);
    // The first value after the panel loads is the saved or current state, pushed so the controls
    // show it. It is not an instruction to the synth: sending it is what used to push a reopened
    // project at the hardware on window open, whatever the restore policy said. The processor's
    // restore decision is the only thing that sends a saved patch.
    if (seed) return;
    // 2. Send the bound device parameter(s) to the synth — the same call a user drag makes, so
    //    automation playback drives the hardware. 'continuous' = rate-limited stream.
    for (const b of m.bindings ?? []) {
      commitDeviceParameter({
        requestId: `automation_${parameterId}_${Date.now()}`,
        deviceRole: b.deviceRole || deviceRole,
        parameterId: b.parameterId,
        value: writeValue,
        interactionPhase: 'continuous',
        dryRun: false,
      });
    }
  }

  // The user moved a control -> tell C++ to drive the matching host parameter (records automation),
  // with a drag held as one DAW gesture (utils/playerParamEvents.js says why).
  const openGestures = new Set();
  function emitChangedParams(sessions, backend) {
    const events = paramEvents(sessions, controlByParam, {
      lastParamValue, openGestures, ready: paramSyncReady,
      valueOf: (session, { leaf, choiceParam, sectionField, channel }) => controlParamValue(session, leaf, choiceParam, sectionField, channel),
    });
    for (const [name, payload] of events) backend.emitEvent(name, payload);
    paramSyncReady = true;  // first pass only seeds lastParamValue, never emits
  }

  function flushIncoming() {
    incomingRaf = 0;
    const pend = pendingIncoming;
    pendingIncoming = null;
    if (!pend) return;
    const patches = [];
    const sessions = get(panelPreviewSessions) ?? {};
    const controls = new Map(flatControls(panel?.controls ?? []).map((c) => [c?._children?.Core?.id, c]));
    for (const { controlId, port, value } of incomingFeedbackEntries(pend)) {
      // Move the on-screen control WITHOUT re-emitting a send (updatePanelPreviewSession
      // directly, not patchControlSession) so we don't fight the synth / create a loop.
      // incomingFeedbackPatch says what each port moves: a value, a display, a page.
      const patch = incomingFeedbackPatch(port, value, { control: controls.get(controlId), session: sessions[controlId] });
      if (patch) patches.push({ controlId, patch });
    }
    updatePanelPreviewSessions(patches);
  }

  // Queue a decoded device value for the next frame (shared by the CC and SysEx decoders).
  // For choice controls (radio/combobox) the device sends a NUMERIC value, but the control keys
  // on the row's id — so map number -> row.internalValue here; sliders keep the numeric value.
  function queueControlValue(rawParameterId, value) {
    const parameterId = panelKeyFor(rawParameterId);
    if (!parameterId) return;
    const controlId = paramControlMap[parameterId];
    const rows = paramRows[parameterId];
    let v;
    if (rows && rows.length) {
      const row = rows.find((r) => Number(r.sendValue) === Number(value))
        ?? rows.find((r) => String(r.receiveValue) === String(value));
      if (!row) return;                       // unknown choice value -> ignore
      v = row.internalValue ?? row.id;
    } else {
      if (!Number.isFinite(value)) return;    // sliders: numeric only
      v = value;
    }
    queueSessionValue(controlId, paramPortMap[parameterId] ?? 'value', v);
  }

  // The same queue, addressed by control instead of by parameter — what a raw CC binding needs,
  // since it has no parameter id to go through.
  function queueSessionValue(controlId, port, value) {
    if (!controlId) return;
    pendingIncoming = queueIncomingFeedback(pendingIncoming, controlId, port, value);
    if (!incomingRaf) incomingRaf = requestAnimationFrame(flushIncoming);
  }

  // Incoming channel MIDI (GAIA knob with Tx Edit Data OFF -> CC 102/103/104).
  function applyIncomingMidi(payload) {
    if (!payload?.hex) return;
    // Raw bindings first, and BEFORE the messageType gate: C++ labels a message "cc" only for 0xB0
    // and "midi"/"raw" for everything else, so aftertouch, velocity, poly pressure and bend all
    // arrive unlabelled. Gating them out here is what would make those binding kinds dead.
    applyMidiControlBindings(payload.hex);
    if (payload.messageType !== 'cc') return;
    if (inboundIndex) { applyDecoded(payload.hex); return; }
    const b = String(payload.hex).trim().split(/\s+/).map((h) => parseInt(h, 16));
    if (b.length < 3 || (b[0] & 0xf0) !== 0xb0) return;  // CC status nibble 0xB
    const parameterId = FALLBACK_CC[b[1]];
    if (parameterId) queueControlValue(parameterId, b[2]);
  }

  // Incoming Roland DT1 SysEx (GAIA Tx Edit Data ON, or an RQ1 reply):
  // F0 41 <dev> 00 00 41 12 <a0 a1 a2 a3> <data...> <checksum> F7
  function applyIncomingSysex(payload) {
    if (!payload || !payload.hex) return;
    if (inboundIndex) { applyDecoded(payload.hex); return; }
    const b = String(payload.hex).trim().split(/\s+/).map((h) => parseInt(h, 16));
    if (b.length < 14 || b[0] !== 0xF0 || b[1] !== 0x41 || b[6] !== 0x12) return;  // Roland DT1
    if (b[3] !== 0x00 || b[4] !== 0x00 || b[5] !== 0x41) return;                   // model 00 00 41
    const addr = b.slice(7, 11).map((x) => x.toString(16).padStart(2, '0').toUpperCase()).join(' ');
    const parameterId = FALLBACK_SYSEX[addr];
    if (parameterId) queueControlValue(parameterId, b[11]);  // 1-byte value (cutoff/resonance 0-127)
  }

  // Both paths, once the index is up: it recognises the message and decodes the value with the
  // parameter's own encoder, which is what makes a nibbled parameter read as its whole value rather
  // than as its top nibble. An unknown or ambiguous message returns null and is ignored. The role's
  // variables go with it: two parameters on one controller (the JP-08's Upper and Lower parts) are
  // told apart by channel, and the channels are this session's, not the profile's defaults.
  //
  // What arrived last for each parameter, so the fine half of a 14-bit CC pair can be put together
  // with the coarse half the instrument sent just before it.
  const inboundValues = {};
  function applyDecoded(hex) {
    const variables = get(deviceRoleMappings)?.[deviceRole]?.variables ?? {};
    const hit = inboundEntry && nrpnReader
      ? decodeInboundWithNrpn(inboundEntry, nrpnReader, hex, inboundValues, variables)
      : decodeInbound(inboundIndex, hex, inboundValues, variables);
    if (!hit) return;
    inboundValues[hit.parameterId] = hit.value;
    queueControlValue(hit.parameterId, hit.value);
  }

  // Raw MIDI bindings, which run alongside the index rather than instead of it: a controller the
  // profile does not describe drives its control by message, and a CC the profile DOES describe can
  // legitimately do both — one panel binding it by name, another by number. matchesMidiControl does
  // the kind check, so aftertouch, velocity, poly pressure and bend all land here too.
  function applyMidiControlBindings(hex) {
    // The assembler runs unconditionally so its per-channel selections track the stream even while
    // no panel is loaded; an NRPN whose 99/98 arrived first still resolves when the 6 lands.
    const assembly = applyNrpnEvents(nrpnState, expressionEventsFromHex(hex));
    nrpnState = assembly.state;
    if (!midiControlBindings.length) return;
    for (const event of [...assembly.passthrough, ...assembly.assembled]) {
      for (const [controlId, binding] of midiControlBindings) {
        if (matchesMidiControl(binding, event)) {
          queueSessionValue(controlId, binding.port, midiControlValue(binding, event));
        }
      }
    }
  }

  // --- SysEx read-back (RQ1): ask the synth for the current value of each bound parameter.
  // The DT1 replies flow back through applyIncomingSysex and update the panel. Pure SysEx,
  // works for every param (incl. SysEx-only ones) regardless of whether the knob sends CC.
  function rolandChecksum(bytes) {
    let sum = 0;
    for (const v of bytes) sum = (sum + v) & 0x7f;
    return (128 - sum) & 0x7f;
  }
  // What to ask for, and how many bytes each answer is. The size mattered and was wrong: this asked
  // for one byte for every parameter, which is right for a u7 and short for every nibbled and
  // 14-bit one — the instrument would have answered with a message longer than the request implied.
  function readTargets() {
    if (inboundIndex) return inboundReadTargets(inboundIndex);
    return Object.entries(FALLBACK_SYSEX).map(([address, parameterId]) => ({ parameterId, address, valueLength: 1 }));
  }

  function syncFromSynth() {
    if (!hasBridge) return;
    for (const target of readTargets()) {
      if (!panelKeyFor(target.parameterId)) continue;    // only request params present on this panel
      const addrBytes = target.address.split(/\s+/).map((h) => parseInt(h, 16));
      const size = [0x00, 0x00, 0x00, target.valueLength & 0x7f];
      const body = [0xF0, 0x41, 0x7F, 0x00, 0x00, 0x41, 0x11, ...addrBytes, ...size,
        rolandChecksum([...addrBytes, ...size]), 0xF7];
      const message = body.map((v) => v.toString(16).padStart(2, '0').toUpperCase()).join(' ');
      triggerRawMidiAction({ deviceRole, actionId: `rq1_${target.parameterId}`, message, dryRun: false });
    }
  }

  // --- Startup read: what the synth is told when the port opens (utils/playerStartup.js) ---
  let synthSyncTimer = 0;
  let startupReadPort = null;   // the port the startup read already ran for — once per port
  let portOpen = $state(null);  // the open hardware output's id, or null

  function loadedProfile() {
    try { return JSON.parse($profileSources?.[profileId]?.source ?? 'null'); } catch { return null; }
  }

  function runStartupRead(plan) {
    if (!hasBridge || !plan) return;
    if (plan === 'pull') {
      // The profile's startup chain: identity, then every block of the current patch. Replies land
      // through the same parsed-dump path as a manual read and move the controls.
      startDeviceSync({ deviceRole, profileId, syncDirection: 'pull', dryRun: false });
      return;
    }
    // Identity alone changes nothing on the synth. It is what makes the role ready, which is what
    // the processor waits for before it will restore the project or ask about it.
    startDeviceSync({ deviceRole, profileId, request: 'identityRequest', dryRun: false });
    if (plan === 'legacy') syncFromSynth();
  }

  // Once per opened port, after a moment for the port to settle, and only when the plan is known:
  // a new instance needs the profile to know which read to run. Re-pairing the input on the same
  // port (the input list arriving late) must not read again.
  $effect(() => {
    const port = portOpen;
    const plan = startupReadPlan({ restored: sessionRestored, profile: loadedProfile() });
    if (!port || !plan || startupReadPort === port) return;
    startupReadPort = port;
    if (synthSyncTimer) clearTimeout(synthSyncTimer);
    synthSyncTimer = setTimeout(() => {
      synthSyncTimer = 0;
      runStartupRead(startupReadPlan({ restored: sessionRestored, profile: loadedProfile() }) ?? plan);
    }, 600);
  });

  function pairedInput(dest) {
    if (dest.type !== 'hardwareOutput') return null;
    const inputs = inPorts.filter((p) => p.type === 'hardwareInput');
    const similar = (p) => p.name && dest.name && (p.name.includes(dest.name) || dest.name.includes(p.name));
    // Plugin hosts supply display names only. Preserve their existing matching order.
    if (!dest.portIdentity) return inputs.find((p) => p.name === dest.name) ?? inputs.find(similar);

    // Standalone clients can publish identical display names. Never open a different
    // client's input or guess between equally good candidates. WinMM client names
    // can be empty, in which case only port and display names distinguish inputs.
    const candidates = inputs.filter((p) => p.portIdentity && p.portDevice === dest.portDevice);
    let matches = candidates.filter((p) => p.portIdentity === dest.portIdentity);
    if (!matches.length) matches = candidates.filter((p) => p.name === dest.name);
    if (!matches.length) matches = candidates.filter(similar);
    return matches.length === 1 ? matches[0] : null;
  }

  function mapRole({ refreshInputs = false, retry = false } = {}) {
    const dest = ports.find((p) => p.id === selectedOut)
      ?? { type: 'previewOnly', id: 'previewOnly', name: 'Preview Only' };
    const input = pairedInput(dest) ?? { type: 'none', id: 'none', name: 'No MIDI Input' };
    // The standalone lists both directions after every device notification.
    // Compare against the accepted mapping, so a failed open can still retry.
    if (refreshInputs && dest.portIdentity) {
      const active = currentSession?.[deviceRole];
      const samePort = (a, b) => a?.type === b.type && a.id === b.id && a.portIdentity === b.portIdentity;
      if (active?.profileId === profileId && samePort(active.midiDestination, dest)
          && samePort(active.midiInput, input)) {
        failedInput = pendingInput = null;
        return;
      }
      if (samePort(pendingInput?.input, input) || (!retry && samePort(failedInput?.input, input))) return;
      pendingInput = { input, requestId: 'player-input-' + (++outputRequest) };
    } else {
      failedInput = pendingInput = null;
    }
    if (dest.portIdentity && !refreshInputs) {
      pendingOutput = { port: dest, input, requestId: 'player-output-' + (++outputRequest) };
    }
    // Standalone saves accepted mappings natively. Writing the editor settings
    // here also echoes the request back to the driver, which may be exclusive.
    mapDeviceRole(deviceRole, profileId, {
      requestId: pendingOutput?.requestId ?? pendingInput?.requestId,
      midiDestination: dest, midiInput: input, persist: !window.__CE_PLAYER_SESSION__?.outputs,
    });
    // Load this profile's parameter list so resolveParameterSend recognizes the bound params.
    if (profileId) listProfileParameters({ profileId, deviceRole });
    // The startup read runs once the port is open — see the effect above.
    if (!pendingOutput) portOpen = dest.type === 'hardwareOutput' ? dest.id : null;
  }
  function selectPort(id) {
    selectedOut = id;
    mapRole();
  }

  function changeOutput(id) {
    if (!waitingForOutput || pendingOutput || !availableOutputs.some((p) => p.id === id)) return;
    mappingAdopted = true;
    selectPort(id);
  }

  function stillListed(port) {
    return availableOutputs.some((p) => p.id === port.id && p.portIdentity === port.portIdentity);
  }

  function outputMapped(reply) {
    if (pendingInput && reply?.requestId === pendingInput.requestId) {
      failedInput = reply.ok ? null : { input: pendingInput.input, error: reply.error || 'Could not update MIDI input' };
      pendingInput = null;
      return;
    }
    // Preview and input refresh replies can arrive while an output is opening.
    if (!pendingOutput || reply?.requestId !== pendingOutput.requestId) return;
    const { port, input } = pendingOutput;
    pendingOutput = null;
    if (!reply.ok) {
      mappingAdopted = false;
      selectedOut = 'previewOnly';
      portOpen = null;
      failedOutput = port;
      waitingForOutput = port.name + ' — ' + (reply.error || 'Could not open MIDI output');
      return;
    }
    liveOutput = port;
    failedOutput = null;
    waitingForOutput = '';
    if (!stillListed(port)) { outputsChanged(ports); return; }
    portOpen = selectedOut;
    // The input list might have arrived during the open.
    const paired = pairedInput(port);
    if ((paired?.id ?? 'none') !== input.id || paired?.portIdentity !== input.portIdentity)
      mapRole({ refreshInputs: true });
  }

  function outputsChanged(list) {
    if (Array.isArray(list) && list.length) ports = list;
    if (failedOutput && !pendingOutput && !stillListed(failedOutput)) {
      liveOutput ??= failedOutput;
      failedOutput = null;
    }
    // A handle can be reused by an unrelated device. Release both directions
    // before the input-list callback can re-pair using that stale handle.
    if (liveOutput && mappingAdopted && !pendingOutput && !stillListed(liveOutput)) {
      if (synthSyncTimer) clearTimeout(synthSyncTimer);
      synthSyncTimer = 0;
      startupReadPort = null;
      mappingAdopted = false;
      selectedOut = 'previewOnly';
      mapRole();
    }
    maybeAdoptMapping(currentSession);
    autoConnect();
  }

  // Adopt a hardware port the processor restored from plugin state: reflect it in the dropdown and
  // load its profile params, WITHOUT calling mapRole (which would re-send the mapping and, with a
  // stale default, clobber it). Retried as the session and the port list arrive (either order).
  function maybeAdoptMapping(session) {
    if (mappingAdopted || failedOutput || liveOutput || !hasBridge) return;
    const own = session?.[deviceRole];
    const m = own ?? session?.[DEFAULT_DEVICE_ROLE];
    const dest = m?.midiDestination;
    if (dest?.type === 'hardwareOutput' && dest.id && ports.some((p) => p.id === dest.id)) {
      mappingAdopted = true;
      selectedOut = dest.id;
      // A project saved before the Player used the panel's own role holds the port under mainSynth.
      // Keep the port, and map it under the role the panel binds so edits and the restore reach it.
      if (!own) { mapRole(); return; }
      if (m.profileId) profileId = m.profileId;
      if (profileId) listProfileParameters({ profileId, deviceRole });
      portOpen = dest.id;
    }
  }

  // Auto-connect: if nothing was restored, pick the hardware port that matches this panel's synth
  // (SH-01 / GAIA / Roland), or the only REAL hardware port. Windows' built-in GS Wavetable / GM
  // synths are ignored so they don't count as "another device". Removes the manual MIDI-out step.
  function autoConnect() {
    if (!panel || mappingAdopted || failedOutput || !hasBridge) return;
    // Real hardware outputs only (ignore Windows' built-in GM/GS synths).
    const hw = availableOutputs;
    // Standalone remembers a successful mapping. Live handles can be reassigned
    // between launches, so wait for a unique match on all three native names.
    const saved = liveOutput
      ? { profileId, identity: liveOutput.portIdentity, name: liveOutput.name }
      : window.__CE_PLAYER_SESSION__?.outputs?.[deviceRole];
    let match;
    if (saved?.profileId === profileId && saved.identity) {
      const matches = hw.filter((p) => p.portIdentity === saved.identity);
      if (matches.length !== 1) {
        waitingForOutput = matches.length ? 'Multiple MIDI outputs match ' + saved.name : 'Waiting for MIDI output ' + saved.name;
        return;
      }
      match = matches[0];
    } else {
      match = hw.find((p) => /SH-?01|GAIA|Roland/i.test(p.name ?? '')) ?? hw[0];
    }
    if (!match) return;
    waitingForOutput = '';
    mappingAdopted = true;
    selectPort(match.id);          // opens the port + loads params + RQ1 sync
  }

  // Accepts a panel object, a JSON string, or a saved .conspire document.
  function loadPanelDocument(input, filePath = null, waitForParamSync = false) {
    if (input == null) return null;
    // The rendered looks the export baked (utils/renderedLook.js): drawn from these, no WebGL needed.
    try {
      const raw = typeof input === 'string' ? JSON.parse(input) : input;
      loadBakedRenderedLooks(raw?.renderedLookImages);
      freeExport = raw?.exportEdition?.edition === 'free';
    } catch { /* not JSON: deserializePanel reports it */ }
    let next = null;
    if (typeof input === 'string') {
      next = deserializePanel(input, filePath, null);
    } else if (typeof input === 'object') {
      // Round-trip through deserialize to merge defaults/normalize.
      next = deserializePanel(JSON.stringify(input), input.filePath ?? filePath, input.name ?? null);
    }
    if (!next) return null;
    // The imported fonts the author's panel carries (utils/documentFonts.js): the only ones the
    // player has. Registered before the controls draw, so text lands in its face, not a fallback.
    registerDocumentFonts(next.fonts);
    // Moving patterns step 30 times a second where the author exported it so (Export tab).
    patternFrameCap.set(frameCapFor(next.exportSettings));
    // The same for the icons it uses (utils/documentIcons.js): the player has no icon library.
    setDocumentIcons(next.icons);
    // A queued frame or partial NRPN belongs to the document that received it. Panel ids and
    // control ids are commonly reused across generated exports, so letting either cross a reload
    // can apply the previous synth's final message to the new panel.
    if (incomingRaf) cancelAnimationFrame(incomingRaf);
    incomingRaf = 0;
    pendingIncoming = null;
    nrpnState = EMPTY_NRPN_STATE;
    // Player is a runtime: make bound controls SEND (not dry-run). Safe — the engine still
    // only transmits when the role's output is a real hardware port (else it's a no-op).
    sendFromBoundControls(next.controls);
    ({ deviceRole, profileId } = playerDeviceTarget(next));
    if (typeof window !== 'undefined' && window.__CE_PLAYER_SESSION__?.restored) sessionRestored = true;
    // Start (or restart) the panel script runtime for this panel — the SAME Lua/JS runtime the editor
    // preview uses, now driving the shipped plugin. Close the previous panel while the old host still
    // points at it, then install and index the new document before seeding its sessions. The session
    // subscriber runs synchronously, so publishing sooner would send through stale host maps.
    setPreviewModeEnabled(false);
    panel = next;
    const generation = ++panelLoadGeneration;
    settling = true;
    waitingForParams = waitForParamSync;
    waitingForScripts = true;
    // A stuck handler or missing host reply must not hide the controls indefinitely.
    clearTimeout(startupTimer);
    startupTimer = setTimeout(() => {
      if (generation !== panelLoadGeneration || (!waitingForParams && !waitingForScripts)) return;
      const pending = [waitingForParams && 'parameter sync', waitingForScripts && 'startup scripts'];
      console.warn('[Player] Showing panel after 3s waiting for ' + pending.filter(Boolean).join(' and '));
      waitingForParams = waitingForScripts = false;
    }, 3000);
    // ce.storage: the plug-in instance's own stores, when there is an instance (the CONspire Player
    // app has none, and the page then keeps its own). Each write goes back to it as it happens. Made
    // once per session the processor hands over: the copy it sent is stale after the first write,
    // and a reload of the panel within the session keeps what was written since.
    const session = typeof window !== 'undefined' ? window.__CE_PLAYER_SESSION__ : null;
    const backendForStorage = hostBackend();
    if (session !== instanceStorageSession) {
      instanceStorageSession = session;
      instanceStorage = session?.storage && backendForStorage
        ? createInstanceStorage(session.storage, (change) => backendForStorage.emitEvent('scriptSetting', change))
        : null;
      // The DAW-state hooks, window open (panelRuntime.js, setDawStateSink): the scripts start from
      // what the instance last saved, and what they would save now goes back to it, so the project
      // saves the state of the scripts that are running. Only a plug-in instance has a dawState to
      // give; the CONspire Player app has none and raises neither hook, as before.
      const instanceHasState = Boolean(session && backendForStorage && Object.hasOwn(session, 'dawState'));
      setDawStateSink(instanceHasState ? (store) => backendForStorage.emitEvent('scriptDawState', { state: store }) : null);
      setDawRestoreForNextStart(instanceHasState ? session.dawState : null);
    }
    const storage = instanceStorage;
    setRuntimeHost(createPlayerHost(
      () => panel,
      // The player keeps its document in $state.raw so native objects remain cloneable. A script
      // changing text, colour or visibility mutates that raw tree; replace the shallow panel shell
      // to tell Svelte and PanelPreviewSurface that the document changed.
      { onDocumentWrite: () => { panel = { ...panel }; }, storage },
    ));
    rebuildParamControlMap(panel.controls ?? []);
    rebuildHostParamMaps(panel);
    // The off→on edge seeds sessions and then fires onPanelLoad/onPanelBuild/onPanelReady.
    const restarting = setPreviewModeEnabled(true);
    // Startup scripts and the host snapshot can finish in either order. Keep the surface
    // mounted for layout, and ignore a previous document finishing after a reload.
    const started = () => {
      if (generation === panelLoadGeneration) waitingForScripts = false;
    };
    const requestValues = () => {
      if (generation !== panelLoadGeneration) return;
      Promise.resolve(previewStartup()).then(started, started);
      if (hasBridge && hostBackend()) hostBackend().emitEvent('requestParamSync', {});
    };
    // A reload may defer both seeding and startup until the previous panel closes.
    if (restarting) restarting.then(requestValues, requestValues);
    else requestValues();
    if (panel?.bgImageEnabled && panel?.bgImage) loadFile(panel.bgImage);
    if (panel?.bgTextureEnabled && panel?.bgTexture) loadFile(panel.bgTexture);
    // Do NOT map to the default (previewOnly) on load — that would overwrite a port restored from
    // plugin state. maybeAdoptMapping() picks up a restored hardware port; first-time use sets it
    // when the user chooses a port from the dropdown.
    if (hasBridge) { maybeAdoptMapping(currentSession); autoConnect(); }
    return panel;
  }

  // Preset-sourced listboxes: rebuild their `_presetRows` whenever the profile source or a preset
  // scan arrives. The panel is $state.raw, so the injector returns a NEW panel only when rows really
  // changed (deep-equal rows are skipped) — replacing it wholesale is the Player's update model.
  $effect(() => {
    if (hasBridge && profileId) requestProfileSource(profileId);
  });
  $effect(() => {
    const source = $profileSources?.[profileId]?.source;
    const scan = $latestPresetListScan;
    if (!panel || !source) return;
    let profile = null;
    try { profile = JSON.parse(source); } catch { return; }
    const result = injectPresetRowsIntoPanel(panel, profile, scan);
    if (result.updated && result.panel !== panel) panel = result.panel;
  });

  // The inbound index for this profile, from the shared cache — built once per profile because it
  // compiles every parameter six times, about 65ms for the GAIA's 882, which would be absurd on a
  // CC stream (a matched message costs a few microseconds, an unrecognised one less). The MIDI
  // tab reads the same cache, so the two cannot disagree about what a message means. Deliberately
  // independent of `panel`: the index describes the instrument, not the layout.
  $effect(() => {
    const entry = inboundIndexFor(profileId, $profileSources?.[profileId]?.source);
    // A fresh reader for another profile, role or input: a selection made on one says nothing
    // about the next.
    const mapping = $deviceRoleMappings?.[deviceRole];
    const owner = JSON.stringify([deviceRole, mapping?.midiInput?.id ?? '', mapping?.variables ?? {}]);
    if (entry !== inboundEntry || owner !== nrpnReaderFor) {
      nrpnReader = entry?.nrpn ? createNrpnReader(entry.nrpn) : null;
      nrpnReaderFor = owner;
    }
    inboundEntry = entry ?? null;
    inboundIndex = entry?.index ?? null;
  });

  // Fit the panel inside the viewport (whole panel visible), capped at 1x.
  let vw = $state(typeof window !== 'undefined' ? window.innerWidth : 800);
  let vh = $state(typeof window !== 'undefined' ? window.innerHeight : 600);
  let scale = $derived(
    panel && panel.width > 0 && panel.height > 0
      ? Math.min(1, (vw - 32) / panel.width, (vh - 32) / panel.height)
      : 1
  );

  let bgLayers = $derived(panel
    ? {
        solid: buildSolidStyle(panel),
        gradient: buildGradientStyle(panel),
        image: buildLayerStyle(panel, 'Image', panel?.bgImage ? $fileCache[panel.bgImage] : null),
        texture: buildLayerStyle(panel, 'Texture', panel?.bgTexture ? $fileCache[panel.bgTexture] : null),
      }
    : {});

  onMount(() => {
    initPanelRuntime();   // start the panel script runtime (Lua/JS) so the loaded panel's scripts run
    setInteractionPreviewPanelProvider(() => panel);
    // Expose a loader the host can call directly (and for browser testing).
    const loadPanel = (doc, filePath) => loadPanelDocument(doc, filePath);
    window.__CE_LOAD_PANEL__ = loadPanel;

    // Native player host (B3): announce readiness, then receive the panel via "loadPanel".
    const backend = hostBackend();
    hasBridge = !!backend;
    let loadToken = null;
    let portsUnsub = null;
    let inputsUnsub = null;
    let inMsgUnsub = null;
    let mappingUnsub = null;
    let sysexUnsub = null;
    let sessionsUnsub = null;
    let paramSyncToken = null;
    let dawInfoToken = null;
    let dawProgramToken = null;
    let deviceUnsub = null;
    let restoreToken = null;
    let sessionToken = null;
    let dawRestoreToken = null;
    let hostWindowToken = null;
    let stopHostKeys = null;
    if (backend) {
      initDeviceProfileBridge();   // register device event listeners (incl. the port-list reply)
      listDeviceProfiles();        // populate the profile list — resolveParameterSend gates on it
      listMidiDestinations();      // ask C++ for available MIDI outputs -> fills midiDestinations
      listMidiInputs();            // ask C++ for available MIDI inputs -> fills midiInputs (bidirectional)
      getDeviceSessionState();     // fetch any port restored from plugin state (project reload)
      // Adopt a restored hardware port as soon as both the session state and the port list exist.
      deviceUnsub = deviceSessionState.subscribe((s) => { currentSession = s ?? {}; maybeAdoptMapping(currentSession); autoConnect(); });
      portsUnsub = midiDestinations.subscribe(outputsChanged);
      inputsUnsub = midiInputs.subscribe((d) => {
        if (Array.isArray(d) && d.length) inPorts = d;
        // Auto-connect may have mapped the OUTPUT before this input list arrived, leaving no input
        // paired (so the synth's knob couldn't move the panel). Re-pair now that inputs exist.
        if (mappingAdopted && !pendingOutput && ports.some((p) => p.id === selectedOut && p.type === 'hardwareOutput')) {
          mapRole({ refreshInputs: true });
        }
      });
      mappingUnsub = onDeviceRoleMappingSet(outputMapped);
      inMsgUnsub = onMidiInputMessage(applyIncomingMidi);   // panel follows synth: incoming CC -> control
      sysexUnsub = onSysexInputMessage(applyIncomingSysex); // panel follows synth: incoming DT1 SysEx -> control
      // Host parameter <-> control (M2 two-way): user moves a control -> emitChangedParams records
      // automation; DAW automation -> applyParamSync moves the control.
      sessionsUnsub = panelPreviewSessions.subscribe((sessions) => emitChangedParams(sessions, backend));
      paramSyncToken = backend.addEventListener('paramSync', (p) => {
        if (p?.complete) waitingForParams = false;
        else applyParamSync(p?.id, p?.value, p?.host !== false);
      });
      // ce.daw, window open: the processor's picture of the DAW, and the scripts' changes back to it.
      dawInfoToken = backend.addEventListener('dawInfo', (info) => setDawInfo(info));
      dawProgramToken = backend.addEventListener('dawProgram', (program) => raiseDawProgramIn(program));
      setDawCommandSink((command) => backend.emitEvent('dawCommand', command));
      setDawParamSink((id, value) => backend.emitEvent('paramChanged', { id, value }));
      loadToken = backend.addEventListener('loadPanel', (payload) => {
        loadPanelDocument(payload?.panel ?? payload?.json ?? payload, null, payload?.waitForParamSync === true);
      });
      // Total Recall S2. The processor decides whether and when to ask; this is only where the
      // question goes. It arrives at most once per project load, and only with a device ready.
      restoreToken = backend.addEventListener('restorePrompt', (payload) => {
        restorePromptDevice = String(payload?.deviceName ?? 'the connected device');
      });
      // A host that restores state into an open window: from here on this is a saved project, and
      // a read that has not started yet must not run over it.
      // Whether the host's window is showing ours (stores/hostWindow.js): a plug-in's page is not
      // told by the browser, so PlayerHost looks and says.
      hostWindowToken = backend.addEventListener('hostWindow', (payload) => hostWindowShown.set(payload?.shown !== false));
      // A project restored while the window is open: the page's scripts hear it as the window-shut
      // engines do (the processor sends the store after its own engines have had it).
      dawRestoreToken = backend.addEventListener('scriptDawRestore', (payload) => {
        if (payload?.storage) instanceStorage?.restore(payload.storage);
        const state = payload?.dawState ?? payload?.state;
        if (state && typeof state === 'object') raiseDawRestoreState(state);
      });
      sessionToken = backend.addEventListener('sessionRestored', () => {
        sessionRestored = true;
        if (synthSyncTimer) { clearTimeout(synthSyncTimer); synthSyncTimer = 0; startupReadPort = null; }
      });
      // In a DAW, the keys the panel does not use go to the host: Space starts its transport while
      // the plug-in has focus (utils/hostKeys.js). PlayerHost says whether this window is one.
      stopHostKeys = installHostKeyForwarding({
        enabled: () => window.__CE_PLAYER_SESSION__?.hostKeys === true,
        send: (payload) => backend.emitEvent('hostKey', payload),
        // The panel's panic key stays the panel's, whatever key it is.
        pageKeeps: (event) => isPanicShortcut(event, { shortcut: panel?.panicShortcut ?? DEFAULT_PANIC_SHORTCUT }),
      });
      backend.emitEvent('playerReady', {});
    } else if (window.__CE_PANEL__ != null) {
      // Browser/dev fallback: boot from a pre-injected document.
      loadPanelDocument(window.__CE_PANEL__);
    }

    const onResize = () => { vw = window.innerWidth; vh = window.innerHeight; };
    window.addEventListener('resize', onResize);
    return () => {
      clearTimeout(startupTimer);
      window.removeEventListener('resize', onResize);
      if (incomingRaf) cancelAnimationFrame(incomingRaf);
      incomingRaf = 0;
      pendingIncoming = null;
      if (synthSyncTimer) clearTimeout(synthSyncTimer);
      synthSyncTimer = 0;
      if (window.__CE_LOAD_PANEL__ === loadPanel) delete window.__CE_LOAD_PANEL__;
      if (backend && loadToken != null) backend.removeEventListener(loadToken);
      if (backend && paramSyncToken != null) backend.removeEventListener(paramSyncToken);
      if (backend && dawInfoToken != null) backend.removeEventListener(dawInfoToken);
      if (backend && dawProgramToken != null) backend.removeEventListener(dawProgramToken);
      setDawInfo(null);
      setDawCommandSink(null);
      setDawParamSink(null);
      if (backend && restoreToken != null) backend.removeEventListener(restoreToken);
      if (backend && sessionToken != null) backend.removeEventListener(sessionToken);
      if (backend && dawRestoreToken != null) backend.removeEventListener(dawRestoreToken);
      setDawStateSink(null);
      if (backend && hostWindowToken != null) backend.removeEventListener(hostWindowToken);
      hostWindowShown.set(true);
      if (stopHostKeys) stopHostKeys();
      if (portsUnsub) portsUnsub();
      if (inputsUnsub) inputsUnsub();
      if (inMsgUnsub) inMsgUnsub();
      mappingUnsub?.();
      if (sysexUnsub) sysexUnsub();
      if (sessionsUnsub) sessionsUnsub();
      // A press the page never finished must not hold a DAW parameter in touch mode (the processor
      // ends any it still has when the window closes, too).
      for (const [name, payload] of endOpenGestures(openGestures)) backend?.emitEvent(name, payload);
      if (deviceUnsub) deviceUnsub();
      setPreviewModeEnabled(false);
      setRuntimeHost(null);
      setInteractionPreviewPanelProvider(null);
    };
  });
</script>

<div class="player-root">
  {#if failedInput}
    <div class="restore-bar output-choice">
      <span class="restore-text" role="status">{failedInput.input.name} — {failedInput.error}</span>
      <button class="restore-btn primary" disabled={!!pendingInput}
        onclick={() => mapRole({ refreshInputs: true, retry: true })}>Retry input</button>
    </div>
  {/if}
  <!-- Standalone can retry a failed open or choose another device. -->
  {#if waitingForOutput}
    <div class="restore-bar output-choice">
      <span class="restore-text" role="status">{waitingForOutput}</span>
      {#if failedOutput && stillListed(failedOutput)}
        <button class="restore-btn primary" disabled={!!pendingOutput}
          onclick={() => changeOutput(failedOutput.id)}>Retry</button>
      {/if}
      {#if availableOutputs.some((p) => p.id !== failedOutput?.id)}
        <select class="restore-btn" aria-label="Change MIDI output" disabled={!!pendingOutput}
          onchange={(event) => { changeOutput(event.currentTarget.value); event.currentTarget.selectedIndex = 0; }}>
          <option value="" disabled selected>Use another output…</option>
          {#each availableOutputs.filter((p) => p.id !== failedOutput?.id) as port}
            <option value={port.id}>{port.name}{availableOutputs.some((p) => p !== port && p.name === port.name) ? ' (' + port.id.replaceAll('\n', ' ') + ')' : ''}</option>
          {/each}
        </select>
      {/if}
    </div>
  {/if}
  {#if restorePromptDevice}
    <!-- A bar rather than a modal: the panel behind it is the thing the question is about, and a
         modal over a plugin window in a DAW is a good way to lose a take. -->
    <div class="restore-bar" role="status">
      <span class="restore-text">
        This project has a saved sound. <strong>{restorePromptDevice}</strong> is still on whatever
        patch it was left on.
      </span>
      <button class="restore-btn primary" onclick={() => answerRestore('always')}
        title="Send the project's saved sound to the synth, now and whenever this project opens.">Send saved sound</button>
      <button class="restore-btn" onclick={() => answerRestore('load')}
        title="Keep the synth's current patch and make it this project's sound.">Load from {restorePromptDevice}</button>
      <button class="restore-btn" onclick={() => answerRestore('')}>Not now</button>
      <button class="restore-btn" onclick={() => answerRestore('never')}
        title="Never send this project's sound to the synth.">Never</button>
    </div>
  {/if}
  <div class="player-viewport">
    {#if panel}
      <div class="player-stage" style:visibility={waitingForParams || waitingForScripts ? 'hidden' : null}
           style="width: {panel.width * scale}px; height: {panel.height * scale}px;">
        {#key panelLoadGeneration}
          <PanelPreviewSurface {panel} {scale} {bgLayers} testSignals={false} />
        {/key}
      </div>
    {:else}
      <div class="placeholder">No panel loaded.</div>
    {/if}
  </div>
  {#if $scriptStatus.message}
    <!-- ce.ui.status(): the plug-in has no status bar, so the line lies along the foot of the
         window while a script has one set. It takes no clicks: what is under it still works. -->
    <div class={['script-status', `script-status-${$scriptStatus.kind}`]} role="status">{$scriptStatus.message}</div>
  {/if}
  <ScriptNotifications />
  <ScriptDialog />
  {#if madeWith}
    <div class="made-with" role="status" data-testid="made-with-conspire">
      <div class="made-with-card">
        <div class="made-with-title">Made with CONspire</div>
        <div class="made-with-line">Free edition · for non-commercial use</div>
      </div>
    </div>
  {/if}
</div>

<style>
  .made-with {
    position: fixed;
    inset: 0;
    z-index: 2147483000;
    display: flex;
    align-items: center;
    justify-content: center;
    background: rgba(10, 12, 16, 0.82);
    animation: made-with-out 0.6s ease-in forwards;
    animation-delay: 3.4s;
  }
  .made-with-card {
    padding: 22px 30px;
    border-radius: 10px;
    background: #15181e;
    border: 1px solid #2c323c;
    color: #e8ebf0;
    font: 14px/1.4 system-ui, sans-serif;
    text-align: center;
  }
  .made-with-title { font-size: 20px; font-weight: 600; letter-spacing: 0.02em; }
  .made-with-line { margin-top: 6px; color: #9aa3ae; }
  @keyframes made-with-out { to { opacity: 0; } }
  .player-root {
    width: 100%;
    height: 100%;
    display: flex;
    flex-direction: column;
    background: #1E1E1E;
  }
  .player-viewport {
    flex: 1 1 auto;
    display: flex;
    align-items: center;
    justify-content: center;
    overflow: auto;
  }
  .player-stage { position: relative; }

  .script-status {
    position: fixed;
    left: 0;
    right: 0;
    bottom: 0;
    z-index: 800;
    padding: 3px 10px;
    background: rgba(22, 24, 27, 0.88);
    border-top: 1px solid #33383E;
    color: #C9D1D9;
    font-size: 11px;
    line-height: 1.5;
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
    pointer-events: none;
  }
  .script-status-warn { color: #E0C070; }
  .script-status-error { color: #E08080; }
  .placeholder { color: #777; font-size: 13px; }

  .restore-bar {
    flex: 0 0 auto;
    display: flex;
    align-items: center;
    gap: 8px;
    padding: 7px 10px;
    background: #2A3138;
    border-bottom: 1px solid #3E4750;
    font-size: 12px;
    color: #D6DDE4;
  }
  .output-choice { flex-wrap: wrap; overflow-wrap: anywhere; }
  .output-choice select { max-width: 100%; }
  .restore-text { flex: 1; }
  .restore-text strong { color: #FFF; }
  .restore-btn {
    background: #383F47;
    border: 1px solid #4C555E;
    border-radius: 4px;
    color: #DDD;
    font-family: inherit;
    font-size: 12px;
    padding: 3px 10px;
    cursor: pointer;
  }
  .restore-btn:hover { background: #454E57; color: #FFF; }
  .restore-btn.primary { background: #3A5A80; border-color: #4A72A0; color: #FFF; }
  .restore-btn.primary:hover { background: #44688F; }
</style>
