import { reconnectScriptBinding } from '../scripting/scriptPanelBinding.js';
import { writable, derived, get } from 'svelte/store';
import {
  savePanelAs as bridgeSavePanelAs,
  savePanel as bridgeSavePanel,
  openPanel as bridgeOpenPanel,
  openPanelFile as bridgeOpenPanelFile,
  loadOpenPanels as bridgeLoadOpenPanels,
  updateOpenPanels as bridgeUpdateOpenPanels,
  onPanelSaved,
  onPanelOpened,
  onOpenPanelPaths,
  requestFileData,
  onFileData,
  buildVst3 as bridgeBuildVst3,
  onBuildProgress,
  onBuildComplete,
  sendInstrumentHostCommand,
} from '../bridge/bridge.js';
import { clog, cinfo, cwarn, cerror } from './console.js';
import { notify } from './scriptUi.js';
import { preparePanelForExport } from './panelExportPreparation.js';
import { mayExportPanelCode } from '../scripting/scriptTrust.js';
import {
  appendRunLine, beginRun, claimIdentity, finishRun, identityFor, newCopyPatch, exportIdentityPrompt,
} from './exportRuns.js';
import {
  reopenLastSession,
  autosaveEnabled,
  autosaveIntervalSeconds,
  restoreUnsavedWork,
} from './runtimePreferences.js';
import { createPerfDebugTimer, logPerfDebug } from '../utils/perfDebug.js';
import { findControlById } from '../utils/containment.js';
import { fileDataByteSize, fileDataText } from '../utils/fileDataPayload.js';
import { confirmDiscardUnsaved } from '../utils/confirmDiscard.js';
import { profileEditors } from './unsavedEditors.js';
import { runWhenIdle } from '../utils/runWhenIdle.js';
import { rememberRecentFile } from './recentFiles.js';
import { equalityWritable } from '../utils/equalityStore.js';
import { applyPanelUpdates } from './panelDocumentHelpers.js';
import { controlSetForPanel, normalizeControlSet } from '../models/controlSets.js';
import { createPanel, deserializePanel, panelOpenReport, serializePanel, uniquePanelPaths, makeGuid } from './panelModel.js';
import {
  getProjectDeviceSessionSnapshot,
  requestProjectDeviceSessionRestore,
} from './projectDeviceSession.js';
import {
  clearUnsavedSessionSnapshot,
  persistUnsavedSessionSnapshot as persistSessionSnapshot,
  readUnsavedSession,
} from './panelSessionPersistence.js';
import {
  activeComponentDocumentId,
  closeComponentDocument,
  componentDocuments,
  openComponentSurfaceWorkspace,
  setActiveComponentDocument,
} from './componentWorkspace.js';
import {
  activeScriptDocumentId,
  closeScriptWorkspaceDocument,
  markPanelBoundScriptWorkspaceSaved,
  saveActiveScriptWorkspace,
  saveActiveScriptWorkspaceAs,
  scriptDocuments,
  setActiveScriptDocument,
} from './scriptWorkspace.js';
import {
  closeScreenDocument,
  saveScreenDocument,
  screenDocuments,
  setActiveScreenDocument,
} from './screenBuilder.js';
import { withoutSettingsLinks } from '../utils/presetSettings.js';
import { DEFAULT_PLUGIN_NAME, PRODUCT_NAME } from '../product.js';

export { createPanel };

/**
 * Panel data model.
 * Each panel has: id, name, width, height, modified, filePath, controls (empty for now).
 */

let autosaveTimer = null;
let sessionRestoreInitialized = false;
const pendingOpenPanelFileTimers = new Map();
const pendingOpenPanelFiles = new Set();
let pendingManualOpenTimer = null;
let panelDataRequestCounter = 0;
const pendingPanelDataRequests = new Map();
let panelDataListenerRegistered = false;
const DPD_SPLIT_SIZE_STORAGE_KEY = 'ceditor.dpdSplitSizes.v1';

function readDesignerSplitSizes() {
  if (typeof localStorage === 'undefined') return {};
  try {
    const parsed = JSON.parse(localStorage.getItem(DPD_SPLIT_SIZE_STORAGE_KEY) || '{}');
    return parsed && typeof parsed === 'object' && !Array.isArray(parsed) ? parsed : {};
  } catch {
    return {};
  }
}

function storedDesignerSplitSize(panelId) {
  const value = Number(readDesignerSplitSizes()[String(panelId)]);
  return Number.isFinite(value) ? Math.min(0.94, Math.max(0.06, value)) : 0.5;
}

function persistDesignerSplitSize(panelId, size) {
  if (typeof localStorage === 'undefined' || panelId == null) return;
  try {
    const values = readDesignerSplitSizes();
    values[String(panelId)] = Math.min(0.94, Math.max(0.06, Number(size) || 0.5));
    localStorage.setItem(DPD_SPLIT_SIZE_STORAGE_KEY, JSON.stringify(values));
  } catch {
    // UI preference persistence is optional.
  }
}

function formatBytes(bytes) {
  const value = Number(bytes);
  if (!Number.isFinite(value) || value <= 0) return '0 B';
  if (value >= 1024 * 1024) return `${(value / (1024 * 1024)).toFixed(2)} MB`;
  if (value >= 1024) return `${(value / 1024).toFixed(1)} KB`;
  return `${Math.round(value)} B`;
}

function panelPerfLabel(name, filePath) {
  return String(name ?? filePath ?? 'panel').trim() || 'panel';
}

function finishPendingPanelTimers(filePath, label, payloadSizeBytes, extra = '') {
  const detail = `label="${label}" bytes=${formatBytes(payloadSizeBytes)}${extra ? ` ${extra}` : ''}`;
  pendingManualOpenTimer?.(detail);
  pendingManualOpenTimer = null;

  const queuedTimer = pendingOpenPanelFileTimers.get(filePath);
  queuedTimer?.(detail);
  pendingOpenPanelFileTimers.delete(filePath);
}

function ensurePanelDataListener() {
  if (panelDataListenerRegistered) return;
  panelDataListenerRegistered = true;

  onFileData((payload) => {
    const pending = pendingPanelDataRequests.get(payload?.requestId);
    if (!pending) return;

    pendingPanelDataRequests.delete(payload.requestId);

    try {
      const decodedText = fileDataText(payload);
      const byteSize = fileDataByteSize(payload);
      pending.stopTimer?.(
        `bytes=${formatBytes(byteSize)} read=${Number(payload?.readMs || 0).toFixed(1)}ms encode=${Number(payload?.encodeMs || 0).toFixed(1)}ms`
      );
      pending.resolve({
        data: decodedText,
        byteSize,
        readMs: Number(payload?.readMs),
        encodeMs: Number(payload?.encodeMs),
      });
    } catch (error) {
      pending.stopTimer?.('decode failed');
      pending.reject(error);
    }
  });
}

function requestDeferredPanelData(filePath, label) {
  ensurePanelDataListener();

  return new Promise((resolve, reject) => {
    const requestId = `panel_${++panelDataRequestCounter}`;
    logPerfDebug(`panel data request ${label}`, filePath);
    pendingPanelDataRequests.set(requestId, {
      resolve,
      reject,
      stopTimer: createPerfDebugTimer(`panel data load ${label}`),
    });
    requestFileData(requestId, filePath);
  });
}

function schedulePanelOpenHousekeeping(label) {
  setTimeout(() => {
    const stopTimer = createPerfDebugTimer(`panel post-open housekeeping ${label}`);
    persistOpenPanelPaths();
    flushUnsavedSessionSnapshot();
    stopTimer();
  }, 0);
}

function panelWithBoundScripts(panel) {
  const document = get(scriptDocuments).find((entry) => String(entry.panelId) === String(panel?.id));
  if (!document) return panel;
  const authored = Array.isArray(document.scripts) ? document.scripts : [];
  const embedded = Array.isArray(panel.scripts) ? panel.scripts : [];
  // A dirty editor wins, including an intentional deletion of every script.
  // An old empty workspace must not erase scripts loaded from a .cepanel.
  if (document.modified) return { ...panel, scripts: authored };
  // Rescue panel-bound scripts authored before the editor mirrored them into panel documents.
  if (!embedded.length && authored.length) return { ...panel, scripts: authored };
  return panel;
}

/** The document Save writes for `panel`: its scripts as the script editor has them, its device session. */
export function serializePanelDocument(panel) {
  return serializePanel(panelWithBoundScripts(panel), {
    deviceSession: getProjectDeviceSessionSnapshot(),
  });
}

/**
 * The document handed to the exporter, which is not the same document we save.
 *
 * A saved .cepanel stores each control as a diff against its type's defaults and is expanded again
 * by deserializePanel. The exported plugin never runs that code: Player/PanelValueModel.h parses
 * the .cepanel in C++ and reads Core, Behavior and Scripts directly off controls[]. A field that
 * was elided is simply absent to it. So the build payload is written in full — all but authored
 * parts, which that C++ never reads and the player page expands as it loads them.
 */
export function serializePanelForExport(panel) {
  // A preset's settings are followed in the editor only (utils/presetSettings.js): the plug-in gets the
  // settings, not which preset set them.
  return serializePanel(withoutSettingsLinks(panelWithBoundScripts(panel)), {
    deviceSession: getProjectDeviceSessionSnapshot(),
    // An in-progress capture is saved in the .cepanel and has no business in a plugin binary: the
    // player's C++ reads Core, Behavior and Scripts and has never heard of a capture session, so
    // carrying one would compile tens of KB of somebody's SysEx dumps into the build for nothing.
    captureSession: null,
    // Colour tokens resolved to literals against the panel's set — see serializePanel.
    bakeControlSet: controlSetForPanel(panel),
    elide: false,
  });
}

function restorePanelDeviceSession(panel, label) {
  if (!panel?.deviceSession) return;

  requestProjectDeviceSessionRestore(panel.deviceSession, {
    source: 'panel',
    label,
  });
}

let recoveryWarningShown = false;
function persistUnsavedSessionSnapshot({ unloading = false } = {}) {
  // The snapshot is taken NOW (the panel list as it is at this call); only the storing is
  // asynchronous. See stores/panelSessionPersistence.js for where it goes and why.
  return persistSessionSnapshot({
    panelList: get(panels),
    activeEditorTab: get(activeEditorTab),
    autosaveEnabled: get(autosaveEnabled),
    restoreUnsavedWork: get(restoreUnsavedWork),
    unloading,
  }).then((stored) => {
    if (!stored && !recoveryWarningShown) {
      recoveryWarningShown = true;
      notify(`Automatic recovery could not save your latest changes. Save your open panels to files before closing ${PRODUCT_NAME}.`, { kind: 'error', duration: 0 });
    } else if (stored) {
      recoveryWarningShown = false;
    }
    return stored;
  }).catch((error) => {
    console.error('[panels] recovery snapshot could not be stored', error);
    return false;
  });
}

/**
 * Take the recovery snapshot now, rather than at the next autosave tick. The snapshot is built
 * before this returns; storing it finishes asynchronously, in order with every other write.
 * `unloading` (the window closing) also writes a synchronous copy where it fits, because a closing
 * WebView does not promise to finish an IndexedDB write.
 */
export function flushUnsavedSessionSnapshot({ unloading = false } = {}) {
  if (autosaveTimer != null) {
    clearTimeout(autosaveTimer);
    autosaveTimer = null;
  }

  return persistUnsavedSessionSnapshot({ unloading });
}

// Autosave is suspended for the length of a preview run. A preview mutates the document — scripts
// write to it, and several component gesture handlers write to it — and all of that is put back
// when preview stops. Persisting a half-way state would mean a crash mid-preview restores a panel
// the author never authored; the last snapshot taken before preview started is the right one to
// keep. See stores/previewRehearsal.js.
let autosaveSuspended = false;

export function setAutosaveSuspended(on) {
  autosaveSuspended = on === true;
  if (!autosaveSuspended) {
    scheduleUnsavedSessionAutosave();   // resume from whatever the document looks like now
    return;
  }
  if (autosaveTimer != null) {
    clearTimeout(autosaveTimer);
    autosaveTimer = null;
  }
}

function scheduleUnsavedSessionAutosave() {
  if (autosaveTimer != null) {
    clearTimeout(autosaveTimer);
    autosaveTimer = null;
  }

  if (autosaveSuspended) return;

  if (!sessionRestoreInitialized || !get(autosaveEnabled) || !get(restoreUnsavedWork)) {
    if (!get(restoreUnsavedWork)) clearUnsavedSessionSnapshot();
    return;
  }

  autosaveTimer = setTimeout(() => {
    autosaveTimer = null;
    // WHEN THE BROWSER IS FREE, not when the timer happens to fire. Serialising the document is
    // measured in hundreds of milliseconds on a large panel, and a bare setTimeout drops that on
    // whatever the author is doing five seconds after an edit — which is a freeze in the middle of
    // a drag with no visible cause. requestIdleCallback waits for a gap instead, and its `timeout`
    // guarantees the snapshot still happens on a busy editor rather than being starved.
    //
    // flushUnsavedSessionSnapshot takes its snapshot synchronously: it runs before destructive
    // actions and on the way out, where the point is that the state captured is the current one.
    runWhenIdle(() => { persistUnsavedSessionSnapshot(); }, 2000);
  }, Math.max(5, get(autosaveIntervalSeconds)) * 1000);
}

async function restoreUnsavedSessionFromSnapshot() {
  if (!get(restoreUnsavedWork)) {
    await clearUnsavedSessionSnapshot();
    return;
  }

  const { panels: snapshot, activeEditorTab: savedActiveTab } = await readUnsavedSession();
  if (!Array.isArray(snapshot) || snapshot.length === 0) return;

  const idMap = new Map();
  const restoredPanels = snapshot
    .filter((panel) => panel && typeof panel === 'object')
    .map((panelData) => {
      const fresh = createPanel();
      const restored = {
        ...fresh,
        ...panelData,
        // The panel's own set, never the new-panel default: a snapshot from before sets is a
        // document on the base set, as a .cepanel without the key is (panelModel deserializePanel).
        controlSet: normalizeControlSet(panelData.controlSet),
        controlSets: Array.isArray(panelData.controlSets) ? panelData.controlSets : [],
        // Session IDs key tabs and must come from this run's allocator. Keeping a saved ID can
        // collide with the next opened panel; panelGuid remains the persistent document identity.
        id: fresh.id,
        modified: panelData.modified !== false,
      };

      idMap.set(panelData.id, restored.id);
      return restored;
    });

  if (restoredPanels.length === 0) return;

  panels.update((list) => [
    ...list,
    ...restoredPanels.filter((candidate) =>
      !candidate.filePath || !list.some((panel) => panel.filePath && panel.filePath === candidate.filePath)
    ),
  ]);

  const restoredActiveId = idMap.get(savedActiveTab?.id) ?? restoredPanels[restoredPanels.length - 1]?.id ?? null;

  if (restoredActiveId != null) {
    activePanelId.set(restoredActiveId);
    activeEditorTab.set({ type: 'panel', id: restoredActiveId });
    const restoredPanel = get(panels).find((panel) => panel.id === restoredActiveId);
    maybeAutoOpenComponentDesigner(restoredPanel);
  }
}

/** Currently selected component ids (Set). Empty = panel is selected. */
export const selectedComponentIds = writable(new Set());

/** Backward-compatible: first selected id or null */
export const selectedComponentId = derived(
  selectedComponentIds,
  ($ids) => $ids.size > 0 ? [...$ids][0] : null
);

/** Key object id — the most recently clicked component in a multi-select */
export const keyObjectId = writable(null);

/** Selection helpers */
export function selectComponent(id, addToSelection = false) {
  if (id == null) return;

  if (addToSelection) {
    selectedComponentIds.update(ids => {
      const next = new Set(ids);
      if (next.has(id)) next.delete(id); else next.add(id);
      return next;
    });
  } else {
    selectedComponentIds.set(new Set([id]));
  }
  keyObjectId.set(id);
}

export function clearSelection() {
  selectedComponentIds.set(new Set());
  keyObjectId.set(null);
}

export function isSelected(id) {
  return get(selectedComponentIds).has(id);
}

/**
 * Active multi-drag delta — applied visually to all selected components during drag.
 *
 * Object-valued, and set to the idle value at the end of EVERY drag whether or not a multi-drag
 * happened — which a plain writable turns into a notification, because safe_not_equal cannot see
 * that two objects hold the same numbers. The same defect that made selecting a control cost
 * 200 ms (utils/equalityStore.js); here it is worth a single callback, and it is fixed because it
 * is the same bug rather than because the measurement demanded it.
 */
// `followers`: the controls attached to what is dragged that are not selected themselves (a knob's
// Labels, utils/attachedLabels.js), which follow it on screen as the selection does.
export const multiDragDelta = equalityWritable(
  { x: 0, y: 0, active: false, followers: null },
  (a, b) => a?.x === b?.x && a?.y === b?.y && a?.active === b?.active && a?.followers === b?.followers,
);

/** Editor zoom state */
export const editorZoom = writable(100);
export const editorZoomIncrement = writable(10);

/** All open panels */
export const panels = writable([]);
// Register before runtime-derived stores so a recycled id cannot target another panel.
let reconnectingScriptBindings = false;
function reconnectScriptDocuments() {
 if (reconnectingScriptBindings) return;
 const documents=get(scriptDocuments), list=get(panels);
 const next=documents.map(doc=>reconnectScriptBinding(doc,list));
 if (next.some((doc,index)=>doc!==documents[index])) {
  reconnectingScriptBindings=true;
  try { scriptDocuments.set(next); } finally { reconnectingScriptBindings=false; }
 }
}
panels.subscribe(reconnectScriptDocuments);
scriptDocuments.subscribe(reconnectScriptDocuments);

/** ID of the active (visible) panel */
export const activePanelId = writable(null);

/** Whether the global Settings editor tab is open */
export const settingsTabOpen = writable(false);
/** Settings page requested by a menu or a contextual "Manage" link. */
export const settingsSection = writable('general');
export const instrumentHostTabOpen = writable(false);
/** Whether the Documentation tab is open. The manual's place (tab or its own window) and what it
 *  shows are stores/documentation.js's; only the tab itself lives here, beside its siblings. */
export const documentationTabOpen = writable(false);

// The CTRL49 belongs to HoSTage while its tab is open, and goes back to its own screen when the
// tab closes — not only when the whole program exits. Sent on changes only, and never before the
// tab has been open once, so starting CEditor does not start the host just to say "not now".
let instrumentHostTabWasOpen = false;
instrumentHostTabOpen.subscribe((open) => {
  if (open === instrumentHostTabWasOpen) return;
  instrumentHostTabWasOpen = open;
  sendInstrumentHostCommand({ cmd: 'setSurfaceActive', active: open });
});

/** Open device profile editor tabs */
export const deviceProfileTabs = writable([]);

/**
 * Open Animation Designer tabs (components/animationDesigner/AnimationDesigner.svelte), by the id
 * of the panel each edits: one a panel, as the script workspace is. The tab is a view of its panel's
 * scenes and animations and writes them by the panel's id; it is never the active panel, so paste,
 * insert and delete never reach a panel nobody can see. Closing the panel closes it.
 */
export const animationDesignerTabs = writable([]);

/** Active editor tab descriptor: { type: 'panel'|'settings'|'documentation'|'instrumentHost'|'deviceProfile'|'component'|'script'|'screen'|'animation', id } */
export const activeEditorTab = writable({ type: 'panel', id: null });

/** Per-panel Device Profile Designer companions keyed by panel id. */
export const panelDesignerSplits = writable({});

export const activePanelDesignerSplit = derived(
  [panelDesignerSplits, activeEditorTab],
  ([$panelDesignerSplits, $activeEditorTab]) => {
    const panelId = $activeEditorTab?.type === 'panel' ? $activeEditorTab.id : null;
    return panelId != null ? ($panelDesignerSplits?.[panelId] ?? null) : null;
  }
);

/** Active panel id with fallback resolution when selection state lags behind open panels. */
export const resolvedActivePanelId = derived(
  [panels, activePanelId, activeEditorTab],
  ([$panels, $activePanelId, $activeEditorTab]) =>
    resolvePanelSelection($panels, $activePanelId, $activeEditorTab)?.id ?? null
);

/** Panel targeted by the script RUNTIME. On a script tab this is the script
 *  document's bound panel — an explicit binding, not "whatever panel tab sits
 *  behind the workspace". Everywhere else it matches resolvedActivePanelId.
 *  Panel-editing commands (undo, paste, insert) must keep using
 *  resolvedActivePanelId, which is null on script tabs. */
export const scriptRuntimePanelId = derived(
  [panels, activePanelId, activeEditorTab, scriptDocuments],
  ([$panels, $activePanelId, $tab, $scriptDocuments]) => {
    if ($tab?.type === 'script') {
      const doc = $scriptDocuments.find((d) => d.id === $tab.id);
      const boundId = doc?.panelId ?? null;
      return $panels.find((p) => String(p.id) === String(boundId))?.id ?? null;
    }
    return resolvePanelSelection($panels, $activePanelId, $tab)?.id ?? null;
  }
);

/** All editor tabs shown in the top tab bar */
export const editorTabs = derived(
  [panels, settingsTabOpen, instrumentHostTabOpen, deviceProfileTabs, componentDocuments, scriptDocuments, screenDocuments, documentationTabOpen, animationDesignerTabs],
  ([$panels, $settingsTabOpen, $instrumentHostTabOpen, $deviceProfileTabs, $componentDocuments, $scriptDocuments, $screenDocuments, $documentationTabOpen, $animationDesignerTabs]) => {
    const tabs = $panels.map(panel => ({
      id: panel.id,
      tabType: 'panel',
      name: panel.name,
      modified: panel.modified,
    }));

    if ($settingsTabOpen) {
      tabs.push({
        id: 'settings',
        tabType: 'settings',
        name: 'Settings',
        modified: false,
      });
    }

    if ($instrumentHostTabOpen) {
      tabs.push({
        id: 'instrumentHost',
        tabType: 'instrumentHost',
        name: 'Hostage',
        modified: false,
      });
    }

    if ($documentationTabOpen) {
      tabs.push({
        id: 'documentation',
        tabType: 'documentation',
        name: 'Documentation',
        modified: false,
      });
    }

    for (const profileTab of $deviceProfileTabs) {
      tabs.push({
        id: profileTab.id,
        tabType: 'deviceProfile',
        name: profileTab.name || `Profile: ${profileTab.id}`,
        modified: profileTab.modified === true,
      });
    }

    for (const componentDocument of $componentDocuments) {
      tabs.push({
        id: componentDocument.id,
        tabType: 'component',
        name: componentDocument.name || 'Untitled Component',
        modified: componentDocument.modified === true,
      });
    }

    for (const scriptDocument of $scriptDocuments) {
      tabs.push({
        id: scriptDocument.id,
        tabType: 'script',
        name: scriptDocument.name || 'Untitled Script Workspace',
        modified: scriptDocument.modified === true,
      });
    }

    for (const screenDocument of $screenDocuments) {
      tabs.push({
        id: screenDocument.id,
        tabType: 'screen',
        name: screenDocument.name || 'Untitled Screen',
        modified: screenDocument.modified === true,
      });
    }

    // The Animation Designer edits its panel: the panel's dirty dot is its own.
    for (const panelId of $animationDesignerTabs) {
      const panel = $panels.find((entry) => entry.id === panelId);
      if (!panel) continue;
      tabs.push({ id: panelId, tabType: 'animation', name: `Animation · ${panel.name}`, modified: false });
    }

    return tabs;
  }
);

function resolvePanelSelection(list, activeId, tab) {
  if (!Array.isArray(list) || list.length === 0) return null;
  if (tab?.type === 'settings') return null;
  if (tab?.type === 'instrumentHost') return null;
  if (tab?.type === 'documentation') return null;
  if (tab?.type === 'component') return null;
  if (tab?.type === 'deviceProfile') return null;
  // Script tabs edit script documents, not panels. Falling through here made
  // every panel-scoped command (undo, paste, insert) silently hit an
  // off-screen panel while a script workspace was in front.
  if (tab?.type === 'script') return null;
  if (tab?.type === 'screen') return null;
  // The Animation Designer writes its panel by id (components/animationDesigner), and has undo of
  // its own (registerHistoryContext); it is not the panel, for the reason above.
  if (tab?.type === 'animation') return null;

  const panelFromTab = tab?.type === 'panel'
    ? list.find((panel) => panel.id === tab.id) ?? null
    : null;
  const panelFromActiveId = list.find((panel) => panel.id === activeId) ?? null;

  return panelFromTab ?? panelFromActiveId ?? list[list.length - 1] ?? null;
}

/** The active panel object (derived) */
export const activePanel = derived(
  [panels, activePanelId, activeEditorTab],
  ([$panels, $activePanelId, $activeEditorTab]) =>
    resolvePanelSelection($panels, $activePanelId, $activeEditorTab)
);

function firstCustomComponent(panel) {
  return (panel?.controls ?? []).find((control) =>
    control?._children?.Core?.controlType === 'CustomComponent'
  ) ?? null;
}

function maybeAutoOpenComponentDesigner(panel) {
  if (panel?._codexAutoOpenComponentDesigner !== true) return;
  const customControl = firstCustomComponent(panel);
  const customId = customControl?._children?.Core?.id;
  if (!customId) return;

  queueMicrotask(() => {
    activePanelId.set(panel.id);
    activeEditorTab.set({ type: 'panel', id: panel.id });
    selectComponent(customId);
    openComponentSurfaceWorkspace();
  });
}

/** Add a new panel and make it active */
export function addPanel(panel = null) {
  const p = panel ?? createPanel();
  clearSelection();
  panels.update(list => [...list, p]);
  activePanelId.set(p.id);
  activeEditorTab.set({ type: 'panel', id: p.id });
  maybeAutoOpenComponentDesigner(p);
  return p;
}

/**
 * Open the global Settings editor tab and activate it, on `section` when one is named. Without one
 * it stays on the section it was on: clicking its tab after visiting a panel called this with none,
 * and it went back to General every time.
 */
export function openSettingsTab(section = '') {
  if (section) settingsSection.set(String(section));
  settingsTabOpen.set(true);
  activeEditorTab.set({ type: 'settings', id: 'settings' });
  clearSelection();
}

/** Open the global Hostage workspace tab and activate it */
export function openInstrumentHostTab() {
  instrumentHostTabOpen.set(true);
  activeEditorTab.set({ type: 'instrumentHost', id: 'instrumentHost' });
  clearSelection();
}

/** Close the global Hostage workspace tab */
export function closeInstrumentHostTab() {
  instrumentHostTabOpen.set(false);

  const panelId = get(activePanelId);
  if (panelId != null) {
    activeEditorTab.set({ type: 'panel', id: panelId });
  } else if (get(settingsTabOpen)) {
    activeEditorTab.set({ type: 'settings', id: 'settings' });
  } else {
    activeEditorTab.set({ type: 'panel', id: null });
  }
}

/** Open the Documentation tab and bring it to the front. What it shows: stores/documentation.js. */
export function openDocumentationTab() {
  documentationTabOpen.set(true);
  activeEditorTab.set({ type: 'documentation', id: 'documentation' });
}

/** Close the Documentation tab, falling back to the panel, then Settings, then Hostage. */
export function closeDocumentationTab() {
  const wasActive = get(activeEditorTab)?.type === 'documentation';
  documentationTabOpen.set(false);
  if (!wasActive) return;

  const panelId = get(activePanelId);
  if (panelId != null) {
    activeEditorTab.set({ type: 'panel', id: panelId });
  } else if (get(settingsTabOpen)) {
    activeEditorTab.set({ type: 'settings', id: 'settings' });
  } else if (get(instrumentHostTabOpen)) {
    activeEditorTab.set({ type: 'instrumentHost', id: 'instrumentHost' });
  } else {
    activeEditorTab.set({ type: 'panel', id: null });
  }
}

/** Close the global Settings editor tab */
export function closeSettingsTab() {
  settingsTabOpen.set(false);

  const panelId = get(activePanelId);
  if (panelId != null) {
    activeEditorTab.set({ type: 'panel', id: panelId });
  } else {
    activeEditorTab.set({ type: 'panel', id: null });
  }
}

/** Open a device profile designer beside the active panel. */
export function openDeviceProfileTab(profile) {
  const id = String(profile?.id ?? '').trim();
  if (!id) return;
  const currentPanelId = get(activePanelId);
  const name = profile?.name || `Profile: ${id}`;

  ensureDeviceProfileTab(id, name);

  if (currentPanelId != null) {
    panelDesignerSplits.update((splits) => ({
      ...splits,
      [currentPanelId]: {
        profileId: id,
        profileName: name,
        orientation: splits?.[currentPanelId]?.orientation ?? 'vertical',
        deviceOnLeft: splits?.[currentPanelId]?.deviceOnLeft ?? true,
        designerSize: splits?.[currentPanelId]?.designerSize ?? storedDesignerSplitSize(currentPanelId),
      },
    }));
    activeEditorTab.set({ type: 'panel', id: currentPanelId });
  }
  clearSelection();
}

/** Open a standalone Device Profile Designer tab for MIDI CC, NRPN, and SysEx authoring. */
export function openStandaloneDeviceProfileTab(profile) {
  const id = String(profile?.id ?? '').trim();
  if (!id) return null;
  const name = profile?.name || `Profile: ${id}`;
  ensureDeviceProfileTab(id, name);
  activeEditorTab.set({ type: 'deviceProfile', id });
  clearSelection();
  return { id, name };
}

/** Update the active panel's already-open DPD companion to a different profile. */
export function syncOpenDeviceProfileDesigner(profile) {
  const id = String(profile?.id ?? '').trim();
  if (!id) return;
  const currentPanelId = get(activePanelId);
  if (currentPanelId == null) return;

  const currentSplit = get(panelDesignerSplits)?.[currentPanelId];
  if (!currentSplit) return;

  const name = profile?.name || `Profile: ${id}`;

  panelDesignerSplits.update((splits) => ({
    ...splits,
    [currentPanelId]: {
      ...splits[currentPanelId],
      profileId: id,
      profileName: name,
    },
  }));
}

function ensureDeviceProfileTab(id, name) {
  deviceProfileTabs.update((tabs) => {
    const existing = tabs.find((tab) => tab.id === id);
    if (existing) {
      return tabs.map((tab) =>
        tab.id === id
          ? { ...tab, name: name || tab.name || `Profile: ${id}` }
          : tab
      );
    }

    return [
      ...tabs,
      {
        id,
        name,
        modified: false,
      },
    ];
  });
}

/** Close a device profile editor tab. It asks first when its Designer has unsaved changes, as
 *  every other tab does (stores/unsavedEditors.js); returns false when the user keeps it open. */
export function closeDeviceProfileTab(id) {
  const unsaved = profileEditors(id).find((entry) => { try { return entry.isDirty?.() === true; } catch { return false; } });
  if (unsaved && !confirmDiscardUnsaved(unsaved.name?.() ?? get(deviceProfileTabs).find((tab) => tab.id === id)?.name)) return false;
  const closingActive = get(activeEditorTab)?.type === 'deviceProfile' && get(activeEditorTab)?.id === id;
  deviceProfileTabs.update((tabs) => tabs.filter((tab) => tab.id !== id));
  panelDesignerSplits.update((splits) => {
    const next = { ...splits };
    for (const [panelId, split] of Object.entries(next)) {
      if (split?.profileId === id) delete next[panelId];
    }
    return next;
  });

  if (closingActive) {
    const panelId = get(activePanelId);
    if (panelId != null) {
      activeEditorTab.set({ type: 'panel', id: panelId });
    } else if (get(settingsTabOpen)) {
      activeEditorTab.set({ type: 'settings', id: 'settings' });
    } else if (get(instrumentHostTabOpen)) {
      activeEditorTab.set({ type: 'instrumentHost', id: 'instrumentHost' });
    } else {
      activeEditorTab.set({ type: 'panel', id: null });
    }
  }
  return true;
}

export function swapEditorSplit() {
  const activeTab = get(activeEditorTab);
  const panelId = activeTab?.type === 'panel' ? activeTab.id : get(activePanelId);
  if (panelId == null) return;
  panelDesignerSplits.update((splits) => {
    const split = splits?.[panelId];
    if (!split) return splits;
    return {
      ...splits,
      [panelId]: {
        ...split,
        deviceOnLeft: !split.deviceOnLeft,
      },
    };
  });
}

export function toggleEditorSplitOrientation() {
  const activeTab = get(activeEditorTab);
  const panelId = activeTab?.type === 'panel' ? activeTab.id : get(activePanelId);
  if (panelId == null) return;
  panelDesignerSplits.update((splits) => {
    const split = splits?.[panelId];
    if (!split) return splits;
    return {
      ...splits,
      [panelId]: {
        ...split,
        orientation: split.orientation === 'horizontal' ? 'vertical' : 'horizontal',
      },
    };
  });
}

export function setPanelDesignerSplitSize(panelId, designerSize) {
  if (panelId == null) return;
  const size = Math.min(0.94, Math.max(0.06, Number(designerSize) || 0.5));
  persistDesignerSplitSize(panelId, size);
  panelDesignerSplits.update((splits) => {
    const split = splits?.[panelId];
    if (!split) return splits;
    return {
      ...splits,
      [panelId]: {
        ...split,
        designerSize: size,
      },
    };
  });
}

export function openTabToSide(tab) {
  if (!tab) return;
  const current = get(activeEditorTab);
  const panelId = current?.type === 'panel' ? current.id : get(activePanelId);
  if ((tab.tabType === 'deviceProfile' || tab.type === 'deviceProfile') && panelId != null) {
    const profileId = tab.id;
    panelDesignerSplits.update((splits) => ({
      ...splits,
      [panelId]: {
        profileId,
        profileName: tab.name || `Profile: ${profileId}`,
        orientation: splits?.[panelId]?.orientation ?? 'vertical',
        deviceOnLeft: splits?.[panelId]?.deviceOnLeft ?? true,
        designerSize: splits?.[panelId]?.designerSize ?? storedDesignerSplitSize(panelId),
      },
    }));
    activeEditorTab.set({ type: 'panel', id: panelId });
    clearSelection();
  }
  // Nothing else opens to the side: a device profile beside its panel is the one split there is.
  // A general split of any two tabs was kept here as a layout nothing drew, so a script tab and
  // its panel were never on screen together, whatever the script editor's comments said.
}

/** Close a CTRL49 Screen Builder tab. It asks first when the screen has unsaved changes, as a
 *  panel's tab does (Ctrl+W used to close one without a word, while the tab's × did nothing at
 *  all: the tab bar sent it to closePanel, which knows no screens). Returns false when the user
 *  keeps it open. */
export function closeScreenTab(id) {
  const closing = get(screenDocuments).find((doc) => doc.id === id);
  if (closing?.modified && !confirmDiscardUnsaved(closing.name)) return false;
  closeScreenDocument(id);
  const active = get(activeEditorTab);
  if (active?.type === 'screen' && active?.id === id) {
    activeEditorTab.set({ type: 'panel', id: get(activePanelId) ?? null });
  }
  return true;
}

/** Close a panel by id. Prompts when the panel has unsaved changes; returns
 *  false when the user keeps the panel open. */
export function closePanel(id) {
  const closing = get(panels).find((p) => p.id === id);
  if (closing?.modified && !confirmDiscardUnsaved(closing.name)) return false;
  if (get(activePanelId) === id || (get(activeEditorTab)?.type === 'panel' && get(activeEditorTab)?.id === id)) clearSelection();

  panelDesignerSplits.update((splits) => {
    if (!splits || !(id in splits)) return splits;
    const next = { ...splits };
    delete next[id];
    return next;
  });
  // Its Animation Designer goes with it: a designer of a panel that is not open edits nothing.
  if (get(animationDesignerTabs).includes(id)) closeAnimationDesigner(id, { toPanel: false });

  panels.update(list => {
    const idx = list.findIndex(p => p.id === id);
    const newList = list.filter(p => p.id !== id);
    const wasActivePanelTab = get(activeEditorTab)?.type === 'panel' && get(activeEditorTab)?.id === id;

    // If we closed the active tab, activate an adjacent one
    activePanelId.update(activeId => {
      if (activeId !== id) return activeId;
      if (newList.length === 0) return null;
      // Prefer the tab to the left, or the first remaining
      const newIdx = Math.min(idx, newList.length - 1);
      return newList[newIdx].id;
    });

    if (wasActivePanelTab) {
      const nextPanelId = newList.length > 0
        ? newList[Math.min(idx, newList.length - 1)].id
        : null;

      if (nextPanelId != null) {
        activeEditorTab.set({ type: 'panel', id: nextPanelId });
      } else if (get(settingsTabOpen)) {
        activeEditorTab.set({ type: 'settings', id: 'settings' });
      } else if (get(instrumentHostTabOpen)) {
        activeEditorTab.set({ type: 'instrumentHost', id: 'instrumentHost' });
      } else {
        activeEditorTab.set({ type: 'panel', id: null });
      }
    }

    return newList;
  });

  // Update persisted open panel paths
  persistOpenPanelPaths();
  flushUnsavedSessionSnapshot();
  return true;
}

/**
 * The control that was selected on a panel when a script tab took over from it: `{ panelId, id }`,
 * or null. Every tab switch clears the selection (setActiveEditorTab), so without this the script
 * editor's Panel file screen (editor/PanelFileView.svelte) could not open on the control someone had
 * just been looking at, which is how they get there: select it, then Script Editor in the Look bar.
 */
export const selectionBeforeScriptTab = writable(null);

/**
 * A control picked in a script tab to be its panel's selection: `{ panelId, id }`, or null. The
 * script editor's Values tab picks one from a row that names a control (Select, beside it).
 *
 * A script tab shows no canvas, and every tab switch clears the selection, so the way back to the
 * panel would clear a selection made there. Nor is the selection set while the script tab is in
 * front: a change of selection lets go of the display panel's colour and gradient targets
 * (colorTarget.js, gradientTarget.js), which would end an edit the Values tab has open in them. So
 * the pick is held here, and the control is selected once its panel's tab is in front, whichever
 * way it gets there (the tab bar, closing the script tab). A pick for another panel waits for that
 * panel; a newer pick replaces it. The Panel file screen opens on it, as it opens on the control
 * selected when the script tab took over.
 */
export const panelSelectionPick = writable(null);

/** Select control `id` on panel `panelId` when that panel's tab is next in front. An `id` of null
 *  takes back the pick made for that panel. */
export function pickPanelSelection(panelId, id) {
  if (panelId == null) return;
  if (id == null || id === '') {
    if (String(get(panelSelectionPick)?.panelId) === String(panelId)) panelSelectionPick.set(null);
    return;
  }
  panelSelectionPick.set({ panelId, id });
}

/** Switch to a panel by id */
export function setActivePanel(id) {
  const nextTab = { type: 'panel', id };
  if (get(activeEditorTab)?.type !== 'panel' || get(activePanelId) !== id) clearSelection();
  activePanelId.set(id);
  activeEditorTab.set(nextTab);
}

/** Switch to any editor tab by descriptor */
export function setActiveEditorTab(tab) {
  if (!tab) return;

  if (tab.tabType === 'settings' || tab.type === 'settings' || tab.id === 'settings') {
    openSettingsTab();
    return;
  }

  if (tab.tabType === 'instrumentHost' || tab.type === 'instrumentHost') {
    openInstrumentHostTab();
    return;
  }

  if (tab.tabType === 'documentation' || tab.type === 'documentation') {
    openDocumentationTab();
    return;
  }

  if (tab.tabType === 'deviceProfile' || tab.type === 'deviceProfile') {
    const nextTab = { type: 'deviceProfile', id: tab.id };
    activeEditorTab.set(nextTab);
    clearSelection();
    return;
  }

  if (tab.tabType === 'component' || tab.type === 'component') {
    const nextTab = { type: 'component', id: tab.id };
    activeEditorTab.set(nextTab);
    setActiveComponentDocument(tab.id);
    clearSelection();
    return;
  }

  if (tab.tabType === 'script' || tab.type === 'script') {
    // Read before the tab changes: on a script tab there is no active panel to ask.
    const fromPanelId = get(resolvedActivePanelId);
    if (fromPanelId != null) {
      const [selectedId] = get(selectedComponentIds);
      selectionBeforeScriptTab.set(selectedId != null ? { panelId: fromPanelId, id: selectedId } : null);
    }
    const nextTab = { type: 'script', id: tab.id };
    activeEditorTab.set(nextTab);
    setActiveScriptDocument(tab.id);
    clearSelection();
    return;
  }

  if (tab.tabType === 'screen' || tab.type === 'screen') {
    const nextTab = { type: 'screen', id: tab.id };
    activeEditorTab.set(nextTab);
    setActiveScreenDocument(tab.id);
    clearSelection();
    return;
  }

  if (tab.tabType === 'animation' || tab.type === 'animation') {
    activeEditorTab.set({ type: 'animation', id: tab.id });
    clearSelection();
    return;
  }

  const panelId = tab.id ?? null;
  if (panelId != null) {
    setActivePanel(panelId);
  } else if (tab.tabType === 'panel' || tab.type === 'panel') {
    activeEditorTab.set({ type: 'panel', id: null });
    clearSelection();
  }
}

/** Close whichever editor tab is currently active */
export function closeActiveEditorTab() {
  const tab = get(activeEditorTab);
  if (!tab) return;

  if (tab.type === 'settings') {
    closeSettingsTab();
    return;
  }

  if (tab.type === 'instrumentHost') {
    closeInstrumentHostTab();
    return;
  }

  if (tab.type === 'documentation') {
    closeDocumentationTab();
    return;
  }

  if (tab.type === 'deviceProfile') {
    closeDeviceProfileTab(tab.id);
    return;
  }

  if (tab.type === 'component') {
    closeComponentDocument(tab.id);
    const nextComponentId = get(activeComponentDocumentId);
    if (nextComponentId) {
      activeEditorTab.set({ type: 'component', id: nextComponentId });
    } else if (get(activePanelId) != null) {
      activeEditorTab.set({ type: 'panel', id: get(activePanelId) });
    } else {
      activeEditorTab.set({ type: 'panel', id: null });
    }
    return;
  }

  if (tab.type === 'script') {
    closeScriptWorkspaceDocument(tab.id);
    const nextScriptId = get(activeScriptDocumentId);
    if (nextScriptId) {
      activeEditorTab.set({ type: 'script', id: nextScriptId });
    } else if (get(activePanelId) != null) {
      activeEditorTab.set({ type: 'panel', id: get(activePanelId) });
    } else {
      activeEditorTab.set({ type: 'panel', id: null });
    }
    return;
  }

  if (tab.type === 'screen') {
    closeScreenTab(tab.id);
    return;
  }

  if (tab.type === 'animation') {
    closeAnimationDesigner(tab.id);
    return;
  }

  if (tab.type === 'panel' && tab.id != null) {
    closePanel(tab.id);
    return;
  }

  const resolvedPanelId = get(resolvedActivePanelId);
  if (resolvedPanelId != null) {
    closePanel(resolvedPanelId);
  }
}

/** Open the Animation Designer on a panel (the active one when none is named), or go to it. */
export function openAnimationDesigner(panelId = get(resolvedActivePanelId)) {
  if (panelId == null || !get(panels).some((panel) => panel.id === panelId)) return false;
  animationDesignerTabs.update((list) => (list.includes(panelId) ? list : [...list, panelId]));
  activeEditorTab.set({ type: 'animation', id: panelId });
  clearSelection();
  return true;
}

/** Close a panel's Animation Designer; in front, its panel comes back unless `toPanel` is false. */
export function closeAnimationDesigner(panelId, { toPanel = true } = {}) {
  animationDesignerTabs.update((list) => list.filter((id) => id !== panelId));
  const tab = get(activeEditorTab);
  if (tab?.type !== 'animation' || tab.id !== panelId) return;
  const panelOpen = toPanel && get(panels).some((panel) => panel.id === panelId);
  if (panelOpen) setActivePanel(panelId);
  else activeEditorTab.set({ type: 'panel', id: get(activePanelId) ?? null });
}

/** Update a panel's properties */
export function updatePanel(id, updates) {
  panels.update((list) =>
    list.map((panel) => (panel.id === id ? applyPanelUpdates(panel, updates) : panel))
  );
}

// --- Save / Open actions ---

/** Save the active panel. If it has no filePath, triggers Save As. */
export function savePanelById(id, forceSaveAs = false) {
  const panel = get(panels).find((entry) => String(entry.id) === String(id));
  if (!panel) return;

  if (panel.filePath && !forceSaveAs) {
    bridgeSavePanel(String(panel.id), panel.filePath, serializePanelDocument(panel));
  } else {
    bridgeSavePanelAs(String(panel.id), serializePanelDocument(panel));
  }
}

export function saveActivePanel() {
  const panel = get(activePanel);
  if (panel) savePanelById(panel.id);
}

/** Save the active panel with a file dialog. */
export function saveActivePanelAs() {
  const panel = get(activePanel);
  if (panel) savePanelById(panel.id, true);
}

/** Save a bound script tab into its panel; an unbound workspace keeps its own file. */
export function saveActiveEditorDocument({ saveAs = false } = {}) {
  const tab = get(activeEditorTab);
  if (tab?.type === 'screen') {
    saveScreenDocument(tab.id, { saveAs });
    return;
  }
  // The Animation Designer edits its panel's scenes and animations: Save saves that panel.
  if (tab?.type === 'animation') {
    savePanelById(tab.id, saveAs);
    return;
  }
  if (tab?.type === 'script') {
    const document = get(scriptDocuments).find((entry) => entry.id === tab.id);
    const panel = get(panels).find((entry) => String(entry.id) === String(document?.panelId));
    if (panel) savePanelById(panel.id, saveAs);
    else if (saveAs) saveActiveScriptWorkspaceAs();
    else saveActiveScriptWorkspace();
    return;
  }
  if (saveAs) saveActivePanelAs();
  else saveActivePanel();
}

// --- In-app VST3 build (Build menu → "Build VST3") -------------------------------------------
// Drives the same exporter the CLI uses (tools/scripts/export-panel-vst3.mjs) from inside the
// editor: C++ writes the serialized panel to a temp .cepanel, runs npm build + cmake, and streams
// the log back. Output is surfaced in the global console (ConsolePanel).
let buildListenersReady = false;
let buildInFlight = false;

function ensureBuildListeners() {
  if (buildListenersReady) return;
  buildListenersReady = true;
  onBuildProgress((p) => {
    const line = p?.line;
    if (line == null || !String(line).length) return;
    clog('[vst3]', String(line));
    // Also captured per run. The console is where every subsystem's chatter goes, and a build's
    // output interleaved with MIDI traffic is not a build log — see stores/exportRuns.js.
    appendRunLine(String(line));
  });
  onBuildComplete((r) => {
    buildInFlight = false;
    if (r?.ok) cinfo('[vst3] ✓ Build complete →', r.path ?? '(see export-out/)');
    else cerror('[vst3] ✗ Build failed:', r?.message ?? `exit ${r?.code ?? '?'}`);
    finishRun({
      ok: r?.ok === true,
      path: r?.path ?? '',
      message: r?.message ?? (r?.ok ? '' : `exit ${r?.code ?? '?'}`),
    });
  });
}

/**
 * Build the active panel into a VST3. Returns true if a build was started. Requires the JUCE
 * backend (no-op in plain-browser dev). Reuses the panel's stable GUID, minting + persisting one
 * the first time so re-exports keep the same plugin identity.
 */
export function buildActivePanelVst3({ identityChoice = null } = {}) {
  let panel = get(activePanel);
  if (!panel) { cwarn('[vst3] No active panel to build.'); return false; }
  if (!mayExportPanelCode(panel)) {
    notify('Enable this panel’s scripts before exporting executable code.', { kind: 'warn' });
    return false;
  }
  if (buildInFlight) { cwarn('[vst3] A build is already running.'); return false; }

  ensureBuildListeners();

  // The identity fork (export plan D1). The collision that matters is not two panels picking the
  // same random GUID — it is a .cepanel being COPIED: export the copy and it takes over the
  // original plugin's identity, silently replacing it in every project that loaded it. `ask` is
  // returned only for that case, so the ordinary re-export still runs without a question.
  const decision = identityFor(panel);
  if (decision.action === 'ask' && identityChoice === null) {
    exportIdentityPrompt.set({ panelId: panel.id, decision });
    cwarn(`[vst3] ${decision.reason}. Choose Update or New copy on the Export tab.`);
    return { needsChoice: true, decision };
  }

  exportIdentityPrompt.set(null);
  let guid = panel.panelGuid;
  if (identityChoice === 'new') {
    const patch = newCopyPatch(panel, makeGuid);
    guid = patch.panelGuid;
    updatePanel(panel.id, patch);
    panel = { ...panel, ...patch };
    cinfo(`[vst3] New independent plugin identity — exporting as "${patch.exportSettings.pluginName}".`);
  } else if (!guid) {
    guid = makeGuid();
    updatePanel(panel.id, { panelGuid: guid }); // persist identity into the document
  }

  // Claimed BEFORE the build, not after: a failed first export would otherwise leave the panel
  // holding a GUID nothing has claimed, and the next export of a copy of it would read as "adopt"
  // rather than "ask" — which is exactly the collision this is here to catch.
  claimIdentity({
    guid,
    panelId: String(panel.id),
    panelPath: panel.filePath ?? '',
    productName: panel.exportSettings?.pluginName?.trim() || String(panel.name ?? ''),
  });

  // Match the exporter's choice (Export settings pluginName overrides the panel name) so the
  // streamed "Build complete → path" reflects the real output file.
  const pluginName = panel.exportSettings?.pluginName?.trim();
  const productName = pluginName || String(panel.name || DEFAULT_PLUGIN_NAME).trim() || DEFAULT_PLUGIN_NAME;
  buildInFlight = true;
  beginRun({
    panelId: String(panel.id),
    panelPath: panel.filePath ?? '',
    panelName: String(panel.name ?? ''),
    productName,
    guid,
    format: 'VST3',
  });
  cinfo(`[vst3] Preparing "${productName}" for export…`);
  // Serialize with the GUID merged in so the temp .cepanel carries it too (harmless if unused).
  preparePanelForExport(serializePanelForExport({ ...panel, panelGuid: guid }))
    .then((document) => bridgeBuildVst3(String(panel.id), document, guid, productName))
    .catch((error) => {
      buildInFlight = false;
      const message = error?.message ?? String(error);
      appendRunLine(message);
      finishRun({ ok: false, message });
      cerror('[vst3]', message);
      notify(message, { kind: 'error', duration: 0 });
    });
  return true;
}

/** Open a panel from a file dialog. */
export function openPanelFromFile() {
  pendingManualOpenTimer?.('cancelled-or-superseded');
  pendingManualOpenTimer = createPerfDebugTimer('panel manual open roundtrip');
  logPerfDebug('panel open requested from UI');
  bridgeOpenPanel();
}

/** Persist the list of saved (filePath != null) open panel paths to C++ settings. */
function persistOpenPanelPaths() {
  const list = get(panels);
  const paths = uniquePanelPaths(list.filter(p => p.filePath).map(p => p.filePath));
  bridgeUpdateOpenPanels(paths);
}

function syncPanelSelection() {
  const tab = get(activeEditorTab);
  if (tab?.type === 'settings' || tab?.type === 'instrumentHost' || tab?.type === 'documentation' || tab?.type === 'deviceProfile' || tab?.type === 'component' || tab?.type === 'script' || tab?.type === 'screen' || tab?.type === 'animation') return;

  const list = get(panels);
  const activeId = get(activePanelId);

  if (list.length === 0) {
    if (activeId !== null) activePanelId.set(null);
    if (tab?.type !== 'panel' || tab?.id !== null) {
      activeEditorTab.set({ type: 'panel', id: null });
    }
    return;
  }

  const resolvedPanel = resolvePanelSelection(list, activeId, tab);

  if (!resolvedPanel) return;
  if (activeId !== resolvedPanel.id) activePanelId.set(resolvedPanel.id);
  if (tab?.type !== 'panel' || tab?.id !== resolvedPanel.id) {
    activeEditorTab.set({ type: 'panel', id: resolvedPanel.id });
  }
}

panels.subscribe(() => {
  scheduleUnsavedSessionAutosave();
  syncPanelSelection();
});

autosaveEnabled.subscribe(() => {
  scheduleUnsavedSessionAutosave();
});

autosaveIntervalSeconds.subscribe(() => {
  scheduleUnsavedSessionAutosave();
});

restoreUnsavedWork.subscribe((enabled) => {
  if (!enabled) clearUnsavedSessionSnapshot();
  scheduleUnsavedSessionAutosave();
});

activePanelId.subscribe(() => {
  syncPanelSelection();
});

activeEditorTab.subscribe((tab) => {
  if (tab?.type === 'settings' || tab?.type === 'deviceProfile' || tab?.type === 'component' || tab?.type === 'script' || tab?.type === 'screen' || tab?.type === 'animation') return;
  syncPanelSelection();
});

// A control picked in a script tab (panelSelectionPick) is selected when its panel's tab is in
// front. By then setActivePanel has cleared the selection the tab switch clears, so this one stays.
// A control the panel no longer has is not selected.
activeEditorTab.subscribe((tab) => {
  const pick = get(panelSelectionPick);
  if (!pick || tab?.type !== 'panel' || tab.id == null || String(tab.id) !== String(pick.panelId)) return;
  panelSelectionPick.set(null);
  const panel = get(panels).find((p) => String(p.id) === String(pick.panelId));
  if (panel && findControlById(panel.controls, pick.id)) selectComponent(pick.id);
});

// --- Bridge event listeners ---

/**
 * What a `panelSaved` event means for the document. Exported so the rule below can be tested
 * without standing up a bridge, and returns whether the save counted.
 *
 * `ok === false` is a save that DID NOT HAPPEN — a read-only file, a full disk, a folder that
 * went away. The flag used to be absent and the event was trusted either way, so the dirty dot
 * cleared on a failed write, history adopted that state as saved, the unsaved-session snapshot
 * skipped the panel, and closing the tab asked nothing. The work was gone with no message at any
 * point. So a failure changes nothing about the document except to say so: the panel stays
 * modified, keeps its old path, and never reaches Open Recent.
 *
 * A payload with no `ok` at all is treated as a success, because that is what every backend
 * older than this one sends.
 */
export function applyPanelSavedPayload(payload) {
  const label = panelPerfLabel(payload?.name, payload?.filePath);

  if (payload?.ok === false) {
    cerror('[panel] save failed —', payload?.filePath ?? '(unknown path)');
    notify(
      `Could not save "${label}". The file may be read-only, open elsewhere, or on a full disk. `
      + 'Your changes are still here — try File > Save As to a different folder.',
      { kind: 'error', duration: 0 },
    );
    return false;
  }

  const panelId = parseInt(payload.panelId, 10);
  const updates = { filePath: payload.filePath, modified: false };
  if (payload.name) updates.name = payload.name;

  panels.update(list =>
    list.map(p => p.id === panelId ? { ...panelWithBoundScripts(p), ...updates } : p)
  );
  markPanelBoundScriptWorkspaceSaved(panelId);

  // No markContextSaved() call here on purpose: history.js imports this module, so importing it
  // back would close a cycle for something it does not need. Its noteCleanState() adopts this
  // state as the saved marker the moment the cleared `modified` flag reaches its subscription,
  // which is this same tick — so undo back to here clears the dirty dot either way.
  if (updates.filePath) {
    rememberRecentFile({ kind: 'panel', path: updates.filePath, name: updates.name });
  }

  // Persist open panel paths now that this panel has a file
  schedulePanelOpenHousekeeping(label);
  return true;
}

/** Initialize bridge listeners. Call once at app startup. */
export function initPanelBridge() {
  // Panel saved — update filePath, name and the modified flag, unless the write failed.
  onPanelSaved(applyPanelSavedPayload);

  // Panel opened from file — create panel and make it active
  onPanelOpened(async (payload) => {
    const label = panelPerfLabel(payload?.name, payload?.filePath);
    let payloadSizeBytes = Number(payload?.byteSize) || String(payload?.data ?? '').length;
    const filePath = String(payload?.filePath ?? '').trim();

    // Check if this file is already open
    const existing = get(panels).find(p => p.filePath === filePath);
    if (existing) {
      finishPendingPanelTimers(filePath, label, payloadSizeBytes);
      logPerfDebug(`panel reuse ${label}`, `id=${existing.id}`);
      setActivePanel(existing.id);
      return;
    }

    if (filePath && pendingOpenPanelFiles.has(filePath)) {
      finishPendingPanelTimers(filePath, label, payloadSizeBytes, 'duplicate-request-ignored');
      return;
    }

    if (filePath) pendingOpenPanelFiles.add(filePath);

    let panelData = String(payload?.data ?? '');
    let nativeReadMs = Number(payload?.readMs);

    if (!panelData && filePath) {
      try {
        const deferred = await requestDeferredPanelData(filePath, label);
        panelData = deferred.data;
        payloadSizeBytes = Number(deferred?.byteSize) || payloadSizeBytes;
        nativeReadMs = Number.isFinite(deferred?.readMs) ? deferred.readMs : nativeReadMs;
      } catch (error) {
        if (filePath) pendingOpenPanelFiles.delete(filePath);
        finishPendingPanelTimers(filePath, label, payloadSizeBytes, 'failed');
        console.error('[panels] Failed to load deferred panel data:', error);
        notify(`Could not read "${label}". Check that the file is accessible, then try opening it again.`, { kind: 'error', duration: 0 });
        return;
      }
    }

    const existingAfterLoad = get(panels).find((panel) => panel.filePath === filePath);
    if (existingAfterLoad) {
      if (filePath) pendingOpenPanelFiles.delete(filePath);
      finishPendingPanelTimers(filePath, label, payloadSizeBytes, 'reused-after-load');
      setActivePanel(existingAfterLoad.id);
      maybeAutoOpenComponentDesigner(existingAfterLoad);
      return;
    }

    finishPendingPanelTimers(filePath, label, payloadSizeBytes);

    const openTimer = createPerfDebugTimer(`panel open ${label}`);
    const deserializeTimer = createPerfDebugTimer(`panel deserialize ${label}`);
    const panel = deserializePanel(panelData, filePath, payload.name);
    if (!panel) {
      if (filePath) pendingOpenPanelFiles.delete(filePath);
      deserializeTimer('failed');
      // The loader says which field is wrong (utils/panelFormat.js): a hand-edited or generated file
      // is fixable in a minute when the message names the path, and not at all when it does not.
      const reason = panelOpenReport().error ?? 'the file is corrupted or is not a valid .cepanel document';
      notify(`Cannot open "${label}": ${reason}.`, { kind: 'error', duration: 0 });
      return;
    }
    for (const warning of panelOpenReport().warnings) notify(`"${label}": ${warning}`, { kind: 'warn', duration: 0 });
    restorePanelDeviceSession(panel, label);
    const controlCount = Array.isArray(panel?.controls) ? panel.controls.length : 0;
    deserializeTimer(
      `controls=${controlCount} bytes=${formatBytes(payloadSizeBytes)}${Number.isFinite(nativeReadMs) ? ` nativeRead=${nativeReadMs.toFixed(1)}ms` : ''}`
    );

    const activateTimer = createPerfDebugTimer(`panel activate ${label}`);
    addPanel(panel);
    if (filePath) rememberRecentFile({ kind: 'panel', path: filePath, name: panel?.name });
    activateTimer(`controls=${controlCount}`);

    requestAnimationFrame(() => {
      requestAnimationFrame(() => {
        openTimer(
          `controls=${controlCount} bytes=${formatBytes(payloadSizeBytes)}${Number.isFinite(nativeReadMs) ? ` nativeRead=${nativeReadMs.toFixed(1)}ms` : ''}`
        );
      });
    });

    if (filePath) pendingOpenPanelFiles.delete(filePath);
    persistOpenPanelPaths();
    flushUnsavedSessionSnapshot();
  });

  // Session restore — receive list of paths, open each one
  onOpenPanelPaths((paths) => {
    if (Array.isArray(paths)) {
      const uniquePaths = uniquePanelPaths(paths);
      logPerfDebug('restore open-panel paths received', `count=${paths.length} unique=${uniquePaths.length}`);
      for (const path of uniquePaths) {
        pendingOpenPanelFileTimers.set(path, createPerfDebugTimer(`panel file bridge ${panelPerfLabel('', path)}`));
        bridgeOpenPanelFile(path);
      }
    }
  });

}

export function restoreSessionFromPreferences() {
  if (sessionRestoreInitialized) return;
  sessionRestoreInitialized = true;

  const unsavedRestoreTimer = createPerfDebugTimer('restore unsaved session snapshot');
  // The recovery snapshot is read (asynchronously, from IndexedDB) BEFORE the last session's files
  // are asked for, and that order is the whole point: a file that reopens finds its recovered,
  // modified copy already open and reuses it (see the file-data handler's existingAfterLoad). The
  // other way round, the clean copy from disk would open first and the unsaved edits would be
  // dropped as a duplicate.
  return restoreUnsavedSessionFromSnapshot()
    .catch((error) => { console.error('[panels] recovery snapshot could not be restored', error); })
    .then(() => {
      unsavedRestoreTimer(`panels=${get(panels).length}`);
      if (get(reopenLastSession)) {
        logPerfDebug('restore saved panel paths requested');
        bridgeLoadOpenPanels();
      } else {
        scheduleUnsavedSessionAutosave();
      }
    });
}
