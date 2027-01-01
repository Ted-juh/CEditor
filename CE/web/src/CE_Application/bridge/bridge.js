/** Events between the page and the program that shows it (../../shared/hostBridge.js). */
import { filterOutboundMidi } from '../scripting/midiFilters.js';
import { DEFAULT_DEVICE_ROLE } from '../stores/deviceConstants.js';
import { hostBackend, isHostAvailable } from '../../shared/hostBridge.js';
import { fetchLatestRelease } from '../utils/updateCheck.js';

export { isHostAvailable };

/** Ask the native host to close the application through its normal shutdown path. */
export function closeApplication() {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('closeApplication', {});
}

// --- Quitting (QuitGate.h, stores/quitGuard.js) ---
// The program asks before it quits: 'quitRequested' comes in, and the page answers "asking" at
// once, then "quit" or "stay". Without an answer in a few seconds the program quits anyway.

/** Listen for 'quitRequested'. */
export function onQuitRequested(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('quitRequested', callback);
  return () => hostBackend().removeEventListener(token);
}

// --- Documents of the page's own kinds (stores/typedDocuments.js) ---
// Saved and opened as text files by kind ('ctrl49Screen'); C++ answers every request with
// 'typedDocumentResult' { requestId, ok, cancelled, filePath, name, data }.

export function saveTypedDocumentAs(requestId, kind, suggestedName, data) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('saveTypedDocumentAs', { requestId, kind, suggestedName, data });
}

export function saveTypedDocument(requestId, kind, filePath, data) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('saveTypedDocument', { requestId, kind, filePath, data });
}

export function openTypedDocument(requestId, kind) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('openTypedDocument', { requestId, kind });
}

export function onTypedDocumentResult(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('typedDocumentResult', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Answer a quit request: 'asking' | 'quit' | 'stay'. */
export function answerQuit(answer) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('quitAnswer', { answer });
}

// --- Panel file operations ---

/** Request a "Save As" dialog for a panel. C++ will emit 'panelSaved' on success. */
export function savePanelAs(panelId, data) {
  if (!isHostAvailable()) {
    console.warn('[bridge] No program to ask — savePanelAs ignored');
    return;
  }
  hostBackend().emitEvent('savePanelAs', { panelId: String(panelId), data });
}

/** Save a panel to its existing file path. C++ will emit 'panelSaved' on success. */
export function savePanel(panelId, filePath, data) {
  if (!isHostAvailable()) {
    console.warn('[bridge] No program to ask — savePanel ignored');
    return;
  }
  hostBackend().emitEvent('savePanel', { panelId: String(panelId), filePath, data });
}

/**
 * Build a VST3 from the given panel document. C++ writes the JSON to a temp .conspire, then runs
 * tools/scripts/export-panel-vst3.mjs (npm build + cmake). Streams 'buildProgress' { line } and
 * a final 'buildComplete' { ok, code, message, path }. `guid` is the panel's stable export GUID.
 */
export function buildVst3(panelId, data, guid, productName) {
  if (!isHostAvailable()) {
    console.warn('[bridge] No program to ask — buildVst3 ignored');
    return;
  }
  hostBackend().emitEvent('buildVst3', {
    panelId: String(panelId), data, guid, productName,
  });
}

// --- CONspire's licence (CE/conspire/src/Licence.h) -----------------------------------------------
// Free or Pro. Every command is answered with 'licenceStatus' { required, edition, editionLabel,
// state, detail, licensee, orderId, updatesUntil, error? }.
export function requestLicenceStatus() {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('licenceStatus', {});
}
export function installLicence(code) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('installLicence', { code: String(code ?? '') });
}
export function removeLicence() {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('removeLicence', {});
}
export function onLicenceStatus(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('licenceStatus', callback);
  return () => hostBackend().removeEventListener(token);
}

// --- Scripting Toolchains (Settings → Scripting Toolchains) ---------------------------------------
/** Ask C++ for per-language toolchain status. C++ replies with the 'toolchainStatus' event. */
export function requestToolchainStatus() {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('toolchainStatus', {});
}
/** Subscribe to toolchain status ({ languages: [...] }). Returns an unsubscribe fn. */
export function onToolchainStatus(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('toolchainStatus', callback);
  return () => hostBackend().removeEventListener(token);
}
/** Install the toolchains for the given language ids (array). Streams 'toolchainProgress', ends 'toolchainDone'. */
export function provisionToolchains(languages) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('provisionToolchains', { languages });
}
/** Remove the (exclusive) toolchains for the given language ids (array). Ends with 'toolchainDone'. */
export function removeToolchains(languages) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('removeToolchains', { languages });
}
/** Subscribe to toolchain provision/remove progress lines ({ line }). Returns an unsubscribe fn. */
export function onToolchainProgress(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('toolchainProgress', callback);
  return () => hostBackend().removeEventListener(token);
}
/** Subscribe to toolchain job completion ({ ok, code }). Returns an unsubscribe fn. */
export function onToolchainDone(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('toolchainDone', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Request an "Open" dialog. C++ will emit 'panelOpened' on success. */
export function openPanel() {
  if (!isHostAvailable()) {
    console.warn('[bridge] No program to ask — openPanel ignored');
    return;
  }
  hostBackend().emitEvent('openPanel', {});
}

/**
 * The interface size, Settings → General, in percent. The program sets the window's page zoom from
 * it (cw::WebView::setZoom); the engine's own Ctrl+wheel zoom is blocked by pageZoomGuard.js.
 */
export function setInterfaceZoom(percent) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('setInterfaceZoom', { factor: Number(percent) / 100 });
}

/** Open a specific panel file by path (used for session restore). */
export function openPanelFile(filePath) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('openPanelFile', { filePath });
}

/** Request list of previously open panel paths from settings. C++ emits 'openPanelPaths'. */
export function loadOpenPanels() {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('loadOpenPanels', {});
}

/** Persist the current list of open panel file paths to settings. */
export function updateOpenPanels(paths) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('updateOpenPanels', paths);
}

// --- Script workspace file operations ---

export function saveScriptWorkspaceAs(documentId, data) {
  if (!isHostAvailable()) {
    console.warn('[bridge] No program to ask — saveScriptWorkspaceAs ignored');
    return;
  }
  hostBackend().emitEvent('saveScriptWorkspaceAs', { documentId: String(documentId), data });
}

export function saveScriptWorkspace(documentId, filePath, data) {
  if (!isHostAvailable()) {
    console.warn('[bridge] No program to ask — saveScriptWorkspace ignored');
    return;
  }
  hostBackend().emitEvent('saveScriptWorkspace', { documentId: String(documentId), filePath, data });
}

export function openScriptWorkspace() {
  if (!isHostAvailable()) {
    console.warn('[bridge] No program to ask — openScriptWorkspace ignored');
    return;
  }
  hostBackend().emitEvent('openScriptWorkspace', {});
}

export function openScriptWorkspaceFile(filePath) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('openScriptWorkspaceFile', { filePath });
}

export function loadOpenScriptWorkspaces() {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('loadOpenScriptWorkspaces', {});
}

export function updateOpenScriptWorkspaces(paths) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('updateOpenScriptWorkspaces', paths);
}

/** Request persisted app settings. C++ emits 'appSettingsLoaded'. */
export function loadAppSettings() {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('loadAppSettings', {});
}

/** Persist app settings payload. */
export function updateAppSettings(settings) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('updateAppSettings', settings);
}

/** Enable or disable native perf debug logging. */
export function setPerfDebugEnabled(enabled) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('setPerfDebugEnabled', enabled === true);
}

// --- Device profile / MIDI preview operations ---

export function listDeviceProfiles() {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('listDeviceProfiles', {});
}

export function importDeviceProfile() {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('importDeviceProfile', {});
}

export function getDeviceProfileSource(payload) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('getDeviceProfileSource', payload ?? {});
}

export function validateDeviceProfileSource(payload) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('validateDeviceProfileSource', payload ?? {});
}

export function saveDeviceProfileSource(payload) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('saveDeviceProfileSource', payload ?? {});
}

export function saveProfileParameterDetail(payload) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('saveProfileParameterDetail', payload ?? {});
}

export function setDeviceRoleMapping(payload) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('setDeviceRoleMapping', payload ?? {});
}

export function listProfileParameters(payload) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('listProfileParameters', payload ?? {});
}

export function getProfileParameterDetail(payload) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('getProfileParameterDetail', payload ?? {});
}

export function listMidiDestinations() {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('listMidiDestinations', {});
}

export function listMidiInputs() {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('listMidiInputs', {});
}

export function getDeviceTransportCapabilities() {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('getDeviceTransportCapabilities', {});
}

export function getDeviceSessionState() {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('getDeviceSessionState', {});
}

export function overrideDeviceIdentityMismatch(payload) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('overrideDeviceIdentityMismatch', payload ?? {});
}

export function startDeviceSync(payload) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('startDeviceSync', payload ?? {});
}

export function startPresetListScan(payload) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('startPresetListScan', payload ?? {});
}

export function cancelPresetListScan(payload) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('cancelPresetListScan', payload ?? {});
}

export function getPresetListScans() {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('getPresetListScans', {});
}

export function startBulkDumpSend(payload) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('startBulkDumpSend', payload ?? {});
}

export function cancelBulkDumpSend(payload) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('cancelBulkDumpSend', payload ?? {});
}

export function getBulkDumpSends() {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('getBulkDumpSends', {});
}

export function compileParameterMessage(payload) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('compileParameterMessage', payload ?? {});
}

export function setDeviceParameter(payload) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('setDeviceParameter', payload ?? {});
}

export function compileRawMidiAction(payload) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('compileRawMidiAction', payload ?? {});
}

export function triggerRawMidiAction(payload) {
  if (!isHostAvailable()) return { status: 'MIDI sending requires the desktop app.' };
  // ce.midi.interceptOut sits here: this is the one door every outbound message goes through,
  // a control's own binding as much as a script's sendCC. Filtering only the scripting side would
  // leave the case that actually floods a synth — a fast drag — with no answer.
  const filtered = filterOutboundMidi(payload ?? {});
  if (filtered === null || filtered === undefined) return { status: 'Not sent: dropped by an outgoing MIDI filter.' };
  hostBackend().emitEvent('triggerRawMidiAction', filtered);
}

export function parseDumpMessage(payload) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('parseDumpMessage', payload ?? {});
}

export function ingestIncomingMidiMessage(payload) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('ingestIncomingMidiMessage', payload ?? {});
}

export function runDeviceProfileTests(payload) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('runDeviceProfileTests', payload ?? {});
}

export function getDeviceRuntimeState() {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('getDeviceRuntimeState', {});
}

export function getMidiMonitorEvents() {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('getMidiMonitorEvents', {});
}

/**
 * Forget the monitor log, on the side that owns it.
 *
 * The engine keeps the last 500 events and pushes the whole list to the UI on every message, so
 * emptying only the local store cleared the view until the next slider move brought it all back.
 */
export function clearMidiMonitorEvents() {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('clearMidiMonitorEvents', {});
}

export function getDeviceDiagnostics() {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('getDeviceDiagnostics', {});
}

export function requestMidiCiDiscovery(deviceRole = DEFAULT_DEVICE_ROLE) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('requestMidiCiDiscovery', { deviceRole });
}

export function onMidiCiDiscovered(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('midiCiDiscovered', callback);
  return () => hostBackend().removeEventListener(token);
}

export function setMidiCiProfile(muid, profileId, enabled) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('setMidiCiProfile', { muid, profileId, enabled: !!enabled });
}

export function onMidiCiDiscoveryStarted(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('midiCiDiscoveryStarted', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onMidiCiDiscoveryComplete(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('midiCiDiscoveryComplete', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onDeviceProfilesListed(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('deviceProfilesListed', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onDeviceProfileImported(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('deviceProfileImported', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onDeviceProfileSource(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('deviceProfileSource', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onDeviceProfileSourceValidated(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('deviceProfileSourceValidated', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onDeviceProfileSourceSaved(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('deviceProfileSourceSaved', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onDeviceRoleMappingSet(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('deviceRoleMappingSet', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onProfileParametersListed(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('profileParametersListed', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onProfileParameterDetail(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('profileParameterDetail', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onProfileParameterDetailSaved(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('profileParameterDetailSaved', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onMidiDestinationsListed(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('midiDestinationsListed', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onMidiInputsListed(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('midiInputsListed', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onDeviceTransportCapabilities(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('deviceTransportCapabilities', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onDeviceSessionState(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('deviceSessionState', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onMidiInputMessage(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('midiInputMessage', callback);
  return () => hostBackend().removeEventListener(token);
}

// The DAW playhead, pushed by the exported plugin's editor timer at 30Hz and
// only when it changes (see PlayerHost::pushHostTransport). Fields the host
// didn't report are ABSENT rather than zero — see utils/transportLayout.js's
// parseHostPosition, which has to tell "no tempo yet" from "0 bpm".
export function onHostTransport(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('hostTransport', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onSysexInputMessage(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('sysexInputMessage', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onDeviceSyncStarted(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('deviceSyncStarted', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onDeviceRequestResolved(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('deviceRequestResolved', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onDeviceRequestTimedOut(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('deviceRequestTimedOut', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onDeviceRequestContinued(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('deviceRequestContinued', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onDeviceIdentityReply(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('deviceIdentityReply', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onDeviceIdentityMismatch(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('deviceIdentityMismatch', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onDeviceIdentityOverride(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('deviceIdentityOverride', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onPresetListScanStarted(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('presetListScanStarted', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onPresetListScanUpdated(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('presetListScanUpdated', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onPresetListScans(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('presetListScans', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onBulkDumpSendStarted(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('bulkDumpSendStarted', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onBulkDumpSendUpdated(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('bulkDumpSendUpdated', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onBulkDumpSends(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('bulkDumpSends', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onMidiPreview(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('midiPreview', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onDeviceParameterSet(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('deviceParameterSet', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onRawMidiPreview(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('rawMidiPreview', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onRawMidiActionTriggered(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('rawMidiActionTriggered', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onDumpMessageParsed(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('dumpMessageParsed', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onDumpCollectionUpdated(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('dumpCollectionUpdated', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onIncomingMidiIngested(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('incomingMidiIngested', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onDeviceProfileTestsFinished(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('deviceProfileTestsFinished', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onDeviceRuntimeState(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('deviceRuntimeState', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onMidiMonitorEvents(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('midiMonitorEvents', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onDeviceDiagnostics(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('deviceDiagnostics', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Request a font import dialog. C++ emits 'fontsImported' on success. */
/* ------------------------------------------------- scripting modules (ce.ext.*) */
// Third-party scripting modules install into the APP, not into a panel — a module extends what the
// application can do, so every panel gets it. They live as .cemodule files under the user data dir;
// the host owns that directory and the WebView never touches the filesystem itself.

export function listScriptModules() {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('listScriptModules', {});
}

/** Open a file picker and install whatever the user chooses. */
export function importScriptModule() {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('importScriptModule', {});
}

/** Install a manifest we already hold — the copy an exported panel carries, typically. */
export function installScriptModule(manifest) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('installScriptModule', { manifest });
}

export function removeScriptModule(moduleId) {
  if (!isHostAvailable()) return;
  hostBackend().emitEvent('removeScriptModule', { id: moduleId });
}

export function onScriptModulesListed(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('scriptModulesListed', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onScriptModuleChanged(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('scriptModuleChanged', callback);
  return () => hostBackend().removeEventListener(token);
}

export function importFonts() {
  if (!isHostAvailable()) {
    console.warn('[bridge] No program to ask — importFonts ignored');
    return;
  }
  hostBackend().emitEvent('importFonts', {});
}

/** Request an image file browser dialog. C++ will emit 'imageBrowsed' on success. */
export function browseImage(requestId, { patterns = '', title = '' } = {}) {
  if (!isHostAvailable()) {
    console.warn('[bridge] No program to ask — browseImage ignored');
    return;
  }
  // `patterns` ("*.psd") narrows the picker for a caller that reads something other than an image.
  hostBackend().emitEvent('browseImage', { requestId, ...(patterns ? { patterns } : {}), ...(title ? { title } : {}) });
}

/** Listen for 'imageBrowsed' events. Callback receives { requestId, filePath }. */
export function onImageBrowsed(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('imageBrowsed', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Request file metadata (size, created, modified). C++ will emit 'fileInfo' with { filePath, size, created, modified }. */
export function requestFileInfo(filePath) {
  if (!isHostAvailable()) {
    console.warn('[bridge] No program to ask — requestFileInfo ignored');
    return;
  }
  hostBackend().emitEvent('requestFileInfo', { filePath });
}

/** Listen for 'fileInfo' events. Callback receives { filePath, size, created, modified }. */
export function onFileInfo(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('fileInfo', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Request a file's contents as a data URL. C++ will emit 'fileData' with { requestId, data, mimeType }. */
export function requestFileData(requestId, filePath) {
  if (!isHostAvailable()) {
    console.warn('[bridge] No program to ask — requestFileData ignored');
    return;
  }
  hostBackend().emitEvent('requestFileData', { requestId, filePath });
}

/** Listen for 'fileData' events. Callback receives { requestId, data, mimeType }. */
export function onFileData(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('fileData', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Request a native-rendered text preview for a custom font. */
export function renderFontPreview(requestId, payload) {
  if (!isHostAvailable()) {
    console.warn('[bridge] No program to ask — renderFontPreview ignored');
    return;
  }

  hostBackend().emitEvent('renderFontPreview', {
    requestId,
    ...payload,
  });
}

/** Listen for native text preview results. Callback receives { requestId, data?, error? }. */
export function onFontPreviewRendered(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('fontPreviewRendered', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Listen for 'panelSaved' events. Callback receives { panelId, filePath, name? }. */
export function onPanelSaved(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('panelSaved', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Listen for 'buildProgress' events during a VST3 build. Callback receives { line }. */
export function onBuildProgress(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('buildProgress', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Listen for the terminal 'buildComplete' event. Callback receives { ok, code, message, path }. */
export function onBuildComplete(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('buildComplete', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Listen for 'panelOpened' events. Callback receives metadata and may include data inline. */
export function onPanelOpened(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('panelOpened', callback);
  return () => hostBackend().removeEventListener(token);
}

// --- Update check ---
// One HTTP GET in C++, reported back as an event. OFF BY DEFAULT and gated on the web side before
// it ever reaches here: a check sends this machine's IP to GitHub, which is unremarkable and still
// not something the program should do on its own the first time somebody starts it.

/** Fetch the latest release. Answers on 'updateCheckResult'. In CONspire the page fetches it itself
    and hands the answer to its own listeners; the old programs fetch it in C++. */
export function checkForUpdates() {
  if (!isHostAvailable()) {
    console.warn('[bridge] No program to ask — checkForUpdates ignored');
    return;
  }
  const conspire = globalThis.window?.__conspire__;
  if (conspire) {
    fetchLatestRelease().then((answer) => conspire._deliver('updateCheckResult', JSON.stringify(answer)));
    return;
  }
  hostBackend().emitEvent('checkForUpdates', {});
}

/** Listen for 'updateCheckResult'. Callback receives { ok, release } or { ok: false, error }. */
export function onUpdateCheckResult(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('updateCheckResult', callback);
  return () => hostBackend().removeEventListener(token);
}

// --- Panel packages (.conspirepkg) ---
// A shareable panel with its images embedded. Both of these are dialogs and nothing more: the
// package text goes out as the payload, and an opened package comes back as a path that the web
// side reads through requestFileData.

/** Request a "Share Panel As" dialog. C++ emits 'panelPackageSaved' with { filePath, name, ok }. */
export function savePanelPackageAs(suggestedName, data) {
  if (!isHostAvailable()) {
    console.warn('[bridge] No program to ask — savePanelPackageAs ignored');
    return;
  }
  hostBackend().emitEvent('savePanelPackageAs', { suggestedName, data });
}

// --- Pictures (File → Export Picture, stores/pictureExport.js) ---
// The PNG goes out as base64 with the name to offer; C++ shows a save dialog for .png files and
// writes the bytes there, and answers with where (or that it could not).

/** Request a "Save Picture As" dialog. C++ emits 'pictureSaved' with { ok, filePath, cancelled }. */
export function savePictureAs(suggestedName, base64) {
  if (!isHostAvailable()) {
    console.warn('[bridge] No program to ask — savePictureAs ignored');
    return;
  }
  hostBackend().emitEvent('savePictureAs', { suggestedName, data: base64 });
}

/** Listen for 'pictureSaved'. Callback receives { ok, filePath, cancelled }. */
export function onPictureSaved(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('pictureSaved', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Request an "Open Shared Panel" dialog. C++ emits 'panelPackageOpened' with { filePath, name }. */
export function openPanelPackage() {
  if (!isHostAvailable()) {
    console.warn('[bridge] No program to ask — openPanelPackage ignored');
    return;
  }
  hostBackend().emitEvent('openPanelPackage', {});
}

/** Listen for 'panelPackageSaved'. Callback receives { filePath, name, ok }. */
export function onPanelPackageSaved(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('panelPackageSaved', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Listen for 'panelPackageOpened'. Callback receives { filePath, name, byteSize }. */
export function onPanelPackageOpened(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('panelPackageOpened', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Listen for 'openPanelPaths' events (session restore). Callback receives string[]. */
export function onOpenPanelPaths(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('openPanelPaths', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onScriptWorkspaceSaved(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('scriptWorkspaceSaved', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onScriptWorkspaceOpened(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('scriptWorkspaceOpened', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onOpenScriptWorkspacePaths(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('openScriptWorkspacePaths', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Listen for 'appSettingsLoaded' events. */
export function onAppSettingsLoaded(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('appSettingsLoaded', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Listen for 'fontsImported' events. Callback receives imported font metadata array. */
export function onFontsImported(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('fontsImported', callback);
  return () => hostBackend().removeEventListener(token);
}

// --- Hostage ---
// One command event in ({ cmd, ... }), three events out. The whole surface is
// CE/src/InstrumentHost/InstrumentHostService.h — its header comment is the contract.

/** Send one instrument-host command ({ cmd: 'getState' | 'scan' | 'addPart' | ... }). */
export function sendInstrumentHostCommand(payload) {
  if (!isHostAvailable()) {
    console.warn('[bridge] No program to ask — instrumentHost command ignored:', payload?.cmd);
    return;
  }
  hostBackend().emitEvent('instrumentHost', payload ?? {});
}

/** Full host state ({ instruments, modules, scanPaths, scanning, rack }), after every mutation. */
export function onInstrumentHostPageLayout(callback) {
  if (!isHostAvailable()) return () => {};
  const token=hostBackend().addEventListener('instrumentHostPageLayout',callback);
  return () => hostBackend().removeEventListener(token);
}

export function onInstrumentHostState(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostState', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Scan progress lines ({ line, done }); done:true means "ask for state again". */
export function onInstrumentHostScanProgress(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostScanProgress', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Auditioner progress ({ done, total, what, running }) while it plays the library. */
export function onInstrumentHostAnalysisProgress(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostAnalysisProgress', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Audition stages ({ recordId, stage, detail, phrase, bars }) — snapshot, live, silent. */
export function onInstrumentHostAudition(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostAudition', callback);
  return () => hostBackend().removeEventListener(token);
}

/** A parameter-level comparison of two saves ({ recordId, nameA, nameB, parameters, … }). */
export function onInstrumentHostVersionDiff(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostVersionDiff', callback);
  return () => hostBackend().removeEventListener(token);
}

/** The closest measured sounds to one ({ recordId, matches }). */
export function onTouchedPageCandidates(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostTouchedPage',callback);
  return () => hostBackend().removeEventListener(token);
}

export function onRecordingMatches(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostRecordingMatches',callback);
  return () => hostBackend().removeEventListener(token);
}

export function onInstrumentHostSimilar(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostSimilar', callback);
  return () => hostBackend().removeEventListener(token);
}

/** What you own and have never played, nearest first to what you reach for
    ({ enough, from, matches }). */
export function onInstrumentHostUnplayed(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostUnplayed', callback);
  return () => hostBackend().removeEventListener(token);
}

/** A record's whole line ({ recordId, rootRecordId, nodes, truncated }). */
export function onInstrumentHostRecordFamily(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostRecordFamily', callback);
  return () => hostBackend().removeEventListener(token);
}

/** What a captured rack needs before it can play here ({ recordId, parts, needing }). */
export function onInstrumentHostSubstitutes(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostSubstitutes', callback);
  return () => hostBackend().removeEventListener(token);
}

/** What the hardware is showing while it browses ({ browsing, title, rows, encoders, pads }). */
export function onInstrumentHostSurfaceBrowse(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostSurfaceBrowse', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Refused or failed commands ({ message }). */
export function onInstrumentHostError(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostError', callback);
  return () => hostBackend().removeEventListener(token);
}

/** The edition holds no more plug-ins, and somebody just tried to add one. */
export function onInstrumentHostPluginLimit(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostPluginLimit', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onInstrumentHostLineCheck(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostLineCheck', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onInstrumentHostMidiPortLearn(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostMidiPortLearn', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onInstrumentHostInputLearn(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostInputLearn', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onDrumFile(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostDrumFile',callback);
  return () => hostBackend().removeEventListener(token);
}
export function onInstrumentHostPractice(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostPractice', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Device enumeration answers ({ outputs, current, midiInputs }) to the getAudioDevices command. */
export function onInstrumentHostAudioDevices(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostAudioDevices', callback);
  return () => hostBackend().removeEventListener(token);
}

/** The Host Project manifest ({ productName, version, publisher, appId, includeStandalone,
    includeVst3 }), answered by getHostProject and after every setHostProject. */
export function onInstrumentHostProject(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostProject', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Host product build lines ({ line, done, ok? }); done:true carries the verdict. */
export function onInstrumentHostBuildProgress(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostBuildProgress', callback);
  return () => hostBackend().removeEventListener(token);
}

/** One part's full parameter registry with live values ({ partId, parameters, warnings }),
    answered by the getParameters command. */
export function onInstrumentHostParameters(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostParameters', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Coalesced parameter deltas ({ partId, changes:[{id,value,text}], gestures:[{id,phase}] })
    — vendor-editor edits and automation, drained at UI rate by the native side. */
export function onInstrumentHostParamValues(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostParamValues', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Stereo peak intervals, independent of rack/document snapshots. */
export function onInstrumentHostMeters(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostMeters', callback);
  return () => hostBackend().removeEventListener(token);
}

/** The Stage 4 library ({ records, counts, paths, query, type }), answered by getLibrary and
    after every library mutation. */
export function onInstrumentHostLibrary(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostLibrary', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Emitted only after a captured preset, chain or rack was written to the library file. */
export function onInstrumentHostLibrarySaved(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostLibrarySaved', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Emitted when a player has been made: its name and the folder it was made in. */
export function onInstrumentHostPlayerCreated(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostPlayerCreated', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Emitted when Build product finished well: { name, folder, installer } (installer empty when
 *  the product was built as its folder alone). */
export function onInstrumentHostProductBuilt(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostProductBuilt', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Emitted after a show was written: saved in the program's shows folder, or exported. */
export function onInstrumentHostShowSaved(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostShowSaved', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Emitted after something was saved in a file of its own: { what, name }. */
export function onInstrumentHostSaved(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostSaved', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Result of loading a library preset, including asynchronous instrument construction. */
export function onInstrumentHostLibraryLoad(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostLibraryLoad', callback);
  return () => hostBackend().removeEventListener(token);
}

/** MIDI arriving from any enabled input ({ device, text }) — at most one per UI tick,
    carrying the latest message. The Audio & MIDI panel's "is it even plugged in" answer. */
export function onInstrumentHostLayerNote(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostLayerNote', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onInstrumentHostMidiActivity(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostMidiActivity', callback);
  return () => hostBackend().removeEventListener(token);
}

/** MIDI health while something is wrong ({ inputs, issues }) — once a second at most, so the
    ages in the Health panel tick without the whole rack being re-announced. The same block
    travels in state as reliability.midi whenever the set of issues changes. */
export function onInstrumentHostMidiHealth(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostMidiHealth', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onInstrumentHostSurface(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostSurface', callback);
  return () => hostBackend().removeEventListener(token);
}

/** The CTRL49 display page's bytes, as the broker built them ({ labels, values, pageIndex,
    pageCount, pageKind, onKeyboard }) — sent whether or not a keyboard is there to show them. */
export function onInstrumentHostSurfaceScreen(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostSurfaceScreen', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onInstrumentHostSurfaceLayout(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostSurfaceLayout', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onInstrumentHostMidiLearn(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostMidiLearn', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onInstrumentHostParamLearn(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostParamLearn', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onInstrumentHostArpStep(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostArpStep', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Lightweight control-rate meter updates for MIDI LFOs. The full rack stays authoritative;
    this event only replaces each oscillator's transient phase and value. */
export function onInstrumentHostLfoActivity(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostLfoActivity', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Lightweight ADSR stage/value updates; authored envelope settings still arrive in state. */
export function onInstrumentHostEnvelopeActivity(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostEnvelopeActivity', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Lightweight MSEG playhead/value updates; the breakpoint curve remains authored state. */
export function onInstrumentHostMsegActivity(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostMsegActivity', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Once a beat while a song plays: where it is, and its chords. */
export function onInstrumentHostSongPlace(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostSongPlace', callback);
  return () => hostBackend().removeEventListener(token);
}

/** About ten times a second while HoSTage plays, and once when it stops: the bar and beat, and how far each block is. */
export function onInstrumentHostPlayhead(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostPlayhead', callback);
  return () => hostBackend().removeEventListener(token);
}

/** HoSTage in a DAW: the DAW's automation moved a macro or the master level. */
export function onInstrumentHostDawValues(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostDawValues', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Lightweight seeded-random phase/value updates; authored settings remain in full state. */
export function onInstrumentHostRandomModulatorActivity(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener(
    'instrumentHostRandomModulatorActivity', callback);
  return () => hostBackend().removeEventListener(token);
}

/** The Chords module playing ({ partId, chord, step, pads }): the set chord it last played,
    the progression step that plays next, and a bit per sounding pad. */
/** The MIDI modules' lights ({ partId, slots: { slotId: count } }): how many blocks each module
    has changed something in; a count that moved means it just did. */
export function onInstrumentHostModuleActivity(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostModuleActivity', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onInstrumentHostChordsLive(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostChordsLive', callback);
  return () => hostBackend().removeEventListener(token);
}

export function onInstrumentHostChordLearn(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostChordLearn', callback);
  return () => hostBackend().removeEventListener(token);
}

/** A hardware patch capture, while it runs ({ armed, partId, messages, bytes }). The counter
    is the whole feedback a person gets that the synth actually answered. */
export function onInstrumentHostHardwarePatchCapture(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostHardwarePatchCapture', callback);
  return () => hostBackend().removeEventListener(token);
}

/** A captured patch on its way back to the synth ({ partId, sent, total, done, delivered }).
    Paced by the native side, so this is progress rather than a promise. */
export function onInstrumentHostHardwarePatchSend(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostHardwarePatchSend', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Where two hardware patches differ ({ partId, recordId, nameA, nameB, identical, messagesA,
    messagesB, bytesA, bytesB, totalDifferences, truncated, differences: [{ message, offset,
    before, after }] }). Offsets, never meanings — the bytes stay unread. */
export function onInstrumentHostPatchCompare(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostPatchCompare', callback);
  return () => hostBackend().removeEventListener(token);
}

/** Asked once when a session opens carrying patches whose policy is "ask"
    ({ parts: [{ partId, patchName }] }). Nothing has been transmitted when this arrives. */
export function onInstrumentHostHardwarePatchPrompt(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostHardwarePatchPrompt', callback);
  return () => hostBackend().removeEventListener(token);
}

/** The receipt for a released activation ({ receipt }). Emitted only when a seat was actually
    released — it is the one thing the customer needs to keep, so it travels as an event rather
    than as a return value nobody sees. */
export function onInstrumentHostLicenceReceipt(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostLicenceReceipt', callback);
  return () => hostBackend().removeEventListener(token);
}

/** The §17.7 support-bundle answer
    ({ entries, includeStateBlobs, includeWorkerDumps, written?, path? }). The same
    event carries the preview and the export, because they are the same list — the difference
    is only whether a file was written, which the payload says. */
export function onInstrumentHostSupportBundle(callback) {
  if (!isHostAvailable()) return () => {};
  const token = hostBackend().addEventListener('instrumentHostSupportBundle', callback);
  return () => hostBackend().removeEventListener(token);
}
