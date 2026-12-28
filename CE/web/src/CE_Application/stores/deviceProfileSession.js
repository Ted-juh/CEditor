// Bridge wiring + session lifecycle for device profiles: registers all JUCE bridge event
// listeners (exactly once, guarded by `initialized`), persists/restores the device session
// via appSettings/projectDeviceSession, and owns role-mapping + profile/source refresh calls.
import { get } from 'svelte/store';
import { clearDeviceParameterValues } from './deviceParameterValues.js';
import { isParameterTablePage, acceptParameterTablePage, forgetParameterTable, setParameterTableBridge } from './deviceParameterTable.js';
import { syncFeedbackRoutes, invalidateDeviceFeedback, noteDeviceFeedbackReceived, noteDeviceFeedbackResult, noteDeviceFeedbackRead, noteDeviceFeedbackIdentity } from './deviceSyncFeedback.js';
import {
  getDeviceProfileSource,
  getProfileParameterDetail,
  getDeviceDiagnostics,
  getDeviceRuntimeState,
  getDeviceSessionState,
  getDeviceTransportCapabilities,
  getMidiMonitorEvents,
  listDeviceProfiles,
  listMidiDestinations,
  listMidiInputs,
  listProfileParameters,
  onDeviceParameterSet,
  onDeviceDiagnostics,
  onDeviceIdentityOverride,
  onDeviceSessionState,
  onDeviceTransportCapabilities,
  onDumpCollectionUpdated,
  onDumpMessageParsed,
  onDeviceProfileImported,
  onDeviceProfileSource,
  onDeviceProfileSourceSaved,
  onDeviceProfileSourceValidated,
  onDeviceProfileTestsFinished,
  onDeviceProfilesListed,
  onDeviceRoleMappingSet,
  onFileData,
  onDeviceRuntimeState,
  onMidiDestinationsListed,
  onMidiInputMessage,
  onMidiInputsListed,
  onMidiMonitorEvents,
  onMidiPreview,
  onProfileParameterDetail,
  onProfileParameterDetailSaved,
  onProfileParametersListed,
  onSysexInputMessage,
  setDeviceRoleMapping,
  onDeviceSyncStarted,
  onDeviceRequestContinued,
  onDeviceRequestResolved,
  onDeviceRequestTimedOut,
  onDeviceIdentityReply,
  onDeviceIdentityMismatch,
  onPresetListScanStarted,
  onPresetListScanUpdated,
  onBulkDumpSendStarted,
  onBulkDumpSendUpdated,
  onBulkDumpSends,
  onMidiCiDiscovered,
  onMidiCiDiscoveryStarted,
  onMidiCiDiscoveryComplete,
  getBulkDumpSends,
  requestFileData,
  startDeviceSync,
} from '../bridge/bridge.js';
import { fileDataText, profileSourceText } from '../utils/fileDataPayload.js';
import { createNrpnReader, decodeInboundWithNrpn } from '../utils/inboundNrpn.js';
import { createNativeRuntimeDelta } from '../utils/nativeRuntimeDelta.js';
import { createInboundRefreshQueue } from '../utils/inboundRefresh.js';
import { inboundIndexFor } from './inboundIndexCache.js';
import { midiCiPropertiesToProfile } from '../generated/dpd/import-midici.mjs';
import { appSettings, removeDeviceSessionRole, replaceDeviceSessionSettings, updateDeviceSessionSettings } from './appSettings.js';
import {
  createProjectDeviceSessionSnapshot,
  mergeProjectDeviceRoleMapping,
  projectDeviceSessionDiagnostics,
  registerProjectDeviceSessionRestoreHandler,
  setProjectDeviceSession,
} from './projectDeviceSession.js';
import {
  deviceProfiles,
  midiDestinations,
  midiInputs,
  discoveredMidiCiProfiles,
  midiCiStatus,
  selectedDeviceProfileId,
  selectedMidiDestinationId,
  selectedMidiInputId,
  selectedSyncDirection,
  deviceRoleMappings,
  latestMidiPreview,
  latestMidiInputMessage,
  latestSysexInputMessage,
  latestDeviceSyncResult,
  latestDeviceRequestContinued,
  latestDeviceRequestResolved,
  latestDeviceRequestTimedOut,
  latestDeviceIdentityReply,
  latestDeviceIdentityMismatch,
  latestDeviceIdentityOverride,
  latestPresetListScan,
  latestBulkDumpSend,
  bulkDumpSends,
  deviceRuntimeState,
  deviceSessionState,
  deviceTransportCapabilities,
  midiMonitorEvents,
  deviceDiagnostics,
  latestProfileTestResult,
  latestProfileImport,
  profileParameters,
  profileParameterPages,
  profileParameterDetails,
  profileSources,
  latestProfileSourceValidation,
  latestProfileSourceSave,
  latestDumpParseResult,
  latestDumpCollectionResult,
} from './deviceProfileStores.js';
import {
  markRuntimeOrigin,
  recordRuntimeConflict,
  rememberOutboundEcho,
  shouldSuppressEcho,
  sourceControlIdFromRequestId,
} from './deviceMidiRuntime.js';
import { DEFAULT_DEVICE_ROLE, DEFAULT_ECHO_WINDOW_MS } from './deviceConstants.js';
// The inbound choke point below calls this, and never imported it — so every incoming CC threw a
// ReferenceError inside the handler and latestMidiInputMessage was never set. midiFilters.js names
// this file as the inbound seam in its own header; the outbound half in bridge.js imports its
// counterpart correctly. Dependency-free by design, so there is no cycle to avoid here.
import { filterInboundMidi } from '../scripting/midiFilters.js';
import { mergeMonitorEvents } from '../utils/midiMonitor.js';

// The editor and player have panels. A standalone monitor only needs the device state.
// Look up the callbacks at delivery time, even if a bridge listener was installed earlier.
let panelPreview;

export function setDevicePanelPreview(preview) {
  panelPreview = preview;
}

// Echo window per role: role mapping timingOverrides.echoWindowMs wins, then the profile
// source's timing.echoWindowMs, then the conservative default. The parsed value is cached per
// profile and self-invalidates when the source text changes (saves replace the string).
const echoWindowCache = new Map(); // profileId -> { source, ms }

function echoWindowMsForRole(deviceRole) {
  const role = String(deviceRole ?? DEFAULT_DEVICE_ROLE);
  const mapping = get(deviceRoleMappings)?.[role];

  const override = Number(mapping?.timingOverrides?.echoWindowMs);
  if (Number.isFinite(override) && override > 0) return override;

  const profileId = String(mapping?.profileId ?? '');
  if (!profileId) return DEFAULT_ECHO_WINDOW_MS;

  const sourceText = get(profileSources)?.[profileId]?.source ?? '';
  const cached = echoWindowCache.get(profileId);
  if (cached && cached.source === sourceText) return cached.ms;

  let ms = DEFAULT_ECHO_WINDOW_MS;
  try {
    const configured = Number(JSON.parse(sourceText)?.timing?.echoWindowMs);
    if (Number.isFinite(configured) && configured > 0) ms = configured;
  } catch {
    // no source loaded or invalid JSON — keep the default
  }
  echoWindowCache.set(profileId, { source: sourceText, ms });
  return ms;
}

/**
 * Make the editor's panel follow the instrument.
 *
 * The reverse index was built, tested and then wired into the Player only — so the exported plugin
 * followed the synth and the editor, where every panel is actually built and tried, did not. Turning
 * a knob showed the CC arriving in the monitor and moved nothing, which reads exactly like a broken
 * binding and is not one.
 *
 * Everything else that moves a control in the editor comes from C++: a parsed dump, a runtime state
 * push, the echo of our own send. None of those fire for a live CC or a single-parameter SysEx,
 * because the engine has no notion of a profile's `inbound` declaration — that mapping exists only
 * here. So this is the one path from "the instrument sent something" to "the panel shows it".
 *
 * Per role, because two synths can be mapped at once and a message arriving on one must not move
 * the other's controls. Echo-suppressed, or our own send comes back a few milliseconds later and
 * fights the hand that is still turning the knob.
 */
const nativeRuntimeDelta = createNativeRuntimeDelta();
const inboundRefresh = createInboundRefreshQueue(payload => {
  if (get(deviceRoleMappings)?.[payload.deviceRole]?.profileId === payload.profileId) startDeviceSync(payload);
});
const lastRawSysex = new Map();

function mergeRuntimeValues(delta) {
  const current = get(deviceRuntimeState);
  let next = current;
  for (const [role, values] of Object.entries(delta)) {
    for (const [id, value] of Object.entries(values)) {
      if (Object.is(next?.[role]?.[id], value)) continue;
      if (next === current) next = { ...current };
      if (next[role] === current?.[role]) next[role] = { ...current?.[role] };
      (next[role] ??= {})[id] = value;
    }
  }
  if (next !== current) deviceRuntimeState.set(next);
}

// One NRPN reader per device role, for the profile and mapping it was made for: an NRPN arrives as
// several messages, and what CC 99 and 98 selected has to be remembered until CC 6 brings the value.
// A remapped role (another input, profile or channel) starts afresh.
const nrpnReaders = new Map();
function nrpnReaderFor(role, table, mapping) {
  // By what the mapping says, not by its object: the store hands out new objects for changes to
  // other roles, and those must not drop a selection half way through an NRPN.
  const owner = JSON.stringify([mapping?.profileId ?? '', mapping?.midiInput?.id ?? '', mapping?.variables ?? {}]);
  const held = nrpnReaders.get(role);
  if (held?.table === table && held.owner === owner) return held.reader;
  const reader = createNrpnReader(table);
  nrpnReaders.set(role, { table, owner, reader });
  return reader;
}

export function followInboundMessage(payload) {
  const hex = String(payload?.hex ?? '');
  if (!hex) return;

  const role = String(payload?.deviceRole ?? DEFAULT_DEVICE_ROLE);
  if (/^c[0-9a-f]\s+[0-7][0-9a-f]$/i.test(hex.trim())) invalidateDeviceFeedback(role, 'PATCH CHANGED — READ REQUIRED');
  const profileId = String(get(deviceRoleMappings)?.[role]?.profileId ?? '');
  if (!profileId) return;

  const indexed = inboundIndexFor(profileId, get(profileSources)?.[profileId]?.source ?? '');
  if (!indexed?.index) return;   // the source has not arrived yet; ordinary, not an error

  const values = get(deviceRuntimeState)?.[role] ?? {};
  const cc = /^b[0-9a-f]\s+([0-7][0-9a-f])\s+[0-7][0-9a-f]$/i.exec(hex.trim());
  let readingContext = false;
  if (cc && get(deviceRoleMappings)?.[role]?.midiDestination?.type !== 'previewOnly') {
    for (const rule of indexed.inboundRefresh) {
      if (!rule.controllers?.includes(parseInt(cc[1], 16))) continue;
      if (rule.whenMissing && values[rule.whenMissing] !== undefined) continue;
      inboundRefresh.request({ deviceRole: role, profileId, request: rule.request });
      readingContext = true;
    }
  }
  if (readingContext) return;
  // The role's own variables, because a profile can put two parameters on one controller and tell
  // them apart only by channel — the JP-08's Upper and Lower parts — and which channel each part is
  // on is this session's setting, not the profile's.
  const hit = decodeInboundWithNrpn(indexed, nrpnReaderFor(role, indexed.nrpn, get(deviceRoleMappings)?.[role]), hex, values,
    get(deviceRoleMappings)?.[role]?.variables ?? {});
  if (!hit) return;

  noteDeviceFeedbackReceived(role, { [hit.parameterId]: hit.value });
  if (shouldSuppressEcho(role, hit.parameterId, hit.value)) return;
  markRuntimeOrigin(role, hit.parameterId, 'deviceInbound');
  recordRuntimeConflict(role, hit.parameterId, hit.value, { source: 'inbound' });
  mergeRuntimeValues({ [role]: { [hit.parameterId]: hit.value } });
  panelPreview?.queueParameter(role, hit.parameterId, hit.value);
}

let initialized = false;
let sessionPersistenceInitialized = false;
let applyingPersistedDeviceSession = false;
const profileSourceFallbackRequests = new Map();

function fallbackPreviewDestination() {
  return { type: 'previewOnly', id: 'previewOnly', name: 'Preview Only' };
}

function fallbackMidiInput() {
  return { type: 'none', id: 'none', name: 'No MIDI Input' };
}

function destinationId(destination) {
  return String(destination?.id ?? 'previewOnly');
}

function inputId(input) {
  return String(input?.id ?? 'none');
}

export function normalizeSyncDirection(value) {
  const direction = String(value ?? '').trim().toLowerCase();
  return ['pull', 'push', 'live'].includes(direction) ? direction : 'pull';
}

function normalizeRoleMappingForStore(mapping, role = DEFAULT_DEVICE_ROLE) {
  return {
    role: String(mapping?.role ?? role),
    profileId: String(mapping?.profileId ?? 'test-cc-synth'),
    midiDestination: mapping?.midiDestination ?? fallbackPreviewDestination(),
    midiInput: mapping?.midiInput ?? fallbackMidiInput(),
    syncDirection: normalizeSyncDirection(mapping?.syncDirection ?? mapping?.syncPolicy ?? mapping?.startupPolicy),
    variables: mapping?.variables && typeof mapping.variables === 'object' ? { ...mapping.variables } : {},
    timingOverrides: mapping?.timingOverrides && typeof mapping.timingOverrides === 'object'
      ? { ...mapping.timingOverrides }
      : {},
  };
}

function normalizeRoleMappingsForStore(roleMappings, fallbackSession = {}) {
  const rawMappings = roleMappings && typeof roleMappings === 'object' && !Array.isArray(roleMappings)
    ? roleMappings
    : {};
  const normalizedMappings = {};

  for (const [role, mapping] of Object.entries(rawMappings)) {
    normalizedMappings[role] = normalizeRoleMappingForStore(mapping, role);
  }

  if (!normalizedMappings.mainSynth) {
    normalizedMappings.mainSynth = normalizeRoleMappingForStore(fallbackSession?.mainSynth, DEFAULT_DEVICE_ROLE);
  }

  return normalizedMappings;
}

function sessionSnapshotForMappings(session = {}, roleMappings = {}) {
  const mainSynth = roleMappings.mainSynth ?? normalizeRoleMappingForStore(null, DEFAULT_DEVICE_ROLE);
  return createProjectDeviceSessionSnapshot({
    selectedProfileId: session.selectedProfileId || mainSynth.profileId,
    selectedDestinationId: session.selectedDestinationId || destinationId(mainSynth.midiDestination),
    selectedInputId: session.selectedInputId || inputId(mainSynth.midiInput),
    selectedSyncDirection: normalizeSyncDirection(session.selectedSyncDirection || mainSynth.syncDirection),
    roleMappings,
  });
}

function updateProjectDeviceSessionDiagnostics(session = createCurrentDeviceSessionSnapshot()) {
  const diagnostics = projectDeviceSessionDiagnostics(session, {
    profiles: get(deviceProfiles),
    midiDestinations: get(midiDestinations),
    midiInputs: get(midiInputs),
  });

  deviceDiagnostics.update((current) => {
    const nativeIssues = (current?.issues ?? []).filter((issue) => issue?.projectDeviceSession !== true);
    const nativeOk = current?.ok !== false || nativeIssues.length === 0;
    return {
      ...(current ?? {}),
      ok: nativeOk && diagnostics.ok,
      issues: [
        ...nativeIssues,
        ...diagnostics.issues.map((issue) => ({
          ...issue,
          projectDeviceSession: true,
        })),
      ],
    };
  });

  return diagnostics;
}

function persistDeviceSession(mapping) {
  if (applyingPersistedDeviceSession) return;

  const snapshot = mergeProjectDeviceRoleMapping(mapping, {
    selectedProfileId: mapping.profileId,
    selectedDestinationId: destinationId(mapping.midiDestination),
    selectedInputId: inputId(mapping.midiInput),
    selectedSyncDirection: normalizeSyncDirection(mapping.syncDirection),
  });

  updateProjectDeviceSessionDiagnostics(snapshot);
  updateDeviceSessionSettings(snapshot);
}

function initDeviceSessionPersistence() {
  if (sessionPersistenceInitialized) return;
  sessionPersistenceInitialized = true;

  appSettings.subscribe((settings) => {
    const session = settings?.deviceSession;
    if (!session) return;

    const roleMappings = normalizeRoleMappingsForStore(session.roleMappings, session);
    const snapshot = setProjectDeviceSession(sessionSnapshotForMappings(session, roleMappings));
    updateProjectDeviceSessionDiagnostics(snapshot);

    applyingPersistedDeviceSession = true;
    try {
      selectedDeviceProfileId.set(snapshot.selectedProfileId);
      selectedMidiDestinationId.set(snapshot.selectedDestinationId);
      selectedMidiInputId.set(snapshot.selectedInputId);
      selectedSyncDirection.set(snapshot.selectedSyncDirection);
      deviceRoleMappings.update((mappings) => ({
        ...mappings,
        ...roleMappings,
      }));
    } finally {
      applyingPersistedDeviceSession = false;
    }

    // Unconditional. This was guarded by `if (initialized)`, which is false during the very first
    // restore — this subscription is installed from the top of initDeviceProfileBridge, before that
    // flag is set — so the one restore that matters, the one at launch, was the one that never
    // reached the engine. setDeviceRoleMapping is an outbound emit and no-ops without a bridge, so
    // there is nothing for the guard to protect.
    for (const mapping of Object.values(roleMappings)) {
      setDeviceRoleMapping(mapping);
    }
  });
}

// The whole-table loader's pages come back through the listener registered below.
setParameterTableBridge(() => initDeviceProfileBridge());

export function initDeviceProfileBridge() {
  initDeviceSessionPersistence();
  if (initialized) return;
  initialized = true;
  const refreshFeedbackRoute = () => syncFeedbackRoutes(get(deviceRoleMappings), get(midiDestinations), get(midiInputs));
  deviceRoleMappings.subscribe(refreshFeedbackRoute);
  midiDestinations.subscribe(refreshFeedbackRoute);
  midiInputs.subscribe(refreshFeedbackRoute);

  onDeviceProfilesListed((payload) => {
    deviceProfiles.set(Array.isArray(payload?.profiles) ? payload.profiles : []);
    updateProjectDeviceSessionDiagnostics();
  });

  onDeviceProfileImported((payload) => {
    latestProfileImport.set(payload);
    // An import over a profile of the same id replaces its parameters.
    if (payload?.ok === true) forgetParameterTable(payload?.profileId ?? payload?.profile?.id);
  });

  onMidiCiDiscovered((payload) => {
    // C++ surfaced a discovered device's raw Property Exchange resources; turn them into a draft
    // (partial) DPD profile via the bundled importer and collect it for the UI to open.
    if (!payload || payload.deviceInfo == null) return;
    let entry;
    try {
      const { profile, summary } = midiCiPropertiesToProfile({
        deviceInfo: payload.deviceInfo,
        allCtrlList: payload.allCtrlList,
        channelList: payload.channelList,
        programList: payload.programList,
      });
      entry = { muid: payload.muid ?? null, deviceRole: payload.deviceRole ?? DEFAULT_DEVICE_ROLE, profile, summary, profiles: Array.isArray(payload.profiles) ? payload.profiles : [] };
    } catch (err) {
      entry = { muid: payload.muid ?? null, deviceRole: payload.deviceRole ?? DEFAULT_DEVICE_ROLE, error: String(err?.message ?? err), profiles: Array.isArray(payload.profiles) ? payload.profiles : [] };
    }
    discoveredMidiCiProfiles.update((list) => [...list.filter((e) => e.muid !== entry.muid), entry]);
  });

  onMidiCiDiscoveryStarted((payload) => {
    // The C++ start result: ok -> scanning continues; otherwise surface the reason (e.g. no output).
    if (payload?.ok === false || payload?.error) {
      midiCiStatus.set({ state: 'error', message: payload?.error || 'MIDI-CI discovery could not start' });
    }
  });

  onMidiCiDiscoveryComplete(() => {
    midiCiStatus.update((s) => (s.state === 'error' ? s : { state: 'done', message: '' }));
  });

  onDeviceProfileSource((payload) => {
    if (payload?.ok !== true || !payload?.profileId) return;
    // The engine answered, so the armed fallback has nothing left to fall back to.
    clearProfileSourceRequest(payload.profileId);
    profileSourceFallbackRequests.delete(`profile_source_file_${payload.profileId}`);
    profileSources.update((sources) => ({
      ...sources,
      [payload.profileId]: {
        profileId: payload.profileId,
        filePath: payload.filePath,
        source: profileSourceText(payload),
        lastModified: payload.lastModified ?? '',
        native: true,
        fallback: false,
      },
    }));
    // Build the decoder while idle, before the first physical fader movement.
    const warm = () => inboundIndexFor(payload.profileId, get(profileSources)?.[payload.profileId]?.source ?? '');
    if (typeof window !== 'undefined' && window.requestIdleCallback) window.requestIdleCallback(warm, { timeout: 500 });
    else setTimeout(warm, 0);
  });

  onFileData((payload) => {
    const request = profileSourceFallbackRequests.get(payload?.requestId);
    if (!request) return;

    profileSourceFallbackRequests.delete(payload.requestId);
    profileSources.update((sources) => {
      const existing = sources?.[request.profileId];
      if (existing?.native === true) return sources;

      return {
        ...sources,
        [request.profileId]: {
        profileId: request.profileId,
        filePath: request.filePath,
        source: fileDataText(payload),
        lastModified: '',
        fallback: true,
      },
      };
    });
  });

  onDeviceProfileSourceValidated((payload) => {
    latestProfileSourceValidation.set(payload);
  });

  onDeviceProfileSourceSaved((payload) => {
    latestProfileSourceSave.set(payload);
    if (payload?.ok !== true) return;
    // A saved source can add, rename or remove parameters: the whole table is loaded again.
    forgetParameterTable(payload?.profileId);

    if (payload?.profileId && payload?.source !== undefined) {
      profileSources.update((sources) => ({
        ...sources,
        [payload.profileId]: {
          profileId: payload.profileId,
          filePath: payload.filePath,
          source: profileSourceText(payload),
          lastModified: payload.lastModified ?? '',
          native: true,
          fallback: false,
        },
      }));
    }

    refreshDeviceProfiles();
    refreshProfileParameters(payload.profileId);
    requestProfileSource(payload.profileId);
  });

  onMidiDestinationsListed((payload) => {
    midiDestinations.set(Array.isArray(payload?.destinations) ? payload.destinations : []);
    updateProjectDeviceSessionDiagnostics();
  });

  onMidiInputsListed((payload) => {
    midiInputs.set(Array.isArray(payload?.inputs) ? payload.inputs : []);
    updateProjectDeviceSessionDiagnostics();
  });

  onDeviceTransportCapabilities((payload) => {
    deviceTransportCapabilities.set(payload ?? {});
  });

  onDeviceSessionState((payload) => {
    deviceSessionState.set(payload ?? {});
  });

  onMidiInputMessage((payload) => {
    if (payload?.messageType === 'sysex') lastRawSysex.set(payload.deviceRole, payload);
    // ce.midi.interceptIn sits HERE, not in the scripting runtime, because everything downstream —
    // the panel's bindings, the note input, the transport — reads this store. A filter applied only
    // where scripts listen would be a rule that holds for scripts and not for the panel.
    const filtered = filterInboundMidi(payload ?? null);
    if (filtered === null || filtered === undefined) return;   // a filter swallowed it
    latestMidiInputMessage.set(filtered);
    followInboundMessage(filtered);
  });

  onSysexInputMessage((payload) => {
    latestSysexInputMessage.set(payload ?? null);
    const raw = lastRawSysex.get(payload?.deviceRole);
    if (raw && raw.timestampSeconds != null && raw.timestampSeconds === payload?.timestampSeconds && raw.hex === payload?.hex) return;
    followInboundMessage(payload);
  });

  onDeviceSyncStarted((payload) => {
    noteDeviceFeedbackRead(payload);
    latestDeviceSyncResult.set(payload ?? null);
    if (payload?.sessionState) deviceSessionState.set(payload.sessionState);
  });

  onDeviceRequestContinued((payload) => {
    latestDeviceRequestContinued.set(payload ?? null);
    if (payload?.dumpCollection) latestDumpCollectionResult.set(payload.dumpCollection);
  });

  onDeviceRequestResolved((payload) => {
    inboundRefresh.finish(payload?.correlationId);
    noteDeviceFeedbackRead(payload, 'resolved');
    latestDeviceRequestResolved.set(payload ?? null);
  });

  onDeviceRequestTimedOut((payload) => {
    inboundRefresh.finish(payload?.correlationId);
    noteDeviceFeedbackRead(payload, 'timeout');
    latestDeviceRequestTimedOut.set(payload ?? null);
  });

  onDeviceIdentityReply((payload) => {
    noteDeviceFeedbackIdentity(payload);
    latestDeviceIdentityReply.set(payload ?? null);
  });

  onDeviceIdentityMismatch((payload) => {
    noteDeviceFeedbackIdentity({ ...payload, matched: false });
    latestDeviceIdentityMismatch.set(payload ?? null);
  });

  onDeviceIdentityOverride((payload) => {
    latestDeviceIdentityOverride.set(payload ?? null);
    latestDeviceIdentityMismatch.set(null);
    if (payload?.sessionState) deviceSessionState.set(payload.sessionState);
  });

  onPresetListScanStarted((payload) => {
    latestPresetListScan.set(payload ?? null);
  });

  onPresetListScanUpdated((payload) => {
    latestPresetListScan.set(payload ?? null);
  });

  onBulkDumpSendStarted((payload) => {
    latestBulkDumpSend.set(payload ?? null);
    if (payload?.bulkSendId) {
      bulkDumpSends.update((jobs) => [
        ...jobs.filter((job) => job?.bulkSendId !== payload.bulkSendId),
        payload,
      ]);
    }
  });

  onBulkDumpSendUpdated((payload) => {
    latestBulkDumpSend.set(payload ?? null);
    if (payload?.bulkSendId) {
      bulkDumpSends.update((jobs) => [
        ...jobs.filter((job) => job?.bulkSendId !== payload.bulkSendId),
        payload,
      ]);
    }
  });

  onBulkDumpSends((payload) => {
    bulkDumpSends.set(Array.isArray(payload) ? payload : []);
  });

  onDeviceRoleMappingSet((payload) => {
    if (payload?.ok !== true || !payload?.role) return;
    const previous = get(deviceRoleMappings)?.[payload.role] ?? {};
    const mapping = normalizeRoleMappingForStore({
      ...previous,
      role: payload.role,
      profileId: payload.profileId ?? previous.profileId,
      midiDestination: payload.midiDestination ?? previous.midiDestination,
      midiInput: payload.midiInput ?? previous.midiInput,
      syncDirection: payload.syncDirection ?? previous.syncDirection,
      variables: payload.variables ?? previous.variables,
      timingOverrides: payload.timingOverrides ?? previous.timingOverrides,
    }, payload.role);

    deviceRoleMappings.update((mappings) => ({
      ...mappings,
      [payload.role]: mapping,
    }));

    if (payload.role === DEFAULT_DEVICE_ROLE) {
      selectedDeviceProfileId.set(mapping.profileId);
      selectedMidiDestinationId.set(destinationId(mapping.midiDestination));
      selectedMidiInputId.set(inputId(mapping.midiInput));
      selectedSyncDirection.set(mapping.syncDirection);
    }
    const snapshot = mergeProjectDeviceRoleMapping(mapping, payload.role === DEFAULT_DEVICE_ROLE
      ? {
        selectedProfileId: mapping.profileId,
        selectedDestinationId: destinationId(mapping.midiDestination),
        selectedInputId: inputId(mapping.midiInput),
        selectedSyncDirection: mapping.syncDirection,
      }
      : {});
    updateProjectDeviceSessionDiagnostics(snapshot);
    if (payload.sessionState) deviceSessionState.set(payload.sessionState);
    if (payload.capabilities) deviceTransportCapabilities.set(payload.capabilities);
  });

  onProfileParametersListed((payload) => {
    // A page of the whole table (deviceParameterTable.js) is that table's, and never the
    // Designer's page, which shows what its own search asked for.
    if (isParameterTablePage(payload)) { acceptParameterTablePage(payload); return; }
    if (payload?.ok !== true || !payload?.profileId) return;
    const parameters = Array.isArray(payload.parameters) ? payload.parameters : [];
    const offset = Number(payload.offset ?? 0);
    profileParameters.update((profiles) => {
      const existing = offset > 0 && Array.isArray(profiles[payload.profileId]) ? profiles[payload.profileId] : [];
      return {
        ...profiles,
        [payload.profileId]: offset > 0 ? [...existing, ...parameters] : parameters,
      };
    });
    profileParameterPages.update((pages) => ({
      ...pages,
      [payload.profileId]: {
        profileId: payload.profileId,
        offset,
        limit: Number(payload.limit ?? parameters.length),
        loaded: offset + parameters.length,
        total: Number(payload.total ?? parameters.length),
        hasMore: payload.hasMore === true,
        query: String(payload.query ?? ''),
        group: String(payload.group ?? ''),
        type: String(payload.type ?? ''),
        access: String(payload.access ?? ''),
        groups: Array.isArray(payload.groups) ? payload.groups : [],
        types: Array.isArray(payload.types) ? payload.types : [],
      },
    }));
  });

  onProfileParameterDetail((payload) => {
    if (payload?.ok !== true || !payload?.profileId || !payload?.parameterId) return;
    const key = `${payload.profileId}:${payload.parameterId}`;
    profileParameterDetails.update((details) => ({
      ...details,
      [key]: {
        profileId: payload.profileId,
        parameterId: payload.parameterId,
        parameterIndex: payload.parameterIndex,
        parameter: payload.parameter ?? null,
        recipe: payload.recipe ?? null,
        tests: Array.isArray(payload.tests) ? payload.tests : [],
        filePath: payload.filePath ?? '',
        lastModified: payload.lastModified ?? '',
      },
    }));
  });

  onProfileParameterDetailSaved((payload) => {
    latestProfileSourceSave.set(payload);
    if (payload?.ok !== true || !payload?.profileId || !payload?.parameterId) return;
    forgetParameterTable(payload.profileId);

    const key = `${payload.profileId}:${payload.parameterId}`;
    profileParameterDetails.update((details) => ({
      ...details,
      [key]: {
        ...(details[key] ?? {}),
        profileId: payload.profileId,
        parameterId: payload.parameterId,
        parameter: payload.parameter ?? details[key]?.parameter ?? null,
        filePath: payload.filePath ?? details[key]?.filePath ?? '',
        lastModified: payload.lastModified ?? details[key]?.lastModified ?? '',
      },
    }));

    profileParameters.update((profiles) => {
      const list = Array.isArray(profiles[payload.profileId]) ? [...profiles[payload.profileId]] : [];
      const index = list.findIndex((parameter) => String(parameter?.id ?? '') === String(payload.parameterId));
      if (index >= 0) list[index] = payload.parameter;
      return { ...profiles, [payload.profileId]: list };
    });
  });

  onMidiPreview((payload) => {
    latestMidiPreview.set(payload);
  });

  onDeviceParameterSet((payload) => {
    noteDeviceFeedbackResult(payload);
    latestMidiPreview.set(payload);
    mergeRuntimeValues(nativeRuntimeDelta(payload?.runtimeState));
    if (payload?.ok === true && payload?.parameterId) {
      const value = payload?.transaction?.semanticValue
        ?? payload?.runtimeState?.[payload.deviceRole ?? DEFAULT_DEVICE_ROLE]?.[payload.parameterId];
      rememberOutboundEcho(payload.deviceRole ?? DEFAULT_DEVICE_ROLE, payload.parameterId, value, {
        requestId: payload?.requestId,
        echoWindowMs: echoWindowMsForRole(payload.deviceRole),
      });
      if (value !== undefined) {
        mergeRuntimeValues({ [payload.deviceRole ?? DEFAULT_DEVICE_ROLE]: { [payload.parameterId]: value } });
        panelPreview?.queueParameter(payload.deviceRole ?? DEFAULT_DEVICE_ROLE, payload.parameterId, value, {
          skipControlId: sourceControlIdFromRequestId(payload?.requestId),
        });
      }
    }
  });

  onDumpMessageParsed((payload) => {
    // Manual/file parses and runtime caches must never impersonate a hardware reply.
    if (payload?.ok === true && String(payload?.requestId ?? '').startsWith('incoming_')) {
      noteDeviceFeedbackReceived(payload.deviceRole ?? DEFAULT_DEVICE_ROLE, payload.values);
    }
    latestDumpParseResult.set(payload);
    mergeRuntimeValues(nativeRuntimeDelta(payload?.runtimeState,
      payload?.ok === true ? { [payload.deviceRole ?? DEFAULT_DEVICE_ROLE]: payload.values ?? {} } : {}));
    if (payload?.ok === true && payload?.values && typeof payload.values === 'object') {
      for (const [parameterId, value] of Object.entries(payload.values)) {
        markRuntimeOrigin(payload.deviceRole ?? DEFAULT_DEVICE_ROLE, parameterId, 'device', {
          requestId: payload?.requestId,
          dumpId: payload?.dumpId ?? '',
        });
        recordRuntimeConflict(payload.deviceRole ?? DEFAULT_DEVICE_ROLE, parameterId, value, {
          source: 'dump',
          requestId: payload?.requestId,
          dumpId: payload?.dumpId ?? '',
        });
        if (shouldSuppressEcho(payload.deviceRole ?? DEFAULT_DEVICE_ROLE, parameterId, value)) continue;
        panelPreview?.queueParameter(payload.deviceRole ?? DEFAULT_DEVICE_ROLE, parameterId, value);
      }
    }
  });

  onDumpCollectionUpdated((payload) => {
    latestDumpCollectionResult.set(payload ?? null);
    if (payload?.values) mergeRuntimeValues({ [payload.deviceRole ?? DEFAULT_DEVICE_ROLE]: payload.values });
    if (payload?.values && typeof payload.values === 'object') {
      for (const [parameterId, value] of Object.entries(payload.values)) {
        markRuntimeOrigin(payload.deviceRole ?? DEFAULT_DEVICE_ROLE, parameterId, 'deviceCollection', {
          requestId: payload?.requestId,
          collectionId: payload?.collectionId ?? '',
        });
        recordRuntimeConflict(payload.deviceRole ?? DEFAULT_DEVICE_ROLE, parameterId, value, {
          source: 'dumpCollection',
          requestId: payload?.requestId,
          collectionId: payload?.collectionId ?? '',
        });
        if (shouldSuppressEcho(payload.deviceRole ?? DEFAULT_DEVICE_ROLE, parameterId, value)) continue;
        panelPreview?.queueParameter(payload.deviceRole ?? DEFAULT_DEVICE_ROLE, parameterId, value);
      }
    }
  });

  onDeviceRuntimeState((payload) => {
    const delta = nativeRuntimeDelta(payload ?? {});
    mergeRuntimeValues(delta);
    const filtered = {};
    for (const [role, values] of Object.entries(delta)) {
      if (!values || typeof values !== 'object') continue;
      filtered[role] = {};
      for (const [parameterId, value] of Object.entries(values)) {
        markRuntimeOrigin(role, parameterId, 'deviceRuntime');
        recordRuntimeConflict(role, parameterId, value, { source: 'runtimeState' });
        if (!shouldSuppressEcho(role, parameterId, value)) filtered[role][parameterId] = value;
      }
    }
    panelPreview?.syncRuntimeState(filtered);
  });

  onMidiMonitorEvents((payload) => {
    midiMonitorEvents.update((current) => mergeMonitorEvents(current, payload));
  });

  onDeviceDiagnostics((payload) => {
    deviceDiagnostics.set(payload ?? { ok: false, issues: [] });
    updateProjectDeviceSessionDiagnostics();
  });

  onDeviceProfileTestsFinished((payload) => {
    latestProfileTestResult.set(payload);
  });

  // EVERY device, not just mainSynth — and this line is why a card could show "CTRL49 MIDI" while
  // the engine refused the send with "Not sent: MIDI destination is preview-only".
  //
  // The restore above pushes its mappings to C++ only `if (initialized)`, and
  // initDeviceSessionPersistence() is called at the TOP of this function, before initialized is set.
  // A Svelte store subscription fires synchronously with the value it already holds, so on any
  // launch where the saved settings are present the restore runs with initialized still false, the
  // push is skipped, and the mappings land in the JS store and nowhere else.
  //
  // This line was the compensation for that, and it named one device: `mainSynth`, from before there
  // could be more than one. Every other device — every role a panel names, which is all of them now
  // — was restored into the UI and never mentioned to the engine, which then default-constructed a
  // mapping for the unknown role with a preview-only destination. The settings page and the thing
  // doing the sending disagreed, and only the settings page was on screen.
  for (const mapping of Object.values(get(deviceRoleMappings) ?? {})) {
    if (mapping) setDeviceRoleMapping(mapping);
  }

  // And ask for the profile catalog, which nothing did outside the settings page. The listener for
  // the reply is registered above — this file's own header records the identical bug for the port
  // list, "registers the LISTENER for the port-list reply; it never asks for the list", and the
  // profile catalog had it too. Every send checks that catalog before compiling, so opening a panel
  // without visiting Settings first meant every control on it was refused with "Not sent:
  // unresolved profile for <role>".
  listDeviceProfiles();
  // Receiving must work without visiting the Device/Parameter Browser dock.
  // The selected profile can differ from the profiles bound to the open panel.
  deviceRoleMappings.subscribe(mappings => {
    for (const id of new Set(Object.values(mappings ?? {}).map(mapping => mapping?.profileId).filter(Boolean))) {
      if (!get(profileSources)?.[id]?.source) requestProfileSource(id);
    }
  });
}

export function refreshProfileParameters(profileId, deviceRole = DEFAULT_DEVICE_ROLE, options = {}) {
  initDeviceProfileBridge();
  listProfileParameters({
    profileId,
    deviceRole,
    offset: Number(options.offset ?? 0),
    limit: Number(options.limit ?? 160),
    query: String(options.query ?? ''),
    group: String(options.group ?? ''),
    type: String(options.type ?? ''),
    access: String(options.access ?? ''),
  });
}

export function requestProfileParameterDetail(profileId, parameterId, deviceRole = DEFAULT_DEVICE_ROLE) {
  initDeviceProfileBridge();
  getProfileParameterDetail({
    requestId: `profile_parameter_detail_${profileId}_${parameterId}`,
    profileId,
    parameterId,
    deviceRole,
  });
}

export function refreshDeviceProfiles() {
  initDeviceProfileBridge();
  listDeviceProfiles();
  listMidiDestinations();
  listMidiInputs();
  getDeviceTransportCapabilities();
  getDeviceSessionState();
  getDeviceRuntimeState();
  getMidiMonitorEvents();
  getDeviceDiagnostics();
  getBulkDumpSends();
}

export function createCurrentDeviceSessionSnapshot() {
  return createProjectDeviceSessionSnapshot({
    selectedProfileId: get(selectedDeviceProfileId),
    selectedDestinationId: get(selectedMidiDestinationId),
    selectedInputId: get(selectedMidiInputId),
    selectedSyncDirection: get(selectedSyncDirection),
    roleMappings: get(deviceRoleMappings),
  });
}

export function restoreProjectDeviceSession(session, options = {}) {
  initDeviceProfileBridge();
  const snapshot = setProjectDeviceSession(session);

  if (options.persist !== false) {
    replaceDeviceSessionSettings(snapshot);
  }

  const diagnostics = updateProjectDeviceSessionDiagnostics(snapshot);
  if (diagnostics.issues.length === 0) getDeviceDiagnostics();

  return {
    ok: diagnostics.ok,
    source: options.source ?? 'project',
    label: options.label ?? '',
    deviceSession: snapshot,
    diagnostics,
  };
}

registerProjectDeviceSessionRestoreHandler(restoreProjectDeviceSession);

/**
 * Ask for a profile's source text, once.
 *
 * Two things here used to make one screen cost minutes of frozen window, and both were invisible
 * because each looked harmless on its own.
 *
 * The file read was called a fallback and behaved like a duplicate: it fired alongside every native
 * request, and the handler for it then threw the result away whenever the native source had already
 * arrived — which is nearly always. For the 790 KB GAIA profile that discarded copy cost 55 seconds
 * of blocked message thread, on top of the 55 the native one cost.
 *
 * And nothing tracked that a request was outstanding. presetProfileForRole asks for a source it does
 * not have and returns null, on every sync — so a source slow to arrive was requested again, and
 * again, each repeat stalling the app for as long as the last. The log reads as one stall per fetch,
 * forever.
 */
const PROFILE_SOURCE_FALLBACK_MS = 2000;
const profileSourceRequestsInFlight = new Map();   // profileId -> fallback timer

function clearProfileSourceRequest(profileId) {
  const id = String(profileId ?? '');
  const timer = profileSourceRequestsInFlight.get(id);
  if (timer !== undefined) clearTimeout(timer);
  profileSourceRequestsInFlight.delete(id);
}

export function requestProfileSource(profileId) {
  const id = String(profileId ?? '');
  if (!id) return;

  initDeviceProfileBridge();
  if (profileSourceRequestsInFlight.has(id)) return;   // already asking; asking louder does not help

  getDeviceProfileSource({ requestId: `profile_source_${id}`, profileId: id });

  // Armed, not fired. If the engine answers — the normal case — the timer is cleared before this
  // runs and the file is never read at all.
  const filePath = get(deviceProfiles).find((item) => String(item?.id ?? '') === id)?.filePath;
  profileSourceRequestsInFlight.set(id, setTimeout(() => {
    profileSourceRequestsInFlight.delete(id);
    if (!filePath || get(profileSources)?.[id]?.source) return;

    const requestId = `profile_source_file_${id}`;
    profileSourceFallbackRequests.set(requestId, { profileId: id, filePath });
    requestFileData(requestId, filePath);
  }, PROFILE_SOURCE_FALLBACK_MS));
}

/**
 * Forget a device: remove its mapping from the store and from the saved session.
 *
 * The counterpart to mapDeviceRole, needed once devices are named by the user rather than picked
 * from a fixed set — a name you can create is a name you have to be able to get rid of, and a
 * rename is a create followed by one of these.
 */
export function forgetDeviceRole(role) {
  const name = String(role ?? '');
  if (!name) return;

  deviceRoleMappings.update((mappings) => {
    if (!(name in (mappings ?? {}))) return mappings;
    const { [name]: _gone, ...rest } = mappings;
    return rest;
  });

  removeDeviceSessionRole(name);
  getDeviceDiagnostics();
}

export function mapDeviceRole(role, profileId, options = {}) {
  initDeviceProfileBridge();
  const payload = {
    role,
    profileId,
    midiDestination: options.midiDestination ?? get(deviceRoleMappings)?.[role]?.midiDestination ?? fallbackPreviewDestination(),
    midiInput: options.midiInput ?? get(deviceRoleMappings)?.[role]?.midiInput ?? fallbackMidiInput(),
    syncDirection: normalizeSyncDirection(options.syncDirection ?? get(deviceRoleMappings)?.[role]?.syncDirection ?? get(selectedSyncDirection)),
    variables: options.variables ?? get(deviceRoleMappings)?.[role]?.variables ?? {},
    timingOverrides: options.timingOverrides ?? get(deviceRoleMappings)?.[role]?.timingOverrides ?? {},
  };

  // A role pointed at a different profile is a different device. Its recorded parameter values
  // describe the old one, and two profiles sharing a parameter id (filter.cutoff is not rare)
  // would otherwise show the previous device's setting as though it were this one's.
  if (String(get(deviceRoleMappings)?.[role]?.profileId ?? '') !== String(profileId ?? '')) {
    clearDeviceParameterValues(role);
  }

  deviceRoleMappings.update((mappings) => ({
    ...mappings,
    [role]: payload,
  }));

  if (role === DEFAULT_DEVICE_ROLE) {
    selectedDeviceProfileId.set(profileId);
    selectedMidiDestinationId.set(destinationId(payload.midiDestination));
    selectedMidiInputId.set(inputId(payload.midiInput));
    selectedSyncDirection.set(payload.syncDirection);
  }
  if (options.persist !== false) persistDeviceSession(payload);
  setDeviceRoleMapping(options.requestId ? { ...payload, requestId: options.requestId } : payload);
  getDeviceDiagnostics();
}
