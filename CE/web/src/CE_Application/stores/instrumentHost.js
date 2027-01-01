import { performancePayload, performanceCommands } from '../utils/performanceCommands.js';
import { SAVED_COMMANDS, savedCommand } from '../utils/savedMock.js';
import { SONG_COMMANDS, dropUnusedSongScenes, songCommand, songPlayhead } from '../utils/songMock.js';
import { receivePlayhead } from '../utils/playhead.js';
import { sectionAt, songPlace } from '../utils/songTransport.js';
import { applyRackPlacement } from '../utils/rackPlacement.js';
import {controllerPages} from '../screen/controllerPages.js';
import { resizeCurve } from '../screen/graphicEq.js';
/**
 * instrumentHost.js — UI state for the Hostage workspace.
 *
 * The native side is authoritative: every command answers with a full `instrumentHostState`
 * push and this store just renders the latest one. The pure pieces — payload normalization,
 * the instrument search filter, and the mock reducer that stands in for the backend when the
 * app runs in a plain browser — are exported for the node tests.
 *
 * Mock mode matters here the same way it does everywhere else in this app: `localhost:5173`
 * without the program must still show a working workspace, so the mock reducer applies
 * the same commands to a local state instead of dropping them on the floor.
 */
import { writable, derived, get } from 'svelte/store';
import { blockAt, sectionChords } from '../utils/songGrid.js';
import { chordName } from '../utils/chordNames.js';
import {
  isHostAvailable,
  sendInstrumentHostCommand,
  onInstrumentHostState, onInstrumentHostPageLayout,
  onInstrumentHostScanProgress,
  onInstrumentHostError,
  onInstrumentHostPluginLimit,
  onInstrumentHostLineCheck, onInstrumentHostMidiPortLearn, onInstrumentHostInputLearn, onInstrumentHostPractice, onInstrumentHostAudioDevices,
  onInstrumentHostProject,
  onInstrumentHostBuildProgress,
  onInstrumentHostParameters,
  onInstrumentHostParamValues,
  onInstrumentHostMeters,
  onInstrumentHostLibrary,
  onInstrumentHostLibraryLoad,
  onInstrumentHostLibrarySaved,
  onInstrumentHostShowSaved,
  onInstrumentHostSaved,
  onInstrumentHostPlayerCreated,
  onInstrumentHostProductBuilt,
  onInstrumentHostSupportBundle,
  onInstrumentHostLicenceReceipt,
  onInstrumentHostMidiActivity, onInstrumentHostLayerNote,
  onInstrumentHostMidiHealth,
  onInstrumentHostSurface,
  onInstrumentHostSurfaceLayout,
  onInstrumentHostSurfaceScreen,
  onInstrumentHostMidiLearn,
  onInstrumentHostParamLearn,
  onInstrumentHostArpStep,
  onInstrumentHostLfoActivity,
  onInstrumentHostEnvelopeActivity,
  onInstrumentHostMsegActivity,
  onInstrumentHostRandomModulatorActivity,
  onInstrumentHostDawValues,
  onInstrumentHostSongPlace,
  onInstrumentHostPlayhead,
  onInstrumentHostChordLearn,
  onInstrumentHostChordsLive,
  onInstrumentHostModuleActivity,
  onInstrumentHostHardwarePatchCapture,
  onInstrumentHostHardwarePatchSend,
  onInstrumentHostHardwarePatchPrompt,
  onInstrumentHostPatchCompare,
  onInstrumentHostAnalysisProgress,
  onInstrumentHostAudition,
  onInstrumentHostVersionDiff,
  onInstrumentHostSimilar, onRecordingMatches, onTouchedPageCandidates,
  onInstrumentHostUnplayed,
  onInstrumentHostRecordFamily,
  onInstrumentHostSubstitutes,
  onInstrumentHostSurfaceBrowse,
} from '../bridge/bridge.js';
import { stageCommandAllowed } from '../utils/stageLock.js';
import { editorOnlyCommand, editorOnlyRefusal } from '../utils/hostageRole.js';
import { BUILT_IN_EFFECTS, builtInParameters, builtInText } from '../utils/builtInEffects.js';
import { rackLabelPayload, rackStatePayload, performanceLabelPayload, performanceStatePayload,
         soundcheckPayload, layersPayload, discoverPayload, discoverFirstRow, cuePayload,
         changesPayload, channelPayload, metersPayload, metersFirstPart, metersNudgeVolume, livePayload, liveNextRate, liveNextMode,
         ARP_MODE_NAMES } from '../screen/ctrl49Payloads.js';
import { sanitizeLayout, layoutViews, appendLayoutLabels, appendLayoutValues } from '../screen/screenLayout.js';
import { receiveHostMeters, resetHostMeters } from './hostMeters.js';
import {
  RESPONSE_CURVES, normalizeResponseCurvePoints,
} from '../utils/responseCurve.js';

// Browser-preview entities must be just as addressable as native UUID-backed entities. The
// clock alone is not an identity source: two button presses, test commands, or linked actions
// can land in the same millisecond. Keep the readable timestamp, then disambiguate every mint
// with one session-wide monotonic serial.
let mockEntitySerial = 0;
const nextMockSuffix = () => `${Date.now()}-${++mockEntitySerial}`;
const nextMockId = (prefix) => `${prefix}-${nextMockSuffix()}`;

// The library's facet names, declared before the stores because emptyHostLibrary()
// runs at module load and builds an empty list per facet from them.
export const LIBRARY_FACETS = ['categories', 'tags', 'instruments', 'manufacturers', 'sources'];
export const MEASURED_AXES = ['brightness', 'attack', 'tail', 'width', 'cost'];

export const hostState = writable();
export const hostScanLog = writable([]);
export const hostLastError = writable('');
/** True while the popup that offers Pro is open: the Free edition was asked for another plug-in. */
export const hostProOffer = writable(false);
export const hostSaveNotice = writable('');
let saveNoticeTimer;
function clearSaveNotice() {
  clearTimeout(saveNoticeTimer);
  hostSaveNotice.set('');
}
function showLibrarySaved(payload) {
  clearSaveNotice();
  const name = String(payload?.name ?? '').trim();
  if (!name) return;
  hostSaveNotice.set(`Saved “${name}” to library.`);
  saveNoticeTimer = setTimeout(clearSaveNotice, 5000);
  saveNoticeTimer?.unref?.();
}
function showPlayerCreated(payload) {
  clearSaveNotice();
  const name = String(payload?.name ?? '').trim();
  const folder = String(payload?.folder ?? '').trim();
  hostSaveNotice.set(`Made the player${name ? ` “${name}”` : ''}${folder ? ` in ${folder}` : ''}.`);
  saveNoticeTimer = setTimeout(clearSaveNotice, 8000);
  saveNoticeTimer?.unref?.();
}
function showProductBuilt(payload) {
  clearSaveNotice();
  const name = String(payload?.name ?? '').trim();
  const installer = String(payload?.installer ?? '').trim();
  const folder = String(payload?.folder ?? '').trim();
  hostSaveNotice.set(`Built${name ? ` “${name}”` : ' the product'}${installer ? `: ${installer}` : folder ? ` in ${folder}` : ''}.`);
  saveNoticeTimer = setTimeout(clearSaveNotice, 8000);
  saveNoticeTimer?.unref?.();
}
function showSaved(payload) {
  clearSaveNotice();
  hostSaveNotice.set(`Saved “${String(payload?.name ?? '').trim()}”.`);
  saveNoticeTimer = setTimeout(clearSaveNotice, 5000);
}
function showShowSaved(payload) {
  clearSaveNotice();
  const name = String(payload?.name ?? '').trim();
  const where = String(payload?.path ?? '').trim();
  hostSaveNotice.set(where ? `Saved the show${name ? ` “${name}”` : ''} to ${where}.` : `Saved the show “${name}”.`);
  saveNoticeTimer = setTimeout(clearSaveNotice, 5000);
  saveNoticeTimer?.unref?.();
}
export const hostPractice = writable({song:null, options:{}, playing:false, beat:0, bar:0, next:[], rig:[]});
export const practiceCommand = (cmd, fields = {}) => send({ ...fields, cmd });
let practiceRead = 0;
export function closePracticeSong() {
  ++practiceRead;
  practiceCommand('closePracticeSong');
}
export async function openPracticeSong(file) {
  if (!file) return;
  if (file.size > 32 * 1024 * 1024) { hostLastError.set('Choose a song up to 32 MiB.'); return; }
  const reader = new FileReader();
  const request = ++practiceRead;
  reader.onload = () => {
    if (request !== practiceRead) return;
    let legacyShowRig = true;
    try { legacyShowRig = localStorage.getItem('hostage.practice.showBackingNotes') !== 'false'; } catch {}
    practiceCommand('openPracticeSong', {name:file.name, bytes:String(reader.result).split(',')[1], legacyShowRig});
  };
  reader.onerror = () => { if (request === practiceRead) hostLastError.set('Could not read ' + file.name); };
  reader.readAsDataURL(file);
}
export const hostLineCheck = writable({active:false,rows:[],index:0});
export const hostMidiPortLearn = writable({});
export const hostInputLearn = writable({});
export const hostAudioDevices = writable(emptyAudioDevices());
export const hostProject = writable(emptyHostProject());
export const hostBuild = writable(emptyHostBuild());
export const hostParameters = writable(emptyHostParameters());
// Several host views share this registry. Coalesce repeated reads for a target while one is
// in flight, but replay the latest request after the reply: a return can be added while the
// first read is still running, and that response may contain the old parameter roster.
const parameterRequestsInFlight = new Set();
const parameterRequestsPending = new Set();
export const hostLibrary = writable(emptyHostLibrary());
export const hostRackCaptures = writable([]);
/** What HostSaveFirst.svelte asks: { kind, name, go(extra) }, or null. */
export const hostSaveFirst = writable(null);
export const assignmentSounds = writable({query:'',records:[]});
export const requestAssignmentSounds = query => send({cmd:'getLibrary',type:'preset',consumer:'assignments',query,limit:80});
export const finishPluginSwap = (partId,token,matches,dismiss=false) => send({cmd:'finishPluginSwap',partId,token,matches,dismiss});
/** `as`: wav | midi | markers. */
export const exportSong = (itemId, as) => send({ cmd: 'exportSong', itemId, as });
export const closeSongExport = () => send({ cmd: 'closeSongExport' });
export const makeSongRigFromSound = (itemId,partId,recordId) => send({cmd:'makeSongRigFromSound',itemId,partId,recordId});
export const hostPaletteSounds = writable({ query: null, records: [] });
export const hostLibraryLoad = writable(normalizeLibraryLoad());

export function normalizeLibraryLoad(payload = {}) {
  return {
    recordId: String(payload?.recordId ?? ''), name: String(payload?.name ?? ''),
    partId: String(payload?.partId ?? ''), message: String(payload?.message ?? ''),
    phase: ['loading', 'loaded', 'failed'].includes(payload?.phase) ? payload.phase : 'idle',
  };
}
/** What the auditioner is doing, if anything. `running` is what the browser gates its
 *  Listen button on; `total` of 0 with running false is the idle state. */
export const hostAnalysis = writable({ done: 0, total: 0, what: '', running: false });
/** What the audition is doing. `stage` is 'snapshot' while the rendered preview is standing in,
 *  'live' once the real instrument took over, 'silent' for records that load rather than
 *  preview, and '' when nothing is auditioning. */
export const hostAudition = writable({ recordId: '', stage: '', detail: '',
                                       phrase: 'recent', bars: 4 });
/** The last parameter comparison of two saves. null until something asks for one. */
export const hostVersionDiff = writable(null);
/** The closest measured sounds to whatever last asked. */
export const recordingPreviewError = writable({requestId:'',error:''});
export const touchedPageCandidates = writable(null);
export const getTouchedPageCandidates = () => { touchedPageCandidates.set(null); send({cmd:'getTouchedPageCandidates'}); };
export const createTouchedPage = (name,rows) => send({cmd:'createTouchedPage',name,rows});
const mockPageTouches = new Map();
let mockTouchSequence = 0;
export const recordingMatches = writable({requestId:'', matches:[], error:''});
export const playRecordingPreview = fields => send({cmd:'playRecordingPreview',...fields});
export const stopRecordingPreview = requestId => send({cmd:'stopRecordingPreview',requestId});
export const matchRecording = fields => send({cmd:'matchRecording',...fields});
export const hostSimilar = writable({ recordId: '', measured: false, matches: [] });

/** What you own and have never played, nearest first to what you actually reach for. `enough`
    is false when there is not yet a habit to recommend from, and that is an answer rather than
    an empty list to be drawn as "nothing matches". */
export const hostUnplayed = writable({ enough: false, from: 0, matches: [] });
/** The selected record's whole line, root first and breadth-first after, so a parent always
    precedes its children and the tree draws in one pass. */
export const hostRecordFamily = writable({ recordId: '', rootRecordId: '', truncated: false, nodes: [] });

export const normalizeRecordFamily = (p) => ({
  recordId: String(p?.recordId ?? ''),
  rootRecordId: String(p?.rootRecordId ?? ''),
  truncated: p?.truncated === true,
  nodes: (Array.isArray(p?.nodes) ? p.nodes : []).map((n) => ({
    recordId: String(n?.recordId ?? ''),
    name: String(n?.name ?? ''),
    parentRecordId: String(n?.parentRecordId ?? ''),
    depth: Math.max(0, Number(n?.depth ?? 0) || 0),
  })).filter((n) => n.recordId),
});
/** What a captured rack needs before it can play on this machine. null until asked. */
export const hostSubstitutes = writable(null);

/** What the connected surface is showing while it browses. `browsing` false is the resting
 *  state; `limitations` is what this particular surface cannot do, in a sentence. */
export function emptySurfaceBrowse() {
  return { browsing: false, title: '', rows: [], encoders: [], pads: [], index: 0, total: 0,
           limitations: '',
           surface: { encoders: 0, pads: 0, hasDisplay: false, displayRows: 0, displayColumns: 0 } };
}
export const hostSurfaceBrowse = writable(emptySurfaceBrowse());

export function normalizeSurfaceBrowse(payload) {
  const p = payload && typeof payload === 'object' ? payload : {};
  const s = p.surface && typeof p.surface === 'object' ? p.surface : {};
  return {
    browsing: p.browsing === true,
    title: String(p.title ?? ''),
    index: Number(p.index ?? 0),
    total: Number(p.total ?? 0),
    limitations: String(p.limitations ?? ''),
    rows: (Array.isArray(p.rows) ? p.rows : []).map((r) => ({
      name: String(r?.name ?? ''),
      detail: String(r?.detail ?? ''),
      current: r?.current === true,
      available: r?.available === true,
      instant: r?.instant === true,
    })),
    encoders: (Array.isArray(p.encoders) ? p.encoders : []).map((e) => ({
      role: String(e?.role ?? ''),
      label: String(e?.label ?? ''),
      value: String(e?.value ?? ''),
    })),
    pads: (Array.isArray(p.pads) ? p.pads : []).map((pad) => ({
      name: String(pad?.name ?? ''),
      available: pad?.available === true,
    })),
    surface: {
      encoders: Number(s.encoders ?? 0),
      pads: Number(s.pads ?? 0),
      hasDisplay: s.hasDisplay === true,
      displayRows: Number(s.displayRows ?? 0),
      displayColumns: Number(s.displayColumns ?? 0),
    },
  };
}

/** One ranked match: the percentage a person reads, the distance it came from, and the axes
    that agreed or did not — so the number can be argued with rather than trusted. */
function normalizeMatch(m) {
  return {
    recordId: String(m?.recordId ?? ''),
    name: String(m?.name ?? ''),
    instrument: String(m?.instrument ?? ''),
    sourceType: String(m?.sourceType ?? ''),
    distance: Number(m?.distance ?? 1),
    percent: Number(m?.percent ?? 0),
    axes: (Array.isArray(m?.axes) ? m.axes : []).map((a) => ({
      axis: String(a?.axis ?? ''),
      delta: Number(a?.delta ?? 0),
    })).filter((a) => a.axis !== ''),
  };
}

export function normalizeSimilar(payload) {
  const p = payload && typeof payload === 'object' ? payload : {};
  return {
    recordId: String(p.recordId ?? ''),
    measured: p.measured === true,
    matches: (Array.isArray(p.matches) ? p.matches : []).map(normalizeMatch)
               .filter((m) => m.recordId !== ''),
  };
}

export function normalizeUnplayed(payload) {
  const p = payload && typeof payload === 'object' ? payload : {};
  return {
    // Whether there was enough played to have an opinion at all. Distinct from an empty match
    // list, which means "you have opened everything that sounds like this".
    enough: p.enough === true,
    from: Number(p.from ?? 0),
    matches: (Array.isArray(p.matches) ? p.matches : []).map(normalizeMatch)
               .filter((m) => m.recordId !== ''),
  };
}

export function normalizeSubstitutes(payload) {
  const p = payload && typeof payload === 'object' ? payload : {};
  return {
    recordId: String(p.recordId ?? ''),
    name: String(p.name ?? ''),
    needing: Number(p.needing ?? 0),
    parts: (Array.isArray(p.parts) ? p.parts : []).map((part) => ({
      partId: String(part?.partId ?? ''),
      pluginCeId: String(part?.pluginCeId ?? ''),
      pluginName: String(part?.pluginName ?? ''),
      presetName: String(part?.presetName ?? ''),
      installed: part?.installed === true,
      measured: part?.measured === true,
      candidates: (Array.isArray(part?.candidates) ? part.candidates : []).map(normalizeMatch),
      // The substitute you chose for this sound before, if you chose one. Machine-local on the
      // C++ side and never part of a library somebody hands you.
      remembered: String(part?.remembered ?? ''),
    })),
  };
}

export function normalizeVersionDiff(payload) {
  const p = payload && typeof payload === 'object' ? payload : {};
  return {
    recordId: String(p.recordId ?? ''),
    nameA: String(p.nameA ?? ''),
    nameB: String(p.nameB ?? ''),
    differing: Number(p.differing ?? 0),
    total: Number(p.total ?? 0),
    identical: p.identical === true,
    parameters: (Array.isArray(p.parameters) ? p.parameters : []).map((r) => ({
      definitionId: String(r?.definitionId ?? ''),
      name: String(r?.name ?? ''),
      a: Number(r?.a ?? 0),
      b: Number(r?.b ?? 0),
      aText: String(r?.aText ?? ''),
      bText: String(r?.bText ?? ''),
      changed: r?.changed === true,
    })),
  };
}
export const hostSupportBundle = writable(emptySupportBundle());
export const hostLicenceReceipt = writable('');
/** The latest MIDI message seen on any enabled input, with a monotonically increasing `seq`
 *  so the view can flash on every arrival even when two identical notes repeat. */
export const hostLayerNote = writable(null);
export const hostMidiActivity = writable({ device: '', text: '', cc: -1, note: -1, channel: 0, value: 0, touch: [], seq: 0 });
// The CTRL49 hardware surface as the broker reports it: searching (no device), connecting,
// connected, heldElsewhere (another instance owns it), failed. Fail-safe like every other
// host store — a malformed payload lands on 'searching', never a crash.
export const hostSurface = writable({
  state: 'searching', detail: '', device: '', pageIndex: 0, activeSlot: 0, padBank: 0,
  movementSeq: 0, movingSlot: -1, deviceError: '', deviceRefusals: 0, searchReason: '',
});

// --- the CTRL49 screen in the app ---------------------------------------------------------------
//
// The display page's own bytes, exactly as the broker built them for the keyboard, sent whether a
// keyboard is connected or not. The app runs the same Lua page on them (Ctrl49ScreenCard), so what
// it shows is what the device shows. `received` stays false until the broker has said anything.

export function emptySurfaceScreen() {
  return { labels: [], values: [], call: '', payload: [], pageIndex: 0, pageCount: 1, pageKind: 'control', pageId: '',
           onKeyboard: false, received: false };
}

// A stage page is one call with one payload instead of a knob page's set_labels + set_values.
// Only these two: the name is a function the page runs, so nothing else is let through.
export const SURFACE_STAGE_CALLS = { groove:"set_build_kit",beatbox:"set_build_kit",steps:"set_build_kit",duck:"set_build_kit",samples:"set_build_kit",keys:"set_build_kit",energy:"set_build_kit",line:"set_build_kit",drums:"set_build_kit",kit:"set_build_kit",pattern:"set_build_kit", chain:"set_chain", module:"set_module", effect:"set_effect", feedback:'set_feedback', channel:'set_channel', lineCheck:'set_linecheck', practice:'set_practice', graphicEq: 'set_graphic_eq', eq: 'set_eq', help: 'set_help', presets: 'set_presets', rack: 'set_rack', layers: 'set_layers', soundcheck: 'set_check', discover: 'set_discover', cue: 'set_cue',
                                     changes: 'set_changes', meters: 'set_meters', live: 'set_live' };

export function normalizeSurfaceScreen(payload) {
  const bytes = (list) => (Array.isArray(list) ? list : [])
    .map((b) => Math.max(0, Math.min(255, Math.trunc(Number(b) || 0))));
  const count = Math.max(1, Math.trunc(Number(payload?.pageCount ?? 1) || 1));
  return {
    labels: bytes(payload?.labels),
    values: bytes(payload?.values),
    call: Object.values(SURFACE_STAGE_CALLS).includes(payload?.call) ? payload.call : '',
    payload: bytes(payload?.payload),
    pageIndex: Math.max(0, Math.min(count - 1, Math.trunc(Number(payload?.pageIndex ?? 0) || 0))),
    pageCount: count,
    chooserGroup: Number(payload?.chooserGroup ?? -1),
    activeGroup: payload?.activeGroup,
    pageKind: ['groove','beatbox','steps','duck','samples','keys','energy','line','drums','kit','pattern','chain','lineCheck','practice','chooser','help','eq','presets', 'rack', 'control', 'performance', 'browse', 'layers', 'soundcheck', 'discover', 'cue', 'changes', 'meters', 'live']
      .includes(payload?.pageKind)
      ? payload.pageKind : 'control',
    pageId: String(payload?.pageId ?? ''),
    onKeyboard: payload?.onKeyboard === true,
    received: payload != null && typeof payload === 'object',
  };
}

export const hostSurfaceScreen = writable(emptySurfaceScreen());

/** Press or turn one of the keyboard's controls from the app: the three bytes the hidden cable
    would carry (CC 11-18 encoders, 01 up / 7F down; 19-26 encoder switches; 39/40 Page Left/Right;
    1-8 pads). The broker cannot tell these from the real keyboard, which is the point. */
/** Shows a control page: the keyboard (or its screen card) moves there, the drawing follows,
    and knobs learned on several pages drive this one. */
export const renameShortcutBank = (bankIndex,partId,name) => send({cmd:"setControllerNavigation",bankIndex,partId,name});
export const setControllerNavigation = rows => send({cmd: 'setControllerNavigation', rows});
export const setMasterEq = fields => send({ cmd: 'setMasterEq', ...fields });
export const showSurfaceStagePage = (kind, target = {}) => send({ ...target, cmd: 'showSurfaceStagePage', kind });
export const showControlPage = (pageId) => send({ cmd: 'showControlPage', pageId });

/** Ties a page to the preset `partId` has loaded now, so loading that preset shows it; with no
    partId the page is untied and becomes an ordinary page again. */
export const setControlPagePreset = (pageId, partId = '') =>
  send({ cmd: 'setControlPagePreset', pageId, partId });

export const surfaceInput = (cc, value) =>
  send({ cmd: 'surfaceInput', data: [0xB0, Math.trunc(cc) & 0x7f, Math.trunc(value) & 0x7f] });

// Without the native bridge (Vite, the browser checks) there is no broker, so this stands in for
// it over the mock rack: control pages then Performance, Page Left/Right wrapping, an encoder turn
// nudging its slot. Built with the same payload builders the C++ uses, so the screen still draws.
// The mock does not keep slot values (setControlSlotValue only drives its parameter view), so
// the stand-in remembers where it turned each knob.
const mockSurfaceCursor = writable({ page: 0, active: 0, turned: {}, song: -1, part: -1, sound: 0, kind: '', picked: -1,
                                     first: 0, touched: -1, step: 0 });
// Shift, held (cable CC 58): it changes what a pad does on LIVE and draws nothing, so it is not in the cursor.
let mockSurfaceShift = false;

/** The stage pages the mock's surface has, in the broker's order: after the performance page. */
function mockStagePages(state, directKind) {
  return ['cue', 'live', 'layers', 'meters', 'soundcheck', 'discover', 'changes'].filter((kind) => state?.surfacePages?.[kind] === true || kind === directKind).concat(directKind === 'help' ? ['eq','help'] : ['eq']);
}

const clampStage = (value, low, high) => Math.max(low, Math.min(high, Math.trunc(Number(value) || 0)));

function mockLayersFocus(state, cursor) {
  const parts = state?.rack?.parts ?? [];
  const focused = Math.max(0, parts.findIndex((p) => p.partId === state?.rack?.focusedPartId));
  return clampStage((cursor.part ?? -1) >= 0 ? cursor.part : focused, 0, Math.max(0, parts.length - 1));
}

function mockSoundcheckSongs(state) {
  const entries = state?.soundcheck?.entries ?? [];
  const db = (linear) => (linear > 1e-6 ? 20 * Math.log10(linear) : -120);
  return (state?.performance?.setlist?.items ?? []).map((item, i) => {
    const entry = entries.find((row) => row.itemId === item.itemId);
    const issues = entry?.issues ?? [];
    const problems = entry?.error ? [entry.error, ...issues] : issues;
    return {
      name: item.name || `Song ${i + 1}`, checked: (entry?.checkedAt ?? 0) > 0,
      problems: problems.length, issues: problems, basis: entry?.basis ?? '',
      measured: entry?.measured === true, rmsDb: db(entry?.rms ?? 0), peakDb: db(entry?.peak ?? 0),
      seconds: entry?.seconds ?? 0, loadSeconds: entry?.loadSeconds ?? -1,
      loadTimedOut: entry?.loadTimedOut === true, preloaded: entry?.loadPreloaded === true,
    };
  });
}

function mockSoundcheckSelected(state, cursor) {
  const count = state?.performance?.setlist?.items?.length ?? 0;
  const current = state?.performance?.setlist?.currentIndex ?? -1;
  return clampStage((cursor.song ?? -1) >= 0 ? cursor.song : Math.max(0, current), 0, Math.max(0, count - 1));
}

// DISCOVER over the demo library, as surfaceDiscover answers it natively: never opened, nearest
// first to the load-weighted centre, kept to one kind, with the map's points. `library` is the
// Sounds page's store, which holds the favourites the demo has been told about.
function mockDiscover(cursor, library) {
  const records = mockLibraryRecords();
  const favourites = new Map((library?.records ?? []).map((r) => [r.recordId, r.favourite === true]));
  const { enough, matches } = mockUnplayedLikeHabits(records, 200);
  const counts = new Map();
  for (const { record } of matches) if (record.category) counts.set(record.category, (counts.get(record.category) ?? 0) + 1);
  const kinds = [...counts].sort((x, y) => y[1] - x[1]).map(([name]) => name).slice(0, 12);
  const kind = kinds.includes(cursor.kind) ? cursor.kind : '';
  const loaded = records.filter((r) => !r.hidden && Number(r.loadCount ?? 0) > 0 && r.sonic && !r.sonic.silent)
    .sort((x, y) => y.loadCount - x.loadCount);
  const sounds = matches.filter(({ record }) => !kind || record.category === kind).slice(0, 48)
    .map(({ record, distance }) => {
      const like = loaded.reduce((best, r) => {
        const d = mockSonicDistance(r.sonic, record.sonic);
        return d < best.d ? { d, r } : best;
      }, { d: 2, r: null }).r;
      return { recordId: record.recordId, name: record.name, instrument: record.instrument ?? '',
               at: { x: Math.round(100 * record.sonic.brightness), y: Math.round(100 * record.sonic.attack) },
               percent: Math.round(100 * (1 - distance)),
               kept: favourites.get(record.recordId) ?? record.favourite === true,
               likeName: like?.name ?? '', likeLoads: like?.loadCount ?? 0 };
    });
  const centre = mockHabitualProfile(records);
  return {
    enough, sounds, kinds, kind,
    selected: clampStage(cursor.sound ?? 0, 0, Math.max(0, sounds.length - 1)),
    neverOpened: records.filter((r) => !r.hidden && !(Number(r.loadCount ?? 0) > 0)).length,
    regularsCounted: loaded.length,
    centre: centre ? { x: Math.round(100 * centre.brightness), y: Math.round(100 * centre.attack) } : { x: 0, y: 0 },
    regulars: loaded.slice(0, 48).map((r) => ({ x: Math.round(100 * r.sonic.brightness), y: Math.round(100 * r.sonic.attack) })),
  };
}

// The song's place on CUE. Without a clock the chord is the section's first.
function mockCueSong(performance, item, pickedSection) {
  const { items, playing, currentIndex, staying } = performance?.arrangement ?? { items: [] };
  const section = playing ? items[currentIndex] : null;
  const chords = section ? sectionChords(performance, item, section.sceneId) : [];
  const ascii = (chord) => (chord ? chordName(chord).replaceAll('♯', '#').replaceAll('♭', 'b') : '');
  return {
    section: section?.name ?? '', sectionBar: section ? performance.arrangement.bar || 1 : 0, sectionBars: section?.bars ?? 0,
    nextSection: section ? items[staying ? currentIndex : currentIndex + 1]?.name ?? '' : '', staying,
    pickedSection: pickedSection !== (section ? currentIndex : -1) ? items[pickedSection]?.name ?? '' : '',
    chord: ascii(chords[0]), nextChord: ascii(chords[1]),
    tracks: (item?.tracks ?? []).map((t) => ({ name: t.name, state: t.byHand ? 2 : !section || blockAt(performance, section.sceneId, t.trackId) ? 1 : 0 })),
  };
}

// CUE over the demo setlist. The demo keeps no clocks, so the song's time reads 0.
function mockCueScreen(state, cursor) {
  const setlist = state?.performance?.setlist ?? { items: [], currentIndex: -1 };
  const name = (i) => setlist.items[i]?.name || `Song ${i + 1}`;
  const current = setlist.currentIndex ?? -1;
  const item = setlist.items[current];
  const picked = (cursor.picked ?? -1) >= 0 ? cursor.picked : current;
  return { call: SURFACE_STAGE_CALLS.cue, payload: cuePayload({
    songs: setlist.items.length, current, picked, song: item ? name(current) : '',
    tempo: Number(state?.performance?.transport?.tempo ?? 0) || 0, plannedSeconds: item?.plannedSeconds ?? 0,
    notes: String(item?.notes ?? '').split('\n').map((l) => l.trim()).filter(Boolean),
    nextSong: current >= 0 && current + 1 < setlist.items.length ? name(current + 1) : '',
    pickedSong: picked !== current && picked >= 0 ? name(picked) : '',
    ...mockCueSong(state.performance, item, cursor.pickedSection ?? -1),
  }) };
}

// LIVE over the mock rack, as the broker builds it: the focused part's arp lane (or sixteen plain
// steps when none is drawn), every part's zone. The demo plays nothing, so no playhead or notes.
function mockLivePart(state) {
  const parts = state?.rack?.parts ?? [];
  const at = parts.findIndex((p) => p.partId === state?.rack?.focusedPartId);
  return at >= 0 ? at : parts.length ? 0 : -1;
}
function mockLiveLane(arp) {
  const rows = [arp?.velocityPattern, arp?.octavePattern, arp?.ratchetPattern, arp?.chancePattern, arp?.tiePattern]
    .map((row) => (Array.isArray(row) ? row : []));
  const length = Math.max(...rows.map((row) => row.length));
  const at = (row, i, fallback) => (row.length ? row[i % row.length] : fallback);
  return Array.from({ length: length || 16 }, (_, i) => ({
    velocity: at(rows[0], i, 100), octave: at(rows[1], i, 0), ratchet: at(rows[2], i, 1), chance: at(rows[3], i, 100),
    tie: at(rows[4], i, 0) !== 0 }));
}

function mockDeskBanks(state,mixId = '') {
  const rack = state.rack ?? {};
  const parts = (rack.parts ?? []).map((p,i) => ({
    id:p.partId, name:p.liveInput ? p.inputConnection || `Input ${p.audioReturnChannel+1}`
      : p.presetName || p.pluginName || `Part ${i+1}`,
    liveInput:p.liveInput, kind:0, volume:p.volume, pan:p.pan, muted:p.mute, solo:p.solo, enabled:p.enabled
  }));
  const buses = (rack.buses ?? []).map(b => ({id:b.busId,name:b.name,volume:b.level,kind:1,muted:b.mute,solo:b.solo}));
  const returns = (rack.returns ?? []).map(r => ({id:r.returnId,name:r.name,volume:r.level,kind:2,muted:r.mute,solo:r.solo,monitor:r.outputPair>0}));
  const groups = [
    ['Inputs',parts.filter(p=>p.liveInput)], ['Parts',parts.filter(p=>!p.liveInput)],
    ['Buses and returns',[...buses,...returns.filter(r=>!r.monitor)]], ['Monitor mixes',returns.filter(r=>r.monitor)]
  ];
  if (mixId) {
    const mixes=returns.filter(r=>r.monitor);
    const at=mixes.findIndex(r=>r.id===mixId);
    if (at<0) return [];
    const ordered=[...groups[0][1],...groups[1][1]];
    const metadata={bank:mixes[at].name,mixId,mixSlot:at%6,
      mixNames:mixes.slice(at-at%6,at-at%6+6).map(r=>r.name),masterVolume:mixes[at].volume};
    const result=[];
    for(let first=0;first<Math.max(1,ordered.length);first+=8) {
      result.push({...metadata,bankFirst:first,bankTotal:ordered.length,parts:ordered.slice(first,first+8).map(row=>{
        const send=rack.parts.find(p=>p.partId===row.id).sends.find(s=>s.returnId===mixId);
        return {...row,volume:send?.level ?? 0,pan:send?.pan ?? 0};
      })});
    }
    return result;
  }
  const banks = [];
  for (const [bank,rows] of groups) for (let first=0; first<rows.length; first+=8) {
    banks.push({bank,bankTotal:rows.length,bankFirst:first,parts:rows.slice(first,first+8).map(row=>({
      ...row,listen:state.product?.daw?.listenStrips?.includes(row.id)
    }))});
  }
  return banks.length ? banks : [{bank:'Parts',bankTotal:0,bankFirst:0,parts:[]}];
}

function mockDeskBank(state,cursor) {
  const mixBanks = cursor.deskMix ? mockDeskBanks(state,cursor.deskMix) : [];
  if (mixBanks.length) return mixBanks[Math.min(cursor.mixBank ?? 0,mixBanks.length-1)];
  const banks = mockDeskBanks(state);
  return banks[Math.min(cursor.deskBank ?? 0,banks.length-1)];
}

function mockStageScreen(kind, state, cursor, library) {
  if (kind === 'eq' || kind === 'help') {
    const eq = state.rack.masterEq;
    if (kind === 'eq' && eq?.mode === 'graphic')
      return {call:SURFACE_STAGE_CALLS.graphicEq,payload:[cursor.graphicBand??0,+eq.enabled,1,eq.graphicPreset+1,(cursor.graphicMenu??-1)+1,...Array.from({length:8},(_,i)=>Math.round(2*(eq.graphicGain[eq.eqBank*8+i]??0)+24)),eq.bandCount,eq.eqBank,...eq.graphicGain.map(v=>Math.round(2*v+24))]};
    const band = cursor.eqBand ?? 0;
    const b = eq?.bands[band] ?? { frequency: 100, gain: 0, q: 0.707 };
    const labels = kind === 'help' ? ['Cursors select encoders', 'Shift+Control: add ADSR', 'Shift+Setup: return  Main: rack'] : [
      'Band|' + ['Low shelf', 'Bell 1', 'Bell 2', 'High shelf'][band], 'Frequency|' + Math.round(b.frequency) + ' Hz',
      'Gain|' + b.gain.toFixed(1) + ' dB', 'Width Q|' + b.q.toFixed(2),
      'Output|' + (eq?.output ?? 0).toFixed(1) + ' dB', 'EQ|' + (eq?.enabled ? 'On' : 'Bypassed')];
    return { call: SURFACE_STAGE_CALLS[kind], payload: rackLabelPayload(kind === 'eq' ? 'MASTER EQ' : 'HELP', labels.map(label => ({label, assigned:true, resolved:true}))) };
  }
  if (kind === 'cue') return mockCueScreen(state, cursor);
  if (kind === 'live') {
    const parts = state?.rack?.parts ?? [];
    const index = mockLivePart(state);
    const arp = parts[index]?.arp ?? {};
    const steps = mockLiveLane(arp).slice(0, 16);
    const name = (p, i) => p.presetName || p.pluginName || `Part ${i + 1}`;
    return { call: SURFACE_STAGE_CALLS.live, payload: livePayload({
      melody: arp.mode === 'pattern' ? arp.degreePattern : [], semitoneRows: arp.patternSemitones,
      part: index >= 0 ? name(parts[index], index) : '', arpOn: arp.enabled === true,
      mode: Math.max(0, ARP_MODE_NAMES.indexOf(arp.mode)), stepsPerBeat: arp.stepsPerBeat ?? 4,
      gate: Math.round((arp.gate ?? 0.5) * 100), steps, cursor: cursor.step ?? 0,
      lane: ['velocityPattern', 'octavePattern', 'ratchetPattern', 'chancePattern', 'tiePattern'].some((k) => arp[k]?.length),
      tempo: Number(state?.performance?.transport?.tempo ?? 120) || 120,
      zones: parts.map((p, i) => ({ name: name(p, i), keyLow: p.keyLow ?? 0, keyHigh: p.keyHigh ?? 127,
                                    playable: p.enabled !== false && p.mute !== true && !p.midiSourcePartId })),
      focused: index,
    }) };
  }
  if (kind === 'meters') {
    // The faders are the mock rack's; the demo plays no audio, so every level is silence.
    const daw=state.product?.daw;
    if (cursor.finder && daw?.feedbackTarget===cursor.finder) {
      const name=state.rack.returns.find(r=>r.returnId===cursor.finder)?.name ?? 'Main';
      const label=Array.from(name.slice(0,32),c=>c.charCodeAt(0)<128?c.charCodeAt(0):63);
      return {call:'set_feedback',payload:[daw.feedbackHz&255,daw.feedbackHz>>8,daw.feedbackNotchHz&255,daw.feedbackNotchHz>>8,label.length,...label]};
    }
    const channel = state.rack.parts.find(p=>p.partId===cursor.deskChannel && p.liveInput);
    if (channel) return {call:'set_channel', payload:channelPayload(channel,cursor.channelEncoder ?? 0,
      state.product?.daw?.listenStrips?.includes(channel.partId))};
    return { call: SURFACE_STAGE_CALLS.meters, payload: metersPayload({
      masterVolume: state?.product?.daw?.masterLevel ?? 1,
      ...mockDeskBank(state,cursor), touched:cursor.touched ?? -1, padMode:0,
    }) };
  }
  if (kind === 'changes') {
    // Changes are read through the plug-in, which only HoSTage has: the demo says so rather than
    // making some up.
    return { call: SURFACE_STAGE_CALLS.changes, payload: changesPayload({
      state: 0, problemText: 'HoSTage reads changes through the plug-in; this preview has none.' }) };
  }
  if (kind === 'discover') {
    const d = mockDiscover(cursor, library);
    const selected = d.sounds[d.selected];
    return { call: SURFACE_STAGE_CALLS.discover, payload: discoverPayload({
      state: !d.enough ? 0 : d.sounds.length === 0 ? 2 : 1, sounds: d.sounds, selected: d.selected,
      neverOpened: d.neverOpened, regularsCounted: d.regularsCounted, kind: d.kind.toUpperCase(),
      centre: d.centre, regulars: d.regulars, likeName: selected?.likeName ?? '', likeLoads: selected?.likeLoads ?? 0,
    }) };
  }
  if (kind === 'layers') {
    const parts = state?.rack?.parts ?? [];
    // Each part's layer group, as the broker finds it: the first enabled group that holds it.
    const groups = state?.rack?.layerGroups ?? [];
    const layerOf = (partId) => {
      for (let g = 0; g < groups.length; g++) {
        const member = groups[g].enabled ? groups[g].members.find((m) => m.partId === partId) : null;
        if (member) return {
          group: g + 1, source: ['velocity', 'key', 'cc', 'expression', 'macro'].indexOf(groups[g].source),
          allocation: ['all', 'roundRobin', 'leastBusy'].indexOf(groups[g].allocation),
          layerLow: Math.round(member.minimum * 127), layerHigh: Math.round(member.maximum * 127),
          layerFade: Math.round(member.crossfade * 127),
        };
      }
      return {};
    };
    return { call: SURFACE_STAGE_CALLS.layers, payload: layersPayload({
      parts: parts.map((p, i) => ({
        name: p.presetName || p.pluginName || `Part ${i + 1}`, keyLow: p.keyLow, keyHigh: p.keyHigh,
        velocityLow: p.velocityLow, velocityHigh: p.velocityHigh, transpose: p.transpose,
        enabled: p.enabled !== false, muted: p.mute === true, fromKeyboard: !p.midiSourcePartId,
        ...layerOf(p.partId),
      })),
      focused: mockLayersFocus(state, cursor),
    }) };
  }
  const songs = mockSoundcheckSongs(state);
  const selected = mockSoundcheckSelected(state, cursor);
  const song = songs[selected];
  return { call: SURFACE_STAGE_CALLS.soundcheck, payload: soundcheckPayload({
    songs, selected, current: state?.performance?.setlist?.currentIndex ?? -1,
    basis: song?.basis ?? '', problems: song?.issues ?? [], seconds: song?.seconds ?? 0,
    preloadOff: (state?.performance?.setlist?.preloadAhead ?? 1) === 0,
  }) };
}

/** What a control page sends the keyboard's page program: its title and eight labels, and its
    values, with the page's own layout after each when it has one. The preview draws from this,
    and so does the Controller's Screen tab while a widget is being dragged. `turned` holds the
    positions of knobs turned in the preview, by "pageId/slotId". */
export function controlPageScreen(page, { active = -1, turned = {}, number = 1, count = 1, parts = [],
                                          levelOf = () => [0, 0], pages = [] } = {}) {
  const positionOf = (slot) => turned[`${page.pageId}/${slot.slotId}`] ?? slot.value ?? 0;
  const slots = (page.slots ?? []).slice(0, 8).map((slot) => ({
    label: slot.shortLabel || slot.displayName,
    position: Math.round(positionOf(slot) * 127),
    assigned: slot.assigned, resolved: slot.resolved, valueText: slot.valueText ?? '',
  }));
  const labels = rackLabelPayload(page.name, slots);
  const laidOut = sanitizeLayout(page.screenLayout);
  const values = rackStatePayload(active, slots, { number, count, envelopeLayout: page.envelopeLayout && !laidOut });
  if (laidOut) {
    // A laid-out page: its widgets after the labels, their values after the knobs'.
    // `parts` are the rack's, for a meter's name; `levelOf` its levels (the mock has no audio);
    // `pages` the rack's, for the page a switch on the strip goes to.
    const views = layoutViews(laidOut, page, { activeEncoder: active, positionOf, parts, levelOf, pages });
    appendLayoutValues(values, views, appendLayoutLabels(labels, views));
  }
  return { labels, values };
}

export function mockSurfaceScreen(state, cursor, library) {
  const pages = Array.isArray(state?.rack?.pages) ? state.rack.pages : [];
  const stage = mockStagePages(state, cursor.directKind);
  const pageCount = pages.length + 1 + stage.length;
  const pageIndex = Math.max(0, Math.min(pageCount - 1, cursor.page));
  if (pageIndex < pages.length) {
    const page = pages[pageIndex];
    const { labels, values } = controlPageScreen(page, { active: cursor.active, turned: cursor.turned,
                                                         number: pageIndex + 1, count: pages.length,
                                                         parts: state?.rack?.parts ?? [], pages });
    return { labels, values,
             call: '', payload: [], pageIndex, pageCount, pageKind: 'control', pageId: page.pageId,
             onKeyboard: false, received: true };
  }
  if (pageIndex > pages.length) {
    const kind = stage[pageIndex - pages.length - 1];
    return { labels: [], values: [], ...mockStageScreen(kind, state, cursor, library),
             pageIndex, pageCount, pageKind: kind, pageId: '', onKeyboard: false, received: true };
  }
  const tempo = Number(state?.performance?.transport?.tempo ?? 120) || 120;
  const transport = { playing: false, bar: 1, beat: 1, tempo, beatsPerBar: 4 };
  return { labels: performanceLabelPayload(transport, []), values: performanceStatePayload(cursor.active, [], transport),
           call: '', payload: [], pageIndex, pageCount, pageKind: 'performance', pageId: '', onKeyboard: false, received: true };
}

// The stage pages' encoders, as the broker reads them: LAYERS E1 picks the part and E2-E6 turn
// its zone (lowest key, highest key, transpose, lowest and highest velocity); SOUNDCHECK E1
// walks the set and E8 checks it again.
function mockLiveEdit(state, cursor, turns, pad, endAtStep = 0) {
  const parts = state?.rack?.parts ?? [];
  const part = parts[mockLivePart(state)];
  if (!part) return;
  const arp = part.arp ?? {};
  const edit = { cmd: 'setPartArp', partId: part.partId };
  if (pad >= 0 || endAtStep > 0 || turns[1] || turns[2] || turns[3] || turns[4]) {
    let steps = mockLiveLane(arp);
    // Shift + pad: the lane ends there. A longer one goes on as it was already sounding.
    if (endAtStep > 0) {
      const was = steps;
      steps = Array.from({ length: clampStage(endAtStep, 1, 16) }, (_, i) => ({ ...was[i % was.length] }));
    }
    if (pad >= 0 && steps[pad]) steps[pad].velocity = steps[pad].velocity > 0 ? 0 : 100;
    const step = steps[cursor.step ?? 0];
    if (step) {
      step.velocity = clampStage(step.velocity + 4 * (turns[1] ?? 0), 0, 127);
      step.octave = clampStage(step.octave + (turns[2] ?? 0), -10, 10);
      step.ratchet = clampStage(step.ratchet + (turns[3] ?? 0), 1, 4);
      step.chance = clampStage(step.chance + 5 * (turns[4] ?? 0), 0, 100);
    }
    Object.assign(edit, { velocityPattern: steps.map((s) => s.velocity), octavePattern: steps.map((s) => s.octave),
                          ratchetPattern: steps.map((s) => s.ratchet), chancePattern: steps.map((s) => s.chance),
                          tiePattern: steps.map((s) => (s.tie ? 1 : 0)) });
  }
  if (turns[5]) edit.gate = Math.max(0.05, Math.min(1, (arp.gate ?? 0.5) + 0.05 * turns[5]));
  if (turns[6]) edit.stepsPerBeat = liveNextRate(arp.stepsPerBeat ?? 4, turns[6]);
  if (turns[7]) {
    const mode = liveNextMode(arp.enabled ? Math.max(0, ARP_MODE_NAMES.indexOf(arp.mode)) : -1, turns[7]);
    edit.enabled = mode >= 0;
    if (mode >= 0) edit.mode = ARP_MODE_NAMES[mode];
  }
  send(edit);
}

function mockStageTurn(kind, state, cursor, encoder, delta) {
  if (kind === 'eq') {
    if (state.rack.masterEq.mode === 'graphic') {
      if(encoder>=state.rack.masterEq.bandCount) return;
      const band=state.rack.masterEq.eqBank*8+encoder;
      mockSurfaceCursor.set({...cursor,graphicBand:encoder});
      send({cmd:'setMasterEq',graphicBand:band,gainDb:Math.max(-12,Math.min(12,state.rack.masterEq.graphicGain[band]+delta*0.5))});
      return;
    }
    const band = cursor.eqBand ?? 0;
    if (encoder === 0) { mockSurfaceCursor.set({...cursor,eqBand:clampStage(band + delta,0,3)}); return; }
    const eq = state.rack.masterEq;
    if (encoder === 4) send({cmd:'setMasterEq', output: Math.max(-24, Math.min(12, eq.output + delta * 0.5))});
    else if (encoder === 5) send({cmd:'setMasterEq', enabled: delta > 0});
    else if (encoder >= 1 && encoder <= 3) {
      const bands = eq.bands.map(b => ({...b}));
      if (encoder === 1) bands[band].frequency = Math.max(20, Math.min(20000, bands[band].frequency * 2 ** (delta / 24)));
      if (encoder === 2) bands[band].gain = Math.max(-18, Math.min(18, bands[band].gain + delta * 0.5));
      if (encoder === 3) bands[band].q = Math.max(0.2, Math.min(10, bands[band].q + delta * 0.05));
      send({cmd:'setMasterEq',bands});
    }
    return;
  }
  if (kind === 'live') {
    // E1 the step, E2-E5 its velocity, octave, ratchets and chance, E6-E8 gate, rate, mode.
    if (encoder === 0) { mockSurfaceCursor.set({ ...cursor, active: 0, octaveRest: 0, step: clampStage((cursor.step ?? 0) + delta, 0, 15) }); return; }
    const turns = [0, 0, 0, 0, 0, 0, 0, 0];
    if (encoder === 2) {
      const partId = state?.rack?.parts?.[mockLivePart(state)]?.partId;
      let rest = cursor.octavePart === partId ? cursor.octaveRest ?? 0 : 0;
      if (rest * delta < 0) rest = 0;
      rest += delta;
      turns[encoder] = Math.trunc(rest / 4);
      mockSurfaceCursor.set({ ...cursor, octavePart: partId, octaveRest: rest % 4 });
      if (!turns[encoder]) return;
    } else turns[encoder] = delta;
    mockLiveEdit(state, cursor, turns, -1);
    return;
  }
  if (kind === 'meters') {
    const input = state.rack.parts.find(p=>p.partId===cursor.deskChannel && p.liveInput);
    if (input) {
      const s=input.channelStrip;
      const clamp=(v,lo,hi)=>Math.min(hi,Math.max(lo,v));
      let fields;
      if (encoder===0) fields={trimDb:clamp(input.inputTrimDb+delta*.5,-24,24)};
      else if (encoder===1) fields={gateDb:clamp(s.gateDb+delta,-90,0)};
      else if (encoder===6) fields={thresholdDb:clamp(s.thresholdDb+delta,-60,0)};
      else if (encoder===7) fields={ratio:clamp(s.ratio+delta*.1,1,20)};
      else fields={bands:s.bands.map((b,i)=>i!==encoder-2?b:mockSurfaceShift
        ? {...b,hz:clamp(b.hz*2**(delta/24),20,20000)} : {...b,gain:clamp(b.gain+delta*.5,-18,18)})};
      mockSurfaceCursor.set({...cursor,channelEncoder:encoder});
      setInputChannelStrip(input.partId,fields);
      return;
    }
    const part = mockDeskBank(state,cursor).parts[encoder];
    if (part?.kind === 0) {
      mockSurfaceCursor.set({ ...cursor, touched:encoder });
      const pan=Math.min(1,Math.max(-1,(part.pan ?? 0) + delta*.02));
      if (cursor.deskMix) setMonitorPan(part.id,cursor.deskMix,pan);
      else setPartMixer(part.id,{pan});
    }
    return;
  }
  if (kind === 'cue') {
    const setlist = state?.performance?.setlist ?? { items: [], currentIndex: -1 };
    const { items, currentIndex } = state.performance.arrangement;
    if (encoder === 1 && items.length) mockSurfaceCursor.set({ ...cursor, active: 1,
      pickedSection: clampStage(((cursor.pickedSection ?? -1) >= 0 ? cursor.pickedSection : currentIndex) + delta, 0, items.length - 1) });
    if (encoder !== 0 || setlist.items.length === 0) return;
    const from = (cursor.picked ?? -1) >= 0 ? cursor.picked : setlist.currentIndex ?? -1;
    const picked = clampStage(from + delta, 0, setlist.items.length - 1);
    mockSurfaceCursor.set({ ...cursor, active: 0, picked: picked === setlist.currentIndex ? -1 : picked });
    return;
  }
  if (kind === 'discover') {
    const d = mockDiscover(cursor, get(hostLibrary));
    const last = Math.max(0, d.sounds.length - 1);
    if (encoder === 0) mockSurfaceCursor.set({ ...cursor, active: 0, sound: clampStage(d.selected + delta, 0, last) });
    else if (encoder === 1) mockSurfaceCursor.set({ ...cursor, active: 0, sound: clampStage(d.selected + 8 * delta, 0, last) });
    else if (encoder === 2) {
      const at = clampStage(d.kinds.indexOf(d.kind) + 1 + delta, 0, d.kinds.length);
      mockSurfaceCursor.set({ ...cursor, active: 0, sound: 0, kind: at === 0 ? '' : d.kinds[at - 1] });
    } else if (encoder === 3 && d.sounds[d.selected] && d.sounds[d.selected].kept !== delta > 0) {
      send({ cmd: 'setLibraryUserMetadata', recordId: d.sounds[d.selected].recordId, favourite: delta > 0 });
    }
    return;
  }
  if (kind === 'layers') {
    const parts = state?.rack?.parts ?? [];
    const focused = mockLayersFocus(state, cursor);
    if (encoder === 0) {
      mockSurfaceCursor.set({ ...cursor, active: 0, part: clampStage(focused + delta, 0, Math.max(0, parts.length - 1)) });
      return;
    }
    const part = parts[focused];
    if (!part || encoder > 5) return;
    const zone = { keyLow: part.keyLow, keyHigh: part.keyHigh, transpose: part.transpose,
                   velocityLow: part.velocityLow, velocityHigh: part.velocityHigh };
    if (encoder === 1) zone.keyLow = clampStage(zone.keyLow + delta, 0, zone.keyHigh);
    else if (encoder === 2) zone.keyHigh = clampStage(zone.keyHigh + delta, zone.keyLow, 127);
    else if (encoder === 3) zone.transpose = clampStage(zone.transpose + delta, -48, 48);
    else if (encoder === 4) zone.velocityLow = clampStage(zone.velocityLow + delta, 1, zone.velocityHigh);
    else zone.velocityHigh = clampStage(zone.velocityHigh + delta, zone.velocityLow, 127);
    send({ cmd: 'setPartMidiRules', partId: part.partId, ...zone });
    return;
  }
  if (encoder === 0) {
    const count = state?.performance?.setlist?.items?.length ?? 0;
    const song = clampStage(mockSoundcheckSelected(state, cursor) + delta, 0, Math.max(0, count - 1));
    mockSurfaceCursor.set({ ...cursor, active: 0, song });
  } else if (encoder === 7) {
    send({ cmd: 'checkSetlistSoundcheck' });
  }
}

function mockSurfaceInput(data) {
  const [status, cc, value] = Array.isArray(data) ? data : [];
  if ((status & 0xf0) !== 0xb0) return;
  const state = get(hostState);
  const controlPages = state?.rack?.pages?.length ?? 0;
  const stage = mockStagePages(state, get(mockSurfaceCursor).directKind);
  const pageCount = controlPages + 1 + stage.length;
  const cursor = get(mockSurfaceCursor);
  if (stage[cursor.page-controlPages-1] === 'meters') {
    const active=cursor.finder && state.product.daw.feedbackTarget===cursor.finder;
    if (mockSurfaceShift && cc===33 && value===127 && !cursor.deskChannel) {
      if (active) stopFeedbackFinder(cursor.finder);
      else startFeedbackFinder(cursor.deskMix || '@master');
      mockSurfaceCursor.set({...cursor,finder:active?'':cursor.deskMix || '@master'});
      return;
    }
    if (active && cc>=1 && cc<=8) {
      if (value && cc===1) applyFeedbackNotch(cursor.finder,state.product.daw.feedbackHz);
      if (value && cc===2) clearFeedbackNotch(cursor.finder);
      if (value && cc===8) stopFeedbackFinder(cursor.finder);
      return;
    }
  }
  if (stage[cursor.page-controlPages-1] === 'meters' && !mockSurfaceShift) {
    const mixes = state.rack.returns.filter(r=>r.outputPair>0);
    const mixAt=mixes.findIndex(r=>r.returnId===cursor.deskMix);
    if (mixAt>=0 && cc===34) {
      const delta=value<64?value:value-128;
      const id=mixes[Math.max(0,Math.min(mixes.length-1,mixAt+delta))].returnId;
      mockSurfaceCursor.set({...cursor,deskMix:id,mixBank:0});
      return;
    }
    if (value === 127 && (cc === 29 || cc === 31)) {
      const key=mixAt>=0?'mixBank':'deskBank';
      const bank = Math.min(mockDeskBanks(state,cursor.deskMix).length-1,Math.max(0,(cursor[key] ?? 0)+(cc===29?-1:1)));
      mockSurfaceCursor.set({...cursor,[key]:bank,touched:-1,deskChannel:''});
      return;
    }
    if (mixAt < 0 && !cursor.deskChannel && !cursor.finder && (cc===34 || (cc===33 && value===127))) {
      const rows=mockDeskBank(state,cursor).parts;
      if (!rows.length) return;
      const delta=cc===34 ? (value<64 ? value : value-128) : 0;
      const touched=Math.max(0,Math.min(rows.length-1,Math.max(0,cursor.touched ?? 0)+delta));
      const row=rows[touched];
      if (cc===34) mockSurfaceCursor.set({...cursor,touched});
      else if (row.monitor) mockSurfaceCursor.set({...cursor,deskMix:row.id,mixBank:0,touched:-1});
      else if (row.kind===0) {
        focusRackPart(row.id,{followEditor:false});
        mockSurfaceCursor.set({...cursor,touched,deskChannel:row.liveInput ? row.id : '',channelEncoder:0});
      }
      return;
    }
    if (value > 0 && cc>=1 && cc<=8) {
      if (mixAt>=0) {
        if (cc===8) mockSurfaceCursor.set({...cursor,deskMix:''});
        else if (cc<=6 && mixes[mixAt-mixAt%6+cc-1]) mockSurfaceCursor.set({...cursor,deskMix:mixes[mixAt-mixAt%6+cc-1].returnId,mixBank:0});
        return;
      }
      const input = state.rack.parts.find(p=>p.partId===cursor.deskChannel && p.liveInput);
      if (input) {
        const field=['highPass','gate','equalizer','compressor'][cc-1];
        if (field) setInputChannelStrip(input.partId,{[field]:!input.channelStrip[field]});
        if (cc===5) listenStrip(input.partId);
        if (cc===8) mockSurfaceCursor.set({...cursor,deskChannel:''});
        return;
      }
      return;
    }
  }
  if (cc === 1 && value > 0 && stage[cursor.page - controlPages - 1] === 'cue' && (cursor.picked ?? -1) >= 0) {
    // Pad 1 goes to the song E1 picked, as setlistGo does on the keyboard.
    mockSurfaceCursor.set({ ...cursor, picked: -1 });
    send({ cmd: 'setlistGo', index: cursor.picked });
  } else if (cc >= 2 && cc <= 8 && value > 0 && stage[cursor.page - controlPages - 1] === 'cue') {
    const { arrangement, setlist } = state.performance;
    const track = setlist.items[setlist.currentIndex]?.tracks?.[cc - 4];
    if (cc === 2 && (cursor.pickedSection ?? -1) >= 0) send({ cmd: 'goToSection', index: cursor.pickedSection });
    else if (cc === 3 && arrangement.playing) send({ cmd: 'stayInSection', on: !arrangement.staying });
    else if (track) send({ cmd: 'setTrackByHand', trackId: track.trackId, on: !track.byHand });
  } else if (cc === 58) {
    mockSurfaceShift = value === 127;
  } else if (cc === 65 && value === 127 && mockSurfaceShift) {
    if(cursor.directKind==='help') mockSurfaceCursor.set({...cursor,page:cursor.helpReturnPage,directKind:cursor.helpReturnKind});
    else mockSurfaceCursor.set({...cursor,page:controlPages+mockStagePages(state,'help').length,directKind:'help',helpReturnPage:cursor.page,helpReturnKind:cursor.directKind});
  } else if (cc >= 1 && cc <= 8 && value > 0 && stage[cursor.page - controlPages - 1] === 'live') {
    // A pad turns a step of the cursor's half on or off; with Shift held it ends the lane there.
    const step = ((cursor.step ?? 0) < 8 ? 0 : 8) + cc;
    mockLiveEdit(state, cursor, [0, 0, 0, 0, 0, 0, 0, 0], mockSurfaceShift ? -1 : step - 1, mockSurfaceShift ? step : 0);
  } else if (cc >= 1 && cc <= 8 && value > 0 && stage[cursor.page - controlPages - 1] === 'discover') {
    // A pad auditions the sound in its row, as on the keyboard.
    const d = mockDiscover(cursor, get(hostLibrary));
    const row = d.sounds[discoverFirstRow(d.sounds.length, d.selected) + cc - 1];
    if (row) send({ cmd: 'auditionRecord', recordId: row.recordId });
  } else if ((cc === 39 || cc === 40) && value === 127) {
    if(cursor.directKind==='help') return;
    const page = (cursor.page + (cc === 40 ? 1 : pageCount - 1)) % pageCount;
    mockSurfaceCursor.set({ ...cursor, page, active: 0, deskChannel:'',deskMix:'' });
  } else if (cc >= 19 && cc <= 26 && value === 127) {
    mockSurfaceCursor.set({ ...cursor, active: cc - 19 });
  } else if (cc >= 11 && cc <= 18) {
    const active = cc - 11;
    const delta = value === 127 ? -1 : value;
    if (cursor.page > controlPages) {
      mockStageTurn(stage[cursor.page - controlPages - 1], state, cursor, active, delta);
      return;
    }
    mockSurfaceCursor.set({ ...cursor, active });
    const page = state?.rack?.pages?.[cursor.page];
    const slot = page?.slots?.[active];
    if (slot?.assigned && slot?.resolved) {
      const key = `${page.pageId}/${slot.slotId}`;
      const next = Math.max(0, Math.min(1, (cursor.turned[key] ?? slot.value ?? 0) + delta / 127));
      mockSurfaceCursor.set({ ...cursor, active, turned: { ...cursor.turned, [key]: next } });
      send({ cmd: 'setControlSlotValue', pageId: page.pageId, slotId: slot.slotId, value: next });
    }
  }
}

// When pages go away (a control page removed, a stage page turned off) the stand-in's cursor
// comes back onto a page that exists, as the broker's does (Ctrl49Reducer::setPageCount): later
// Page presses then step from there rather than from a page that is no longer counted.
hostState.subscribe((state) => {
  if (!state) return;
  const count = (state?.rack?.pages?.length ?? 0) + 1 + mockStagePages(state,get(mockSurfaceCursor).directKind).length;
  const cursor = get(mockSurfaceCursor);
  if (cursor.page > count - 1) mockSurfaceCursor.set({ ...cursor, page: count - 1, active: 0 });
});

/** What the app's CTRL49 screen draws: the broker's bytes in the application, the stand-in
    everywhere else. */
export const ctrl49Screen = derived(
  [hostSurfaceScreen, hostState, mockSurfaceCursor, hostLibrary],
  ([live, state, cursor, library]) => (isHostAvailable() ? live : mockSurfaceScreen(state, cursor, library)),
);

// MIDI learn: which slot is armed and listening right now. The bind itself lands in the
// state (each slot's midiCc/midiChannel); this store only tracks the transient arming.
export const hostMidiLearn = writable({ armed: false, pageId: '', slotId: '' });
/** Parameter learn: which slot is waiting for you to move something in the plug-in. */
export const hostParamLearn = writable({ armed: false, pageId: '', slotId: '', parameterId: '' });

// The arp playhead per part: partId -> live pattern step (-1 while idle). Fed by tiny
// change-driven events from the engine; the grid only lights the column it names.
export const hostArpStep = writable({});

// The chorder's capture: which part is listening and what it wants next (the target key,
// then the chord). Driven by instrumentHostChordLearn events; the map itself lands in the
// part's midiFx via the state.
export const hostChordLearn = writable({ armed: false, partId: '', stage: '', key: -1 });

// The Chords module playing, by part: { chord, step, pads } — the set chord it last played,
// the progression step that plays next, a bit per sounding pad. instrumentHostChordsLive.
export const hostChordsLive = writable({});

// Each MIDI module's light, by part and slot: a count that moves when the module changes a note.
export const hostModuleActivity = writable({});

/** What localhost pretends the engine did with a chordPad / chordStep (MidiFxChain's rules),
    so the editor's lights can be tried without a host. */
export function applyMockChordsLive(live, fx, payload) {
  const was = live ?? { chord: -1, step: 0, pads: 0 };
  const steps = fx?.chordProgression ? (fx.progression ?? []).length : 0;
  if (payload?.cmd === 'chordPad') {
    const pad = Number(payload.pad);
    if (!(pad >= 0 && pad < 32)) return was;
    if (Number(payload.velocity ?? 100) <= 0) return { ...was, pads: was.pads & ~(1 << pad) };
    const chord = fx?.chordPads ? (fx.padMap?.[pad] ?? -1) : -1;
    if (chord < 0 || chord >= (fx.chordSet ?? []).length) return was;
    return { ...was, chord, pads: was.pads | (1 << pad) };
  }
  if (payload?.cmd === 'chordStep' && steps > 0) {
    const to = 'step' in payload ? Number(payload.step) : was.step + Number(payload.delta ?? 1);
    return { ...was, step: ((to % steps) + steps) % steps };
  }
  return was;
}

// The one keyboard on screen has two jobs. `play`: a selectable span to audition with. `range`: all
// 128 keys with every part's key range drawn beneath, for setting a split by dragging — the
// same picture, grown, rather than a second keyboard somewhere else that never quite lined up
// with the first. Session state, not document state: which mode you are in is not a setting.
export const hostKeyboardMode = writable({ mode: 'play', partId: '' });
/** A part's colour on the keyboard and on its own row, by rack position — the same six the
    split lanes used, so a colour seen on a key is findable in the rack without a legend. */
export const partColor = (index) =>
  ['#3d81c4', '#4aa88c', '#b4854a', '#9a6bbf', '#c46a6a', '#6a94c4'][((index % 6) + 6) % 6];
export function showPartRange(partId) {
  hostKeyboardMode.set({ mode: 'range', partId: String(partId ?? '') });
  // Range editing selects the part but must not replace/open a plug-in editor. A VST editor
  // can block its message thread while opening, which has nothing to do with setting a split.
  if (partId) focusRackPart(partId, { followEditor: false });
}
export function showKeyboardPlay() {
  hostKeyboardMode.set({ mode: 'play', partId: '' });
}

// Hardware total recall, in its three moments.
//
// Capturing: which part is listening and how much has arrived. The byte counter is the only
// evidence a person gets that the synth answered at all — a dump that never came looks
// exactly like a dump still coming.
export const hostPatchCapture = writable({ armed: false, partId: '', messages: 0, bytes: 0 });
// Sending: progress on the paced transmission, per part. Cleared as each one finishes, so
// an empty map means nothing is going out.
export const hostPatchSends = writable({});
// The question a session asks when it opens holding patches whose policy is "ask". Nothing
// has been transmitted at this point, and nothing will be until somebody says so.
export const hostPatchPrompt = writable([]);
// The last compare: where the part's patch and a library patch differ. null until asked.
export const hostPatchCompare = writable(null);

export function normalizePatchCompare(payload) {
  if (!payload || typeof payload !== 'object') return null;
  const int = (v, d = 0) => (Number.isInteger(v) ? v : d);
  return {
    partId: String(payload.partId ?? ''),
    recordId: String(payload.recordId ?? ''),
    nameA: String(payload.nameA ?? ''),
    nameB: String(payload.nameB ?? ''),
    identical: payload.identical === true,
    messagesA: int(payload.messagesA), messagesB: int(payload.messagesB),
    bytesA: int(payload.bytesA), bytesB: int(payload.bytesB),
    totalDifferences: int(payload.totalDifferences),
    truncated: payload.truncated === true,
    differences: (Array.isArray(payload.differences) ? payload.differences : []).map((d) => ({
      message: int(d?.message), offset: int(d?.offset),
      before: int(d?.before, -1), after: int(d?.after, -1),
    })),
  };
}

/** What is currently being dragged, so the canvas can light up the legal targets. It has to be
    a store rather than the drag event's own payload: dataTransfer is deliberately unreadable
    during dragover — the moment when the answer is needed. Cleared on dragend, always. */
export const hostCanvasDrag = writable({ kind: '', id: '', label: '' });

/** The parameter being dragged onto the controller drawing, if any.

    A store rather than a dataTransfer payload for the same reason the canvas drag is one: a
    dragover handler cannot READ dataTransfer's data (the browser withholds it until the drop),
    so the only way to decide whether a target should light up is to have put the answer
    somewhere both ends can see. */
export const hostParamDrag = writable({ partId: '', parameterId: '', name: '' });

export function normalizeMidiLearn(payload) {
  return {
    armed: payload?.armed === true,
    pageId: String(payload?.pageId ?? ''),
    slotId: String(payload?.slotId ?? ''),
    // What bound, when something did: a controller, or a pad's note. -1 for the other.
    cc: Number.isInteger(payload?.cc) ? payload.cc : -1,
    note: Number.isInteger(payload?.note) ? payload.note : -1,
  };
}

export function normalizeHostSurface(payload) {
  const known = ['searching', 'heldElsewhere', 'connecting', 'connected', 'failed', 'paused'];
  const state = String(payload?.state ?? '');
  return {
    state: known.includes(state) ? state : 'searching',
    detail: String(payload?.detail ?? ''),
    device: String(payload?.device ?? ''),
    pageIndex: Math.max(0, Math.trunc(Number(payload?.pageIndex ?? 0) || 0)),
    activeSlot: Math.max(0, Math.min(7, Number(payload?.activeSlot ?? 0) || 0)),
    padBank: Math.max(0, Math.min(3, Number(payload?.padBank ?? 0) || 0)),
    movementSeq: Math.max(0, Math.trunc(Number(payload?.movementSeq ?? 0) || 0)),
    movingSlot: Math.max(-1, Math.min(7, Math.trunc(Number(payload?.movingSlot ?? -1) || 0))),
    // The keyboard's last refusal of a display command, by name ("The keyboard refused draw:
    // out of memory"), and how many there have been this connection.
    deviceError: String(payload?.deviceError ?? ''),
    deviceRefusals: Math.max(0, Math.trunc(Number(payload?.deviceRefusals ?? 0) || 0)),
    // Why it is not connected, when that is known: see surfaceStatusText.
    searchReason: ['unplugged', 'noDriver', 'portBusy', 'captureFailed', 'error'].includes(payload?.searchReason)
      ? payload.searchReason : '',
  };
}

/** The CTRL49's status in words, for every place that shows it. `short` is one line for a
    status row; `detail` is the broker's own explanation (a driver hint, the port error), shown
    wherever there is room. Each reason is a different thing to do, so each reads differently —
    before, a keyboard with no driver and a keyboard in a drawer both said "looking for a CTRL49". */
export function surfaceStatusText(surface) {
  const detail = String(surface?.detail ?? '');
  switch (surface?.state) {
    case 'connected': return { short: `${surface.device || 'CTRL49'} connected`, detail: '', tone: 'ok' };
    case 'connecting': return { short: 'CTRL49 found, starting its display…', detail: '', tone: 'busy' };
    case 'heldElsewhere': return { short: 'CTRL49 is in use by another HoSTage window', detail: '', tone: 'warn' };
    case 'failed': return { short: 'The CTRL49 did not start', detail, tone: 'error' };
    case 'paused': return { short: 'CTRL49 released (HoSTage is closed)', detail: '', tone: 'idle' };
    default: break;
  }
  switch (surface?.searchReason) {
    case 'noDriver': return { short: 'CTRL49 plugged in, but its driver is missing', detail, tone: 'error' };
    case 'portBusy': return { short: 'CTRL49 is in use by another program', detail, tone: 'warn' };
    case 'captureFailed': return { short: "CTRL49's display port would not open", detail, tone: 'error' };
    case 'error': return { short: 'CTRL49 could not be opened', detail, tone: 'error' };
    default: return { short: 'No CTRL49 connected', detail: '', tone: 'idle', hint: 'plug it in and it connects by itself' };
  }
}

// --- the surface as a picture --------------------------------------------------------------------

export function emptySurfaceLayout() {
  return { displayName: '', vendor: '', aspect: 0, controls: [], regions: [], connected: false,
           // The owner's own controller, when they described one: what to prefill the form
           // with, and whether a count is running.
           profileId: '', own: false, profiles: [], userSurface: '', userEncoders: 0, userFaders: 0, userPads: 0,
           learning: false, heard: 0 };
}

// The regions a person actually thinks in — "the encoders", "the pads", "the keys" — rather
// than sixty individual controls. Clicking one zooms the drawing to it; the back button
// returns to the whole instrument.
const SURFACE_REGIONS = [
  { id: 'encoders',  label: 'Encoders',  kinds: ['encoder'] },
  { id: 'pads',      label: 'Pads',      kinds: ['pad', 'switch'] },
  { id: 'faders',    label: 'Faders',    kinds: ['fader'] },
  { id: 'buttons',   label: 'Buttons',   kinds: ['button', 'dial'] },
  { id: 'keys',      label: 'Keys',      kinds: ['keys', 'wheel'] },
];

export function normalizeSurfaceLayout(payload) {
  const p = payload && typeof payload === 'object' ? payload : {};
  const controls = (Array.isArray(p.controls) ? p.controls : []).map((c) => ({
    controlId: String(c?.controlId ?? ''),
    kind: String(c?.kind ?? ''),
    label: String(c?.label ?? ''),
    x: Number(c?.x ?? 0),
    y: Number(c?.y ?? 0),
    w: Number(c?.w ?? 0),
    h: Number(c?.h ?? 0),
    // -1 is the honest answer for a control CONspire cannot reach, and the drawing has to keep
    // saying so rather than rounding it to 0 and implying "the first one".
    index: Number.isFinite(Number(c?.index)) ? Number(c.index) : -1,
  }));

  const regions = SURFACE_REGIONS
    .map((region) => {
      const members = controls.filter((c) => region.kinds.includes(c.kind));
      if (members.length === 0) return null;
      // The box that holds them, with a little air so a zoomed region does not sit against
      // the edges of its own frame.
      const pad = 0.015;
      const x = Math.max(0, Math.min(...members.map((c) => c.x)) - pad);
      const y = Math.max(0, Math.min(...members.map((c) => c.y)) - pad);
      const right = Math.min(1, Math.max(...members.map((c) => c.x + c.w)) + pad);
      const bottom = Math.min(1, Math.max(...members.map((c) => c.y + c.h)) + pad);
      return {
        id: region.id,
        label: region.label,
        count: members.length,
        addressable: members.filter((c) => c.index >= 0).length,
        x, y, w: right - x, h: bottom - y,
      };
    })
    .filter(Boolean);

  return {
    profileId: String(p.profileId ?? ''),
    // The drawing is of a controller plugged in right now (matched by its MIDI port name).
    connected: p.connected === true,
    displayName: String(p.displayName ?? ''),
    vendor: String(p.vendor ?? ''),
    aspect: Number(p.aspect ?? 0) || 0,
    controls,
    regions,
    // The owner's own controller, when they described one: enough to prefill the form and to
    // show a running count, without a second round trip for either.
    // Which drawing this is, and which others exist: the described one stands in for the
    // authored ones by default, and the picker in the panel is how you get the CTRL49's own
    // picture back without forgetting what you described.
    // eslint-disable-next-line no-dupe-keys -- the first `profileId` keeps the key in first place
    profileId: String(p?.profileId ?? ''),
    own: p?.own === true,
    profiles: (Array.isArray(p?.profiles) ? p.profiles : []).map((r) => ({
      profileId: String(r?.profileId ?? ''),
      displayName: String(r?.displayName ?? ''),
      vendor: String(r?.vendor ?? ''),
    })).filter((r) => r.profileId),
    userSurface: String(p.userSurface ?? ''),
    userEncoders: Number(p.userEncoders ?? 0),
    userFaders: Number(p.userFaders ?? 0),
    userPads: Number(p.userPads ?? 0),
    learning: p.learning === true,
    heard: Number(p.heard ?? 0),
  };
}

/** The id the host mints for a control's slot (InstrumentRackHost::ensureSurfaceSlot): the
    first layer keeps the id every slot always had, later layers carry theirs. */
export function surfaceSlotId(kind, index, layer = 0) {
  return `${kind}-${index + 1}${layer > 0 ? `-L${layer + 1}` : ''}`;
}

/** How many layers a pad has on a page and which one it is playing (CE RackModel
    ControlPage::padLayers). A pad the page does not list has one layer, and plays it. */
export function padLayers(page, index) {
  const found = (Array.isArray(page?.padLayers) ? page.padLayers : []).find((l) => l.index === index);
  return found ? { count: found.count, active: found.active } : { count: 1, active: 0 };
}

/** The colour a pad shows on a layer when nobody chose one — the same four the host lights the
    hardware with (padLayerColour in RackModel.cpp): the unit's stock orange first. */
export const PAD_LAYER_COLOURS = ['#ffa500', '#00c8ff', '#e040ff', '#40ff60'];
export const MAX_PAD_LAYERS = 4;

export function padColourCss(slot, layer) {
  const colour = Number.isInteger(slot?.colour) && slot.colour >= 0 ? slot.colour : -1;
  return colour >= 0 ? `#${colour.toString(16).padStart(6, '0')}`
    : PAD_LAYER_COLOURS[Math.max(0, Math.min(MAX_PAD_LAYERS - 1, layer))];
}

/** The control-page slot a physical control drives, or null for one the runtime cannot reach.

    One number joins the drawing to the assignments. A control page has eight slots; the
    profile gives its encoders index 0..7 (SurfaceProfile.cpp, "Ctrl49Reducer: encoderSlot
    0..7"), and the runtime addresses slot N with encoder N. Encoders, faders and pads address
    slots; everything else is drawn, labelled and inert.

    A pad has a slot per LAYER. Asked without one, this answers for the layer the pad is
    playing, because that is the slot the pad drives and the one the drawing shows. */
export function surfaceControlSlot(page, control, layer) {
  if (!page || !control) return null;
  const kind = String(control.kind ?? '');
  if (kind !== 'encoder' && kind !== 'fader' && kind !== 'pad' && kind !== 'button' && kind !== 'switch') return null;
  const index = Number(control.index);
  if (!Number.isInteger(index) || index < 0) return null;
  const wanted = kind === 'pad' ? (Number.isInteger(layer) ? layer : padLayers(page, index).active)
    : kind === 'fader' ? (Number.isInteger(layer) ? layer : (page.faderLayers?.active ?? 0)) : 0;
  // A slot says which physical control it rides. One that says nothing is from before slots
  // could — an encoder, at its place among the encoders — which is the join the drawing has
  // always used and must keep using for every page saved before faders and pads had slots.
  let legacyEncoders = 0;
  for (const slot of (Array.isArray(page.slots) ? page.slots : [])) {
    const slotKind = slot?.kind ?? 'encoder';
    const slotIndex = Number.isInteger(slot?.index) && slot.index >= 0
      ? slot.index : (slotKind === 'encoder' ? legacyEncoders++ : -1);
    if (slotKind === kind && slotIndex === index && (slot?.layer ?? 0) === wanted) return slot;
  }
  return null;
}

export const hostSurfaceLayout = writable(emptySurfaceLayout());

// The browser preview has no hardware and no native profile registry, so it gets a stand-in
// with the same SHAPE — a couple of controls of each kind, including one nobody can address —
// so the drawing, the regions and the "not mapped" wording are all exercisable off Windows.
export function mockSurfaceLayout() {
  const controls = [
    { controlId: 'display', kind: 'display', label: 'Screen', x: 0.46, y: 0.06, w: 0.13, h: 0.2, index: -1 },
    { controlId: 'fader-master', kind: 'fader', label: 'Master volume', x: 0.12, y: 0.09, w: 0.02, h: 0.18, index: 8 },
    { controlId: 'keys', kind: 'keys', label: '49 keys', x: 0.11, y: 0.51, w: 0.88, h: 0.46, index: -1 },
    { controlId: 'wheel-pitch', kind: 'wheel', label: 'Pitch', x: 0.02, y: 0.63, w: 0.03, h: 0.18, index: -1 },
  ];
  for (let i = 0; i < 8; i += 1) {
    controls.push({ controlId: `fader-${i + 1}`, kind: 'fader', label: `F${i + 1}`,
                    x: 0.174 + i * 0.0345, y: 0.09, w: 0.024, h: 0.18, index: i });
    controls.push({ controlId: `encoder-${i + 1}`, kind: 'encoder', label: `${i + 1}`,
                    x: 0.788 + (i % 4) * 0.044, y: 0.062 + Math.floor(i / 4) * 0.089,
                    w: 0.035, h: 0.08, index: i });
    controls.push({ controlId: `pad-${i + 1}`, kind: 'pad', label: `${i + 1}`,
                    x: 0.787 + (i % 4) * 0.044, y: i >= 4 ? 0.38 : 0.289,
                    w: 0.037, h: 0.08, index: i + 1 });
    // The small switch above each pad (SurfaceProfile.cpp, button-division-N): S1-S8.
    controls.push({ controlId: `button-division-${i + 1}`, kind: 'switch', label: `S${i + 1}`,
                    x: 0.794 + (i % 4) * 0.044, y: i >= 4 ? 0.348 : 0.257,
                    w: 0.022, h: 0.028, index: i + 1 });
    controls.push({ controlId: `button-b${i + 1}`, kind: 'button', label: `B${i + 1}`,
                    x: 0.174 + i * 0.0345, y: 0.384, w: 0.024, h: 0.04, index: i });
  }
  return { profileId: 'akai-ctrl49', displayName: 'M-Audio CTRL49', vendor: 'M-Audio',
           aspect: 2.31, controls };
}

// --- §17.7: the support bundle ------------------------------------------------------------------

export function emptySupportBundle() {
  return { entries: [], includeStateBlobs: false, includeWorkerDumps: false,
           written: false, path: '' };
}

export function normalizeSupportBundle(payload) {
  const p = payload && typeof payload === 'object' ? payload : {};
  return {
    entries: (Array.isArray(p.entries) ? p.entries : []).map((e) => ({
      name: String(e?.name ?? ''),
      description: String(e?.description ?? ''),
      sizeBytes: Number(e?.sizeBytes ?? 0),
      included: e?.included === true,
      note: String(e?.note ?? ''),
    })),
    includeStateBlobs: p.includeStateBlobs === true,
    includeWorkerDumps: p.includeWorkerDumps === true,
    // Absent means "this was a preview", which is not the same as a failed export — the panel
    // has to be able to tell them apart or it will report a file that does not exist.
    written: p.written === true,
    path: String(p.path ?? ''),
  };
}

// --- the Stage 4 library ------------------------------------------------------------------------

// The browser's query. Every facet carries two lists because a chip can be REFUSED as well as
// chosen — "pads, but nothing distorted" is the search a person runs once they know what they
// do not want, and it is the one the product this succeeds could never express. Mirrors
// LibraryQuery in CE/src/InstrumentHost/Library.h; the shape is the wire format both ways.

// The measured scales, mirroring SonicProbe.cpp. They live here as well as there because a
// slider that maps its handle differently from the filter behind it is a slider that lies —
// and the C++ test and the JS test check the same two constants per axis.
const LOG_SCALES = {
  brightness: [120, 9000],     // Hz
  attack: [0.001, 2],          // seconds
  tail: [0.05, 10],            // seconds
};

/** A normalised 0..1 position back into the unit the inspector shows. */
export function measuredValue(axis, normalised) {
  const t = Math.min(1, Math.max(0, Number(normalised) || 0));
  if (axis === 'cost') return t * 25;              // percent of one core
  if (axis === 'width') return t;                  // already a ratio
  const [low, high] = LOG_SCALES[axis] ?? [0, 1];
  return Math.exp(Math.log(low) + t * (Math.log(high) - Math.log(low)));
}

/** And back, so a filter built from a real value lands on the same handle. */
export function measuredNormalised(axis, value) {
  const v = Number(value) || 0;
  if (axis === 'cost') return Math.min(1, Math.max(0, v / 25));
  if (axis === 'width') return Math.min(1, Math.max(0, v));
  const [low, high] = LOG_SCALES[axis] ?? [0, 1];
  if (!(v > 0)) return 0;
  const t = (Math.log(Math.min(high, Math.max(low, v))) - Math.log(low))
            / (Math.log(high) - Math.log(low));
  return Math.min(1, Math.max(0, t));
}

/** What a handle is worth, in words, on each axis. */
export function measuredLabel(axis, normalised) {
  const v = measuredValue(axis, normalised);
  if (axis === 'brightness') return v >= 1000 ? `${(v / 1000).toFixed(1)} kHz` : `${Math.round(v)} Hz`;
  if (axis === 'attack' || axis === 'tail') {
    return v >= 1 ? `${v.toFixed(2)} s` : `${Math.round(v * 1000)} ms`;
  }
  if (axis === 'cost') return `${v.toFixed(1)}%`;
  return v < 0.05 ? 'mono' : v.toFixed(2);
}

export function emptyLibraryQuery() {
  return {
    text: '',
    type: '',
    collection: '',
    favouritesOnly: false,
    minRating: 0,
    availableOnly: false,
    // Zero is off. A record with no arrival time never matches a live filter — see
    // recordAddedWithin in CE/src/InstrumentHost/Library.cpp, which is the authority.
    addedWithinDays: 0,
    // Folded duplicates are out of the browse until something asks for them. Off by default,
    // because the point of folding is not to see them.
    includeHidden: false,
    // Only what has never been loaded. A library you cannot filter down to the part you have
    // never opened is a library you cannot explore.
    neverLoadedOnly: false,
    facets: Object.fromEntries(LIBRARY_FACETS.map((f) => [f, { include: [], exclude: [] }])),
    // A measured range is inactive until somebody moves a handle, because a range that defaults
    // to "all of it" would still refuse every record the auditioner has not reached yet.
    ranges: Object.fromEntries(MEASURED_AXES.map((a) => [a, { min: 0, max: 1, active: false }])),
    measuredOnly: false,
    // The order the host returns results in ('' = library order). The host sorts, because the
    // page only ever holds one slice of a large result. See LIBRARY_SORTS.
    sort: '',
    sortDescending: false,
  };
}

/** The orders the browser offers, mirroring sortLibraryResults in Library.cpp. `descending` is
    the direction a click first picks: newest, most loaded, brightest and best rated come first. */
export const LIBRARY_SORTS = Object.freeze([
  { key: '', label: 'Library order', descending: false },
  { key: 'name', label: 'Name', descending: false },
  { key: 'instrument', label: 'Plug-in', descending: false },
  { key: 'category', label: 'Category', descending: false },
  { key: 'rating', label: 'Rating', descending: true },
  { key: 'recent', label: 'Recently loaded', descending: true },
  { key: 'loads', label: 'Most loaded', descending: true },
  { key: 'added', label: 'Newest', descending: true },
  { key: 'brightness', label: 'Brightness', descending: true },
  { key: 'attack', label: 'Attack', descending: false },
  { key: 'tail', label: 'Tail', descending: true },
  { key: 'width', label: 'Width', descending: true },
]);
const SORT_KEYS = LIBRARY_SORTS.map((s) => s.key);

/** The JavaScript half of sortLibraryResults (Library.cpp), for the browser demo and its tests:
    ties by name, and a record with no value for the key last in either direction. */
export function sortLibraryRecords(records, key, descending = false) {
  if (!key || !SORT_KEYS.includes(key)) return [...records];
  const natural = (a, b) => a.localeCompare(b, undefined, { numeric: true, sensitivity: 'base' });
  const textual = ['name', 'instrument', 'category'].includes(key);
  const number = (r) => {
    if (key === 'rating') return r.rating > 0 ? r.rating : null;
    if (key === 'recent') return r.lastLoadedAtMs > 0 ? r.lastLoadedAtMs : null;
    if (key === 'loads') return r.loadCount > 0 ? r.loadCount : null;
    if (key === 'added') return r.addedAtMs > 0 ? r.addedAtMs : null;
    return r.sonic ? Number(r.sonic[key] ?? 0) : null;
  };
  return records.map((r, i) => [r, i]).sort(([a, ia], [b, ib]) => {
    if (textual) {
      const ta = String(a[key] ?? ''), tb = String(b[key] ?? '');
      if (!ta !== !tb) return ta ? -1 : 1;
      const c = natural(ta, tb);
      if (c !== 0) return descending ? -c : c;
    } else {
      const na = number(a), nb = number(b);
      if ((na === null) !== (nb === null)) return na === null ? 1 : -1;
      if (na !== null && na !== nb) return descending ? nb - na : na - nb;
    }
    return natural(a.name, b.name) || ia - ib;
  }).map(([r]) => r);
}

/** A page of the library joins the rows already held when it continues the same view, and is
    dropped when it belongs to a view that has since changed. A first page (offset 0) replaces. */
export function mergeLibraryPage(previous, next) {
  if (!(next.offset > 0)) return next;
  const same = JSON.stringify(previous.request) === JSON.stringify(next.request);
  if (!same || previous.records.length < next.offset) return previous;
  return { ...next, offset: 0, records: [...previous.records.slice(0, next.offset), ...next.records] };
}

const strings = (value) => (Array.isArray(value) ? value.map(String).filter(Boolean) : []);

export function normalizeLibraryQuery(payload) {
  const p = payload && typeof payload === 'object' ? payload : {};
  const facets = p.facets && typeof p.facets === 'object' ? p.facets : {};
  return {
    // `query` is what the command surface has always called the text box; `text` is what the
    // query structure calls it. Reading both keeps an older payload and a saved collection the
    // same shape to everything downstream.
    text: String(p.text ?? p.query ?? ''),
    type: String(p.type ?? ''),
    collection: String(p.collection ?? ''),
    favouritesOnly: p.favouritesOnly === true,
    minRating: Math.min(5, Math.max(0, Number(p.minRating ?? 0))),
    availableOnly: p.availableOnly === true,
    addedWithinDays: Math.min(365, Math.max(0, Math.floor(Number(p.addedWithinDays ?? 0)) || 0)),
    includeHidden: p.includeHidden === true,
    neverLoadedOnly: p.neverLoadedOnly === true,
    facets: Object.fromEntries(LIBRARY_FACETS.map((f) => [f, {
      include: strings(facets[f]?.include),
      exclude: strings(facets[f]?.exclude),
    }])),
    ranges: Object.fromEntries(MEASURED_AXES.map((axis) => {
      const r = p.ranges && typeof p.ranges === 'object' ? (p.ranges[axis] ?? {}) : {};
      const min = Math.min(1, Math.max(0, Number(r.min ?? 0)));
      const max = Math.min(1, Math.max(0, Number(r.max ?? 1)));
      return [axis, { min: Math.min(min, max), max: Math.max(min, max), active: r.active === true }];
    })),
    measuredOnly: p.measuredOnly === true,
    sort: SORT_KEYS.includes(p.sort) ? p.sort : '',
    sortDescending: p.sortDescending === true,
  };
}

/** True when the query asks for anything at all — what the "Clear" button is gated on. */
export function libraryQueryIsEmpty(query) {
  const q = normalizeLibraryQuery(query);
  return q.text === '' && q.type === '' && q.collection === '' && !q.favouritesOnly
    && q.minRating === 0 && !q.availableOnly && !q.measuredOnly && q.addedWithinDays === 0
    && !q.includeHidden && !q.neverLoadedOnly
    && MEASURED_AXES.every((a) => !q.ranges[a].active)
    && LIBRARY_FACETS.every((f) => q.facets[f].include.length === 0 && q.facets[f].exclude.length === 0);
}

/** One click on a chip, in the browser's three-state cycle: off → include → exclude → off.
    Alt-clicking jumps straight to exclude, which is the gesture the header advertises. */
export function cycleLibraryFacet(query, facet, value, straightToExclude = false) {
  const next = normalizeLibraryQuery(query);
  const selection = next.facets[facet];
  if (!selection) return next;
  const included = selection.include.includes(value);
  const excluded = selection.exclude.includes(value);
  selection.include = selection.include.filter((v) => v !== value);
  selection.exclude = selection.exclude.filter((v) => v !== value);
  if (straightToExclude) {
    if (!excluded) selection.exclude.push(value);
  } else if (!included && !excluded) {
    selection.include.push(value);
  } else if (included) {
    selection.exclude.push(value);
  }
  return next;
}

export function emptyHostLibrary() {
  return {
    offset: 0,
    scanning: false,
    updateFinished: false,
    scanReport: [],
    records: [],
    counts: { total: 0, presets: 0, racks: 0, chains: 0, missing: 0, matched: 0,
              measured: 0, measurable: 0, refused: 0, refusedByCause: refusedByCause(null),
              addedRecently: 0, hidden: 0, everLoaded: 0, neverLoaded: 0,
              snapshots: 0, snapshotBytes: 0 },
    duplicates: [],
    facets: Object.fromEntries(['types', ...LIBRARY_FACETS].map((f) => [f, []])),
    smartCollections: [],
    collections: [],
    request: emptyLibraryQuery(),
    paths: [],
    stateFolders: [],
    query: '',
    type: '',
  };
}

/** The five causes C++ can report (RefusalCause in Library.h), always all present so the browser
    never has to test for a key. Anything unrecognised lands in `other` there, not here — a row
    nobody expected is the signal that a refusal string moved, and it should be visible rather
    than dropped.

    A function declaration with the list inside it, deliberately: `emptyHostLibrary()` runs while
    this module is still evaluating, so a `const` above would be in its temporal dead zone and
    every import of this store would throw. */
function refusedByCause(raw) {
  const out = {};
  for (const cause of ['crashed', 'unreadable', 'mismatch', 'unsupported', 'other'])
    out[cause] = Number(raw?.[cause] ?? 0) || 0;
  return out;
}

export function normalizeHostLibrary(payload) {
  const p = payload && typeof payload === 'object' ? payload : {};
  return {
    // Where these records start in the whole result: 0 for a first page (which replaces what the
    // browser holds), more for a page that continues it (see mergeLibraryPage).
    offset: Math.max(0, Math.floor(Number(p.offset ?? 0)) || 0),
    scanning: p.scanning === true,
    updateFinished: p.updateFinished === true,
    scanReport: (Array.isArray(p.scanReport) ? p.scanReport : []).map((r) => ({
      name: String(r?.name ?? ''), kind: String(r?.kind ?? ''), ceId: String(r?.ceId ?? ''),
      count: Number(r?.count ?? 0), reason: String(r?.reason ?? ''),
      files: Math.max(0, Number(r?.files) || 0), programs: Math.max(0, Number(r?.programs) || 0),
      unavailable: Math.max(0, Number(r?.unavailable) || 0),
      unnamedPrograms: Math.max(0, Number(r?.unnamedPrograms) || 0),
      // A folder named after the plug-in holding files only it reads, found on the last update.
      candidate: r?.candidate && typeof r.candidate === 'object' && r.candidate.path
        ? { path: String(r.candidate.path), extension: String(r.candidate.extension ?? ''),
            files: Math.max(0, Number(r.candidate.files) || 0) }
        : null,
    })),
    records: (Array.isArray(p.records) ? p.records : []).map((r) => ({
      recordId: String(r?.recordId ?? ''),
      type: String(r?.type ?? ''),
      sourceType: String(r?.sourceType ?? ''),
      targetCeId: String(r?.targetCeId ?? ''),
      isEffect: r?.isEffect === true,
      name: String(r?.name ?? ''),
      manufacturer: String(r?.manufacturer ?? ''),
      instrument: String(r?.instrument ?? ''),
      category: String(r?.category ?? ''),
      factory: r?.factory === true,
      missing: r?.missing === true,
      available: r?.available === true,
      reason: String(r?.reason ?? ''),
      favourite: r?.favourite === true,
      rating: Number(r?.rating ?? 0),
      notes: String(r?.notes ?? ''),
      tags: (Array.isArray(r?.tags) ? r.tags : []).map(String),
      collections: (Array.isArray(r?.collections) ? r.collections : []).map(String),
      // Whether a rendered snapshot exists right now. A cache, so it is per answer rather than
      // a property of the record — and false only ever means "this one loads the slow way".
      instant: r?.instant === true,
      // Every save, oldest first, without their blobs — the rail needs when and what they were
      // called, not eighteen kilobytes each.
      versions: (Array.isArray(r?.versions) ? r.versions : []).map((v) => ({
        versionId: String(v?.versionId ?? ''),
        label: String(v?.label ?? ''),
        savedAtMs: Number(v?.savedAtMs ?? 0),
        origin: v?.origin === true,
        bytes: Number(v?.bytes ?? 0),
      })).filter((v) => v.versionId !== ''),
      branchedFrom: String(r?.branchedFrom ?? ''),
      branchedFromName: String(r?.branchedFromName ?? ''),
      // Absent, not zeroed: "not measured yet" and "measured and dark" are not the same thing,
      // and a browser that cannot tell them apart draws a flat line for both.
      sonic: r?.sonic && typeof r.sonic === 'object' ? {
        silent: r.sonic.silent === true,
        brightness: Number(r.sonic.brightness ?? 0),
        centroidHz: Number(r.sonic.centroidHz ?? 0),
        attack: Number(r.sonic.attack ?? 0),
        attackSeconds: Number(r.sonic.attackSeconds ?? 0),
        tail: Number(r.sonic.tail ?? 0),
        tailSeconds: Number(r.sonic.tailSeconds ?? 0),
        width: Number(r.sonic.width ?? 0),
        noisiness: Number(r.sonic.noisiness ?? 0),
        dynamics: Number(r.sonic.dynamics ?? 0),
        cost: Number(r.sonic.cost ?? 0),
        costPercent: Number(r.sonic.costPercent ?? 0),
        latencySamples: Number(r.sonic.latencySamples ?? 0),
        envelope: (Array.isArray(r.sonic.envelope) ? r.sonic.envelope : [])
                    .map((v) => Math.min(1, Math.max(0, Number(v) || 0))),
      } : null,
      // Why there is no measurement, when the auditioner tried and got none. A crashing preset
      // is not a preset nobody has got to yet, and the browser says which it is looking at.
      sonicRefusal: String(r?.sonicRefusal ?? ''),
      // 0 for every record written before the field existed, which is the right answer: a
      // library that has always been there is not new.
      addedAtMs: Number(r?.addedAtMs ?? 0) || 0,
      // Folded into another record. Only ever true when the query asked for hidden rows, so a
      // row that says so is a row the page should offer to unfold rather than one to draw plain.
      hidden: r?.hidden === true,
      // How often this sound has been reached for, and when last. Auditions are counted apart:
      // browsing forty pads to pick one is not using forty pads.
      loadCount: Number(r?.loadCount ?? 0) || 0,
      lastLoadedAtMs: Number(r?.lastLoadedAtMs ?? 0) || 0,
      auditionCount: Number(r?.auditionCount ?? 0) || 0,
    })),
    counts: {
      total: Number(p.counts?.total ?? 0),
      presets: Number(p.counts?.presets ?? 0),
      racks: Number(p.counts?.racks ?? 0),
      chains: Number(p.counts?.chains ?? 0),
      missing: Number(p.counts?.missing ?? 0),
      matched: Number(p.counts?.matched ?? (Array.isArray(p.records) ? p.records.length : 0)),
      measured: Number(p.counts?.measured ?? 0),
      measurable: Number(p.counts?.measurable ?? 0),
      // Tried and it would not. Not part of `measurable`, so it needs its own count or three
      // sounds nobody can hear disappear from the arithmetic entirely.
      refused: Number(p.counts?.refused ?? 0),
      // The same refusals split by what could be done about them. Classified in C++ beside the
      // count above (RefusalCause in Library.h), so the rows add up to `refused` rather than to
      // whatever the current query happens to match.
      refusedByCause: refusedByCause(p.counts?.refusedByCause),
      addedRecently: Number(p.counts?.addedRecently ?? 0),
      // Folded away, counted over the whole library rather than over the query — `total` stays
      // the whole library, so this is how the page says how many rows it is not showing.
      hidden: Number(p.counts?.hidden ?? 0),
      // What you own versus what you play. Two numbers, because "you own 12,000 and have played
      // 40" is the whole sentence and neither half is worth saying alone.
      everLoaded: Number(p.counts?.everLoaded ?? 0),
      neverLoaded: Number(p.counts?.neverLoaded ?? 0),
      snapshots: Number(p.counts?.snapshots ?? 0),
      snapshotBytes: Number(p.counts?.snapshotBytes ?? 0),
    },
    duplicates: (Array.isArray(p.duplicates) ? p.duplicates : []).map((d) => ({
      keyRecordId: String(d?.keyRecordId ?? ''),
      name: String(d?.name ?? ''),
      identical: d?.identical === true,
      recordIds: (Array.isArray(d?.recordIds) ? d.recordIds : []).map(String),
    })).filter((d) => d.keyRecordId !== ''),
    facets: Object.fromEntries(['types', ...LIBRARY_FACETS].map((f) => [f,
      (Array.isArray(p.facets?.[f]) ? p.facets[f] : []).map((v) => ({
        value: String(v?.value ?? ''),
        count: Number(v?.count ?? 0),
        selected: v?.selected === true,
        excluded: v?.excluded === true,
      })).filter((v) => v.value !== ''),
    ])),
    smartCollections: (Array.isArray(p.smartCollections) ? p.smartCollections : []).map((c) => ({
      collectionId: String(c?.collectionId ?? ''),
      name: String(c?.name ?? ''),
      count: Number(c?.count ?? 0),
      query: normalizeLibraryQuery(c?.query),
    })).filter((c) => c.collectionId !== ''),
    collections: (Array.isArray(p.collections) ? p.collections : []).map((c) => ({
      name: String(c?.name ?? ''),
      count: Number(c?.count ?? 0),
    })).filter((c) => c.name !== ''),
    request: normalizeLibraryQuery(p.request ?? { query: p.query, type: p.type }),
    paths: (Array.isArray(p.paths) ? p.paths : []).map(String),
    // Folders of one plug-in's presets in its own format, and what their test load said.
    stateFolders: (Array.isArray(p.stateFolders) ? p.stateFolders : []).map((f) => ({
      path: String(f?.path ?? ''), ceId: String(f?.ceId ?? ''), plugin: String(f?.plugin ?? ''),
      extension: String(f?.extension ?? ''),
      status: ['checking', 'ok', 'refused'].includes(f?.status) ? f.status : 'refused',
      detail: String(f?.detail ?? ''), count: Math.max(0, Number(f?.count) || 0),
    })).filter((f) => f.path !== ''),
    query: String(p.query ?? ''),
    type: String(p.type ?? ''),
  };
}

// The pure half of the query, in JavaScript, for the browser demo and its tests. It mirrors
// matchesQuery() in CE/src/InstrumentHost/Library.cpp — same rules, same order: within a facet
// the chosen values OR, between facets they AND, and an excluded value refuses the record
// whatever else matched.
const recordFacetValues = (record, facet) => ({
  categories: [record.category],
  tags: record.tags ?? [],
  instruments: [record.instrument],
  manufacturers: [record.manufacturer],
  sources: [record.sourceType],
  types: [record.type],
}[facet] ?? []).filter(Boolean);

const admits = (selection, values) => {
  if (values.some((v) => selection.exclude.includes(v))) return false;
  if (selection.include.length === 0) return true;
  return values.some((v) => selection.include.includes(v));
};

export function matchesLibraryQuery(record, query) {
  const q = normalizeLibraryQuery(query);
  if (record.hidden === true && !q.includeHidden) return false;
  if (q.neverLoadedOnly && Number(record.loadCount ?? 0) > 0) return false;
  if (q.type && record.type !== q.type) return false;
  if (q.favouritesOnly && record.favourite !== true) return false;
  if (q.minRating > 0 && Number(record.rating ?? 0) < q.minRating) return false;
  if (q.addedWithinDays > 0) {
    // The same three rules as recordAddedWithin: never-counted does not pass, the boundary is
    // inclusive, and a future stamp stays visible rather than falling out of every view.
    const addedAtMs = Number(record.addedAtMs ?? 0);
    if (!(addedAtMs > 0)) return false;
    if (Date.now() - addedAtMs > q.addedWithinDays * 86400000) return false;
  }
  if (q.collection && !(record.collections ?? []).includes(q.collection)) return false;
  if (q.availableOnly && record.available !== true) return false;

  // The measured half. An active range refuses anything the auditioner has not reached, because
  // an unknown brightness is not a dark one.
  if (q.measuredOnly && !record.sonic) return false;
  for (const axis of MEASURED_AXES) {
    const range = q.ranges[axis];
    if (!range.active) continue;
    const value = record.sonic ? Number(record.sonic[axis] ?? 0) : null;
    if (value === null || value < range.min || value > range.max) return false;
  }

  for (const facet of LIBRARY_FACETS)
    if (!admits(q.facets[facet], recordFacetValues(record, facet)))
      return false;

  const text = q.text.trim().toLowerCase();
  if (!text) return true;
  return [record.name, record.instrument, record.manufacturer, record.category,
          ...(record.tags ?? [])].some((v) => String(v ?? '').toLowerCase().includes(text));
}

/** Facet counts, mirroring tally() in CE/src/InstrumentHost/Library.cpp: the number on a chip
    is what CLICKING it would give you. That is two passes, because the two kinds of chip offer
    different clicks — an unchosen value joins this facet's OR group (so the keep list is lifted
    and the refusals stay), while a refused value's click takes its refusal off. */
export function computeLibraryFacets(records, query) {
  const q = normalizeLibraryQuery(query);
  const build = (facet, selection) => {
    // The base pass, with this facet's keep list lifted and its refusals still in force.
    const base = facet === 'types'
      ? { ...q, type: '' }
      : { ...q, facets: { ...q.facets, [facet]: { include: [], exclude: selection.exclude } } };

    const counts = new Map();
    for (const value of selection.include) if (!counts.has(value)) counts.set(value, 0);
    for (const record of records)
      if (matchesLibraryQuery(record, base))
        for (const value of recordFacetValues(record, facet))
          counts.set(value, (counts.get(value) ?? 0) + 1);

    // A refused value counts nothing above, and zero is not what its chip offers.
    for (const refused of selection.exclude) {
      const lifted = { ...base,
        facets: { ...base.facets,
                  [facet]: { include: [], exclude: selection.exclude.filter((v) => v !== refused) } } };
      counts.set(refused, records.filter((r) => matchesLibraryQuery(r, lifted)
        && recordFacetValues(r, facet).includes(refused)).length);
    }

    return [...counts.entries()]
      .map(([value, count]) => ({ value, count,
        selected: selection.include.includes(value), excluded: selection.exclude.includes(value) }))
      .sort((a, b) => b.count - a.count || a.value.localeCompare(b.value));
  };

  return {
    types: build('types', { include: q.type ? [q.type] : [], exclude: [] }),
    ...Object.fromEntries(LIBRARY_FACETS.map((f) => [f, build(f, q.facets[f])])),
  };
}

/** A measured profile for the browser demo, with an envelope shaped by its own attack and tail
    so the tiles draw as different sounds rather than as one repeated squiggle. */
function mockSonic(brightness, attack, tail, width, cost) {
  const points = 48;
  const envelope = Array.from({ length: points }, (_, i) => {
    const x = i / (points - 1);
    const rise = Math.max(0.02, attack * 0.5);
    const value = x < rise ? Math.pow(x / rise, 0.7)
                           : Math.exp(-((x - rise) / (1 - rise)) * (1.2 + (1 - tail) * 4));
    return Math.min(1, Math.max(0, value * (0.72 + 0.28 * Math.sin(i * 1.7))));
  });
  return {
    silent: false, brightness, attack, tail, width, cost,
    centroidHz: measuredValue('brightness', brightness),
    attackSeconds: measuredValue('attack', attack),
    tailSeconds: measuredValue('tail', tail),
    noisiness: 0.2, dynamics: 0.4,
    costPercent: measuredValue('cost', cost), latencySamples: 0,
    envelope,
  };
}

/** The demo's own distance, mirroring sonicDistance() in Library.cpp — same axes, same weights.
    Unmeasured is maximally far from everything, which is the honest answer rather than a false
    match. */
/** Per-axis, closest first — the reason behind a percentage. */
export function mockAxisDeltas(a, b) {
  if (!a || !b) return [];
  return ['brightness', 'attack', 'tail', 'width', 'noisiness', 'dynamics']
    .map((axis) => ({ axis, delta: Number(b[axis] ?? 0) - Number(a[axis] ?? 0) }))
    .sort((x, y) => Math.abs(x.delta) - Math.abs(y.delta));
}

export function mockSonicDistance(a, b) {
  if (!a || !b) return 1;
  const axes = [['brightness', 1.0], ['attack', 0.85], ['tail', 0.55],
                ['width', 0.4], ['noisiness', 0.45], ['dynamics', 0.25]];
  let sum = 0, weights = 0;
  for (const [axis, weight] of axes) {
    const delta = Number(a[axis] ?? 0) - Number(b[axis] ?? 0);
    sum += weight * delta * delta;
    weights += weight;
  }
  return Math.min(1, Math.sqrt(sum / weights));
}

let mockSmartCollections = [];
// The demo's Library page: one plug-in with presets, two whose preset files sit in a folder
// of their own (one of which will not read), and one with nothing on disk at all.
let mockStateFolders = [];
const MOCK_PRESET_REPORT = [
  { name: 'Massive X', kind: 'Instrument', ceId: 'mock-massive', count: 4139, files: 4139 },
  { name: 'Transfigure', kind: 'Effect', ceId: 'mock-transfigure', count: 0,
    candidate: { path: 'C:\\Users\\You\\Documents\\Sugar Bytes\\Transfigure', extension: 'sbtr', files: 262 } },
  { name: 'TB-303', kind: 'Instrument', ceId: 'mock-tb303', count: 0,
    candidate: { path: 'C:\\ProgramData\\Roland Cloud\\TB-303', extension: 'bin', files: 9 } },
  { name: 'WORMHOLE', kind: 'Effect', ceId: 'mock-wormhole', count: 0 },
];
function mockPresetReport() {
  return MOCK_PRESET_REPORT.map((row) => {
    const folder = mockStateFolders.find((f) => f.ceId === row.ceId && f.status === 'ok');
    return folder ? { ...row, count: folder.count, files: folder.count, candidate: null } : row;
  });
}
// The browser demo remembers its view for the same reason the service does: a mutation must
// not silently drop you back to the whole library while the chips on screen still filter.
let mockLibraryView = emptyLibraryQuery();
let mockMeasuredEverything = false;
let mockVersions = {};
let mockBranches = [];
// Which demo records have been folded away, and the curation each fold gathered onto its
// survivor. Module state rather than store state, because every rail click re-asks for the
// library — a fold that the next answer undid would be a fold nobody could demonstrate.
let mockHiddenRecords = new Set();
let mockMergedCuration = {};
// How often the demo has reached for each record. Module state for the same reason the folds
// are: the browse re-asks for the library on every click, and a count the next answer forgot
// would be a count nobody could demonstrate.
let mockUsage = {};

/** The demo library, before any query is applied. Its own function because folding needs the
    whole of it — the members of a set are the records being folded, and most of them are not
    in whatever the current query happens to match. */
function mockLibraryRecords() {
  const all = [
    { recordId: 'lib-1', type: 'preset', sourceType: 'vstpreset', name: 'Warm Pad',
      manufacturer: 'Mock Audio', instrument: 'Stage Keys', targetCeId: 'mock-keys',
      category: 'Pad', factory: true, available: true, favourite: true, rating: 5,
      tags: ['warm', 'wide'], sonic: mockSonic(0.30, 0.72, 0.66, 0.84, 0.10),
      addedAtMs: Date.now() - 3 * 86400000, mockFingerprint: 'fp-warm',
      loadCount: 9, lastLoadedAtMs: Date.now() - 86400000 },
    // The same bytes in a second folder — what anybody who has ever backed a preset folder up
    // already has. It carries a tag of its own so folding it visibly moves something rather
    // than just making a row disappear.
    { recordId: 'lib-11', type: 'preset', sourceType: 'vstpreset', name: 'Warm Pad (backup)',
      manufacturer: 'Mock Audio', instrument: 'Stage Keys', targetCeId: 'mock-keys',
      category: 'Pad', factory: true, available: true, tags: ['backup'],
      sonic: mockSonic(0.30, 0.72, 0.66, 0.84, 0.10), mockFingerprint: 'fp-warm',
      loadCount: 2, lastLoadedAtMs: Date.now() - 20 * 86400000 },
    // Measured, playable and never once opened — the record the recommendation exists to find.
    // Five distinct records have been loaded above, which is the minimum for having a habit at
    // all, so the preview shows the working answer rather than the honest refusal. The refusal
    // has fixtures of its own in the tests.
    { recordId: 'lib-12', type: 'preset', sourceType: 'vstpreset', name: 'Deep Hall',
      manufacturer: 'Mock Audio', instrument: 'Stage Keys', targetCeId: 'mock-keys',
      category: 'Pad', factory: true, available: true, tags: ['warm', 'wide'],
      sonic: mockSonic(0.26, 0.70, 0.71, 0.82, 0.11) },
    { recordId: 'lib-2', type: 'preset', sourceType: 'userState', name: 'My Growl',
      manufacturer: 'Mock Audio', instrument: 'Analog One', targetCeId: 'mock-keys',
      category: 'Bass', available: true, rating: 4, tags: ['bass', 'distorted'],
      sonic: mockSonic(0.62, 0.08, 0.24, 0.05, 0.35),
      loadCount: 4, lastLoadedAtMs: Date.now() - 5 * 86400000 },
    { recordId: 'lib-6', type: 'preset', sourceType: 'vstpreset', name: 'Never Heard',
      manufacturer: 'Mock Audio', instrument: 'Stage Keys', targetCeId: 'mock-keys',
      category: 'Keys', factory: true, available: true, tags: ['glassy'],
      sonic: mockMeasuredEverything ? mockSonic(0.55, 0.18, 0.40, 0.30, 0.14) : null },
    // Tried, and the plug-in would not have it. A different absence from "not heard yet": this
    // one has had its turn and has an answer, and the auditioner will not ask again on its own.
    { recordId: 'lib-7', type: 'preset', sourceType: 'vstpreset', name: 'Broken Choir',
      manufacturer: 'Mock Audio', instrument: 'Stage Keys', category: 'Pad', factory: true,
      available: true, tags: ['choir'], sonic: null,
      sonicRefusal: 'The plug-in crashed while playing this sound.', mockRefusalCause: 'crashed' },
    { recordId: 'lib-10', type: 'preset', sourceType: 'userState', name: 'Half a Save',
      manufacturer: 'Mock Audio', instrument: 'Analog One', targetCeId: 'mock-keys',
      category: 'Bass', available: true, tags: ['broken'], sonic: null,
      sonicRefusal: 'That saved state could not be read back.', mockRefusalCause: 'unreadable',
      addedAtMs: Date.now() - 2 * 86400000 },
    { recordId: 'lib-8', type: 'preset', sourceType: 'userState', name: 'Warm Pad Darker',
      manufacturer: 'Mock Audio', instrument: 'Stage Keys', targetCeId: 'mock-keys',
      category: 'Pad', available: true, tags: ['warm'], branchedFrom: 'lib-1',
      branchedFromName: 'Warm Pad', sonic: mockSonic(0.18, 0.74, 0.70, 0.80, 0.09),
      loadCount: 3, lastLoadedAtMs: Date.now() - 2 * 86400000 },
    { recordId: 'lib-9', type: 'preset', sourceType: 'userState', name: 'Warm Pad Darker, Longer',
      manufacturer: 'Mock Audio', instrument: 'Stage Keys', targetCeId: 'mock-keys',
      category: 'Pad', available: true, tags: ['warm'], branchedFrom: 'lib-8',
      branchedFromName: 'Warm Pad Darker', sonic: mockSonic(0.17, 0.75, 0.92, 0.81, 0.08),
      loadCount: 1, lastLoadedAtMs: Date.now() - 9 * 86400000 },
    { recordId: 'lib-3', type: 'preset', sourceType: 'vstpreset', name: 'Lost Lead',
      manufacturer: 'Someone', instrument: 'Uninstalled Synth', category: 'Lead', factory: true,
      available: false, tags: ['bright'],
      reason: 'Requires Uninstalled Synth, which is not in the catalogue.' },
    { recordId: 'lib-4', type: 'rack', sourceType: 'rackCapture', name: 'Live Rig',
      available: true, collections: ['Friday'] },
    { recordId: 'lib-5', type: 'chain', sourceType: 'chainCapture', name: 'Big Lead',
      manufacturer: 'Mock Audio', instrument: 'Analog One', category: 'Lead', available: true,
      rating: 3, tags: ['bright', 'wide'], collections: ['Friday'] },
  ];

  all.push(...mockBranches.map((b) => ({ ...b, sonic: mockSonic(0.45, 0.30, 0.50, 0.20, 0.12) })));

  // In the demo a measured sound is an instant one, which is what the native side arranges too:
  // the auditioner keeps the render it measured.
  for (const record of all) {
    record.instant = Boolean(record.sonic) && record.sonic.silent !== true;
    record.versions = record.versions ?? mockVersions[record.recordId] ?? [];
    record.hidden = mockHiddenRecords.has(record.recordId);
    const usage = mockUsage[record.recordId];
    record.loadCount = (record.loadCount ?? 0) + (usage?.loadCount ?? 0);
    record.auditionCount = (record.auditionCount ?? 0) + (usage?.auditionCount ?? 0);
    if (usage?.lastLoadedAtMs) record.lastLoadedAtMs = usage.lastLoadedAtMs;
    if (mockMergedCuration[record.recordId])
      Object.assign(record, mockMergedCuration[record.recordId]);
  }

  return all;
}

/** Whichever member of a set carries the most user metadata is the one to keep. The weights
    mirror libraryDuplicates in CE/src/InstrumentHost/Library.cpp, which is the authority. */
const mockCurationWeight = (r) =>
  (r.favourite ? 4 : 0) + (Number(r.rating ?? 0) > 0 ? 3 : 0)
  + (String(r.notes ?? '') !== '' ? 2 : 0) + ((r.tags ?? []).length ? 2 : 0)
  + ((r.collections ?? []).length ? 1 : 0) + (r.factory ? 0 : 1);

/** The demo's duplicate sets, over whatever is not already folded. The native side measures as
    well as fingerprints; the demo only has the fingerprints, so every set it finds is identical
    and the non-identical case is exercised by the C++ tests rather than here. */
function mockLibraryDuplicates(all) {
  const byFingerprint = new Map();
  for (const record of all) {
    if (!record.mockFingerprint || record.hidden) continue;
    byFingerprint.set(record.mockFingerprint,
                      [...(byFingerprint.get(record.mockFingerprint) ?? []), record]);
  }

  const sets = [];
  for (const members of byFingerprint.values()) {
    if (members.length < 2) continue;
    // Stable sort, so a tie goes to the first — which is library order, as it is in C++.
    const key = [...members].sort((a, b) => mockCurationWeight(b) - mockCurationWeight(a))[0];
    sets.push({ keyRecordId: key.recordId, name: key.name, identical: true,
                recordIds: members.map((r) => r.recordId) });
  }
  return sets;
}

/** What folding a set would put on its survivor: tags and collections unioned, the highest
    rating, favourite if any member is, and the notes kept with the name of the sound each came
    from. Mirrors mergedDuplicateMetadata in CE/src/InstrumentHost/Library.cpp. Pure and
    exported, because the rule is worth testing without a store to mutate. */
export function mergedDuplicateCuration(records, set) {
  const byId = new Map(records.map((r) => [r.recordId, r]));
  const key = byId.get(set.keyRecordId);
  if (!key) return null;

  const merged = {
    favourite: key.favourite === true,
    rating: Number(key.rating ?? 0),
    tags: [...(key.tags ?? [])],
    collections: [...(key.collections ?? [])],
    notes: String(key.notes ?? ''),
  };
  const noteParts = merged.notes ? [merged.notes] : [];

  for (const id of set.recordIds) {
    if (id === set.keyRecordId) continue;
    const other = byId.get(id);
    if (!other) continue;
    merged.favourite = merged.favourite || other.favourite === true;
    merged.rating = Math.max(merged.rating, Number(other.rating ?? 0));
    for (const tag of other.tags ?? []) if (!merged.tags.includes(tag)) merged.tags.push(tag);
    for (const c of other.collections ?? [])
      if (!merged.collections.includes(c)) merged.collections.push(c);
    if (String(other.notes ?? '') !== '') noteParts.push(`${other.name}: ${other.notes}`);
  }

  merged.notes = noteParts.join('\n');
  return merged;
}

/** The average of what has actually been reached for — the demo's mirror of habitualProfile in
    CE/src/InstrumentHost/Library.cpp, which is the authority.

    Weighted by how often each record was loaded, because a sound played fifty times says more
    about a habit than one played once. Returns null when there are fewer than `minimumRecords`
    DISTINCT records to go on: one pad opened fifty times is one data point repeated, and a
    recommendation built on it is confident nonsense — the one outcome that stops anybody
    trusting the feature again. */
export function mockHabitualProfile(records, minimumRecords = 5) {
  const axes = ['brightness', 'centroidHz', 'attack', 'attackSeconds', 'tail', 'tailSeconds',
                'width', 'noisiness', 'dynamics', 'cost'];
  const centre = Object.fromEntries(axes.map((a) => [a, 0]));
  let weight = 0;
  let contributors = 0;

  for (const record of records ?? []) {
    // A folded duplicate is the same sound under another name, so counting it weighs one sound
    // twice. A silent measurement is a measurement of nothing.
    if (record.hidden || !(Number(record.loadCount ?? 0) > 0)) continue;
    if (!record.sonic || record.sonic.silent) continue;

    const w = Number(record.loadCount);
    weight += w;
    contributors += 1;
    for (const axis of axes) centre[axis] += w * Number(record.sonic[axis] ?? 0);
  }

  if (contributors < Math.max(1, minimumRecords) || !(weight > 0)) return null;
  for (const axis of axes) centre[axis] /= weight;
  return centre;
}

/** What you own and have never played, nearest first to what you actually reach for. */
export function mockUnplayedLikeHabits(records, count = 20, minimumRecords = 5) {
  const centre = mockHabitualProfile(records, minimumRecords);
  if (!centre || count <= 0) return { enough: false, from: 0, matches: [] };

  const from = (records ?? []).filter((r) => !r.hidden && Number(r.loadCount ?? 0) > 0
                                             && r.sonic && !r.sonic.silent).length;
  const matches = (records ?? [])
    .filter((r) => !(Number(r.loadCount ?? 0) > 0) && !r.hidden
                   && r.sonic && !r.sonic.silent && r.available !== false)
    .map((r) => ({ record: r, distance: mockSonicDistance(centre, r.sonic) }))
    .sort((x, y) => x.distance - y.distance)
    .slice(0, count);

  return { enough: true, from, matches };
}

export function mockHostLibrary(query = '', type = '', page = {}) {
  const all = mockLibraryRecords();

  // Both call shapes: the older (text, type) pair and the whole query object.
  const request = normalizeLibraryQuery(
    typeof query === 'object' && query !== null ? query : { text: query, type });

  const matches = sortLibraryRecords(all.filter((r) => matchesLibraryQuery(r, request)),
                                     request.sort, request.sortDescending);
  const offset = Math.min(matches.length, Math.max(0, Number(page.offset ?? 0) || 0));
  const limit = Math.max(0, Number(page.limit ?? 0) || 0);
  const records = limit > 0 ? matches.slice(offset, offset + limit) : matches.slice(offset);

  const statics = new Map();
  for (const record of all)
    for (const name of record.collections ?? [])
      statics.set(name, (statics.get(name) ?? 0) + 1);

  return normalizeHostLibrary({
    records,
    offset,
    counts: { total: all.length,
              presets: all.filter((r) => r.type === 'preset').length,
              racks: all.filter((r) => r.type === 'rack').length,
              chains: all.filter((r) => r.type === 'chain').length,
              missing: 0,
              matched: matches.length,
              snapshots: all.filter((r) => r.sonic && !r.sonic.silent).length,
              snapshotBytes: all.filter((r) => r.sonic).length * 35000,
              measured: all.filter((r) => r.sonic).length,
              measurable: all.filter((r) => !r.sonic && r.type === 'preset'
                                              && r.available !== false
                                              && !r.sonicRefusal).length,
              refused: all.filter((r) => !r.sonic && r.sonicRefusal).length,
              addedRecently: all.filter((r) =>
                Number(r.addedAtMs ?? 0) > 0
                  && Date.now() - Number(r.addedAtMs) <= 14 * 86400000).length,
              hidden: all.filter((r) => r.hidden).length,
              everLoaded: all.filter((r) => !r.hidden && Number(r.loadCount ?? 0) > 0).length,
              neverLoaded: all.filter((r) => !r.hidden && !(Number(r.loadCount ?? 0) > 0)).length,
              refusedByCause: all.reduce((acc, r) => {
                if (!r.sonic && r.sonicRefusal) acc[r.mockRefusalCause ?? 'other'] += 1;
                return acc;
              }, refusedByCause(null)) },
    duplicates: mockLibraryDuplicates(all),
    facets: computeLibraryFacets(all, request),
    smartCollections: mockSmartCollections.map((c) => ({
      ...c, count: all.filter((r) => matchesLibraryQuery(r, c.query)).length })),
    collections: [...statics.entries()].map(([name, count]) => ({ name, count })),
    request,
    paths: [],
    stateFolders: mockStateFolders,
    scanReport: mockPresetReport(),
    query: request.text,
    type: request.type,
  });
}

/** The browser demo's saved queries live in the module, because there is no native side to
    keep them. Exported so a test can start from a known state. */
export function setMockSmartCollections(collections) {
  mockSmartCollections = collections.map((c) => ({ ...c, query: normalizeLibraryQuery(c.query) }));
}

// The substitutes chosen in the demo, keyed the way the C++ side keys them: the plug-in that is
// wanted and the preset it was playing.
let mockRememberedSubstitutes = {};

/** Puts the demo back where it starts: nothing saved, nothing measured that was not measured to
    begin with. The auditioner's effect is module state — running it in one test would otherwise
    decide what a later one sees. */
export function resetMockLibraryState() {
  mockSmartCollections = [];
  mockRememberedSubstitutes = {};
  mockMeasuredEverything = false;
  mockVersions = {};
  mockBranches = [];
  mockHiddenRecords = new Set();
  mockMergedCuration = {};
  mockUsage = {};
  hostVersionDiff.set(null);
  mockLibraryView = emptyLibraryQuery();
  hostAudition.set({ recordId: '', stage: '', detail: '', phrase: 'recent', bars: 4 });
  hostAnalysis.set({ done: 0, total: 0, what: '', running: false });
}

export function emptyHostProject() {
  return {
    productName: '',
    version: '',
    publisher: '',
    appId: '',
    includeStandalone: true,
    includeVst3: true,
    // A setlist item's notes are somebody's own words about their own gig, and the authored rack
    // ships inside every built product. Off by default: a build that quietly published them
    // cannot be taken back, and one that left them out can be run again.
    includeStageNotes: false,
  };
}

export function normalizeHostProject(payload) {
  const p = payload && typeof payload === 'object' ? payload : {};
  return {
    productName: String(p.productName ?? ''),
    version: String(p.version ?? ''),
    publisher: String(p.publisher ?? ''),
    appId: String(p.appId ?? ''),
    includeStandalone: p.includeStandalone !== false,
    includeVst3: p.includeVst3 !== false,
    // Opposite default to the two above: an absent field means "do not publish my notes", which
    // is what every project written before the field existed meant whether it knew it or not.
    includeStageNotes: p.includeStageNotes === true,
  };
}

export function mockHostProject() {
  return normalizeHostProject({
    productName: 'My Instrument Rack',
    version: '1.0.0',
    publisher: '',
    appId: 'M0CK0000-0000-4000-8000-000000000000',
  });
}

export function emptyHostBuild() {
  return { running: false, done: false, ok: false, lines: [] };
}

// --- the Stage 2 parameter view -----------------------------------------------------------------

export function emptyHostParameters() {
  // `touched` is the parameter ids the user last reached for in the plug-in's OWN window,
  // newest first — the answer to a plug-in with five hundred parameters and a search box.
  return { partId: '', parameters: [], warnings: [], touched: [], favourites: [] };
}

export function normalizeHostParameters(payload) {
  const p = payload && typeof payload === 'object' ? payload : {};
  return {
    partId: String(p.partId ?? ''),
    touched: (Array.isArray(p.touched) ? p.touched : []).map(String),
    favourites: (Array.isArray(p.favourites) ? p.favourites : []).map(String),
    parameters: (Array.isArray(p.parameters) ? p.parameters : []).map((d) => ({
      id: String(d?.id ?? ''),
      index: Number(d?.index ?? 0),
      name: String(d?.name ?? ''),
      label: String(d?.label ?? ''),
      group: String(d?.group ?? ''),
      value: Number(d?.value ?? 0),
      text: String(d?.text ?? ''),
      defaultValue: Number(d?.defaultValue ?? 0),
      numSteps: Number(d?.numSteps ?? 0),
      discrete: d?.discrete === true,
      valueTexts: (Array.isArray(d?.valueTexts) ? d.valueTexts : []).map(String),
      boolean: d?.boolean === true,
      automatable: d?.automatable !== false,
      meta: d?.meta === true,
    })),
    warnings: (Array.isArray(p.warnings) ? p.warnings : []).map(String),
  };
}

/** Which control a parameter deserves. The registry already classifies every parameter —
 *  rendering them all as one continuous slider is what made a three-value switch mostly
 *  dead travel. Booleans toggle; a labelled handful gets segments; a countable set gets a
 *  stepper that snaps exactly; only the genuinely continuous get the slider. */
/** Whether a parameter is two-sided (pan, detune, an envelope amount): its default sits in the
    middle AND it says so, by name or by printing a sign or a side. A default of one half alone
    is not enough: plenty of plug-ins start a cutoff there. The Params bar fills these from the
    centre. */
export function isBipolarParameter(parameter) {
  if (Math.abs(Number(parameter?.defaultValue ?? 0) - 0.5) > 0.01) return false;
  if (/pan|balance|detune|fine|bend|spread|offset|amount|width/i.test(String(parameter?.name ?? ''))) return true;
  const text = String(parameter?.text ?? '').trim();
  return /^[+\-\u2212]\s*\d/.test(text) || /^[LR]\s*\d/.test(text) || text === 'C';
}

export function parameterControlKind(parameter) {
  if (parameter?.boolean) return 'toggle';
  const steps = Number(parameter?.numSteps ?? 0);
  if (parameter?.discrete && steps >= 2) {
    if (steps <= 6 && (parameter.valueTexts?.length ?? 0) === steps) return 'segments';
    if (steps <= 64) return 'stepper';
  }
  return 'slider';
}

/** Registry rows folded into their plug-in-declared groups, order preserved. Ungrouped
 *  rows share one 'General' bucket so a collapsed list never hides orphans invisibly. */
/** The two short lists that go above the groups: the ones you pinned, and the ones you last
    reached for in the plug-in's own window.

    Both answer the same question — "the handful I actually use on this synth" — from opposite
    directions. Pinned is deliberate and permanent; recent is automatic and disposable. A
    parameter in both appears once, under Pinned, because a pin is the stronger statement and
    two copies of one row in a list about finding things is a joke.

    Order is the caller's, not this function's: favourites keep the order they were marked in,
    recents keep newest-first. Both are already meaningful and re-sorting would destroy them. */
export function parameterShortlist(parameters, favourites, touched) {
  const byId = new Map((Array.isArray(parameters) ? parameters : []).map((d) => [d.id, d]));
  const pinnedIds = (Array.isArray(favourites) ? favourites : []).filter((id) => byId.has(id));
  const pinned = pinnedIds.map((id) => byId.get(id));
  const seen = new Set(pinnedIds);
  const recent = (Array.isArray(touched) ? touched : [])
    .filter((id) => byId.has(id) && !seen.has(id))
    .map((id) => byId.get(id));
  return { pinned, recent };
}

export function groupParameters(parameters) {
  const groups = [];
  for (const parameter of Array.isArray(parameters) ? parameters : []) {
    const name = parameter.group || 'General';
    let group = groups.find((g) => g.name === name);
    if (!group) groups.push((group = { name, parameters: [] }));
    group.parameters.push(parameter);
  }
  return groups;
}

/** Every parameterId of this target that some control slot, macro or modulation route drives — the
 *  "assigned" filter's ground truth, read from the same state the panels render. */
/** Where each of a part's parameters sits, for the Params rows: "Page 1 · knob 3", "Macro
    Brightness". A parameter in several places lists them all, control pages first. */
export function parameterPlaces(state, targetId) {
  const places = new Map();
  const add = (id, text) => places.set(id, [...(places.get(id) ?? []), text]);
  for (const page of state?.rack?.pages ?? [])
    for (const slot of page.slots)
      if (slot.assigned && slot.partId === targetId)
        add(slot.parameterId, `${page.name} · ${slot.kind === 'encoder' ? 'knob' : slot.kind} ${slot.index + 1}`);
  for (const macro of state?.rack?.macros ?? [])
    for (const target of macro.targets)
      if (target.targetId === targetId) add(target.parameterId, `Macro ${macro.name}`);
  return places;
}

export function assignedParameterIds(state, targetId) {
  const ids = new Set();
  for (const page of state?.rack?.pages ?? [])
    for (const slot of page.slots)
      if (slot.assigned && slot.partId === targetId) ids.add(slot.parameterId);
  for (const macro of state?.rack?.macros ?? [])
    for (const target of macro.targets)
      if (target.targetId === targetId) ids.add(target.parameterId);
  for (const route of state?.rack?.modulationRoutes ?? [])
    if (route.targetId === targetId) ids.add(route.parameterId);
  return ids;
}

/** Applies one instrumentHostParamValues delta to the registry snapshot the view renders.
 *  A delta for a different part leaves the snapshot untouched — the native side speaks per
 *  part, and the view holds the focused part's registry only. */
export function applyParamValues(registry, payload) {
  if (!payload || String(payload.partId ?? '') !== registry.partId) return registry;
  const changes = Array.isArray(payload.changes) ? payload.changes : [];
  const touched = Array.isArray(payload.touched) ? payload.touched.map(String) : registry.touched;
  // Favourites never travel on a value change; keeping the old list is the difference between
  // a shortlist that survives a knob move and one that empties every time you turn something.
  if (changes.length === 0) return { ...registry, touched };
  const byId = new Map(changes.map((c) => [String(c?.id ?? ''), c]));
  return {
    ...registry,
    touched,
    parameters: registry.parameters.map((d) => {
      const change = byId.get(d.id);
      return change
        ? { ...d, value: Number(change.value ?? d.value), text: String(change.text ?? d.text) }
        : d;
    }),
  };
}

/** Keep page controls current even when their target is not the open parameter registry.
 * Slot values are control positions: undo the binding's range and inversion, as native does. */
export function applyControlSlotValues(state, payload) {
  const changes = new Map((Array.isArray(payload?.changes) ? payload.changes : [])
    .filter(change => Number.isFinite(change?.value)).map(change => [String(change.id), change]));
  if (!changes.size) return state;
  for (const change of payload.changes)
    if (Number.isInteger(change.index) && !changes.has('#'+change.index)) changes.set('#'+change.index,change);
  let changed = false;
  const pages = state.rack.pages.map(page => {
    let pageChanged = false;
    const slots = page.slots.map(slot => {
      const change = slot.assigned && slot.resolved && slot.partId === payload.partId
        ? changes.get(slot.parameterId) : null;
      if (!change) return slot;
      const span = slot.rangeMax - slot.rangeMin;
      const positioned = span !== 0 ? Math.max(0, Math.min(1, (change.value - slot.rangeMin) / span)) : 0;
      const value = slot.inverted ? 1 - positioned : positioned;
      const valueText = String(change.text ?? '');
      if (value === slot.value && valueText === slot.valueText) return slot;
      changed = pageChanged = true;
      return { ...slot, value, valueText };
    });
    return pageChanged ? { ...page, slots } : page;
  });
  const parts = state.rack.parts?.map(part => {
    if (part.partId !== payload.partId || !part.pinnedControls?.some(pin=>changes.has(pin.id))) return part;
    changed = true;
    return { ...part, pinnedControls: part.pinnedControls.map(pin => changes.has(pin.id)
      ? { ...pin, value: changes.get(pin.id).value } : pin) };
  });
  return changed ? { ...state, rack: { ...state.rack, parts, pages } } : state;
}

/** How well `query` matches `text`, or -1 for no match at all.

    Subsequence rather than substring, because the names in a five-hundred-parameter plug-in
    are long and compound: "Filter 1 Cutoff" answers to "cut" under either rule, but only this
    one answers to "f1cut" or "fcut", which is what somebody actually types when they know
    what they want and not what the vendor called it.

    The score exists so the ranking is defensible rather than incidental. A match that starts
    at a word beats one buried mid-word ("Cutoff" over "Sub Cutoff Trim"), a tight run of
    characters beats a scattered one, and a shorter name beats a longer one when all else is
    equal — which is how a person reads a list of candidates. */
export function fuzzyScore(text, query) {
  const haystack = String(text ?? '').toLowerCase();
  const needle = String(query ?? '').toLowerCase();
  if (!needle) return 0;
  if (!haystack) return -1;

  let score = 0;
  let at = 0;
  let previous = -2;

  for (const character of needle) {
    const found = haystack.indexOf(character, at);
    if (found < 0) return -1;

    // A word start is what the eye looks for, so it is worth the most.
    const isWordStart = found === 0 || /[\s\-_/.()]/.test(haystack[found - 1]);
    if (isWordStart) score += 8;
    // Consecutive characters mean the query is really a fragment of this name.
    if (found === previous + 1) score += 5;
    else score += 1;

    previous = found;
    at = found + 1;
  }

  // Shorter names win ties: "Cutoff" before "Cutoff Modulation Depth" for the query "cut".
  return score - Math.min(haystack.length, 40) / 40;
}

/** The parameters matching `query`, best first. An empty query keeps the plug-in's own
    order, which is the order its groups were authored in and the only one that means
    anything before somebody has typed. */
export function filterParameters(parameters, query) {
  const list = Array.isArray(parameters) ? parameters : [];
  const q = String(query ?? '').trim();
  if (!q) return list;

  return list
    .map((d) => {
      // The name is what people search; the group and the id are fallbacks for when they
      // remember where it lived or what the plug-in calls it, and they score lower so a name
      // match is never buried under them.
      const best = Math.max(fuzzyScore(d.name, q),
                            fuzzyScore(d.group, q) - 4,
                            fuzzyScore(d.id, q) - 6);
      return { d, best };
    })
    .filter((entry) => entry.best >= 0)
    .sort((a, b) => b.best - a.best)
    .map((entry) => entry.d);
}

const MOCK_WAVES = ['Saw', 'Square', 'Sine'];
const mockCeId = (id) => { const rack = get(hostState).rack;
  return [rack.masterEffects, ...[rack.parts, rack.returns, rack.buses].flat().map((chain) => chain.effects)].flat()
    .find((e) => e.effectId === id)?.pluginCeId ?? ''; };
const mockParamText = (d, value, ceId = '') => {
  const own = builtInText(ceId, d.id, value);
  if (own !== null) return own;
  if (d.id === 'wave') return MOCK_WAVES[Math.min(2, Math.round(value * 2))];
  if (d.boolean) return value >= 0.5 ? 'On' : 'Off';
  return value.toFixed(2);
};

export function mockHostParameters(partId) {
  return normalizeHostParameters({
    partId,
    parameters: [
      { id: 'cutoff', index: 0, name: 'Cutoff', group: 'Filter', value: 0.5, text: '0.50', defaultValue: 0.5 },
      { id: 'wave', index: 1, name: 'Wave', group: 'Oscillator', value: 0, text: 'Saw', defaultValue: 0, numSteps: 3, discrete: true, valueTexts: ['Saw', 'Square', 'Sine'] },
      { id: 'drive', index: 2, name: 'Drive', value: 0, text: 'Off', defaultValue: 0, numSteps: 2, discrete: true, boolean: true },
    ],
  });
}

/** Folds one instrumentHostBuildProgress event into the build store's value. */
export function applyBuildProgress(build, payload) {
  const line = String(payload?.line ?? '');
  const lines = line ? [...build.lines.slice(-199), line] : build.lines;
  if (payload?.done === true)
    return { running: false, done: true, ok: payload?.ok === true, lines };
  return { running: true, done: false, ok: false, lines };
}

export function emptyAudioDevices() {
  return { deviceTypes:[], inputs:[], sampleRates:[], bufferSizes:[], availableInputs:0, roundTripMs:-1, outputs: [], current: '', midiInputs: [], midiOutputs: [], inputChannels: 0,
           mackieSection: true, mackiePorts: [] };
}

export function normalizeAudioDevices(payload) {
  const p = payload && typeof payload === 'object' ? payload : {};
  return {
    deviceTypes: Array.isArray(p.deviceTypes) ? p.deviceTypes.map(String) : [],
    deviceType: String(p.deviceType ?? ''),
    inputs: Array.isArray(p.inputs) ? p.inputs.map(String) : [],
    inputName: String(p.inputName ?? ''),
    sampleRates: Array.isArray(p.sampleRates) ? p.sampleRates.map(Number) : [],
    sampleRate: Number(p.sampleRate ?? 0),
    probeActive: p.probeActive === true,
    probeStatus: String(p.probeStatus ?? ''),
    roundTripMs: Number(p.roundTripMs ?? -1),
    bufferSizes: Array.isArray(p.bufferSizes) ? p.bufferSizes.map(Number) : [],
    bufferSize: Number(p.bufferSize ?? 0),
    outputs: (Array.isArray(p.outputs) ? p.outputs : []).map(String),
    current: String(p.current ?? ''),
    midiInputs: (Array.isArray(p.midiInputs) ? p.midiInputs : []).map((m) => ({
      id: String(m?.id ?? ''),
      name: String(m?.name ?? ''),
      enabled: m?.enabled === true,
      ...(m?.disabledAt ? {disabledAt:String(m.disabledAt)} : {}),
    })),
    midiOutputs: (Array.isArray(p.midiOutputs) ? p.midiOutputs : []).map((m) => ({
      id: String(m?.id ?? ''),
      name: String(m?.name ?? ''),
    })),
    oscOutputs: p.oscOutputs && typeof p.oscOutputs === 'object' ? p.oscOutputs : {},
    clockOutput: String(p.clockOutput ?? ''),
    clockOutputReady: p.clockOutputReady === true,
    talkbackInput: Number(p.talkbackInput ?? -1),
    listenDevices: Array.isArray(p.listenDevices) ? p.listenDevices : [],
    listenDevice: String(p.listenDevice ?? ''),
    listenReady: p.listenReady === true,
    listenPair: Number(p.listenPair ?? -1),
    clickPair: Number(p.clickPair ?? -1),
    availableOutputPairs: Number(p.availableOutputPairs ?? 0),
    availableInputs: Number(p.availableInputs ?? p.inputChannels ?? 0),
    inputChannels: Number(p.inputChannels ?? 0),
    // Whether HoSTage reads Mackie Control / HUI ports as controls (the default), and which
    // connected inputs are such ports — so the setting can name what it is about.
    mackieSection: p.mackieSection !== false,
    mackiePorts: (Array.isArray(p.mackiePorts) ? p.mackiePorts : []).map(String),
  };
}

export function mockAudioDevices() {
  return normalizeAudioDevices({
    deviceTypes: ['ALSA'], deviceType: 'ALSA',
    sampleRates: [44100, 48000], sampleRate: 48000, bufferSizes: [64,128,256,512], bufferSize: 256,
    outputs: ['Speakers (Mock Audio Device)', 'Headphones (Mock Audio Device)'],
    current: 'Speakers (Mock Audio Device)',
    midiInputs: [
      { id: 'mock-in-1', name: 'CTRL49 USB', enabled: true },
      { id: 'mock-in-3', name: 'CTRL49 Mackie/HUI', enabled: true },
      { id: 'mock-in-2', name: 'Mock MIDI Keyboard', enabled: false },
    ],
    midiOutputs: [
      { id: 'mock-out-1', name: 'AN1x MIDI Out' },
      { id: 'mock-out-2', name: 'USB MIDI Interface' },
    ],
    inputChannels: 4,
    mackieSection: true,
    mackiePorts: ['CTRL49 Mackie/HUI'],
  });
}

export function emptyHostState() {
  return normalizeHostState({});
}

export function normalizeMicrotuning(value = {}) {
  const source = value && typeof value === 'object' ? value : {};
  const degrees = (Array.isArray(source.degreesCents) ? source.degreesCents :
    Array.from({ length: 13 }, (_, degree) => degree * 100))
    .map(Number).filter(Number.isFinite);
  const validDegrees = degrees.length >= 2 && degrees.length <= 129 && degrees[0] === 0
    && degrees.every((degree, index) => degree >= 0 && degree <= 19200
      && (index === 0 || degree > degrees[index - 1]));
  const safeDegrees = validDegrees ? degrees : Array.from({ length: 13 }, (_, degree) => degree * 100);
  return {
    enabled: source.enabled === true && (!Array.isArray(source.degreesCents) || validDegrees),
    name: String(source.name ?? '12-tone equal temperament').slice(0, 80) || 'Untitled tuning',
    sourceName: String(source.sourceName ?? '').slice(0, 260),
    rootMidiNote: Math.max(0, Math.min(127, Math.round(Number(source.rootMidiNote ?? 60) || 0))),
    referenceMidiNote: Math.max(0, Math.min(127, Math.round(Number(source.referenceMidiNote ?? 69) || 0))),
    referenceFrequency: Math.max(1, Math.min(40000, Number(source.referenceFrequency ?? 440) || 440)),
    mtsDeviceId: Math.max(0, Math.min(127, Math.round(Number(source.mtsDeviceId ?? 127) || 0))),
    mtsProgram: Math.max(0, Math.min(127, Math.round(Number(source.mtsProgram ?? 0) || 0))),
    degreeCount: safeDegrees.length - 1,
    periodCents: safeDegrees[safeDegrees.length - 1],
    degreesCents: safeDegrees,
  };
}

/** Parse the exchange portion of Scala's .scl format for browser preview/tests. The native
 * parser remains authoritative in the app; this mirror makes the file workflow real in the
 * standalone browser rather than accepting any text and inventing a result. */
export function parseScalaTuning(text, sourceName = '') {
  const meaningful = String(text ?? '').split(/\r?\n/)
    .map((line) => line.split('!')[0].trim()).filter(Boolean);
  if (meaningful.length < 2) throw new Error('That Scala file has no description and degree count.');
  if (!/^\d+$/.test(meaningful[1]))
    throw new Error('The Scala degree count must be a whole number from 1 to 128.');
  const count = Number(meaningful[1]);
  if (count < 1 || count > 128)
    throw new Error('The Scala degree count must be a whole number from 1 to 128.');
  if (meaningful.length < count + 2)
    throw new Error('The Scala file ends before all of its declared degrees are present.');

  const degreesCents = [0];
  for (let index = 0; index < count; index += 1) {
    const token = meaningful[index + 2].replace(/\s/g, '');
    let cents;
    if (token.includes('/')) {
      const parts = token.split('/');
      const numerator = Number(parts[0]);
      const denominator = Number(parts[1]);
      if (parts.length !== 2 || !Number.isFinite(numerator) || numerator <= 0
          || !Number.isFinite(denominator) || denominator <= 0)
        throw new Error(`Scala degree ${index + 1} has an invalid ratio.`);
      cents = 1200 * Math.log2(numerator / denominator);
    } else if (token.includes('.')) {
      cents = Number(token);
    } else {
      const ratio = Number(token);
      cents = 1200 * Math.log2(ratio);
    }
    if (!Number.isFinite(cents) || cents <= degreesCents[degreesCents.length - 1] || cents > 19200)
      throw new Error('Scala degrees must rise strictly and remain within sixteen octaves.');
    degreesCents.push(cents);
  }

  return normalizeMicrotuning({
    enabled: true, name: meaningful[0], sourceName, degreesCents,
  });
}

/** The §19 "Trust" block: which edition is in force, the licence behind it, its seats, and —
 *  said out loud rather than inferred — that the application runs whatever the entitlement
 *  date says (§27). */
export function emptyLicence() {
  return {
    edition: 'free',
    editionLabel: 'Free',
    state: 'unlicensed',
    detail: '',
    licensee: '',
    orderId: '',
    updatesUntil: '',
    updatesIncluded: true,
    runnable: true,
    maxLoadedParts: 1,
    loadedParts: 0,
    seatsAllowed: 0,
    seatsUsed: 0,
    activatedHere: false,
    seats: [],
    features: [],
    neverGated: [],
  };
}

// Pro is the one paid edition, in HoSTage and CONspire alike (Core and Founder are gone).
export function hasPro(edition) {
  return edition === 'pro';
}

export function normalizeLicence(payload) {
  const p = payload && typeof payload === 'object' ? payload : {};

  // An edition or state this build does not recognise reads as the safe one, exactly as the
  // native side reads it: a licence from a future build must leave the product usable rather
  // than showing a word the panel cannot explain.
  const editions = ['free', 'pro'];
  const states = ['unlicensed', 'licensed', 'updatesExpired', 'notIncluded', 'sunsetUnlocked',
                  'wrongProduct', 'tampered'];

  // The label follows the edition, never a word of its own: a payload naming an old edition, or
  // none, must not show a name that the edition it unlocks does not have.
  const edition = editions.includes(p.edition) ? p.edition : 'free';

  return {
    edition,
    editionLabel: edition === 'pro' ? 'Pro' : 'Free',
    state: states.includes(p.state) ? p.state : 'unlicensed',
    detail: String(p.detail ?? ''),
    licensee: String(p.licensee ?? ''),
    orderId: String(p.orderId ?? ''),
    updatesUntil: String(p.updatesUntil ?? ''),
    updatesIncluded: p.updatesIncluded !== false,
    // Never read from the payload as a maybe: §27 forbids an entitlement from disabling the
    // application, so the panel treats anything but an explicit false as "it runs".
    runnable: p.runnable !== false,
    maxLoadedParts: Number(p.maxLoadedParts ?? 1),
    loadedParts: Number(p.loadedParts ?? 0),
    seatsAllowed: Number(p.seatsAllowed ?? 0),
    seatsUsed: Number(p.seatsUsed ?? 0),
    activatedHere: p.activatedHere === true,
    seats: (Array.isArray(p.seats) ? p.seats : []).map((s) => ({
      fingerprint: String(s?.fingerprint ?? ''),
      machineName: String(s?.machineName ?? ''),
      firstSeen: String(s?.firstSeen ?? ''),
      lastSeen: String(s?.lastSeen ?? ''),
      isThisMachine: s?.isThisMachine === true,
    })),
    features: (Array.isArray(p.features) ? p.features : []).map((f) => ({
      feature: String(f?.feature ?? ''),
      allowed: f?.allowed === true,
    })),
    neverGated: (Array.isArray(p.neverGated) ? p.neverGated : []).map(String),
  };
}

/** The §17 block: whether this install is healthy and, when it is not, what the product did
 *  about it rather than what it merely noticed. */
export function emptyReliability() {
  return {
    safeMode: { level: 'normal', suspects: [] },
    refusedThisRun: [],
    recovery: {
      interrupted: false, lastOperation: '', lastOperationDetail: '',
      preservedStateFile: '', hasLastKnownGood: false, lastKnownGoodAt: '',
    },
    damagedState: [],
    automaticFailover: {
      isolationAvailable: false, enabled: true, maxAttempts: 3, retryDelayMs: 500, events: [],
    },
    midi: { inputs: [], issues: [] },
  };
}

export const MIDI_ISSUE_KINDS = ['stuckNote', 'heldNote', 'controllerJitter', 'programChange', 'inputGone'];

/** MIDI health as the native side judges it: each input the rig has heard from, and every
    issue standing right now, each naming the parts it reaches so the panic can be aimed. */
export function normalizeMidiHealth(payload) {
  const m = payload && typeof payload === 'object' ? payload : {};
  return {
    inputs: (Array.isArray(m.inputs) ? m.inputs : []).map((input) => ({
      name: String(input?.name ?? ''),
      present: input?.present === true,
      messages: Math.max(0, Math.round(Number(input?.messages ?? 0) || 0)),
      lastAgoMs: Math.max(0, Number(input?.lastAgoMs ?? 0) || 0),
      heldNotes: Math.max(0, Math.round(Number(input?.heldNotes ?? 0) || 0)),
    })).filter((input) => input.name),
    issues: (Array.isArray(m.issues) ? m.issues : []).map((issue) => ({
      kind: MIDI_ISSUE_KINDS.includes(issue?.kind) ? issue.kind : 'heldNote',
      key: String(issue?.key ?? ''),
      device: String(issue?.device ?? ''),
      text: String(issue?.text ?? ''),
      channel: Math.max(0, Math.round(Number(issue?.channel ?? 0) || 0)),
      note: Number.isInteger(issue?.note) ? issue.note : -1,
      noteName: String(issue?.noteName ?? ''),
      cc: Number.isInteger(issue?.cc) ? issue.cc : -1,
      program: Number.isInteger(issue?.program) ? issue.program : -1,
      count: Math.max(0, Math.round(Number(issue?.count ?? 0) || 0)),
      agoMs: Math.max(0, Number(issue?.agoMs ?? 0) || 0),
      parts: (Array.isArray(issue?.parts) ? issue.parts : []).map((part) => ({
        partId: String(part?.partId ?? ''),
        name: String(part?.name ?? ''),
        hasInstrument: part?.hasInstrument === true,
      })).filter((part) => part.partId),
    })).filter((issue) => issue.key),
  };
}

export function normalizeReliability(payload) {
  const r = payload && typeof payload === 'object' ? payload : {};
  const safe = r.safeMode && typeof r.safeMode === 'object' ? r.safeMode : {};
  const recovery = r.recovery && typeof r.recovery === 'object' ? r.recovery : {};
  const failover = r.automaticFailover && typeof r.automaticFailover === 'object'
    ? r.automaticFailover : {};

  // Anything unrecognised reads as normal, exactly as the native side reads it: a state file
  // from a future build must not leave the panel claiming a safe mode it cannot explain.
  const level = ['normal', 'skipSuspects', 'noThirdParty'].includes(safe.level)
    ? safe.level
    : 'normal';

  return {
    safeMode: {
      level,
      suspects: (Array.isArray(safe.suspects) ? safe.suspects : []).map((s) => ({
        modulePath: String(s?.modulePath ?? ''),
        name: String(s?.name ?? ''),
        reason: String(s?.reason ?? ''),
        incidents: Number(s?.incidents ?? 0),
      })),
    },
    refusedThisRun: (Array.isArray(r.refusedThisRun) ? r.refusedThisRun : []).map((f) => ({
      modulePath: String(f?.modulePath ?? ''),
      name: String(f?.name ?? ''),
      reason: String(f?.reason ?? ''),
    })),
    recovery: {
      interrupted: recovery.interrupted === true,
      lastOperation: String(recovery.lastOperation ?? ''),
      lastOperationDetail: String(recovery.lastOperationDetail ?? ''),
      preservedStateFile: String(recovery.preservedStateFile ?? ''),
      hasLastKnownGood: recovery.hasLastKnownGood === true,
      lastKnownGoodAt: String(recovery.lastKnownGoodAt ?? ''),
    },
    damagedState: (Array.isArray(r.damagedState) ? r.damagedState : []).map(String),
    automaticFailover: {
      isolationAvailable: failover.isolationAvailable === true,
      enabled: failover.enabled !== false,
      maxAttempts: Math.max(1, Math.min(5, Math.round(Number(failover.maxAttempts ?? 3) || 3))),
      retryDelayMs: Math.max(100, Math.min(10000,
        Math.round(Number(failover.retryDelayMs ?? 500) || 500))),
      events: (Array.isArray(failover.events) ? failover.events : []).map((event) => ({
        targetId: String(event?.targetId ?? ''),
        name: String(event?.name ?? ''),
        effect: event?.effect === true,
        state: ['waiting', 'loading', 'recovered', 'failed', 'bypassed'].includes(event?.state)
          ? event.state : 'failed',
        attempts: Math.max(0, Math.round(Number(event?.attempts ?? 0) || 0)),
        error: String(event?.error ?? ''),
        nextAttemptMs: Math.max(0, Number(event?.nextAttemptMs ?? 0) || 0),
      })).filter((event) => event.targetId),
    },
    midi: normalizeMidiHealth(r.midi),
  };
}

/** The Stage 7 block: what the DAW sees of this instance, what a restore could not resolve,
 *  whether this platform is actually supported, who owns the hardware, and the crash evidence
 *  §18.9.8 asks for before anyone builds active isolation. */
export function emptyProduct() {
  return normalizeProduct({});
}

/** The shows this program knows (HostShow.h): which one is open, whether the rig has moved on
 *  since it was saved, where changes go, and what the open show needs that this computer lacks. */
export function emptyShows() {
  return { current: null, changed: false, changes: 'keep', list: [], missing: [], canPick: false };
}
export function normalizeShows(payload) {
  const p = payload && typeof payload === 'object' ? payload : {};
  const current = p.current && typeof p.current === 'object' && String(p.current.file ?? '')
    ? { name: String(p.current.name ?? ''), file: String(p.current.file), builtIn: p.current.builtIn === true }
    : null;
  return {
    current,
    gigs: Array.isArray(p.gigs) ? p.gigs : [],
    comparedGig: String(p.comparedGig ?? ''),
    gigChanges: Array.isArray(p.gigChanges) ? p.gigChanges.map(String) : [],
    ...(p.saveError ? { saveError: String(p.saveError) } : {}),
    changed: current !== null && p.changed === true,
    changes: p.changes === 'save' ? 'save' : 'keep',
    list: (Array.isArray(p.list) ? p.list : []).map((row) => ({
      name: String(row?.name ?? ''),
      file: String(row?.file ?? ''),
      builtIn: row?.builtIn === true,
      savedAtMs: Number(row?.savedAtMs ?? 0) || 0,
    })).filter((row) => row.file),
    missing: (Array.isArray(p.missing) ? p.missing : []).map(String),
    canPick: p.canPick === true,
  };
}

/** What is kept in files of its own (HostService_10.cpp): the names by kind, and by the id of a song
 *  and the like which file it is, and whether it changed since. */
export function normalizeSaved(payload) {
  const lists = {}, marks = {};
  for (const [kind, rows] of Object.entries(payload?.lists ?? {}))
    lists[kind] = (Array.isArray(rows) ? rows : []).map((row) => ({ name: String(row?.name ?? ''), savedAtMs: Number(row?.savedAtMs ?? 0) || 0 })).filter((row) => row.name);
  for (const [id, as] of Object.entries(payload?.marks ?? {})) marks[id] = { kind: String(as?.kind ?? ''), name: String(as?.name ?? ''), changed: as?.changed === true };
  return { lists, marks };
}

/** Making players (PlayerCreator.h): what this HoSTage can copy, whether a copy is running, and
 *  how the last one ended. */
export function emptyPlayers() {
  return { standalone: false, vst3: false, canPick: false, busy: false, last: null };
}
export function normalizePlayers(payload) {
  const p = payload && typeof payload === 'object' ? payload : {};
  const last = p.last && typeof p.last === 'object' ? {
    ok: p.last.ok === true,
    name: String(p.last.name ?? ''),
    folder: String(p.last.folder ?? ''),
    message: String(p.last.message ?? ''),
    notes: (Array.isArray(p.last.notes) ? p.last.notes : []).map(String),
  } : null;
  return {
    standalone: p.standalone === true,
    vst3: p.vst3 === true,
    canPick: p.canPick === true,
    busy: p.busy === true,
    last,
  };
}

/** Build product, the creator's (ProductBuilder.h; docs/design/hostage-creator-editor-player.md,
 *  step 5): whether this program builds products at all (CONspire's tab does, a HoSTage does not),
 *  what it has to build them from, whether Inno Setup is there for the installer, the Creator
 *  licence when the build asks for one, and how the last build ended. */
export function emptyCreator() {
  return {
    available: false, standalone: false, vst3: false, helpers: false, installer: false,
    canPick: false, busy: false,
    licence: { required: false, licensed: false, licensee: '', detail: '' },
    last: null,
  };
}
export function normalizeCreator(payload) {
  const p = payload && typeof payload === 'object' ? payload : {};
  const licence = p.licence && typeof p.licence === 'object' ? p.licence : {};
  const last = p.last && typeof p.last === 'object' ? {
    ok: p.last.ok === true,
    name: String(p.last.name ?? ''),
    folder: String(p.last.folder ?? ''),
    installer: String(p.last.installer ?? ''),
    message: String(p.last.message ?? ''),
  } : null;
  return {
    available: p.available === true,
    standalone: p.standalone === true,
    vst3: p.vst3 === true,
    helpers: p.helpers === true,
    installer: p.installer === true,
    canPick: p.canPick === true,
    busy: p.busy === true,
    licence: {
      required: licence.required === true,
      licensed: licence.licensed === true,
      licensee: String(licence.licensee ?? ''),
      detail: String(licence.detail ?? ''),
    },
    last,
  };
}
/** Whether Build product may be pressed: the creator, not busy, with what it needs. */
export function creatorCanBuild(creator) {
  return creator.available && !creator.busy && creator.helpers
    && (creator.standalone || creator.vst3)
    && (!creator.licence.required || creator.licence.licensed);
}

/** Where this program keeps its data, and what became of the rig an earlier build kept in the
 *  folder every product shared (InstrumentHostService::legacyDataState). */
const LEGACY_DATA_STATES = ['none', 'offered', 'pending', 'adopted', 'declined'];
export function normalizeProductData(payload) {
  const d = payload && typeof payload === 'object' ? payload : {};
  return {
    folder: String(d.folder ?? ''),
    legacy: LEGACY_DATA_STATES.includes(d.legacy) ? d.legacy : 'none',
    legacyFolder: String(d.legacyFolder ?? ''),
    legacyFailed: (Array.isArray(d.legacyFailed) ? d.legacyFailed : []).map(String),
  };
}

export function normalizeProduct(payload) {
  const p = payload && typeof payload === 'object' ? payload : {};
  const daw = p.daw && typeof p.daw === 'object' ? p.daw : {};
  const restore = p.restore && typeof p.restore === 'object' ? p.restore : {};
  const platform = p.platform && typeof p.platform === 'object' ? p.platform : {};
  const hardware = p.hardware && typeof p.hardware === 'object' ? p.hardware : {};

  return {
    daw: {
      hostSync: daw.hostSync === true,
      followingHost: daw.followingHost === true,
      offlineRender: daw.offlineRender === true,
      latencySamples: Number(daw.latencySamples ?? 0),
      tailSeconds: Number(daw.tailSeconds ?? 0),
      feedbackTarget: String(daw.feedbackTarget ?? ''),
      feedbackHz: Number(daw.feedbackHz ?? 0),
      feedbackNotchHz: Number(daw.feedbackNotchHz ?? 0),
      talkbackMix: String(daw.talkbackMix ?? ''),
      listenStrips: Array.isArray(daw.listenStrips) ? daw.listenStrips : daw.listenStrip ? [daw.listenStrip] : [],
      outputRoutes: Array.isArray(daw.outputRoutes) ? daw.outputRoutes : [],
      outputLevels: Array.from({length:8},(_,i)=>Number(daw.outputLevels?.[i] ?? 1)),
      outputPairs: Number(daw.outputPairs ?? 1),
      masterLevel: Number(daw.masterLevel ?? 1),
      exposedMacros: (Array.isArray(daw.exposedMacros) ? daw.exposedMacros : []).map((m) => ({
        index: Number(m?.index ?? 0),
        name: String(m?.name ?? ''),
        value: Number(m?.value ?? 0),
        bound: m?.bound === true,
      })),
    },
    restore: {
      degraded: restore.degraded === true,
      missingInstruments: (Array.isArray(restore.missingInstruments) ? restore.missingInstruments : []).map(String),
      missingEffects: (Array.isArray(restore.missingEffects) ? restore.missingEffects : []).map(String),
      notes: (Array.isArray(restore.notes) ? restore.notes : []).map(String),
    },
    platform: {
      name: String(platform.name ?? ''),
      supported: platform.supported !== false,
      rows: (Array.isArray(platform.rows) ? platform.rows : []).map((r) => ({
        id: String(r?.id ?? ''),
        description: String(r?.description ?? ''),
        required: r?.required === true,
        present: r?.present === true,
        detail: String(r?.detail ?? ''),
      })),
    },
    hardware: {
      owner: String(hardware.owner ?? 'nobody'),
      owned: hardware.owned === true,
    },
    activeHostingIncidents: (Array.isArray(p.activeHostingIncidents) ? p.activeHostingIncidents : [])
      .map((i) => ({
        modulePath: String(i?.modulePath ?? ''),
        name: String(i?.name ?? ''),
        count: Number(i?.count ?? 0),
      })),
    surfaceProfiles: (Array.isArray(p.surfaceProfiles) ? p.surfaceProfiles : []).map(String),
    data: normalizeProductData(p.data),
  };
}

/** The Stage 6 half of the state: one transport, the patterns and clips over it, the scenes
 *  that recall whole rigs, the compact arranger that chains them, and the setlist that walks them. */
export function normalizeSoundcheck(payload = {}) {
  const p = payload && typeof payload === 'object' ? payload : {};
  const nonnegative = value => Number.isFinite(Number(value)) ? Math.max(0, Number(value)) : 0;
  return {
    activeItemId: String(p.activeItemId ?? ''), currentItemId: String(p.currentItemId ?? ''),
    blockedReason: String(p.blockedReason ?? 'Select a song first.'),
    entries: (Array.isArray(p.entries) ? p.entries : []).map(row => ({
      itemId: String(row?.itemId ?? ''), checkedAt: nonnegative(row?.checkedAt), basis: String(row?.basis ?? ''),
      issues: (Array.isArray(row?.issues) ? row.issues : []).map(String),
      measured: row?.measured === true && typeof row?.peak === 'number' && Number.isFinite(row.peak) && row.peak >= 0
        && typeof row?.rms === 'number' && Number.isFinite(row.rms) && row.rms >= 0,
      measuredAt: nonnegative(row?.measuredAt), peak: nonnegative(row?.peak), rms: nonnegative(row?.rms),
      seconds: nonnegative(row?.seconds), error: String(row?.error ?? ''),
      // How long the song took to load when last recalled (-1: not recalled yet), whether its
      // rig was preloaded then, and whether the recall gave up waiting.
      loadSeconds: Number.isFinite(Number(row?.loadSeconds)) && Number(row.loadSeconds) >= 0 ? Number(row.loadSeconds) : -1,
      loadPreloaded: row?.loadPreloaded === true, loadTimedOut: row?.loadTimedOut === true,
      loadedAt: nonnegative(row?.loadedAt),
    })).filter(row => row.itemId),
  };
}

export const checkSetlistSoundcheck = () => send({ cmd: 'checkSetlistSoundcheck' });
export const startSoundcheck = itemId => send({ cmd: 'startSoundcheck', itemId });
export const finishSoundcheck = () => send({ cmd: 'finishSoundcheck' });

/** The CTRL49's two stage pages, off until asked for like browsing on the controller: the set's
    soundcheck (turning it on checks the set, so the page opens on fresh results) and every
    part's zone over the keys. `on` omitted flips the page. */
export const setControlScreenSkin = (skin) => send({ cmd: 'setControlScreenSkin', skin });
export const soundcheckOnSurface = (on) =>
  send(on === undefined ? { cmd: 'soundcheckOnSurface' } : { cmd: 'soundcheckOnSurface', on });
export const layersOnSurface = (on) =>
  send(on === undefined ? { cmd: 'layersOnSurface' } : { cmd: 'layersOnSurface', on });
/** CUE on the CTRL49: the setlist read mid-show; E1 picks a song and pad 1 goes to it. */
export const cueOnSurface = (on) =>
  send(on === undefined ? { cmd: 'cueOnSurface' } : { cmd: 'cueOnSurface', on });
/** CHANGES on the CTRL49: the focused part's sound against its saves, heard and put back. */
export const changesOnSurface = (on) =>
  send(on === undefined ? { cmd: 'changesOnSurface' } : { cmd: 'changesOnSurface', on });
/** LIVE on the CTRL49: the keys as played, the zones, and the focused part's arp lane to edit. */
export const liveOnSurface = (on) =>
  send(on === undefined ? { cmd: 'liveOnSurface' } : { cmd: 'liveOnSurface', on });
/** METERS on the CTRL49: every part's level and fader, and the master's; E1-E6 turn the faders. */
export const metersOnSurface = (on) =>
  send(on === undefined ? { cmd: 'metersOnSurface' } : { cmd: 'metersOnSurface', on });
/** DISCOVER on the CTRL49: what you own and have never opened, nearest to what you load. */
export const discoverOnSurface = (on) =>
  send(on === undefined ? { cmd: 'discoverOnSurface' } : { cmd: 'discoverOnSurface', on });

export function emptyPerformance() {
  return normalizePerformance({});
}

const normalizeStep = (s) => ({
  active: s?.active === true,
  note: Number(s?.note ?? 60),
  velocity: Number(s?.velocity ?? 100),
  value: Number(s?.value ?? 0),
  gate: Number(s?.gate ?? 0.5),
  microtiming: Number(s?.microtiming ?? 0),
  probability: Number(s?.probability ?? 100),
  ratchets: Number(s?.ratchets ?? 1),
  accent:!!s?.accent,slide:!!s?.slide,
  tie: s?.tie === true,
  every: Number(s?.every ?? 1),
  offset: Number(s?.offset ?? 0),
  chordNotes: (Array.isArray(s?.chordNotes) ? s.chordNotes : []).map(Number),
});

export const factoryGrooveTemplates = [
  {
    grooveId: '@hostage-mpc54', name: 'MPC-style 54%', source: 'factory', stepsPerBeat: 4,
    timingOffsets: [0, .08, 0, .08, 0, .08, 0, .08, 0, .08, 0, .08, 0, .08, 0, .08],
    velocityMultipliers: [1.08, .94, 1, .92, 1.05, .94, .99, .92, 1.08, .94, 1, .92, 1.05, .94, .99, .92],
  },
  {
    grooveId: '@hostage-mpc62', name: 'MPC-style 62%', source: 'factory', stepsPerBeat: 4,
    timingOffsets: [0, .24, 0, .24, 0, .24, 0, .24, 0, .24, 0, .24, 0, .24, 0, .24],
    velocityMultipliers: [1.10, .90, 1.01, .88, 1.07, .91, .98, .88, 1.10, .90, 1.01, .88, 1.07, .91, .98, .88],
  },
  {
    grooveId: '@hostage-laidback', name: 'Laid-back pocket', source: 'factory', stepsPerBeat: 4,
    timingOffsets: [0, .05, -.02, .12, .01, .07, -.01, .10, 0, .06, -.03, .13, .02, .08, -.01, .11],
    velocityMultipliers: [1.12, .91, .98, .87, 1.07, .92, 1, .88, 1.10, .90, .97, .86, 1.06, .91, .99, .87],
  },
];

/** How many points a stored gesture shape carries. Fixed, mirroring gestureShapePoints in
    CE/src/Performance/PatternModel.h: a shape read off a sixteen-step lane has to land on a
    thirty-two-step one, so it is stored over normalised time rather than as steps. */
export const GESTURE_SHAPE_POINTS = 32;

/** The four movements a hand actually makes. Somebody with an empty library still has something
    to put on a filter and hear what this does, which is the same reason the grooves ship. */
export const factoryGestureShapes = (() => {
  const build = (gestureId, name, curve) => ({
    gestureId, name, source: 'factory',
    points: Array.from({ length: GESTURE_SHAPE_POINTS },
      (_unused, i) => Math.max(0, Math.min(1, curve(i / GESTURE_SHAPE_POINTS)))),
  });
  return [
    build('@hostage-rise', 'Rise', (t) => t),
    build('@hostage-fall', 'Fall', (t) => 1 - t),
    // Up and back down inside one pass — the build-and-release every filter sweep is.
    build('@hostage-swell', 'Swell', (t) => (t < 0.5 ? t * 2 : (1 - t) * 2)),
    // Four cycles around the middle: deep enough to hear, not so deep it flattens at both ends.
    build('@hostage-wobble', 'Wobble', (t) => 0.5 + 0.45 * Math.sin(t * 4 * 2 * Math.PI)),
  ];
})();

export const normalizeGestureShape = (shape) => ({
  gestureId: String(shape?.gestureId ?? ''),
  name: String(shape?.name ?? 'Imported gesture').trim().slice(0, 80) || 'Imported gesture',
  source: shape?.source === 'factory' ? 'factory' : 'imported',
  points: (Array.isArray(shape?.points) ? shape.points : [])
    .slice(0, GESTURE_SHAPE_POINTS).map((value) => clampNumber(value, 0, 1, 0)),
});

/** The value a shape has at `phase` (0..1 of one pass). Wrapped, not clamped: a shape put on a
    lane longer than itself repeats, because running out and holding would turn a wobble into a
    wobble followed by silence. */
export function gestureValueAt(shape, phase) {
  const points = shape?.points ?? [];
  if (points.length === 0) return 0;
  if (points.length === 1) return points[0];
  let wrapped = Number(phase) % 1;
  if (wrapped < 0) wrapped += 1;
  const scaled = wrapped * points.length;
  const lower = Math.floor(scaled);
  const fraction = scaled - lower;
  const a = points[lower % points.length];
  const b = points[(lower + 1) % points.length];
  return a + (b - a) * fraction;
}

/** Reads the shape of a hand movement out of a lane — the browser mirror of gestureFromLane in
    CE/src/Performance/PatternModel.cpp, which is the authority.

    Answers with NO points when there was nothing to read: a lane that is not a parameter or cc
    lane (a note lane has velocities, not a curve), or one with fewer than two active steps,
    because a single value is a position and not a movement. Only active steps carry a value;
    the rest are what the lane's glide passes through. */
export function gestureFromPatternLane(pattern, laneId = '', name = '') {
  const shape = {
    gestureId: '',
    source: 'imported',
    name: String(name ?? '').trim().slice(0, 80)
          || `${String(pattern?.name ?? '')} move`.trim().slice(0, 80),
    points: [],
  };

  const carriesACurve = (lane) => lane?.type === 'parameter' || lane?.type === 'cc';
  const lanes = pattern?.lanes ?? [];
  const source = laneId
    ? lanes.find((lane) => lane.laneId === laneId && carriesACurve(lane))
    : lanes.find((lane) => carriesACurve(lane) && !lane.lockSourceLaneId);
  if (!source || !(source.steps?.length > 0)) return shape;

  const active = source.steps
    .map((step, index) => ({ step, index }))
    .filter(({ step }) => step.active);
  if (active.length < 2) return shape;

  const steps = source.steps.length;
  for (let i = 0; i < GESTURE_SHAPE_POINTS; i += 1) {
    const position = (i / GESTURE_SHAPE_POINTS) * steps;
    // Before the first active step and after the last, hold the nearest: the lane had no
    // movement out there to describe.
    let before = active[0];
    let after = active[active.length - 1];
    for (const candidate of active) {
      if (candidate.index <= position) before = candidate;
      if (candidate.index >= position) { after = candidate; break; }
    }
    const span = after.index - before.index;
    const fraction = span > 0
      ? Math.max(0, Math.min(1, (position - before.index) / span)) : 0;
    const a = Number(before.step.value ?? 0);
    const b = Number(after.step.value ?? 0);
    shape.points.push(Math.max(0, Math.min(1, a + (b - a) * fraction)));
  }

  return shape;
}

/** Writes a gesture onto one parameter or cc lane, at any length. Mirrors applyGestureShape.

    `amount` scales the shape's deviation from ITS OWN MEAN rather than blending with whatever
    the lane held: a gesture at half depth is the same movement, half as deep, centred where the
    movement was centred. Every step it writes becomes active and the lane is set to glide,
    because a gesture left stepping is a staircase rather than a sweep. */
export function applyGestureToLane(pattern, shape, laneId, amount = 1) {
  if (!(shape?.points?.length > 0)) return false;
  const lane = (pattern?.lanes ?? []).find((candidate) => candidate.laneId === laneId
    && (candidate.type === 'parameter' || candidate.type === 'cc'));
  if (!lane || !(lane.steps?.length > 0)) return false;

  const depth = Math.max(0, Math.min(1, Number(amount ?? 1)));
  const mean = shape.points.reduce((sum, value) => sum + value, 0) / shape.points.length;

  const steps = lane.steps.length;
  for (let i = 0; i < steps; i += 1) {
    const sampled = gestureValueAt(shape, i / steps);
    lane.steps[i].value = Math.max(0, Math.min(1, mean + (sampled - mean) * depth));
    lane.steps[i].active = true;
  }
  lane.glide = true;
  return true;
}

export const normalizeGrooveTemplate = (groove) => ({
  grooveId: String(groove?.grooveId ?? ''),
  name: String(groove?.name ?? 'Imported groove').trim().slice(0, 80) || 'Imported groove',
  source: groove?.source === 'factory' ? 'factory' : 'imported',
  stepsPerBeat: clampInt(groove?.stepsPerBeat, 1, 16, 4),
  timingOffsets: (Array.isArray(groove?.timingOffsets) ? groove.timingOffsets : [])
    .slice(0, 64).map((value) => clampNumber(value, -.5, .5, 0)),
  velocityMultipliers: (Array.isArray(groove?.velocityMultipliers)
    ? groove.velocityMultipliers : []).slice(0, 64)
    .map((value) => clampNumber(value, .25, 2, 1)),
});

/** Browser mirror of the native destructive apply: the resulting real step fields are the
 * playback truth and can be edited immediately after the groove is committed. */
export function applyGrooveToPattern(pattern, template, amount = 1, applyVelocity = true) {
  const target = pattern;
  const groove = normalizeGrooveTemplate(template);
  if (!target || groove.timingOffsets.length < 2) return target;
  const strength = clampNumber(amount, 0, 1, 1);
  for (const lane of target.lanes ?? []) {
    const laneRate = Math.max(1, Number(lane.stepsPerBeat) || 1);
    for (let index = 0; index < (lane.steps ?? []).length; index += 1) {
      const step = lane.steps[index];
      const grooveIndex = Math.round(index * groove.stepsPerBeat / laneRate)
        % groove.timingOffsets.length;
      step.microtiming = Math.max(-.5, Math.min(.5,
        groove.timingOffsets[grooveIndex] * laneRate / groove.stepsPerBeat * strength));
      const noteLane = ['note', 'chord', 'drum'].includes(lane.type);
      if (applyVelocity && noteLane && step.active && groove.velocityMultipliers.length) {
        const multiplier = groove.velocityMultipliers[grooveIndex % groove.velocityMultipliers.length];
        step.velocity = Math.max(1, Math.min(127,
          Math.round(step.velocity * (1 + (multiplier - 1) * strength))));
      }
    }
  }
  target.appliedGrooveId = groove.grooveId;
  target.appliedGrooveAmount = strength;
  return target;
}

/** Read a feel back out of a lane — the mirror of `applyGrooveToPattern`, and of
    `grooveFromLane` in CE/src/Performance/PatternModel.cpp, which is the authority. The rules
    that matter are the same ones the C++ header states:

      - the template takes the LANE'S own stepsPerBeat, which is what makes timing exact on the
        way back in (the laneRate/grooveRate scale becomes 1);
      - velocity is a MULTIPLIER over the mean of the active steps and therefore does not round
        trip, because applying multiplies rather than sets;
      - fewer than two active steps yields no multipliers, which means "keep dynamics";
      - 64 offsets is the cap the service stores, so stop there rather than be truncated later.

    Returns empty timingOffsets when there is nothing to read, so the caller refuses. */
export function grooveFromPatternLane(pattern, laneId = '', name = '') {
  const lanes = pattern?.lanes ?? [];
  const source = laneId
    ? lanes.find((lane) => lane.laneId === laneId)
    : lanes.find((lane) => ['note', 'chord', 'drum'].includes(lane.type));

  const groove = {
    grooveId: '',
    name: String(name ?? '').trim().slice(0, 80)
      || `${String(pattern?.name ?? 'Pattern')} feel`.slice(0, 80),
    source: 'imported',
    stepsPerBeat: Math.max(1, Math.min(16, Number(source?.stepsPerBeat) || 4)),
    timingOffsets: [],
    velocityMultipliers: [],
  };

  const steps = (source?.steps ?? []).slice(0, 64);
  if (!steps.length) return groove;

  groove.timingOffsets = steps.map((step) =>
    Math.max(-.5, Math.min(.5, Number(step.microtiming) || 0)));

  const active = steps.filter((step) => step.active);
  if (active.length < 2) return groove;
  const mean = active.reduce((sum, step) => sum + (Number(step.velocity) || 0), 0) / active.length;
  if (!(mean > 0)) return groove;

  // An inactive step keeps 1.0: it has no velocity of its own, and a zero would silence
  // whatever step it later lands on.
  groove.velocityMultipliers = steps.map((step) =>
    Math.max(.25, Math.min(2, step.active ? (Number(step.velocity) || 0) / mean : 1)));

  return groove;
}

const normalizeFollowAction = (clip) => {
  const action = String(clip?.followAction ?? '');
  if (['none', 'clip', 'next', 'random', 'stop'].includes(action)) return action;
  if (clip?.followClipId) return 'clip';
  return Number(clip?.followAfterLoops ?? 0) > 0 ? 'stop' : 'none';
};

/** THE FOLLOW GRAPH. A clip's `followAction` is a song form expressed as five dropdowns, which
    means the shape of a set exists only in the user's head. This turns the clip list into nodes
    and edges so it can be drawn — and, more to the point, so the arrows that will never fire can
    be named before a gig rather than during one.

    Every rule below was established by driving PerformanceEngine rather than by reading it, and
    the engine (PerformanceEngine.cpp, the `doneLooping || doneFollowing` block) is the authority:

      - A follow needs `followAfterLoops > 0`. With zero the action is set and never comes round.
      - A clip that does not loop ends at its first pass, so it only ever reaches loop 1 — a
        non-looping clip with a follow count above 1 stops instead of following.
      - `clip` with no target chosen does not carry on; it STOPS. The dropdown reads
        "Choose clip…" and the behaviour is Stop, which is the one that surprises people.
      - `next` is the next clip in DOCUMENT ORDER and wraps from the last to the first, so the
        order of the list is part of the meaning and this graph must not reorder it.
      - `random` chooses among every other clip, not a designated set. It is reproducible from
        the clip's id and its loop count, but it is not predictable to somebody reading the
        screen, so it is drawn as a fan rather than as one arrow.
      - With only one clip in the song, `next` and `random` have nothing to choose and stop.

    Pure, and it takes the clip array rather than the store, so the rules can be tested without
    a performance to mutate. */
export function clipFollowGraph(clips) {
  const list = (Array.isArray(clips) ? clips : []).filter((c) => c && c.clipId);
  const indexOf = new Map(list.map((c, i) => [c.clipId, i]));

  const nodes = list.map((clip, index) => {
    const action = normalizeFollowAction(clip);
    const afterLoops = Math.max(0, Math.floor(Number(clip.followAfterLoops ?? 0)) || 0);
    const loops = clip.loop !== false;

    // Whether the configured action can ever fire at all. Both boundaries are decided at the
    // same moment in the engine, so a one-shot only ever satisfies a follow count of exactly 1.
    let deadReason = '';
    if (action !== 'none') {
      if (afterLoops <= 0)
        deadReason = 'the loop count is zero, so this never comes round';
      else if (!loops && afterLoops > 1)
        deadReason = `Loop is off, so this clip ends after one pass and never reaches loop ${afterLoops}`;
    }
    const live = action !== 'none' && deadReason === '';

    return { clipId: clip.clipId, name: String(clip.name ?? ''), index,
             action, afterLoops, loop: loops, live, deadReason,
             // Filled in below, once every node exists.
             kind: 'open', target: '', fanOut: 0, stopNote: '',
             reachable: false, reachesRest: false };
  });

  const edges = [];
  for (const node of nodes) {
    if (!node.live) {
      // A clip with no live follow either loops until something stops it, or plays once.
      node.kind = node.loop ? 'open' : 'terminal';
      if (node.kind === 'terminal') node.stopNote = 'plays once and stops';
      continue;
    }

    if (node.action === 'stop') {
      node.kind = 'terminal';
      node.stopNote = `stops after ${node.afterLoops} loop${node.afterLoops === 1 ? '' : 's'}`;
      continue;
    }

    if (node.action === 'clip') {
      const target = String(list[node.index].followClipId ?? '');
      // No target, or one the performance no longer has: the engine finds nothing to launch and
      // the clip simply stops. Drawn as an end, because that is what it is.
      if (!target || !indexOf.has(target)) {
        node.kind = 'terminal';
        node.stopNote = target ? 'stops — the clip it names is gone' : 'stops — no clip chosen';
        continue;
      }
      node.kind = 'follow';
      node.target = target;
      edges.push({ fromClipId: node.clipId, toClipId: target, kind: 'clip' });
      continue;
    }

    if (nodes.length < 2) {
      // Nothing to move to. The engine leaves the clip stopped at its boundary.
      node.kind = 'terminal';
      node.stopNote = 'stops — there is no other clip to go to';
      continue;
    }

    if (node.action === 'next') {
      const target = nodes[(node.index + 1) % nodes.length].clipId;
      node.kind = 'follow';
      node.target = target;
      edges.push({ fromClipId: node.clipId, toClipId: target, kind: 'next' });
      continue;
    }

    // random
    node.kind = 'fan';
    node.fanOut = nodes.length - 1;
    for (const other of nodes)
      if (other.clipId !== node.clipId)
        edges.push({ fromClipId: node.clipId, toClipId: other.clipId, kind: 'random' });
  }

  const byId = new Map(nodes.map((n) => [n.clipId, n]));
  for (const edge of edges) byId.get(edge.toClipId).reachable = true;

  // Does this clip ever come to rest? Worked backwards from every resting place over the live
  // edges — one pass instead of a search per clip.
  //
  // A rest is a clip that STOPS or one that simply loops with no follow, and counting the second
  // one matters: almost every real set ends on a clip looping until the player stops it, and
  // warning about that would put a complaint on the screen the moment anybody made two clips.
  // What is worth saying is the ring — clips that only ever hand on to each other, so the set
  // arrives nowhere and never lands.
  const into = new Map(nodes.map((n) => [n.clipId, []]));
  for (const edge of edges) into.get(edge.toClipId).push(edge.fromClipId);

  const queue = nodes.filter((n) => n.kind === 'terminal' || n.kind === 'open');
  for (const node of queue) node.reachesRest = true;
  while (queue.length) {
    const node = queue.shift();
    for (const fromId of into.get(node.clipId)) {
      const from = byId.get(fromId);
      if (from.reachesRest) continue;
      from.reachesRest = true;
      queue.push(from);
    }
  }

  const warnings = [];
  for (const node of nodes) {
    if (node.deadReason)
      warnings.push({ code: 'dead-follow', clipId: node.clipId, name: node.name,
                      text: `${node.name} is set to follow, but ${node.deadReason}.` });
    else if (node.kind === 'terminal' && node.action === 'clip')
      warnings.push({ code: 'silent-stop', clipId: node.clipId, name: node.name,
                      text: node.stopNote === 'stops — no clip chosen'
                              ? `${node.name} is set to "Target clip" with nothing chosen, which ends the set rather than carrying on.`
                              : `${node.name} names a clip the performance no longer has, so it ends the set.` });
  }

  // One warning for the whole knot, not one per clip in it: a three-clip ring that never lands
  // is a single mistake, and three copies of the same sentence reads like three of them.
  const stranded = nodes.filter((n) => n.live && !n.reachesRest);
  if (stranded.length > 0)
    warnings.push({ code: 'no-way-out', clipId: stranded[0].clipId, name: stranded[0].name,
                    clipIds: stranded.map((n) => n.clipId),
                    text: stranded.length === 1
                            ? `${stranded[0].name} hands back to itself for ever — the set never lands.`
                            : `${stranded.map((n) => n.name).join(' → ')} only ever hand on to each other, so the set never lands.` });

  return { nodes, edges, warnings };
}

const normalizeArp = (a) => ({
  enabled: a?.enabled === true,
  mode: String(a?.mode ?? 'up'),
  stepsPerBeat: Number(a?.stepsPerBeat ?? 4),
  gate: Number(a?.gate ?? 0.5),
  swing: Number(a?.swing ?? 0),
  repeat: Number(a?.repeat ?? 1),
  transpose: Number(a?.transpose ?? 0),
  inversion: Number(a?.inversion ?? 0),
  randomPercent: Number(a?.randomPercent ?? 0),
  octaves: Number(a?.octaves ?? 1),
  latch: a?.latch === true,
  constrainToScale: a?.constrainToScale === true,
  velocityPattern: (Array.isArray(a?.velocityPattern) ? a.velocityPattern : []).map(Number),
  degreePattern: (Array.isArray(a?.degreePattern) ? a.degreePattern : []).map(Number),
  patternSemitones: a?.patternSemitones === true,
  rootNote: Number(a?.rootNote??60), noteFollow:a?.noteFollow||'key', octaveOrder:a?.octaveOrder||'up',
  accent:Number(a?.accent??20),resetBars:Number(a?.resetBars??0),
  notePattern:(a?.notePattern||[]).map(Number),kindPattern:(a?.kindPattern||[]).map(Number),
  // The step lane's other rows (ArpSettings): empty means the plain behaviour on every step.
  ratchetPattern: laneRow(a?.ratchetPattern, 1, 4, 1),
  tiePattern: laneRow(a?.tiePattern, 0, 1, 0),
  octavePattern: laneRow(a?.octavePattern, -10, 10, 0),
  chancePattern: laneRow(a?.chancePattern, 0, 100, 100),
  feel: ['triplet', 'dotted'].includes(a?.feel) ? a.feel : 'straight',
});

function laneRow(values, low, high, fallback) {
  return (Array.isArray(values) ? values : []).slice(0, 32).map((v) => clampInt(v, low, high, fallback));
}

// One MIDI insert. A slot carries both settings blocks and shows the one its type needs —
// the same shape the native side keeps, so the UI never has to guess which half is live.
export const midiSlotTypes = ['arp', 'sequencer', 'key', 'chord', 'velocity', 'fx',
                              'drumMap', 'echo', 'strum', 'humanize', 'chance', 'length', 'latch', 'mpe',
                              'articulation'];

/** Old names still say what they mean: Transpose and Scale are the Key module now. */
export const canonicalSlotType = (type) => (type === 'transpose' || type === 'scale' ? 'key' : type);

export const midiSlotLabels = {
  arp: 'Arpeggiator', sequencer: 'Step sequencer', key: 'Key', chord: 'Chords',
  velocity: 'Velocity / Expression', fx: 'Note shaping',
  echo: 'Echo', strum: 'Strum', humanize: 'Humanize', chance: 'Chance',
  length: 'Note length', latch: 'Latch', mpe: 'MPE Transformer',
  drumMap: 'Drum map', articulation: 'Articulation Manager',
};

export function normalizeMidiSlot(slot) {
  const type = canonicalSlotType(String(slot?.type ?? ''));
  return {
    slotId: String(slot?.slotId ?? ''),
    type: midiSlotTypes.includes(type) ? type : 'arp',
    bypassed: slot?.bypassed === true,
    // How much of its effect the module applies (MidiSlot::amount); 1 = as set.
    amount: clampNumber(slot?.amount, 0, 1, 1),
    arp: normalizeArp(type === 'sequencer' ? { notePattern: [60, 62, 64, 67], ...slot?.arp, mode: 'pattern' } : slot?.arp),
    fx: normalizeMidiFx(slot?.fx),
    mod: normalizeNoteModule(slot?.mod),
  };
}

/** The later note modules' settings. Every default is transparent, which is the same rule the
    native side keeps: an inserted module must not change the sound by existing. */
const STRUM_PATTERNS = ['ascending', 'descending', 'alternate', 'outside in', 'inside out', 'random', 'by velocity'];
const MPE_FORMATS = ['mpe', 'poly aftertouch', 'channel pressure', 'cc'];
const MPE_AXES = ['pressure', 'timbre', 'pitch bend'];
const MPE_COLLAPSE = ['latest', 'highest', 'average'];
const ARTICULATION_TYPES = ['keyswitch', 'program change', 'cc'];
const normalizeArticulations = (entries) => (Array.isArray(entries) ? entries : [])
  .slice(0, 32)
  .map((entry, index) => {
    const type = String(entry?.type ?? 'keyswitch');
    const triggerNote = clampInt(entry?.triggerNote, 0, 127, 24);
    return {
      articulationId: String(entry?.articulationId ?? '') || `articulation-${index + 1}`,
      name: (String(entry?.name ?? 'Articulation').trim() || 'Articulation').slice(0, 80),
      triggerNote,
      triggerChannel: clampInt(entry?.triggerChannel, 0, 16, 0),
      type: ARTICULATION_TYPES.includes(type) ? type : 'keyswitch',
      outputChannel: clampInt(entry?.outputChannel, 0, 16, 0),
      keyswitchNote: clampInt(entry?.keyswitchNote, 0, 127, triggerNote),
      keyswitchVelocity: clampInt(entry?.keyswitchVelocity, 1, 127, 100),
      program: clampInt(entry?.program, 0, 127, 0),
      bankMsb: clampInt(entry?.bankMsb, -1, 127, -1),
      bankLsb: clampInt(entry?.bankLsb, -1, 127, -1),
      controller: clampInt(entry?.controller, 0, 127, 0),
      controllerValue: clampInt(entry?.controllerValue, 0, 127, 127),
    };
  });
const normalizeNoteModule = (m) => {
  const legacyPattern = m?.strumDown === true ? 'descending' : 'ascending';
  const strumPattern = STRUM_PATTERNS.includes(String(m?.strumPattern ?? ''))
    ? String(m.strumPattern) : legacyPattern;
  return {
    echoRepeats: clampInt(m?.echoRepeats, 0, 8, 0),
    echoStepBeats: clampNumber(m?.echoStepBeats, 0.03125, 4, 0.5),
    echoFeedback: clampNumber(m?.echoFeedback, 0.1, 1, 0.7),
    echoTranspose: clampInt(m?.echoTranspose, -12, 12, 0),
    echoFeel: ['dotted', 'triplet'].includes(m?.echoFeel) ? m.echoFeel : 'straight',
    echoScaleClimb: m?.echoScaleClimb === true,
    echoShorter: m?.echoShorter === true,
    echoFloor: clampInt(m?.echoFloor, 1, 127, 1),
    strumBeats: clampNumber(m?.strumBeats, 0, 1, 0),
    strumDown: strumPattern === 'descending',
    strumPattern,
    strumCurve: clampNumber(m?.strumCurve, -1, 1, 0),
    strumVelocityRamp: clampInt(m?.strumVelocityRamp, -64, 64, 0),
    strumGuitar: m?.strumGuitar === true,
    strumHarderFaster: m?.strumHarderFaster === true,
    strumRepeatPerBeat: [2, 3, 4].includes(Number(m?.strumRepeatPerBeat)) ? Number(m.strumRepeatPerBeat) : 0,
    humanizeTimingBeats: clampNumber(m?.humanizeTimingBeats, 0, 0.25, 0),
    humanizeVelocity: clampInt(m?.humanizeVelocity, 0, 64, 0),
    humanizeGatePercent: clampInt(m?.humanizeGatePercent, 0, 100, 0),
    humanizePreserveChords: m?.humanizePreserveChords === true,
    humanizeProtectBeats: m?.humanizeProtectBeats === true,
    humanizeLayBackBeats: clampNumber(m?.humanizeLayBackBeats, 0, 0.125, 0),
    humanizeSwing: clampNumber(m?.humanizeSwing, 0, 0.75, 0),
    humanizeSwingGrid: Number(m?.humanizeSwingGrid) >= 0.375 ? 0.5 : 0.25,
    humanizeAccent: clampInt(m?.humanizeAccent, 0, 40, 0),
    humanizeFreeze: m?.humanizeFreeze === true,
    humanizeSeed: clampInt(m?.humanizeSeed, 1, 9999, 1),
    chance: clampNumber(m?.chance, 0, 1, 1),
    chanceKeepDownbeats: m?.chanceKeepDownbeats === true,
    chanceSoftFirst: m?.chanceSoftFirst === true,
    lengthBeats: clampNumber(m?.lengthBeats, 0, 8, 0),
    legato: m?.legato === true,
    lengthMode: ['at most', 'at least'].includes(m?.lengthMode) ? m.lengthMode : 'fixed',
    latchOn: m?.latchOn === true,
    latchMode: ['add', 'toggle'].includes(m?.latchMode) ? m.latchMode : 'replace',
    latchPedalRelease: m?.latchPedalRelease === true,
    mpeEnabled: m?.mpeEnabled === true,
    mpeInput: MPE_FORMATS.includes(String(m?.mpeInput)) ? String(m.mpeInput) : 'mpe',
    mpeOutput: MPE_FORMATS.includes(String(m?.mpeOutput)) ? String(m.mpeOutput) : 'poly aftertouch',
    mpeInputAxis: MPE_AXES.includes(String(m?.mpeInputAxis)) ? String(m.mpeInputAxis) : 'pressure',
    mpeOutputAxis: MPE_AXES.includes(String(m?.mpeOutputAxis)) ? String(m.mpeOutputAxis) : 'pressure',
    mpeInputCc: clampInt(m?.mpeInputCc, 0, 127, 74),
    mpeOutputCc: clampInt(m?.mpeOutputCc, 0, 127, 74),
    mpeOutputChannel: clampInt(m?.mpeOutputChannel, 1, 16, 1),
    mpeMemberFirst: Math.min(clampInt(m?.mpeMemberFirst, 1, 16, 2),
                             clampInt(m?.mpeMemberLast, 1, 16, 16)),
    mpeMemberLast: Math.max(clampInt(m?.mpeMemberFirst, 1, 16, 2),
                            clampInt(m?.mpeMemberLast, 1, 16, 16)),
    mpeCollapse: MPE_COLLAPSE.includes(String(m?.mpeCollapse)) ? String(m.mpeCollapse) : 'latest',
    articulationEnabled: m?.articulationEnabled === true,
    articulationMapName: String(m?.articulationMapName ?? '').trim().slice(0, 80),
    articulations: normalizeArticulations(m?.articulations),
  };
};

const clampInt = (value, low, high, fallback) =>
  (Number.isFinite(Number(value)) ? Math.min(high, Math.max(low, Math.round(Number(value)))) : fallback);
const clampNumber = (value, low, high, fallback) =>
  (Number.isFinite(Number(value)) ? Math.min(high, Math.max(low, Number(value))) : fallback);

/** Browser mirror of one articulation action. This is the preview/test vocabulary rather than
 *  raw MIDI bytes; order is significant, especially bank select before program change. */
export function buildArticulationMessages(entry, incomingChannel = 1) {
  const articulation = normalizeArticulations([entry])[0];
  if (!articulation) return [];
  const channel = articulation.outputChannel || clampInt(incomingChannel, 1, 16, 1);
  if (articulation.type === 'program change') {
    const messages = [];
    if (articulation.bankMsb >= 0)
      messages.push({ type: 'cc', channel, controller: 0, value: articulation.bankMsb });
    if (articulation.bankLsb >= 0)
      messages.push({ type: 'cc', channel, controller: 32, value: articulation.bankLsb });
    messages.push({ type: 'program change', channel, program: articulation.program });
    return messages;
  }
  if (articulation.type === 'cc')
    return [{ type: 'cc', channel, controller: articulation.controller,
              value: articulation.controllerValue }];
  return [
    { type: 'note on', channel, note: articulation.keyswitchNote,
      velocity: articulation.keyswitchVelocity },
    { type: 'note off', channel, note: articulation.keyswitchNote, velocity: 0 },
  ];
}

/** Pure browser mirror of a Strummer stroke. It returns notes in play order with their
    relative delay and velocity, so localhost and tests can exercise the same musical rules
    without pretending to run the native MIDI scheduler. */
export function buildStrumPlan(inputNotes, options = {}) {
  const notes = (Array.isArray(inputNotes) ? inputNotes : [])
    .slice(0, 16)
    .map((entry) => typeof entry === 'object'
      ? { note: clampInt(entry.note, 0, 127, 60), velocity: clampInt(entry.velocity, 1, 127, 100) }
      : { note: clampInt(entry, 0, 127, 60), velocity: 100 })
    .sort((a, b) => a.note - b.note);
  if (notes.length === 0) return [];

  let pattern = STRUM_PATTERNS.includes(options.pattern) ? options.pattern : 'ascending';
  if (pattern === 'alternate') pattern = options.alternateDown === true ? 'descending' : 'ascending';
  let order = Array.from({ length: notes.length }, (_, i) => i);
  if (pattern === 'descending') order.reverse();
  else if (pattern === 'outside in') {
    let low = 0;
    let high = notes.length - 1;
    order = order.map((_, i) => (i % 2 === 0 ? low++ : high--));
  } else if (pattern === 'inside out') {
    order = [];
    let low = Math.floor((notes.length - 1) / 2);
    let high = Math.floor(notes.length / 2);
    if (low === high) { order.push(low); low -= 1; high += 1; }
    while (order.length < notes.length) {
      if (low >= 0) order.push(low--);
      if (order.length < notes.length && high < notes.length) order.push(high++);
    }
  } else if (pattern === 'random') {
    let state = (clampInt(options.seed, 1, 0x7fffffff, 0x51f15e1d) >>> 0);
    const next = () => {
      state ^= state << 13; state ^= state >>> 17; state ^= state << 5;
      return state >>> 0;
    };
    for (let i = order.length - 1; i > 0; i -= 1) {
      const other = next() % (i + 1);
      [order[i], order[other]] = [order[other], order[i]];
    }
  }

  const spread = clampNumber(options.spread, 0, 1, 0);
  const curve = clampNumber(options.curve, -1, 1, 0);
  const velocityRamp = clampInt(options.velocityRamp, -64, 64, 0);
  const exponent = curve >= 0 ? 1 + 3 * curve : 1 / (1 + 3 * -curve);
  return order.map((noteIndex, rank) => {
    const t = notes.length > 1 ? rank / (notes.length - 1) : 0;
    const position = Math.pow(t, exponent);
    return {
      note: notes[noteIndex].note,
      delayBeats: spread * position,
      velocity: clampInt(notes[noteIndex].velocity + Math.round(velocityRamp * position), 1, 127, 100),
    };
  });
}

const CHORD_VOICINGS = ['close', 'open', 'drop 2', 'wide'];

/** Browser-side mirror of the native Smart Chorder register rules. Besides making localhost
    previews truthful, keeping this pure lets the UI explain/test a voicing without running an
    audio graph. Defaults deliberately preserve the old note order. */
export function applySmartChordVoicing(inputNotes, options = {}) {
  const original = (Array.isArray(inputNotes) ? inputNotes : [])
    .slice(0, 6)
    .map((note) => clampInt(note, 0, 127, 60));
  if (original.length < 2) return original;

  const inversion = clampInt(options.inversion, 0, 3, 0);
  const voicing = CHORD_VOICINGS.includes(options.voicing) ? options.voicing : 'close';
  const voiceLeading = options.voiceLeading === true;
  const previous = (Array.isArray(options.previous) ? options.previous : [])
    .slice(0, 6)
    .map((note) => clampInt(note, 0, 127, 60))
    .sort((a, b) => a - b);

  if (inversion === 0 && voicing === 'close' && !voiceLeading)
    return original;

  let notes = [...original].sort((a, b) => a - b);
  for (let turn = 0; turn < inversion % notes.length; turn += 1)
    notes.push(notes.shift() + 12);

  if (voicing === 'open' && notes.length >= 3) notes[1] += 12;
  else if (voicing === 'drop 2' && notes.length >= 3) notes[notes.length - 2] -= 12;
  else if (voicing === 'wide') {
    notes[0] -= 12;
    notes[notes.length - 1] += 12;
  }
  notes.sort((a, b) => a - b);
  while (notes[0] < 0) notes = notes.map((note) => note + 12);
  while (notes.at(-1) > 127) notes = notes.map((note) => note - 12);
  notes = notes.map((note) => Math.min(127, Math.max(0, note)));

  if (!voiceLeading || previous.length === 0) return notes;

  let best = notes;
  let bestCost = Number.POSITIVE_INFINITY;
  for (let rotation = 0; rotation < notes.length; rotation += 1) {
    const base = [];
    for (let i = 0; i < notes.length; i += 1) {
      let note = notes[(rotation + i) % notes.length];
      while (i > 0 && note <= base[i - 1]) note += 12;
      base.push(note);
    }
    for (let octave = -10; octave <= 10; octave += 1) {
      const candidate = base.map((note) => note + octave * 12);
      if (candidate[0] < 0 || candidate.at(-1) > 127) continue;
      const cost = candidate.reduce((sum, note, i) => {
        const previousIndex = candidate.length === 1 || previous.length === 1 ? 0
          : Math.round(i * (previous.length - 1) / (candidate.length - 1));
        return sum + Math.abs(note - previous[previousIndex]);
      }, 0);
      if (cost < bestCost) {
        bestCost = cost;
        best = candidate;
      }
    }
  }
  return best;
}

const orderedResponsePair = (a, b, low, high, fallbackA, fallbackB) => {
  const first = clampInt(a, low, high, fallbackA);
  const last = clampInt(b, low, high, fallbackB);
  return [Math.min(first, last), Math.max(first, last)];
};

const normalizeMidiFx = (f) => {
  const velocityInput = orderedResponsePair(
    f?.velocityInputMin, f?.velocityInputMax, 1, 127, 1, 127);
  const velocityOutput = orderedResponsePair(
    f?.velocityOutputMin, f?.velocityOutputMax, 1, 127, 1, 127);
  const expressionInput = orderedResponsePair(
    f?.expressionInputMin, f?.expressionInputMax, 0, 127, 0, 127);
  const expressionOutput = orderedResponsePair(
    f?.expressionOutputMin, f?.expressionOutputMax, 0, 127, 0, 127);
  const velocityCurve = RESPONSE_CURVES.includes(String(f?.velocityCurve))
    ? String(f.velocityCurve) : 'linear';
  const expressionCurve = RESPONSE_CURVES.includes(String(f?.expressionCurve))
    ? String(f.expressionCurve) : 'linear';
  const expressionSources = ['cc', 'channel pressure', 'poly aftertouch'];
  return {
    ...(Array.isArray(f?.drumNotes)?{drumNotes:f.drumNotes.slice(0,128)}:{}),
    transpose: Number(f?.transpose ?? 0),
    transposeMode: f?.transposeMode === 'diatonic' ? 'diatonic' : 'chromatic',
    constrainToScale: f?.constrainToScale === true,
    scaleFold: f?.scaleFold === 'drop' ? 'drop' : 'snap',
    followSongKey: f?.followSongKey === true,
    scaleRoot: Number(f?.scaleRoot ?? 0),
    scaleType: String(f?.scaleType ?? 'major'),
    ...normalizeChordLayers(f),
    chordInversion: clampInt(f?.chordInversion, 0, 3, 0),
    chordVoicing: CHORD_VOICINGS.includes(String(f?.chordVoicing ?? 'close'))
      ? String(f?.chordVoicing ?? 'close') : 'close',
    chordVoiceLeading: f?.chordVoiceLeading === true,
    chordBass: f?.chordBass === true,
    ...normalizePadsAndProgression(f),
    chordTopAccent: clampInt(f?.chordTopAccent, 0, 40, 0),
    velocityFixed: clampInt(f?.velocityFixed, 0, 127, 0),
    velocityScale: clampNumber(f?.velocityScale, 0.1, 2, 1),
    responseProfileName: String(f?.responseProfileName ?? '').trim().slice(0, 80),
    velocityCurve,
    velocityInputMin: velocityInput[0],
    velocityInputMax: velocityInput[1],
    velocityOutputMin: velocityOutput[0],
    velocityOutputMax: velocityOutput[1],
    velocityCurveValues: normalizeResponseCurvePoints(f?.velocityCurveValues),
    expressionEnabled: f?.expressionEnabled === true,
    expressionSource: expressionSources.includes(String(f?.expressionSource))
      ? String(f.expressionSource) : 'cc',
    expressionCc: clampInt(f?.expressionCc, 0, 127, 11),
    expressionCurve,
    expressionInputMin: expressionInput[0],
    expressionInputMax: expressionInput[1],
    expressionOutputMin: expressionOutput[0],
    expressionOutputMax: expressionOutput[1],
    expressionCurveValues: normalizeResponseCurvePoints(f?.expressionCurveValues),
  };
};

const MAX_SET_CHORDS = 32;

const normalizeSetChord = (c) => ({
  name: String(c?.name ?? '').slice(0, 40),
  notes: (Array.isArray(c?.notes) ? c.notes : []).slice(0, 6)
    .map((n) => clampInt(n, 0, 127, 60)).sort((a, b) => a - b),
  root: clampInt(c?.root, -1, 127, -1),
  quality: String(c?.quality ?? ''),
  inversion: clampInt(c?.inversion, 0, 3, 0),
  voicing: CHORD_VOICINGS.includes(String(c?.voicing)) ? String(c.voicing) : 'close',
  bass: c?.bass === true,
});

/** The Chords module's set and layers (MidiFxSettings in PatternModel.h), including the
    reading of a state from before the layers, where `chord` alone said everything and learned
    chords were offsets from their key. */
function normalizeChordLayers(f) {
  let chord = String(f?.chord ?? 'off');
  const chordSet = (Array.isArray(f?.chordSet) ? f.chordSet : []).slice(0, MAX_SET_CHORDS)
    .map(normalizeSetChord);
  const keyMap = [];
  const mapKey = (key, index) => {
    const at = keyMap.findIndex((m) => m.key === key);
    if (at >= 0) keyMap.splice(at, 1);
    if (key >= 0 && key <= 127 && index >= 0 && index < chordSet.length) keyMap.push({ key, chord: index });
  };
  for (const m of Array.isArray(f?.keyMap) ? f.keyMap : [])
    mapKey(clampInt(m?.key, -1, 127, -1), clampInt(m?.chord, -1, 1000, -1));
  for (const kc of Array.isArray(f?.keyChords) ? f.keyChords : []) {
    const key = clampInt(kc?.key, 0, 127, 60);
    const notes = (Array.isArray(kc?.offsets) ? kc.offsets : [])
      .map((o) => clampInt(key + Number(o), 0, 127, key)).slice(0, 6).sort((a, b) => a - b);
    if (notes.length === 0) continue;
    let index = chordSet.findIndex((c) => c.notes.join() === notes.join());
    if (index < 0 && chordSet.length < MAX_SET_CHORDS) {
      chordSet.push(normalizeSetChord({ notes }));
      index = chordSet.length - 1;
    }
    if (index >= 0) mapKey(key, index);
  }
  let chordFollow = f?.chordFollow !== false;
  let chordKeyMap = f?.chordKeyMap === true;
  if (typeof f?.chordFollow !== 'boolean') {
    chordFollow = chord !== 'off' && chord !== 'custom keys';
    chordKeyMap = chord === 'custom keys';
  }
  if (chord === 'custom keys') chord = 'triad';
  const low = clampInt(f?.chordFollowLow, 0, 127, 0);
  const high = clampInt(f?.chordFollowHigh, 0, 127, 127);
  return {
    chord, chordFollow, chordKeyMap,
    chordFollowLow: Math.min(low, high), chordFollowHigh: Math.max(low, high),
    chordSet, keyMap: keyMap.sort((a, b) => a.key - b.key),
  };
}

/** The Pads and Progression layers: 32 pad places (bank * 8 + pad, -1 empty) and the steps in
    order. A pad past the set is empty; a step past it is dropped (midiFxFromVar's rule). */
function normalizePadsAndProgression(f) {
  const setSize = Math.min(MAX_SET_CHORDS, Array.isArray(f?.chordSet) ? f.chordSet.length : 0);
  const inSet = (n) => Number.isInteger(Number(n)) && Number(n) >= 0 && Number(n) < setSize;
  const pads = Array.isArray(f?.padMap) ? f.padMap : [];
  const low = clampInt(f?.progressionLow, 0, 127, 0);
  const high = clampInt(f?.progressionHigh, 0, 127, 59);
  return {
    chordPads: f?.chordPads === true,
    padMap: Array.from({ length: 32 }, (_, i) => (inSet(pads[i]) ? Number(pads[i]) : -1)),
    chordProgression: f?.chordProgression === true,
    progression: (Array.isArray(f?.progression) ? f.progression : []).filter(inSet).map(Number).slice(0, 32),
    progressionAdvance: f?.progressionAdvance === 'pedal' ? 'pedal' : 'key',
    progressionLow: Math.min(low, high),
    progressionHigh: Math.max(low, high),
  };
}

/** The native applyMidiFxFields rule for `chord` sent without `chordFollow`: its old
    one-field meaning. The mock applies it so localhost behaves like the host. */
function applyLegacyChordField(block, payload) {
  if (!('chord' in payload) || 'chordFollow' in payload) return;
  const chord = String(payload.chord);
  if (chord === 'off') { block.chordFollow = false; return; }
  if (chord === 'custom keys') { block.chordFollow = false; block.chordKeyMap = true; return; }
  block.chord = chord;
  block.chordFollow = true;
}

/** Array fields of the note-shaping block whose entries are objects, not numbers. */
const OBJECT_ARRAY_FIELDS = ['chordSet', 'keyMap', 'articulations'];
// (padMap and progression are arrays of numbers, which the generic rule already handles.)

/** The calibration fields a response profile carries: which keyboard, not what a part does
    with it (fixed velocity and the final scale stay per part). saveResponseProfile's list. */
export const RESPONSE_PROFILE_FIELDS = [
  'velocityCurve', 'velocityCurveValues', 'velocityInputMin', 'velocityInputMax',
  'velocityOutputMin', 'velocityOutputMax', 'expressionSource', 'expressionCc', 'expressionCurve',
  'expressionCurveValues', 'expressionInputMin', 'expressionInputMax', 'expressionOutputMin',
  'expressionOutputMax',
];

/** A saved keyboard calibration, read with the same rules as a module's own fields. */
export function normalizeResponseProfile(profile) {
  const fx = normalizeMidiFx(profile ?? {});
  return {
    name: String(profile?.name ?? '').trim().slice(0, 80),
    portHint: String(profile?.portHint ?? '').trim().slice(0, 80),
    ...Object.fromEntries(RESPONSE_PROFILE_FIELDS.map((key) => [key, fx[key]])),
  };
}

const normalizeSection = (i) => ({
  commandSteps: Array.isArray(i?.commandSteps) ? i.commandSteps : [],
  useEnergy:!!i?.useEnergy,startEnergy:Number(i?.startEnergy??0),endEnergy:Number(i?.endEnergy??0),riseBars:Number(i?.riseBars??0),
  chart: String(i?.chart ?? ''), rehearsalNote:String(i?.rehearsalNote ?? ''),
  itemId: String(i?.itemId ?? ''),
  name: String(i?.name ?? ''),
  sceneId: String(i?.sceneId ?? ''),
  sceneName: String(i?.sceneName ?? ''),
  missing: i?.missing === true,
  bars: Math.max(1, Math.min(128, Number(i?.bars ?? 4))),
});

export function normalizePerformance(payload) {
  const p = payload && typeof payload === 'object' ? payload : {};
  const t = p.transport && typeof p.transport === 'object' ? p.transport : {};
  const setlist = p.setlist && typeof p.setlist === 'object' ? p.setlist : {};
  const arrangement = p.arrangement && typeof p.arrangement === 'object' ? p.arrangement : {};
  const capture = p.capture && typeof p.capture === 'object' ? p.capture : {};
  const looper = p.looper && typeof p.looper === 'object' ? p.looper : {};
  const gestures = p.gestures && typeof p.gestures === 'object' ? p.gestures : {};
  const performanceRecorder = p.performanceRecorder
    && typeof p.performanceRecorder === 'object' ? p.performanceRecorder : {};
  const performanceReplay = p.performanceReplay
    && typeof p.performanceReplay === 'object' ? p.performanceReplay : {};
  const snapshotMorph = p.snapshotMorph && typeof p.snapshotMorph === 'object'
    ? p.snapshotMorph : {};

  return {
    transport: {
      playing: t.playing === true,
      tempo: Number(t.tempo ?? 120),
      numerator: Number(t.numerator ?? 4),
      denominator: Number(t.denominator ?? 4),
      positionPpq: Number(t.positionPpq ?? 0),
      bar: Number(t.bar ?? 1),
      beat: Number(t.beat ?? 1),
      beatFraction: Number(t.beatFraction ?? 0),
      linkAvailable: t.linkAvailable === true,
      linkPeers: Number(t.linkPeers ?? -1),
      externalClock: t.externalClock === true,
      clockLost: t.clockLost === true,
      defaultQuantize: String(t.defaultQuantize ?? 'bar'),
    },
    grooves: (Array.isArray(p.grooves) ? p.grooves : [])
      .map(normalizeGrooveTemplate).filter((groove) => groove.grooveId && groove.timingOffsets.length >= 2),
    // Named apart from the recorder's own `gestures` on purpose: two different things under one
    // key on one object is a bug waiting to be found by somebody else.
    gestureShapes: (Array.isArray(p.gestureShapes) ? p.gestureShapes : [])
      .map(normalizeGestureShape).filter((shape) => shape.gestureId && shape.points.length >= 2),
    beatbox:p.beatbox??{},
    patterns: (Array.isArray(p.patterns) ? p.patterns : []).map((pattern) => ({
      patternId: String(pattern?.patternId ?? ''),
      name: String(pattern?.name ?? ''),
      swing: Number(pattern?.swing ?? 0),
      seed: Math.max(1, Number(pattern?.seed ?? 1) || 1),
      lengthPpq: Number(pattern?.lengthPpq ?? 4),
      variationGroupId: String(pattern?.variationGroupId ?? ''),
      variationLabel: ['A', 'B', 'C', 'D'].includes(String(pattern?.variationLabel))
        ? String(pattern.variationLabel) : '',
      variationSourcePatternId: String(pattern?.variationSourcePatternId ?? ''),
      energyLines:!!pattern?.energyLines,energyPreviews:pattern?.energyPreviews||[],
      energyDonor:pattern?.energyDonor??"",
      kitRate:Number(pattern?.kitRate??4),
      energy: Number(pattern?.energy ?? 0), kitMode: pattern?.kitMode ?? 'play',
      kitDrum: Number(pattern?.kitDrum ?? 0), fixedKitVelocity:!!pattern?.fixedKitVelocity,kitFull: !!pattern?.kitFull, kitVelocity: Number(pattern?.kitVelocity ?? 96),
      variationAmount: Math.max(0, Math.min(1, Number(pattern?.variationAmount ?? 0.55))),
      appliedGrooveId: String(pattern?.appliedGrooveId ?? ''),
      appliedGrooveAmount: Math.max(0, Math.min(1, Number(pattern?.appliedGrooveAmount ?? 0))),
      lanes: (Array.isArray(pattern?.lanes) ? pattern.lanes : []).map((lane) => ({
        laneId: String(lane?.laneId ?? ''),
        type: String(lane?.type ?? 'note'),
        name: String(lane?.name ?? ''),
        targetPartId: String(lane?.targetPartId ?? ''),
        targetId: String(lane?.targetId ?? ''),
        parameterId: String(lane?.parameterId ?? ''),
        targetName: String(lane?.targetName ?? ''),
        resolved: lane?.resolved === true,
        channel: Number(lane?.channel ?? 1),
        ccNumber: Number(lane?.ccNumber ?? 74),
        fxSharedPart:String(lane?.fxSharedPart??""),
        fxRelative:!!lane?.fxRelative,fxReturn:!!lane?.fxReturn,fxRange:Number(lane?.fxRange??.3),
        lineFollow:lane?.lineFollow??"off",bendRange:Number(lane?.bendRange??2),lineGlide:lane?.lineGlide??"synth",lineRoot:Number(lane?.lineRoot??60),lineAccent:Number(lane?.lineAccent??24),
        drumLevel:Number(lane?.drumLevel??100),
        duckAttackMs:Number(lane?.duckAttackMs??1),
        duckHoldMs:Number(lane?.duckHoldMs??0),
        lineLatch:!!lane?.lineLatch,lineDiatonic:!!lane?.lineDiatonic,lineSource:lane?.lineSource||"",duckLevels:lane?.duckLevels||{},duckNotes:!!lane?.duckNotes,duckStrength:Number(lane?.duckStrength||0),duckReleaseMs:Number(lane?.duckReleaseMs||0),duckPads:lane?.duckPads!==false,duckExtra:lane?.duckExtra||[],
        liveMuted:!!lane?.liveMuted,
        chokeGroup:Number(lane?.chokeGroup??0),
        duckPartId:String(lane?.duckPartId??''),duckDepthDb:Number(lane?.duckDepthDb??8),duckReleaseSteps:Number(lane?.duckReleaseSteps??1),
        drumNote: Number(lane?.drumNote ?? 36),
        stepCount: Number(lane?.stepCount ?? 16),
        stepsPerBeat: Number(lane?.stepsPerBeat ?? 4),
        muted: lane?.muted === true,
        glide: lane?.glide === true,
        lockSourceLaneId: String(lane?.lockSourceLaneId ?? ''),
        euclidPulses: Number(lane?.euclidPulses ?? 0),
        steps: (Array.isArray(lane?.steps) ? lane.steps : []).map(normalizeStep),
      })),
    })),
    clips: (Array.isArray(p.clips) ? p.clips : []).map((c) => ({
      clipId: String(c?.clipId ?? ''),
      name: String(c?.name ?? ''),
      patternId: String(c?.patternId ?? ''),
      launchQuantize: String(c?.launchQuantize ?? 'bar'),
      loop: c?.loop !== false,
      followClipId: String(c?.followClipId ?? ''),
      followAfterLoops: Number(c?.followAfterLoops ?? 0),
      followAction: normalizeFollowAction(c),
      looperLayer: c?.looperLayer === true,
      overdubPasses: Number(c?.overdubPasses ?? 0),
      gestureClip: c?.gestureClip === true,
      gesturePasses: Number(c?.gesturePasses ?? 0),
      frozenMidi: c?.frozenMidi === true,
      frozenFromClipId: String(c?.frozenFromClipId ?? ''),
      frozenCycles: Math.max(1, Math.min(8, Number(c?.frozenCycles ?? 1))),
      frozenNoteCount: Math.max(0, Number(c?.frozenNoteCount ?? 0)),
      fillPatternId: String(c?.fillPatternId ?? ''),
      fillQuantize: String(c?.fillQuantize ?? 'beat'),
      fillCc: Math.max(-1, Math.min(127, Number(c?.fillCc ?? -1))),
      fillChannel: Math.max(0, Math.min(16, Number(c?.fillChannel ?? 0))),
      fillActive: c?.fillActive === true,
      fillPending: c?.fillPending === true,
      trackId: String(c?.trackId ?? ''),       // a song's block: the track it stands on
      active: c?.active === true,
      pending: c?.pending === true,
      phase: Number(c?.phase ?? 0),
    })),
    scenes: (Array.isArray(p.scenes) ? p.scenes : []).map((s) => ({
      sceneId: String(s?.sceneId ?? ''),
      name: String(s?.name ?? ''),
      clipIds: (Array.isArray(s?.clipIds) ? s.clipIds : []).map(String),
      slots: (Array.isArray(s?.slots) ? s.slots : []).map((slot) => ({
        partId: String(slot?.partId ?? ''),
        enabled: slot?.enabled !== false,
        mute: slot?.mute === true,
        volume: Math.max(0, Math.min(2, Number(slot?.volume ?? 1))),
        applyVolume: slot?.applyVolume === true,
        pan: Math.max(-1, Math.min(1, Number(slot?.pan ?? 0))),
        applyPan: slot?.applyPan === true,
      })),
      macros: (Array.isArray(s?.macros) ? s.macros : []).map((macro) => ({
        macroId: String(macro?.macroId ?? ''),
        value: Math.max(0, Math.min(1, Number(macro?.value ?? 0))),
      })),
      parameters: (Array.isArray(s?.parameters) ? s.parameters : []).map((parameter) => ({
        targetId: String(parameter?.targetId ?? ''),
        targetCeId: String(parameter?.targetCeId ?? ''),
        parameterId: String(parameter?.parameterId ?? ''),
        value: Math.max(0, Math.min(1, Number(parameter?.value ?? 0))),
      })),
      focusPartId: String(s?.focusPartId ?? ''),
      pageId: String(s?.pageId ?? ''),
      launchQuantize: String(s?.launchQuantize ?? 'bar'),
      stopOtherClips: s?.stopOtherClips !== false,
      tempo: Number(s?.tempo ?? 0),
      commandSteps: Array.isArray(s?.commandSteps) ? s.commandSteps : [],
      midiCues: Array.isArray(s?.midiCues) ? s.midiCues : [],
      oscCues: Array.isArray(s?.oscCues) ? s.oscCues : [],
      morphBeats: Math.max(0, Math.min(32, Number(s?.morphBeats ?? 0))),
      numSlots: Number(s?.numSlots ?? (Array.isArray(s?.slots) ? s.slots.length : 0)),
      numMacros: Number(s?.numMacros ?? (Array.isArray(s?.macros) ? s.macros.length : 0)),
      numParameters: Number(s?.numParameters
        ?? (Array.isArray(s?.parameters) ? s.parameters.length : 0)),
      // Scene Variations, the same bookkeeping a pattern carries. Only the four labels exist;
      // anything else reads as a plain scene rather than a family nobody can find the rest of.
      variationGroupId: String(s?.variationGroupId ?? ''),
      variationLabel: ['A', 'B', 'C', 'D'].includes(String(s?.variationLabel ?? '').toUpperCase())
        ? String(s.variationLabel).toUpperCase() : '',
      variationSourceSceneId: String(s?.variationSourceSceneId ?? ''),
      songId: String(s?.songId ?? ''),         // made as a section of this song
      variationAmount: Math.max(0, Math.min(1, Number(s?.variationAmount ?? 0))),
    })),
    // The scene whose state was applied last (the scene the stage is in), and one waiting for
    // its boundary.
    currentSceneId: String(p.currentSceneId ?? ''),
    queuedSceneId: String(p.queuedSceneId ?? ''),
    snapshotMorph: {
      active: snapshotMorph.active === true,
      sceneId: String(snapshotMorph.sceneId ?? ''),
      name: String(snapshotMorph.name ?? ''),
      durationBeats: Math.max(0, Math.min(32, Number(snapshotMorph.durationBeats ?? 0))),
      progress: Math.max(0, Math.min(1, Number(snapshotMorph.progress ?? 0))),
      targetCount: Math.max(0, Number(snapshotMorph.targetCount ?? 0)),
    },
    setlist: {
      items: (Array.isArray(setlist.items) ? setlist.items : []).map((i) => ({
        itemId: String(i?.itemId ?? ''),
        name: String(i?.name ?? ''),
        sceneId: String(i?.sceneId ?? ''),
        rackRecordId: String(i?.rackRecordId ?? ''),
        pageId: String(i?.pageId ?? ''),
        sceneName: String(i?.sceneName ?? ''),
        missing: i?.missing === true,
        notes: String(i?.notes ?? ''),
        tempo: Number(i?.tempo ?? 0),
        // How long the song should take on stage, in seconds; 0 = not planned.
        commandSteps: Array.isArray(i?.commandSteps) ? i.commandSteps : [],
        midiCues: Array.isArray(i?.midiCues) ? i.midiCues : [],
        backing: Array.isArray(i?.backing) ? i.backing : [],
        oscCues: Array.isArray(i?.oscCues) ? i.oscCues : [],
        transpose: clampNumber(i?.transpose,-24,24,0),
        plannedSeconds: Math.max(0, Math.min(3600, Math.round(Number(i?.plannedSeconds ?? 0)) || 0)),
        // The song's own structure: sections, each a scene held for a number of bars.
        sections: (Array.isArray(i?.sections) ? i.sections : []).map(normalizeSection),
        tracks: (Array.isArray(i?.tracks) ? i.tracks : []).map((t) => ({
          trackId: String(t?.trackId ?? ''), name: String(t?.name ?? ''), partId: String(t?.partId ?? ''),
          kind: ['chords', 'drums'].includes(t?.kind) ? t.kind : 'notes',
          follow: ['nearest', 'root'].includes(t?.follow) ? t.follow : 'off', silent: t?.silent === true, byHand: t?.byHand === true,
        })),
        sectionsLoop: i?.sectionsLoop === true,
      })),
      currentIndex: Number(setlist.currentIndex ?? -1),
      // The stage's clocks, wall-clock ms: when the set began, and when the song on stage did.
      startedAtMs: Math.max(0, Number(setlist.startedAtMs ?? 0) || 0),
      songStartedAtMs: Math.max(0, Number(setlist.songStartedAtMs ?? 0) || 0),
      transpose: clampNumber(setlist.transpose,-24,24,0),
      preloadAhead: Math.max(0, Math.min(2, Number(setlist.preloadAhead ?? 1))),
      loadingIndex: Number(setlist.loadingIndex ?? -1),
      preloads: (Array.isArray(setlist.preloads) ? setlist.preloads : []).map((preload) => ({
        recordId: String(preload?.recordId ?? ''),
        name: String(preload?.name ?? ''),
        state: String(preload?.state ?? 'loading'),
        total: Math.max(0, Number(preload?.total ?? 0)),
        ready: Math.max(0, Number(preload?.ready ?? 0)),
        failed: Math.max(0, Number(preload?.failed ?? 0)),
        error: String(preload?.error ?? ''),
      })),
    },
    // A song on its way to a file: phase '' | waiting | recording | ringing | saved.
    songExport: {
      phase: String(p.songExport?.phase ?? ''), songId: String(p.songExport?.songId ?? ''), name: String(p.songExport?.name ?? ''),
      file: String(p.songExport?.file ?? ''), dropouts: Number(p.songExport?.dropouts ?? 0),
    },
    arrangement: {
      // What plays: the current song's sections (songId), or the show-wide list ('').
      rehearsalLoopId:String(arrangement.rehearsalLoopId ?? ''),
      items: (Array.isArray(arrangement.items) ? arrangement.items : []).map(normalizeSection),
      songId: String(arrangement.songId ?? ''),
      cursor: Number(arrangement.cursor ?? 0),
      cursorSongId: String(arrangement.cursorSongId ?? ''),
      loop: arrangement.loop === true,
      playing: arrangement.playing === true,
      currentIndex: Number(arrangement.currentIndex ?? -1),
      queuedIndex: Number(arrangement.queuedIndex ?? -1),
      ending: arrangement.ending === true,
      staying: arrangement.staying === true,
      progress: Math.max(0, Math.min(1, Number(arrangement.progress ?? 0))),
      bar: Math.max(0, Number(arrangement.bar ?? 0)),
    },
    capture: {
      armed: capture.armed === true,
      clipId: String(capture.clipId ?? ''),
      laneId: String(capture.laneId ?? ''),
      historySeconds: Number(capture.historySeconds ?? 0),
      historyEvents: Number(capture.historyEvents ?? 0),
      historyHasNotes: capture.historyHasNotes === true,
      historyCapacitySeconds: Number(capture.historyCapacitySeconds ?? 120),
      lastPatternId: String(capture.lastPatternId ?? ''),
      lastClipId: String(capture.lastClipId ?? ''),
      lastNoteCount: Number(capture.lastNoteCount ?? 0),
      lastStepCount: Number(capture.lastStepCount ?? 0),
      lastSeconds: Number(capture.lastSeconds ?? 0),
      lastTrimmed: capture.lastTrimmed === true,
    },
    looper: {
      recording: looper.recording === true,
      overdubbing: looper.overdubbing === true,
      targetClipId: String(looper.targetClipId ?? ''),
      elapsedSeconds: Number(looper.elapsedSeconds ?? 0),
      maxLengthBeats: Number(looper.maxLengthBeats ?? 128),
    },
    gestures: {
      recording: gestures.recording === true,
      mode: ['new', 'overdub', 'replace'].includes(String(gestures.mode))
        ? String(gestures.mode) : 'new',
      targetClipId: String(gestures.targetClipId ?? ''),
      pointCount: Number(gestures.pointCount ?? 0),
      targetCount: Number(gestures.targetCount ?? 0),
      elapsedSeconds: Number(gestures.elapsedSeconds ?? 0),
      truncated: gestures.truncated === true,
      maxPoints: Number(gestures.maxPoints ?? 8192),
      lastClipId: String(gestures.lastClipId ?? ''),
    },
    performanceTakes: (Array.isArray(p.performanceTakes) ? p.performanceTakes : []).map((take) => ({
      rehearsal:take?.rehearsal===true, takeId: String(take?.takeId ?? ''),
      name: String(take?.name ?? ''),
      createdAt: String(take?.createdAt ?? ''),
      durationSeconds: Math.max(0, Number(take?.durationSeconds ?? 0)),
      midiEventCount: Math.max(0, Number(take?.midiEventCount ?? 0)),
      actionCount: Math.max(0, Number(take?.actionCount ?? 0)),
      truncated: take?.truncated === true,
    })),
    performanceRecorder: {
      recording: performanceRecorder.recording === true,
      name: String(performanceRecorder.name ?? ''),
      elapsedSeconds: Math.max(0, Number(performanceRecorder.elapsedSeconds ?? 0)),
      midiEventCount: Math.max(0, Number(performanceRecorder.midiEventCount ?? 0)),
      actionCount: Math.max(0, Number(performanceRecorder.actionCount ?? 0)),
      truncated: performanceRecorder.truncated === true,
    },
    performanceReplay: {
      state: ['idle', 'restoring', 'playing'].includes(String(performanceReplay.state))
        ? String(performanceReplay.state) : 'idle',
      takeId: String(performanceReplay.takeId ?? ''),
      name: String(performanceReplay.name ?? ''),
      progress: Math.max(0, Math.min(1, Number(performanceReplay.progress ?? 0))),
      degraded: performanceReplay.degraded === true,
    },
    scales: (Array.isArray(p.scales) ? p.scales : []).map(String),
  };
}

/** A deterministic signed nudge in -1..+1, mirroring sceneNudge in
    CE/src/Performance/PatternModel.cpp. Seeded from the scene, the label and the name, so asking
    for "B at 40%" twice gives the same scene — which is what makes a variation rehearsable. */
function sceneNudge(sceneId, label, key, salt) {
  const hash = (text) => {
    let value = 0x811c9dc5;
    for (const character of String(text)) {
      value ^= character.charCodeAt(0);
      value = Math.imul(value, 0x01000193) >>> 0;
    }
    return value || 1;
  };
  let mixed = (hash(sceneId) ^ (label.charCodeAt(0) << 24) ^ salt ^ hash(key)) >>> 0;
  mixed ^= mixed >>> 16; mixed = Math.imul(mixed, 0x7feb352d) >>> 0;
  mixed ^= mixed >>> 15; mixed = Math.imul(mixed, 0x846ca68b) >>> 0;
  mixed = (mixed ^ (mixed >>> 16)) >>> 0;
  return 2 * ((mixed & 0x00ffffff) / 0x01000000) - 1;
}

/** A B / C / D version of a whole SCENE, mirroring makeSceneVariation in
    CE/src/Performance/PatternModel.cpp, which is the authority.

    A scene is heterogeneous — clips, mixer levels, macro values, plug-in parameters — so "forty
    per cent different" means something different per kind:

      - clips get the matching variation of their pattern, reusing one that already exists in
        that pattern's variation group rather than minting a rival;
      - continuous values (volume, pan, macros) are nudged deterministically;
      - **booleans are not touched at all** — there is no such thing as forty per cent muted,
        and flipping one would be the program overruling a decision somebody made;
      - plug-in parameters move only where `isContinuous` says they have a midpoint, and
        anything it cannot classify is held, because holding is never wrong.

    Mutates `patterns` and `clips` by appending what it had to mint, as the native side does, and
    leaves the source scene alone: nothing is taken from a set that is playing. */
export function makeSceneVariation(source, label, amount, patterns, clips,
                                   isContinuous = null, mintId = null) {
  const normalizedLabel = ['B', 'C', 'D'].includes(label) ? label : 'B';
  const intensity = Math.max(0, Math.min(1, Number(amount ?? 0.55)));
  const id = mintId ?? ((prefix) => nextMockId(prefix));

  const out = JSON.parse(JSON.stringify(source));
  out.sceneId = id(`mock-scene-variation-${source.sceneId}-${normalizedLabel}`);
  out.name = `${source.name} ${normalizedLabel}`;
  out.variationGroupId = source.variationGroupId || source.sceneId;
  out.variationLabel = normalizedLabel;
  out.variationSourceSceneId = source.variationSourceSceneId || source.sceneId;
  out.variationAmount = intensity;
  out.clipIds = [];

  for (const clipId of source.clipIds ?? []) {
    const sourceClip = clips.find((c) => c.clipId === clipId);
    // A scene can name a clip that has since been removed; the variation is of what it launches
    // NOW. A clip with no pattern is launchable and plays nothing, so it comes across as it is.
    if (!sourceClip) continue;
    const sourcePattern = patterns.find((p) => p.patternId === sourceClip.patternId);
    if (!sourcePattern) { out.clipIds.push(clipId); continue; }

    const groupId = sourcePattern.variationGroupId || sourcePattern.patternId;
    let variation = patterns.find((p) => p.variationGroupId === groupId
                                         && p.variationLabel === normalizedLabel);
    if (!variation) {
      variation = makePatternVariation(sourcePattern, normalizedLabel, intensity,
        id(`mock-variation-${sourcePattern.patternId}-${normalizedLabel}`));
      variation.variationGroupId = groupId;
      variation.variationSourcePatternId = sourcePattern.patternId;
      patterns.push(variation);
    }

    const madeClip = {
      ...JSON.parse(JSON.stringify(sourceClip)),
      clipId: id(`mock-clip-variation-${sourceClip.clipId}-${normalizedLabel}`),
      name: `${sourceClip.name} ${normalizedLabel}`,
      patternId: variation.patternId,
      // A follow names a clip in the SOURCE scene; carrying it over would make the variation
      // hand off into the section it is a variation of, which is never what was meant.
      followClipId: '', followAction: 'none', followAfterLoops: 0,
      // A freeze is a rendering of the source clip's output, so it does not describe this one.
      frozenMidi: false, frozenFromClipId: '', frozenNoteCount: 0,
      active: false, pending: false, phase: 0,
    };
    out.clipIds.push(madeClip.clipId);
    clips.push(madeClip);
  }

  for (const slot of out.slots ?? []) {
    if (slot.applyVolume)
      slot.volume = Math.max(0, Math.min(2, slot.volume + 0.5 * intensity
        * sceneNudge(source.sceneId, normalizedLabel, `${slot.partId}/vol`, 0x51ed270b)));
    if (slot.applyPan)
      slot.pan = Math.max(-1, Math.min(1, slot.pan + 0.35 * intensity
        * sceneNudge(source.sceneId, normalizedLabel, `${slot.partId}/pan`, 0x2545f491)));
    // slot.mute and slot.enabled are deliberately untouched.
  }

  for (const macro of out.macros ?? [])
    macro.value = Math.max(0, Math.min(1, macro.value + 0.4 * intensity
      * sceneNudge(source.sceneId, normalizedLabel, macro.macroId, 0x9e3779b9)));

  for (const parameter of out.parameters ?? []) {
    if (!isContinuous || !isContinuous(parameter.targetId, parameter.parameterId)) continue;
    parameter.value = Math.max(0, Math.min(1, parameter.value + 0.4 * intensity
      * sceneNudge(source.sceneId, normalizedLabel,
                   `${parameter.targetId}/${parameter.parameterId}`, 0x85ebca6b)));
  }

  return out;
}

const variationPatternSeed = (pattern) => {
  if (Number(pattern?.seed) > 0) return Number(pattern.seed) >>> 0;
  let hash = 0x811c9dc5;
  for (const character of String(pattern?.patternId ?? 'pattern')) {
    hash ^= character.charCodeAt(0);
    hash = Math.imul(hash, 0x01000193) >>> 0;
  }
  return hash || 1;
};

const variationRandom = (seed, laneIndex, stepIndex, salt) =>
  deterministicRandomUnit((seed ^ Math.imul(laneIndex + 1, 0x85ebca6b)) >>> 0,
    stepIndex + 1, salt);

const isNoteVariationLane = (type) => ['note', 'chord', 'drum'].includes(type);

/** Builds one browser-preview B/C/D variation with the same musical contract as native:
    B changes feel, C thins/revoices, and D adds an ending fill. Generated lanes receive
    independent ids and lock lanes are remapped to their generated visible lanes. */
export function makePatternVariation(sourcePattern, requestedLabel, requestedAmount = 0.55,
  requestedPatternId = '') {
  const source = sourcePattern && typeof sourcePattern === 'object' ? sourcePattern : {};
  const label = ['B', 'C', 'D'].includes(String(requestedLabel)) ? String(requestedLabel) : 'B';
  const amount = Math.max(0, Math.min(1, Number(requestedAmount) || 0));
  const sourceId = String(source.variationSourcePatternId || source.patternId || 'pattern');
  const groupId = String(source.variationGroupId || source.patternId || sourceId);
  const patternId = String(requestedPatternId
    || nextMockId(`variation-${sourceId}-${label}`));
  const seed = variationPatternSeed(source);
  const oldToNewLaneId = new Map();

  const lanes = (Array.isArray(source.lanes) ? source.lanes : []).map((sourceLane, laneIndex) => {
    const lane = {
      ...sourceLane,
      laneId: `${patternId}-lane-${laneIndex + 1}`,
      steps: (Array.isArray(sourceLane.steps) ? sourceLane.steps : []).map(normalizeStep),
    };
    oldToNewLaneId.set(String(sourceLane.laneId ?? ''), lane.laneId);
    if (lane.lockSourceLaneId) return lane;

    if (label === 'B') {
      lane.steps.forEach((step, stepIndex) => {
        if (!step.active) return;
        const random = variationRandom(seed, laneIndex, stepIndex, 0x42b1d5a7);
        if (isNoteVariationLane(lane.type)) {
          step.velocity = Math.max(1, Math.min(127,
            step.velocity + Math.round((random - 0.42) * 28 * amount)));
          step.gate = Math.max(0.05, Math.min(4,
            step.gate + (random - 0.5) * 0.22 * amount));
          step.microtiming = Math.max(-0.5, Math.min(0.5,
            step.microtiming + (stepIndex % 2 ? 0.045 : -0.018) * amount));
        } else {
          step.value = Math.max(0, Math.min(1, step.value + (random - 0.5) * 0.24 * amount));
        }
      });
    }

    if (label === 'C') {
      const firstActive = lane.steps.findIndex((step) => step.active);
      lane.steps.forEach((step, stepIndex) => {
        if (!step.active) return;
        if (variationRandom(seed, laneIndex, stepIndex, 0xc2b2ae35) < 0.18 + amount * 0.42) {
          step.active = false;
          step.tie = false;
          return;
        }
        if (isNoteVariationLane(lane.type)
          && variationRandom(seed, laneIndex, stepIndex, 0x27d4eb2f) < amount * 0.24) {
          const octave = variationRandom(seed, laneIndex, stepIndex, 0x165667b1) < 0.5 ? -12 : 12;
          step.note = Math.max(0, Math.min(127, step.note + octave));
          step.chordNotes = step.chordNotes.map((note) => Math.max(0, Math.min(127, note + octave)));
        }
      });
      if (firstActive >= 0 && !lane.steps.some((step) => step.active))
        lane.steps[firstActive].active = true;
    }

    if (label === 'D') {
      const fillStart = Math.max(0, Math.floor(lane.steps.length * 3 / 4));
      if (!isNoteVariationLane(lane.type)) {
        lane.steps.forEach((step, stepIndex) => {
          if (step.active && stepIndex >= fillStart) {
            const progress = (stepIndex - fillStart + 1) / Math.max(1, lane.steps.length - fillStart);
            step.value = Math.max(0, Math.min(1, step.value + progress * amount * 0.18));
          }
        });
      } else {
        const lastActive = lane.steps.findLastIndex((step) => step.active);
        const stride = amount < 0.34 ? 4 : (amount < 0.67 ? 2 : 1);
        if (lastActive >= 0) {
          for (let stepIndex = fillStart; stepIndex < lane.steps.length; stepIndex += 1) {
            const step = lane.steps[stepIndex];
            if (!step.active && (stepIndex - fillStart) % stride === stride - 1) {
              let templateIndex = stepIndex - 1;
              while (templateIndex >= 0 && !lane.steps[templateIndex].active) templateIndex -= 1;
              const template = lane.steps[templateIndex >= 0 ? templateIndex : lastActive];
              lane.steps[stepIndex] = {
                ...template,
                chordNotes: [...template.chordNotes],
                active: true, tie: false,
                probability: Math.max(template.probability, 85),
                ratchets: amount > 0.8 ? 3 : 2,
              };
            } else if (step.active && stepIndex > fillStart
              && variationRandom(seed, laneIndex, stepIndex, 0xd3a2646c) < amount * 0.55) {
              step.ratchets = Math.max(step.ratchets, amount > 0.8 ? 3 : 2);
            }
          }
        }
      }
    }
    return lane;
  });

  for (const lane of lanes) {
    if (!lane.lockSourceLaneId) continue;
    const sourceLaneId = oldToNewLaneId.get(String(lane.lockSourceLaneId));
    lane.lockSourceLaneId = sourceLaneId ?? '';
    const triggerLane = lanes.find((candidate) => candidate.laneId === sourceLaneId);
    if (!triggerLane) continue;
    lane.steps.forEach((lock, stepIndex) => {
      const trigger = triggerLane.steps[stepIndex];
      lock.active = lock.active && trigger?.active === true;
      if (lock.active) {
        lock.microtiming = trigger.microtiming;
        lock.probability = trigger.probability;
        lock.every = trigger.every;
        lock.offset = trigger.offset;
      }
    });
  }

  return {
    ...source,
    patternId,
    name: `${String(source.name || 'Pattern')} ${label}`,
    seed: seed || 1,
    variationGroupId: groupId,
    variationLabel: label,
    variationSourcePatternId: sourceId,
    variationAmount: amount,
    lanes,
  };
}

const normalizeEffectSlot = (e) => ({
  effectId: String(e?.effectId ?? ''),
  pluginCeId: String(e?.pluginCeId ?? ''),
  pluginName: String(e?.pluginName ?? ''),
  pluginVendor: String(e?.pluginVendor ?? ''),
  builtIn: e?.builtIn === true,
  failSilent: e?.failSilent === true,
  mix: Math.max(0, Math.min(1, Number(e?.mix ?? 1))),
  bypassed: e?.bypassed === true,
  hasProcessor: e?.hasProcessor === true,
  unresolved: e?.unresolved === true,
});

/** Shapes whatever arrived into the exact structure the view renders — absent fields become
 *  defaults rather than undefined holes. */
// --- the rack canvas ----------------------------------------------------------------------------

// Signal flow as geometry. Pure on purpose: the picture is a second view of the graph the
// document already holds, so the arithmetic that places it belongs where it can be tested
// without a browser, and the component only draws what comes back.
//
// Columns are depth from a source: parts are sources, a bus sits one past the furthest thing
// feeding it, and the master sits past everything. That is why two instruments joining a bus
// line up, and why a sub-bus lands between its bus and the master instead of beside it.
export const CANVAS_NODE_W = 176;
export const CANVAS_NODE_H = 54;
const CANVAS_GAP_X = 64;
const CANVAS_GAP_Y = 14;
const CANVAS_PAD = 12;
const CANVAS_BAND_GAP = 26;
const CANVAS_LANE_H = 7;
export const CANVAS_EFFECT_H = 32;     // one effect under its box, with the gap above it

// --- plug-in tiles ------------------------------------------------------------------------------

// Most plug-ins ship no artwork, so a tile is DERIVED from the one thing that is stable about
// a plug-in: the catalogue's class identity. Same ceId, same tile, on every machine and after
// every rescan — which is what makes it usable as recognition rather than decoration.
//
// Colour alone would fail anyone who cannot separate two hues, so the hash also picks a
// pattern. Two channels, one hash, no images.
//
// The ones that DO ship artwork get it instead: VST3 defines Contents/Resources/Snapshots and
// the scan reads that folder, so those classes arrive with a snapshotUrl. The generated tile
// stays as the fallback for everything else and for an image that fails to load.
export const TILE_PATTERNS = ['plain', 'stripe', 'dots', 'corner'];

function tileHash(text) {
  // FNV-1a, 32-bit. Chosen over anything cleverer because it has to give the same answer in
  // this file for ever: a tile that changes when the hash changes is a tile nobody learns.
  let hash = 0x811c9dc5;
  for (let i = 0; i < text.length; i += 1) {
    hash ^= text.charCodeAt(i);
    hash = Math.imul(hash, 0x01000193) >>> 0;
  }
  return hash >>> 0;
}

/** Two letters that stand for a plug-in: initials of its first two words, or the first two
    letters of a single-word name. Falls back to the vendor, then to a dash — never empty, so
    a tile never renders as a blank square. */
export function pluginInitials(name, vendor = '') {
  const words = String(name ?? '').trim().split(/[\s\-_/]+/).filter(Boolean)
    // "The", "A" and a bare number tell you nothing; the next word does.
    .filter((word) => !/^(the|a|an|vst|vsti)$/i.test(word));
  if (words.length >= 2) return (words[0][0] + words[1][0]).toUpperCase();
  if (words.length === 1) return words[0].slice(0, 2).toUpperCase();
  const fallback = String(vendor ?? '').trim();
  return fallback ? fallback.slice(0, 2).toUpperCase() : '–';
}

/** ceId -> artwork URL, for the catalogue classes that shipped a snapshot.

    Derived once and read by the tile itself rather than passed in, because the places that
    draw a tile mostly do not have the catalogue record: a rack part and a canvas node know
    their ceId and their name and nothing else. Threading a URL through each of those call
    sites would mean every one somebody forgot silently falls back to a generated tile, which
    is the failure you cannot see. */
/** The classes showing a picture the user chose. Read by the browser rows to offer "use its
    own picture again" only where there is something to go back to. */
export const customArtworkIds = derived(hostState, ($state) => {
  const ids = new Set();
  for (const list of [$state?.instruments, $state?.effectClasses])
    for (const record of Array.isArray(list) ? list : [])
      if (record?.artworkSource === 'custom') ids.add(record.ceId);
  return ids;
});

export const pluginSnapshots = derived(hostState, ($state) => {
  const byCeId = {};
  for (const list of [$state?.instruments, $state?.effectClasses])
    for (const record of Array.isArray(list) ? list : [])
      if (record?.ceId && record?.snapshotUrl)
        byCeId[record.ceId] = record.snapshotUrl;
  return byCeId;
});

/** The tile for a plug-in class: a hue, a pattern and its initials, all derived from ceId. */
export function pluginTile(ceId, name = '', vendor = '') {
  const key = String(ceId || name || vendor || '');
  const hash = tileHash(key);
  // 360 degrees in 24 steps: far enough apart to tell two neighbours in a list apart, and
  // quantised so the palette reads as a set rather than as noise.
  const hue = (hash % 24) * 15;
  return {
    hue,
    pattern: TILE_PATTERNS[(hash >>> 5) % TILE_PATTERNS.length],
    initials: pluginInitials(name, vendor),
    // Fixed saturation and lightness, so every tile carries the same weight on a dark panel
    // and the ink on top is legible whatever the hue turns out to be.
    background: `hsl(${hue} 42% 30%)`,
    edge: `hsl(${hue} 46% 46%)`,
    ink: `hsl(${hue} 60% 88%)`,
  };
}

// Which destinations a bus may actually take. The model refuses a routing that would close a
// loop, and a UI that offers one anyway is just a refusal waiting to happen — so the same rule
// lives here, in front of the drop targets AND the mixer's dropdowns.
/** Would sourcing `partId` from `sourcePartId` close a loop — itself, or a part that already
    takes its MIDI, however indirectly, from it? Mirrors Performance::midiRoutingWouldLoop, so
    the picker can refuse the option before the native side has to. */
export function midiSourceWouldLoop(rack, partId, sourcePartId) {
  if (!partId || !sourcePartId) return false;              // the keyboard ends every chain
  if (partId === sourcePartId) return true;
  const byId = new Map((rack?.parts ?? []).map((p) => [p.partId, p]));
  let at = sourcePartId;
  for (let hops = 0; hops <= byId.size; hops += 1) {
    const part = byId.get(at);
    if (!part) return false;
    if (part.midiSourcePartId === partId) return true;
    at = part.midiSourcePartId ?? '';
    if (!at) return false;
  }
  return true;
}

export function busDestinationWouldLoop(rack, busId, destinationBusId) {
  if (!busId || !destinationBusId) return false;          // the master ends every chain
  if (busId === destinationBusId) return true;
  const buses = Array.isArray(rack?.buses) ? rack.buses : [];
  const byId = new Map(buses.map((b) => [b.busId, b]));
  const seen = new Set();
  let at = destinationBusId;
  while (at && !seen.has(at)) {
    if (at === busId) return true;
    seen.add(at);
    at = byId.get(at)?.destinationBusId ?? '';
  }
  return false;
}

// What a thing being dragged may be dropped onto. Legal targets light up and illegal ones do
// not accept the drop at all, so the canvas can never be drawn into a shape the engine would
// refuse — the whole reason the picture is constrained rather than a free patchbay.
// --- dragging a row to reorder a chain -----------------------------------------------------

/** The index a chain command should be given when the row at `fromIndex` is dropped against
    the row at `overIndex`, on its lower half (`dropAfter`) or its upper half.

    Both the service and the mock take "move to this position in the list AFTER the row has
    been lifted out", which is the same semantics as Array#splice — and
    it is exactly one off from what the pointer is saying whenever the row is travelling
    DOWNWARDS, because lifting it out shifts everything below it up by one. Getting that
    wrong lands the row one place short of where it was dropped, every time, in one direction
    only: the kind of bug that survives a demo and a screenshot.

    Returns -1 when the drop would change nothing, so the caller can send no command at all
    rather than a no-op that still costs a state push and a save. */
export function reorderIndexForDrop(fromIndex, overIndex, dropAfter) {
  const from = Number(fromIndex);
  const over = Number(overIndex);
  if (!Number.isInteger(from) || !Number.isInteger(over) || from < 0 || over < 0) return -1;

  let target = dropAfter ? over + 1 : over;
  if (from < target) target -= 1;
  return target === from ? -1 : target;
}

export function canvasDropTargets(rack, drag) {
  const buses = Array.isArray(rack?.buses) ? rack.buses : [];
  const parts = Array.isArray(rack?.parts) ? rack.parts : [];
  if (!drag?.kind) return [];

  // An instrument from the browser lands on a part: that part loads it. Dropping it where you
  // want it is the fix for a Load button that silently targeted whatever was focused.
  if (drag.kind === 'instrument') return parts.map((part) => part.partId);

  // An effect lands on anything that HAS a chain, which is everything with a box on the
  // canvas: a part's inserts, a bus's, a return's, and the master. The service takes exactly
  // these four as a chain id, so the drawing offers exactly these four.
  if (drag.kind === 'effect')
    return [
      ...parts.map((part) => part.partId),
      ...buses.map((bus) => bus.busId),
      ...(Array.isArray(rack?.returns) ? rack.returns : []).map((ret) => ret.returnId),
      '@master',
    ];

  // A part goes to one destination: a bus, or the master. Its current one is not offered
  // again — a drop that changes nothing reads as a drop that failed.
  if (drag.kind === 'part') {
    const part = parts.find((p) => p.partId === drag.id);
    if (!part) return [];
    return [...buses.map((b) => b.busId), '@master']
      .filter((id) => id !== (part.destinationBusId || '@master'));
  }

  if (drag.kind === 'bus') {
    const bus = buses.find((b) => b.busId === drag.id);
    if (!bus) return [];
    return [...buses.map((b) => b.busId), '@master']
      .filter((id) => id !== (bus.destinationBusId || '@master'))
      .filter((id) => id !== drag.id)
      .filter((id) => id === '@master' || !busDestinationWouldLoop(rack, drag.id, id));
  }
  return [];
}

export function rackCanvasLayout(rack) {
  const parts = Array.isArray(rack?.parts) ? rack.parts : [];
  const buses = Array.isArray(rack?.buses) ? rack.buses : [];
  const returns = Array.isArray(rack?.returns) ? rack.returns : [];
  const busById = new Map(buses.map((b) => [b.busId, b]));

  // Depth of a bus = one past the deepest thing that feeds it. The `seen` set is not
  // decoration: the model refuses routing cycles, but a hand-edited manifest can still carry
  // one, and a picture must not hang trying to draw it.
  const busDepth = new Map();
  const depthOfBus = (busId, seen = new Set()) => {
    if (busDepth.has(busId)) return busDepth.get(busId);
    if (seen.has(busId)) return 1;
    seen.add(busId);
    let deepest = 0;
    for (const part of parts) if (part.destinationBusId === busId) deepest = Math.max(deepest, 1);
    for (const other of buses)
      if (other.destinationBusId === busId && other.busId !== busId)
        deepest = Math.max(deepest, depthOfBus(other.busId, seen) + 1);
    const depth = Math.max(1, deepest);
    busDepth.set(busId, depth);
    return depth;
  };
  for (const bus of buses) depthOfBus(bus.busId);

  let masterColumn = 1;
  for (const depth of busDepth.values()) masterColumn = Math.max(masterColumn, depth + 1);

  const columnOf = (node) => (node.kind === 'part' ? 0
                              : node.kind === 'master' ? masterColumn
                              : node.kind === 'return' ? Math.max(1, masterColumn - 1)
                              : busDepth.get(node.id) ?? 1);
  const columnX = (column) => CANVAS_PAD + column * (CANVAS_NODE_W + CANVAS_GAP_X);

  const effectCount = (chain) => (Array.isArray(chain) ? chain.length : 0);
  const effectList = (chain) => (Array.isArray(chain) ? chain : []);
  // A box is as tall as itself and the effects drawn under it.
  const tall = (node) => CANVAS_NODE_H + node.effects.length * CANVAS_EFFECT_H;
  const nodes = [
    ...parts.map((part) => ({
      id: part.partId,
      kind: 'part',
      ceId: part.pluginCeId,
      hasInstrument: part.hasInstrument === true,
      title: part.pluginName || (part.hardware ? 'External' : 'Empty part'),
      // An unresolved part HAS an instrument named in the manifest — the machine just cannot
      // find it. Saying "no instrument" there would send you looking for the wrong problem.
      subtitle: part.unresolved ? 'missing'
                : part.pluginVendor || (part.hasInstrument ? '' : 'no instrument'),
      midi: effectCount(part.midiChain),
      effects: effectList(part.effects),
      unresolved: part.unresolved === true,
      muted: part.mute === true || part.enabled === false,
      focused: part.partId === rack?.focusedPartId,
    })),
    ...buses.map((bus) => ({
      id: bus.busId, kind: 'bus', title: bus.name || 'Bus', subtitle: 'group',
      midi: 0, effects: effectList(bus.effects), unresolved: false, muted: false, focused: false,
    })),
    ...returns.map((ret) => ({
      id: ret.returnId, kind: 'return', title: ret.name || 'Return', subtitle: 'send return',
      midi: 0, effects: effectList(ret.effects), unresolved: false, muted: false, focused: false,
    })),
    { id: '@master', kind: 'master', title: 'Master', subtitle: 'output 1/2',
      midi: 0, effects: effectList(rack?.masterEffects), unresolved: false, muted: false,
      focused: false },
  ];

  // A box the user placed by hand keeps the place they put it; everything else is laid out.
  // Mixing the two on purpose: auto-layout stays useful for the boxes you never touched, and
  // a partly-arranged canvas is the normal state rather than an unsupported one.
  const placed = new Map((Array.isArray(rack?.canvasPositions) ? rack.canvasPositions : [])
    .filter((c) => c && c.nodeId)
    .map((c) => [c.nodeId, { x: Number(c.x) || 0, y: Number(c.y) || 0 }]));

  // Returns sit in a band of their own under the main flow: they take a COPY of a part rather
  // than carrying it, and drawing them in line would say the signal goes through them.
  const columnBottom = new Map();
  for (const node of nodes) {
    if (node.kind === 'return') continue;
    const column = columnOf(node);
    const y = columnBottom.get(column) ?? CANVAS_PAD;
    columnBottom.set(column, y + tall(node) + CANVAS_GAP_Y);
    node.column = column;
    // The COLUMN stays computed even for a placed node. It is what decides a wire's shape and
    // whether a run counts as skipping — those are facts about the signal, not about where
    // the box was dragged, and taking them from a hand position would redraw the cabling
    // every time somebody nudged a box.
    const hand = placed.get(node.id);
    node.placed = hand !== undefined;
    node.x = hand ? hand.x : columnX(column);
    node.y = hand ? hand.y : y;
  }
  const mainBottom = Math.max(...columnBottom.values());

  const nodeById = new Map(nodes.map((n) => [n.id, n]));

  // A wire that skips a column would otherwise be drawn straight THROUGH whatever sits in the
  // column it skips, which reads as "the signal goes in there" — the one thing the picture
  // exists to answer, answered wrongly. Long runs drop into a channel under the nodes, one
  // lane each, the way a schematic routes around a part rather than over it.
  const channelOf = new Map();
  const longRun = (from, to) => from.kind !== 'return' && to.column - from.column > 1;
  const laneY = (key) => mainBottom + 6 + (channelOf.get(key) ?? 0) * CANVAS_LANE_H;
  const path = (from, to, key) => {
    const x1 = from.x + CANVAS_NODE_W;
    const y1 = from.y + CANVAS_NODE_H / 2;
    const x2 = to.x;
    const y2 = to.y + CANVAS_NODE_H / 2;
    if (longRun(from, to)) {
      const out = x1 + CANVAS_GAP_X / 2;
      const back = x2 - CANVAS_GAP_X / 2;
      const lane = laneY(key);
      return `M ${x1} ${y1} H ${out} V ${lane} H ${back} V ${y2} H ${x2}`;
    }
    // Horizontal out, vertical across, horizontal in — the shape the eye follows without
    // having to trace a curve, and the one a rack's cabling actually looks like.
    const mid = x2 > x1 ? x1 + (x2 - x1) / 2 : x1 + CANVAS_GAP_X / 2;
    return `M ${x1} ${y1} H ${mid} V ${y2} H ${x2}`;
  };

  // Two passes, because a wire's shape depends on how many long runs there are: collect what
  // connects to what, give every long run its own lane, then draw.
  const links = [];
  const destinationFor = (busId) => (busId && busById.has(busId) ? busId : '@master');
  for (const part of parts) {
    const to = destinationFor(part.destinationBusId);
    if (nodeById.has(part.partId) && nodeById.has(to))
      links.push({ from: part.partId, to, kind: 'audio' });
    for (const send of Array.isArray(part.sends) ? part.sends : [])
      if (nodeById.has(send.returnId) && send.level > 0)
        links.push({ from: part.partId, to: send.returnId, kind: 'send' });
  }
  for (const bus of buses) {
    const to = destinationFor(bus.destinationBusId === bus.busId ? '' : bus.destinationBusId);
    if (nodeById.has(bus.busId) && nodeById.has(to) && to !== bus.busId)
      links.push({ from: bus.busId, to, kind: 'audio' });
  }
  for (const ret of returns)
    if (nodeById.has(ret.returnId)) links.push({ from: ret.returnId, to: '@master', kind: 'send' });

  // Returns have no column yet — they are placed under the channel band, so a lane can never
  // be drawn across one.
  for (const ret of returns) {
    const node = nodeById.get(ret.returnId);
    node.column = columnOf(node);
  }

  let lanes = 0;
  for (const link of links) {
    const from = nodeById.get(link.from);
    const to = nodeById.get(link.to);
    if (from.kind !== 'return' && to.column - from.column > 1) {
      channelOf.set(link.from + '>' + link.to, lanes);
      lanes += 1;
    }
  }

  const channelBottom = mainBottom + (lanes > 0 ? 6 + lanes * CANVAS_LANE_H : 0);
  let returnY = channelBottom + CANVAS_BAND_GAP;
  returns.forEach((ret) => {
    const node = nodeById.get(ret.returnId);
    const hand = placed.get(node.id);
    node.placed = hand !== undefined;
    node.x = hand ? hand.x : columnX(node.column);
    node.y = hand ? hand.y : returnY;
    returnY += tall(node) + CANVAS_GAP_Y;
  });

  const wires = links.map((link) => ({
    ...link,
    d: path(nodeById.get(link.from), nodeById.get(link.to), link.from + '>' + link.to),
  }));

  // Where a part added right now would land: the instrument column, under the last
  // part. Returned by the layout rather than worked out in the view, because the row height,
  // the padding and the column position are all this function's business and a second copy of
  // them drifts the first time one changes.
  const newPartSlot = {
    x: columnX(0),
    y: columnBottom.get(0) ?? CANVAS_PAD,
  };

  const width = Math.max(...nodes.map((n) => n.x + CANVAS_NODE_W), 0) + CANVAS_PAD;
  // The empty slot counts towards the height even when nothing is being dragged. It reads as
  // room for another instrument, which is what it is — and more importantly the canvas then
  // does not grow the moment a drag starts, which would slide the target out from under the
  // pointer that was aiming at it.
  const height = Math.max(...nodes.map((n) => n.y + tall(n)),
                          newPartSlot.y + CANVAS_NODE_H, channelBottom, 0) + CANVAS_PAD;
  return { nodes, wires, width, height, newPartSlot };
}

/** One catalogue class as the browser reads it. `snapshotUrl` is a route the native side
    serves, never a filesystem path — the WebView is handed a token and can fetch nothing the
    catalogue did not publish (PluginCatalog.h documents why). Empty for the majority of
    plug-ins, which ship no artwork at all. */
function normalizePluginClass(i) {
  return {
    ceId: String(i?.ceId ?? ''),
    name: String(i?.name ?? ''),
    vendor: String(i?.vendor ?? ''),
    version: String(i?.version ?? ''),
    snapshotUrl: String(i?.snapshotUrl ?? ''),
    // Which picture is showing: "custom" (one the user chose), "vendor" (shipped with the
    // plug-in), "capture" (its editor, photographed) or empty for the generated tile.
    artworkSource: String(i?.artworkSource ?? ''),
    // What the plug-in says it is ("Fx|Reverb"), and whether HoSTage made it itself.
    category: String(i?.category ?? ''),
    builtIn: i?.builtIn === true,
  };
}

// One entry per ceId. The page keys its plug-in lists on the ceId, and Svelte stops updating
// the whole page on a repeated key (each_key_duplicate), so a host that lists one plug-in twice
// (the same bundle reached through two scan folders) must not reach the lists as it is.
function pluginClassList(list) {
  const seen = new Set();
  const out = [];
  for (const entry of Array.isArray(list) ? list : []) {
    const record = normalizePluginClass(entry);
    if (seen.has(record.ceId)) continue;
    seen.add(record.ceId);
    out.push(record);
  }
  return out;
}

/** A hardware part's handshake setting (SysexHandshake.h): 'auto', 'none', a preset id, or
 *  'custom' with its own patterns. */
export function normalizeHandshakeSetting(value) {
  const v = value && typeof value === 'object' ? value : {};
  const list = (items) => (Array.isArray(items) ? items : [])
    .map((item) => String(item ?? '').trim()).filter(Boolean);
  return {
    mode: String(v.mode ?? '').trim() || 'auto',
    ack: list(v.ack),
    refuse: list(v.refuse),
    wait: list(v.wait),
    timeoutMs: clampInt(v.timeoutMs, 10, 60000, 1000),
    onTimeout: v.onTimeout === 'stop' ? 'stop' : 'continue',
    onRefuse: v.onRefuse === 'continue' ? 'continue' : 'stop',
    retries: clampInt(v.retries, 0, 10, 0),
    // Hex bytes that ask the synth for its patch when a capture is armed; custom only.
    dumpRequest: String(v.dumpRequest ?? '').trim(),
  };
}

/** What a part's setting comes to on its port: source is auto, chosen, custom or none. */
export function normalizeHandshakeResolved(value) {
  const v = value && typeof value === 'object' ? value : {};
  return {
    active: v.active === true,
    id: String(v.id ?? ''),
    name: String(v.name ?? ''),
    source: ['auto', 'chosen', 'custom'].includes(v.source) ? v.source : 'none',
    asksForPatch: v.asksForPatch === true,
    converts: v.converts === true,
  };
}

/** One progress or result event of a hardware patch send. A finished send leaves nothing
 *  behind unless there is something to say about it: an error, or a handshake that went
 *  unanswered or refused. */
export function normalizePatchSend(payload) {
  return {
    sent: Number(payload?.sent ?? 0),
    total: Number(payload?.total ?? 0),
    done: payload?.done === true,
    handshake: String(payload?.handshake ?? ''),
    waiting: payload?.waiting === true,
    acknowledged: Number(payload?.acknowledged ?? 0),
    unanswered: Number(payload?.unanswered ?? 0),
    refusals: Number(payload?.refusals ?? 0),
    stoppedWaiting: payload?.stoppedWaiting === true,
    error: String(payload?.error ?? ''),
    converted: payload?.converted === true,
  };
}

export function patchSendWorthReporting(send) {
  return send.error !== '' || send.stoppedWaiting || send.unanswered > 0 || send.refusals > 0;
}

export function normalizeHostState(payload) {
  const p = payload && typeof payload === 'object' ? payload : {};
  const rack = p.rack && typeof p.rack === 'object' ? p.rack : {};
  const editorOpenPartIds = (Array.isArray(p.editorOpenPartIds)
    ? p.editorOpenPartIds.map(String)
    : (p.editorOpenPartId === undefined || p.editorOpenPartId === null
        || String(p.editorOpenPartId) === '' ? [] : [String(p.editorOpenPartId)]));

  return {
    instruments: pluginClassList(p.instruments),
    effectClasses: pluginClassList(p.effectClasses),
    modules: (Array.isArray(p.modules) ? p.modules : []).map((m) => ({
      path: String(m?.path ?? ''),
      quarantined: m?.quarantined === true,
      missing: m?.missing === true,
      failureCount: Number(m?.failureCount ?? 0),
      lastFailureReason: String(m?.lastFailureReason ?? ''),
      architectures: (Array.isArray(m?.architectures) ? m.architectures : []).map(String),
      unavailableReason: String(m?.unavailableReason ?? ''),
      numClasses: Number(m?.numClasses ?? 0),
      numInstruments: Number(m?.numInstruments ?? 0),
    })),
    pageCopyReview: p.pageCopyReview || null,
    bandStandby:p.bandStandby===true, bandLeader:String(p.bandLeader || ""), bandStatus:String(p.bandStatus || ""),
    tabletRemoteUrl: String(p.tabletRemoteUrl || ""),
    discoveredHardware: Array.isArray(p.discoveredHardware) ? p.discoveredHardware : [],
    noticedModules: (Array.isArray(p.noticedModules) ? p.noticedModules : []).map(String),
    scanPaths: (Array.isArray(p.scanPaths) ? p.scanPaths : []).map(String),
    scanning: p.scanning === true,
    sequenceCapture: Array.isArray(p.sequenceCapture) ? p.sequenceCapture : [],
    sequenceCapturing: p.sequenceCapturing === true,
    stageLocked: p.stageLocked === true,
    player: p.player === true || p.playerInstalled === true,
    shows: normalizeShows(p.shows),
    saved: normalizeSaved(p.saved),
    players: normalizePlayers(p.players),
    creator: normalizeCreator(p.creator),
    playerInstalled: p.playerInstalled === true,
    swapReview: p.swapReview ?? null,
    rangeCapture: p.rangeCapture ?? null,
    macroLearning: p.macroLearning === true, macroLearnRows: p.macroLearnRows ?? [],
    hasSoundMark: p.hasSoundMark === true,
    heldSoundPart: String(p.heldSoundPart ?? ''),
    heldSoundDifferences: Array.isArray(p.heldSoundDifferences) ? p.heldSoundDifferences : [],
    editHistory: {
      canUndo: p.editHistory?.canUndo === true,
      canRedo: p.editHistory?.canRedo === true,
      undoSteps: (p.editHistory?.undoSteps ?? []).map(String),
      redoSteps: (p.editHistory?.redoSteps ?? []).map(String),
      undoLabel: String(p.editHistory?.undoLabel ?? ''),
      redoLabel: String(p.editHistory?.redoLabel ?? ''),
      blockedReason: String(p.editHistory?.blockedReason ?? ''),
    },
    // Singular is retained for compatibility with an older native host. New UI uses the set.
    editorOpenPartId: editorOpenPartIds.at(-1) ?? '',
    editorOpenPartIds,
    floatingOnlyEditorIds: (Array.isArray(p.floatingOnlyEditorIds) ? p.floatingOnlyEditorIds : []).map(String),
    floatingEditorPartIds: (Array.isArray(p.floatingEditorPartIds) ? p.floatingEditorPartIds : []).map(String),
    responseProfiles: (Array.isArray(p.responseProfiles) ? p.responseProfiles : []).map(normalizeResponseProfile)
      .filter((profile) => profile.name),
    responseProfileForPorts: String(p.responseProfileForPorts ?? ''),
    // The named handshakes a hardware part can choose; the native side owns the list.
    hardwareHandshakes: (Array.isArray(p.hardwareHandshakes) ? p.hardwareHandshakes : [])
      .map((h) => ({ id: String(h?.id ?? ''), name: String(h?.name ?? ''), note: String(h?.note ?? ''),
                     recognised: h?.recognised === true, asksForPatch: h?.asksForPatch === true }))
      .filter((h) => h.id && h.name),
    modulePresets: (Array.isArray(p.modulePresets) ? p.modulePresets : [])
      .map((preset) => ({ type: canonicalSlotType(String(preset?.type ?? '')), name: String(preset?.name ?? '').slice(0, 80),
                          settings: preset?.settings && typeof preset.settings === 'object' ? preset.settings : {} }))
      .filter((preset) => preset.name && midiSlotTypes.includes(preset.type)),
    audio: {
      enabled: p.audio?.enabled === true,
      running: p.audio?.running === true,
      deviceName: String(p.audio?.deviceName ?? ''),
      sampleRate: Number(p.audio?.sampleRate ?? 0),
      bufferSize: Number(p.audio?.bufferSize ?? 0),
      inputChannels: Number(p.audio?.inputChannels ?? 0),
      cpu: Number(p.audio?.cpu ?? 0),
      expectedDevice:String(p.audio?.expectedDevice ?? ''),
      waitingForInterface:!!p.audio?.waitingForInterface,
      xruns: Number(p.audio?.xruns ?? 0),
    },
    performance: normalizePerformance(p.performance),
    product: normalizeProduct(p.product),
    reliability: normalizeReliability(p.reliability),
    soundcheck: normalizeSoundcheck(p.soundcheck),
    surfacePages: { knobsFollow: p.surfacePages?.knobsFollow !== false, skin: Number(p.surfacePages?.skin ?? 0), soundcheck: p.surfacePages?.soundcheck === true, layers: p.surfacePages?.layers === true,
                    discover: p.surfacePages?.discover === true, cue: p.surfacePages?.cue === true,
                    changes: p.surfacePages?.changes === true, meters: p.surfacePages?.meters === true,
                    live: p.surfacePages?.live === true },
    licence: normalizeLicence(p.licence),
    rack: {
      performanceId: String(rack.performanceId ?? ''),
      // What the rack is saved as, and whether it still is that.
      name: String(rack.name ?? ''),
      recordId: String(rack.recordId ?? ''),
      changed: rack.changed === true,
      // Hand-placed canvas boxes. Anything absent is laid out automatically, so a session
      // from before this existed opens exactly as it did.
      canvasPositions: (Array.isArray(rack.canvasPositions) ? rack.canvasPositions : []).map((c) => ({
        nodeId: String(c?.nodeId ?? ''),
        x: Number(c?.x ?? 0),
        y: Number(c?.y ?? 0),
      })).filter((c) => c.nodeId && Number.isFinite(c.x) && Number.isFinite(c.y)),
      focusedPartId: String(rack.focusedPartId ?? ''),
      masterLatencyMs: Number(rack.masterLatencyMs ?? 0),
      microtuning: normalizeMicrotuning(rack.microtuning),
      presetAudition: {
        enabled: rack.presetAudition?.enabled === true,
        phrase: ['single', 'chord', 'scale', 'riff'].includes(rack.presetAudition?.phrase)
          ? rack.presetAudition.phrase : 'chord',
        rootNote: clampInt(rack.presetAudition?.rootNote, 0, 127, 60),
        velocity: clampInt(rack.presetAudition?.velocity, 1, 127, 100),
        noteLengthMs: clampInt(rack.presetAudition?.noteLengthMs, 40, 4000, 360),
        gapMs: clampInt(rack.presetAudition?.gapMs, 0, 2000, 90),
        playing: rack.presetAudition?.playing === true,
      },
      soundComparison: {
        active: rack.soundComparison?.active === true,
        partId: String(rack.soundComparison?.partId ?? ''),
        index: clampInt(rack.soundComparison?.index, -1, 19, -1),
        count: clampInt(rack.soundComparison?.count, 0, 20, 0),
        recordId: String(rack.soundComparison?.recordId ?? ''),
        name: String(rack.soundComparison?.name ?? ''),
        originalRecordId: String(rack.soundComparison?.originalRecordId ?? ''),
        originalName: String(rack.soundComparison?.originalName ?? 'Original sound')
          || 'Original sound',
        recordIds: (Array.isArray(rack.soundComparison?.recordIds)
          ? rack.soundComparison.recordIds : []).map(String).filter(Boolean).slice(0, 20),
      },
      shortcutBanks: Array.isArray(rack.shortcutBanks) ? rack.shortcutBanks : [],
      controllerNavigation: Array.isArray(rack.controllerNavigation) ? rack.controllerNavigation : [],
      masterEq: {
        mode: rack.masterEq?.mode === 'graphic' ? 'graphic' : 'parametric',
        bandCount: rack.masterEq?.bandCount ?? 8,
        eqBank: rack.masterEq?.eqBank ?? 0,
        sizeHistory: rack.masterEq?.sizeHistory ?? [],
        graphicGain: Array.from({length:rack.masterEq?.bandCount ?? 8}, (_,i) => Number(rack.masterEq?.graphicGain?.[i] ?? 0)),
        graphicPreset: Number(rack.masterEq?.graphicPreset ?? 0),
        user1: rack.masterEq?.user1 ?? Array(8).fill(0),
        user2: rack.masterEq?.user2 ?? Array(8).fill(0),
        enabled: rack.masterEq?.enabled === true,
        output: Number(rack.masterEq?.output ?? 0),
        bands: [100, 500, 2500, 10000].map((frequency, i) => ({
          frequency: Number(rack.masterEq?.bands?.[i]?.frequency ?? frequency),
          gain: Number(rack.masterEq?.bands?.[i]?.gain ?? 0),
          q: Number(rack.masterEq?.bands?.[i]?.q ?? (i === 0 || i === 3 ? 0.707 : 1)),
        })),
      },
      masterEffects: (Array.isArray(rack.masterEffects) ? rack.masterEffects : []).map(normalizeEffectSlot),
      buses: (Array.isArray(rack.buses) ? rack.buses : []).map((b) => ({
        mute: b?.mute === true, solo: b?.solo === true,
        busId: String(b?.busId ?? ''),
        name: String(b?.name ?? ''),
        level: Number(b?.level ?? 1),
        destinationBusId: String(b?.destinationBusId ?? ''),
        latencyMs: Number(b?.latencyMs ?? 0),
        effects: (Array.isArray(b?.effects) ? b.effects : []).map(normalizeEffectSlot),
      })),
      returns: (Array.isArray(rack.returns) ? rack.returns : []).map((r) => ({
        mute: r?.mute === true, solo: r?.solo === true,
        returnId: String(r?.returnId ?? ''),
        name: String(r?.name ?? ''),
        level: Number(r?.level ?? 1),
        outputPair: Number(r?.outputPair ?? 0),
        effects: (Array.isArray(r?.effects) ? r.effects : []).map(normalizeEffectSlot),
      })),
      macros: (Array.isArray(rack.macros) ? rack.macros : []).map((m) => ({
        macroId: String(m?.macroId ?? ''),
        name: String(m?.name ?? ''),
        value: Number(m?.value ?? 0),
        targets: (Array.isArray(m?.targets) ? m.targets : []).map((t) => {
          const a = clampNumber(t?.rangeMin, 0, 1, 0);
          const b = clampNumber(t?.rangeMax, 0, 1, 1);
          return {
            targetId: String(t?.targetId ?? ''),
            parameterId: String(t?.parameterId ?? ''),
            targetName: String(t?.targetName ?? ''),
            displayName: String(t?.displayName ?? ''),
            rangeMin: Math.min(a, b),
            rangeMax: Math.max(a, b),
            inverted: t?.inverted === true,
            resolved: t?.resolved === true,
          };
        }),
      })),
      midiLfos: (Array.isArray(rack.midiLfos) ? rack.midiLfos : []).map((lfo, index) => ({
        lfoId: String(lfo?.lfoId ?? ''),
        name: String(lfo?.name ?? '') || `LFO ${index + 1}`,
        shape: ['sine', 'triangle', 'sawUp', 'sawDown', 'square', 'sampleHold'].includes(lfo?.shape)
          ? lfo.shape : 'sine',
        enabled: lfo?.enabled !== false,
        sync: lfo?.sync !== false,
        rateHz: Math.max(0.01, Math.min(40, Number(lfo?.rateHz ?? 1) || 1)),
        syncBeats: Math.max(0.03125, Math.min(64, Number(lfo?.syncBeats ?? 1) || 1)),
        phaseOffset: Math.max(0, Math.min(1, Number(lfo?.phaseOffset ?? 0) || 0)),
        minimum: Math.max(0, Math.min(1, Number(lfo?.minimum ?? 0) || 0)),
        maximum: Math.max(0, Math.min(1, Number(lfo?.maximum ?? 1) || 0)),
        phase: Math.max(0, Math.min(1, Number(lfo?.phase ?? 0) || 0)),
        value: Math.max(0, Math.min(1, Number(lfo?.value ?? 0) || 0)),
        _cycles: Number.isFinite(Number(lfo?._cycles)) ? Number(lfo._cycles) : 0,
        outputs: (Array.isArray(lfo?.outputs) ? lfo.outputs : []).map((output) => ({
          outputId: String(output?.outputId ?? ''),
          type: ['cc', 'nrpn', 'sysex'].includes(output?.type) ? output.type : 'cc',
          targetPartId: String(output?.targetPartId ?? ''),
          targetName: String(output?.targetName ?? ''),
          channel: Math.max(1, Math.min(16, Number(output?.channel ?? 1) || 1)),
          number: Math.max(0, Math.min(output?.type === 'nrpn' ? 16383 : 127,
                                      Number(output?.number ?? 1) || 0)),
          sysexTemplate: String(output?.sysexTemplate ?? 'F0 7D {value7} F7'),
          enabled: output?.enabled === true,
          resolved: output?.resolved !== false,
        })).filter((output) => output.outputId),
      })).filter((lfo) => lfo.lfoId).map((lfo) => lfo.minimum <= lfo.maximum
        ? lfo : { ...lfo, minimum: lfo.maximum, maximum: lfo.minimum }),
      envelopes: (Array.isArray(rack.envelopes) ? rack.envelopes : []).map((envelope, index) => {
        const noteLow = Math.max(0, Math.min(127, Number(envelope?.noteLow ?? 0) || 0));
        const noteHigh = Math.max(0, Math.min(127, Number(envelope?.noteHigh ?? 127) || 0));
        return {
          envelopeId: String(envelope?.envelopeId ?? ''),
          name: String(envelope?.name ?? '') || `Envelope ${index + 1}`,
          enabled: envelope?.enabled !== false,
          channel: Math.max(0, Math.min(16, Number(envelope?.channel ?? 0) || 0)),
          noteLow: Math.min(noteLow, noteHigh),
          noteHigh: Math.max(noteLow, noteHigh),
          retrigger: envelope?.retrigger !== false,
          attackMs: Math.max(0, Math.min(60000, Number(envelope?.attackMs ?? 20) || 0)),
          decayMs: Math.max(0, Math.min(60000, Number(envelope?.decayMs ?? 180) || 0)),
          sustain: Math.max(0, Math.min(1, Number(envelope?.sustain ?? 0.65) || 0)),
          releaseMs: Math.max(0, Math.min(60000, Number(envelope?.releaseMs ?? 350) || 0)),
          curve: Math.max(-1, Math.min(1, Number(envelope?.curve ?? 0) || 0)),
          velocityAmount: Math.max(0, Math.min(1, Number(envelope?.velocityAmount ?? 0) || 0)),
          stage: ['idle', 'attack', 'decay', 'sustain', 'release'].includes(envelope?.stage)
            ? envelope.stage : 'idle',
          stageProgress: Math.max(0, Math.min(1, Number(envelope?.stageProgress ?? 0) || 0)),
          value: Math.max(0, Math.min(1, Number(envelope?.value ?? 0) || 0)),
          gate: envelope?.gate === true,
          _stageElapsed: Math.max(0, Number(envelope?._stageElapsed ?? 0) || 0),
          _stageStartValue: Math.max(0, Math.min(1, Number(envelope?._stageStartValue ?? 0) || 0)),
          _peak: Math.max(0, Math.min(1, Number(envelope?._peak ?? 1) || 0)),
        };
      }).filter((envelope) => envelope.envelopeId),
      msegs: (Array.isArray(rack.msegs) ? rack.msegs : []).map((mseg, index) => {
        const rawRateHz = Number(mseg?.rateHz ?? 0.5);
        const rawSyncBeats = Number(mseg?.syncBeats ?? 4);
        const seenPointIds = new Set();
        const points = (Array.isArray(mseg?.points) ? mseg.points : []).map((point) => ({
          pointId: String(point?.pointId ?? ''),
          position: Math.max(0, Math.min(1, Number(point?.position ?? 0) || 0)),
          value: Math.max(0, Math.min(1, Number(point?.value ?? 0) || 0)),
          curve: Math.max(-1, Math.min(1, Number(point?.curve ?? 0) || 0)),
        })).filter((point) => {
          if (!point.pointId || seenPointIds.has(point.pointId)) return false;
          seenPointIds.add(point.pointId);
          return true;
        }).sort((a, b) => a.position - b.position).slice(0, 64);
        if (points.length >= 2) {
          points[0].position = 0;
          points[points.length - 1].position = 1;
        }
        return {
          msegId: String(mseg?.msegId ?? ''),
          name: String(mseg?.name ?? '') || `MSEG ${index + 1}`,
          enabled: mseg?.enabled !== false,
          sync: mseg?.sync !== false,
          rateHz: Number.isFinite(rawRateHz) ? Math.max(0.01, Math.min(40, rawRateHz)) : 0.5,
          syncBeats: Number.isFinite(rawSyncBeats)
            ? Math.max(0.03125, Math.min(64, rawSyncBeats)) : 4,
          phaseOffset: Math.max(0, Math.min(1, Number(mseg?.phaseOffset ?? 0) || 0)),
          phase: Math.max(0, Math.min(1, Number(mseg?.phase ?? 0) || 0)),
          value: Math.max(0, Math.min(1, Number(mseg?.value ?? 0) || 0)),
          _cycles: Number.isFinite(Number(mseg?._cycles)) ? Number(mseg._cycles) : 0,
          points,
        };
      }).filter((mseg) => mseg.msegId && mseg.points.length >= 2),
      randomModulators: (Array.isArray(rack.randomModulators)
        ? rack.randomModulators : []).map((random, index) => {
          const finite = (value, fallback) => Number.isFinite(Number(value))
            ? Number(value) : fallback;
          const minimum = Math.max(0, Math.min(1, finite(random?.minimum, 0)));
          const maximum = Math.max(0, Math.min(1, finite(random?.maximum, 1)));
          return {
            randomId: String(random?.randomId ?? ''),
            name: String(random?.name ?? '') || `Random ${index + 1}`,
            mode: ['sampleHold', 'smoothRandom', 'chaos', 'randomWalk'].includes(random?.mode)
              ? random.mode : 'sampleHold',
            enabled: random?.enabled !== false,
            sync: random?.sync !== false,
            rateHz: Math.max(0.01, Math.min(40, finite(random?.rateHz, 2))),
            syncBeats: Math.max(0.03125, Math.min(64, finite(random?.syncBeats, 0.5))),
            seed: Math.max(1, Math.min(0x7fffffff,
              Math.floor(finite(random?.seed, 1)))),
            probability: Math.max(0, Math.min(1, finite(random?.probability, 1))),
            smoothing: Math.max(0, Math.min(1, finite(random?.smoothing, 1))),
            stepSize: Math.max(0, Math.min(1, finite(random?.stepSize, 0.2))),
            chaos: Math.max(0, Math.min(1, finite(random?.chaos, 0.85))),
            minimum: Math.min(minimum, maximum),
            maximum: Math.max(minimum, maximum),
            phase: Math.max(0, Math.min(1, finite(random?.phase, 0))),
            value: Math.max(0, Math.min(1, finite(random?.value, 0))),
            step: Math.floor(finite(random?.step, -1)),
            _cycles: Math.max(0, finite(random?._cycles, 0)),
            _previous: Math.max(0, Math.min(1, finite(random?._previous, 0.5))),
            _target: Math.max(0, Math.min(1, finite(random?._target, 0.5))),
            _chaosValue: Math.max(0.0001, Math.min(0.9999,
              finite(random?._chaosValue, 0.5))),
            _walkValue: Math.max(0, Math.min(1, finite(random?._walkValue, 0.5))),
            _initialized: random?._initialized === true,
          };
        }).filter((random) => random.randomId),
      layerGroups: (Array.isArray(rack.layerGroups) ? rack.layerGroups : []).map((group, index) => ({
        layerGroupId: String(group?.layerGroupId ?? ''),
        name: String(group?.name ?? '') || `Layer ${index + 1}`,
        enabled: group?.enabled !== false,
        allocation: ['all', 'roundRobin', 'leastBusy'].includes(group?.allocation)
          ? group.allocation : 'all',
        source: ['velocity', 'key', 'cc', 'expression', 'macro'].includes(group?.source)
          ? group.source : 'velocity',
        controller: Math.max(0, Math.min(127, Math.round(Number(group?.controller ?? 11) || 0))),
        macroId: String(group?.macroId ?? ''),
        members: (Array.isArray(group?.members) ? group.members : []).map((member) => {
          const rawMinimum = Math.max(0, Math.min(1, Number(member?.minimum ?? 0) || 0));
          const rawMaximum = Math.max(0, Math.min(1, Number(member?.maximum ?? 1) || 0));
          return {
            partId: String(member?.partId ?? ''),
            partName: String(member?.partName ?? ''),
            minimum: Math.min(rawMinimum, rawMaximum),
            maximum: Math.max(rawMinimum, rawMaximum),
            crossfade: Math.max(0, Math.min(0.5, Number(member?.crossfade ?? 0) || 0)),
            resolved: member?.resolved !== false,
          };
        }).filter((member) => member.partId).slice(0, 8),
      })).filter((group) => group.layerGroupId).slice(0, 32),
      modulationRoutes: (Array.isArray(rack.modulationRoutes) ? rack.modulationRoutes : []).map((r) => ({
        routeId: String(r?.routeId ?? ''),
        sourceType: String(r?.sourceType ?? ''),
        sourceId: String(r?.sourceId ?? ''),
        sourceChannel: ['macro', 'lfo', 'envelope', 'mseg', 'random'].includes(r?.sourceType) ? 0
          : Math.max(0, Math.min(16, Number(r?.sourceChannel ?? 0) || 0)),
        sourceNumber: ['macro', 'lfo', 'envelope', 'mseg', 'random'].includes(r?.sourceType) ? 0
          : Math.max(0, Math.min(127, Number(r?.sourceNumber ?? 0) || 0)),
        sourceValue: Math.max(0, Math.min(1, Number(r?.sourceValue ?? (r?.sourceType === 'pitchBend' ? 0.5 : 0)) || 0)),
        targetId: String(r?.targetId ?? ''),
        parameterId: String(r?.parameterId ?? ''),
        targetName: String(r?.targetName ?? ''),
        displayName: String(r?.displayName ?? ''),
        amount: Math.max(-1, Math.min(1, Number(r?.amount ?? 0.25) || 0)),
        baseValue: Math.max(0, Math.min(1, Number(r?.baseValue ?? 0) || 0)),
        enabled: r?.enabled !== false,
        resolved: r?.resolved !== false,
      })).filter((r) => r.routeId),
      pages: (Array.isArray(rack.pages) ? rack.pages : []).map((page) => ({
        pageId: String(page?.pageId ?? ''),
        name: String(page?.name ?? ''),
        generated: page?.generated === true,
        fromTouches: !!page?.fromTouches, generatedForPartId: String(page?.generatedForPartId || ""),
        usedBy: Array.isArray(page?.usedBy)?page.usedBy:[],
        layoutName: String(page?.layoutName ?? ''), layoutControls: page?.layoutControls ?? [],
        layoutBindings: page?.layoutBindings ?? {}, envelopeLayout: page?.envelopeLayout === true,
        screenLayout: sanitizeLayout(page?.screenLayout),
        generatedForPartId: String(page?.generatedForPartId ?? ''),
        // A page made for one preset: loading it shows this page (see setControlPagePreset).
        presetRecordId: String(page?.presetRecordId ?? ''),
        presetName: String(page?.presetName ?? ''),
        slots: (Array.isArray(page?.slots) ? page.slots : []).map((slot, position, all) => ({
          commandSteps: Array.isArray(slot?.commandSteps) ? slot.commandSteps : [],
          slotId: String(slot?.slotId ?? ''),
          // Which control on the surface: kind and index in the layout's own terms. Absent
          // means an encoder at its place among the encoders, which is what every page
          // saved before faders and pads had slots of their own means by "slot N".
          kind: ['encoder', 'fader', 'pad', 'button', 'switch'].includes(slot?.kind) ? slot.kind : 'encoder',
          index: Number.isInteger(slot?.index) && slot.index >= 0 ? slot.index
            : (['fader', 'pad', 'button', 'switch'].includes(slot?.kind) ? -1
               : all.slice(0, position).filter((s) => !['fader', 'pad', 'button', 'switch'].includes(s?.kind)).length),
          assigned: slot?.assigned === true,
          partId: String(slot?.partId ?? ''),
          parameterId: String(slot?.parameterId ?? ''),
          label: String(slot?.label ?? ''),
          displayName: String(slot?.displayName ?? ''),
          shortLabel: String(slot?.shortLabel ?? slot?.displayName ?? '').slice(0,8),
          partName: String(slot?.partName ?? ''),
          rangeMin: Number(slot?.rangeMin ?? 0),
          rangeMax: Number(slot?.rangeMax ?? 1),
          inverted: slot?.inverted === true,
          bipolar: slot?.bipolar === true,
          resolved: slot?.resolved === true,
          midiCc: Number.isInteger(slot?.midiCc) ? Math.max(-1, Math.min(127, slot.midiCc)) : -1,
          midiChannel: Number.isInteger(slot?.midiChannel) ? Math.max(0, Math.min(16, slot.midiChannel)) : 0,
          midiNote: Number.isInteger(slot?.midiNote) ? Math.max(-1, Math.min(127, slot.midiNote)) : -1,
          midiPickup: slot?.midiPickup === true,
          midiRelative: slot?.midiRelative === true,
          // 0 two's complement (1 = +1, 127 = -1), 1 offset binary (64 +/- n), 2 sign bit.
          midiRelativeFormat: [0, 1, 2].includes(slot?.midiRelativeFormat) ? slot.midiRelativeFormat : 0,
          // 0 = smooth; 2+ = snaps to that many positions.
          steps: Math.max(0, Math.min(128, Math.trunc(Number(slot?.steps ?? 0) || 0))),
          pickupDirection: slot?.midiPickup === true && slot?.midiRelative !== true && slot?.toggle !== true
            && slot?.midiCc >= 0 && !(slot?.midiNote >= 0) && [-1, 1].includes(slot?.pickupDirection)
            ? slot.pickupDirection : 0,
          toggle: slot?.toggle === true,
          latched: slot?.latched === true,
          // A pad's or a fader's layer (0..3), and a pad's colour on it, 0xRRGGBB; -1 = the
          // layer's default.
          layer: ['pad', 'fader'].includes(slot?.kind) && Number.isInteger(slot?.layer)
            ? Math.max(0, Math.min(MAX_PAD_LAYERS - 1, slot.layer)) : 0,
          colour: Number.isInteger(slot?.colour) && slot.colour >= 0 ? slot.colour & 0xffffff : -1,
          value: Math.max(0, Math.min(1, Number(slot?.value ?? 0) || 0)),
          valueText: String(slot?.valueText ?? ''),
        })),
        padLayers: (Array.isArray(page?.padLayers) ? page.padLayers : [])
          .filter((l) => Number.isInteger(l?.index) && l.index >= 0)
          .map((l) => {
            const count = Math.max(1, Math.min(MAX_PAD_LAYERS, Number.isInteger(l?.count) ? l.count : 1));
            const active = Number.isInteger(l?.active) && l.active >= 0 && l.active < count ? l.active : 0;
            return { index: l.index, count, active };
          }),
        // The fader bank's layers: one set for all faders, stepped by Bank ◀ ▶.
        faderLayers: (() => {
          const count = Math.max(1, Math.min(MAX_PAD_LAYERS,
            Number.isInteger(page?.faderLayers?.count) ? page.faderLayers.count : 1));
          const active = Number.isInteger(page?.faderLayers?.active) && page.faderLayers.active >= 0
            && page.faderLayers.active < count ? page.faderLayers.active : 0;
          return { count, active };
        })(),
      })),
      parts: (Array.isArray(rack.parts) ? rack.parts : []).map((part) => ({
        partId: String(part?.partId ?? ''),
        sampleKits:part?.sampleKits||[],
        samplePads: Array.isArray(part?.samplePads)?part.samplePads:[],
        pluginCeId: String(part?.pluginCeId ?? ''),
        pluginName: String(part?.pluginName ?? ''),
        pluginVendor: String(part?.pluginVendor ?? ''),
        pinnedControls: Array.isArray(part?.pinnedControls) ? part.pinnedControls : [],
        destinationBusId: String(part?.destinationBusId ?? ''),
        presetRecordId: String(part?.presetRecordId ?? ''),
        measuredPeak: Number(part?.measuredPeak ?? 0),
        presetName: String(part?.presetName ?? ''),
        morph: normalizeMorph(part?.morph),
        hasInstrument: part?.hasInstrument === true,
        unresolved: part?.unresolved === true,
        channel: Number(part?.channel ?? 0),
        keyLow: Number(part?.keyLow ?? 0),
        keyHigh: Number(part?.keyHigh ?? 127),
        velocityLow: Number(part?.velocityLow ?? 1),
        velocityHigh: Number(part?.velocityHigh ?? 127),
        transpose: Number(part?.transpose ?? 0),
        effects: (Array.isArray(part?.effects) ? part.effects : []).map(normalizeEffectSlot),
        sends: (Array.isArray(part?.sends) ? part.sends : []).map((s) => ({
          returnId: String(s?.returnId ?? ''),
          level: Number(s?.level ?? 0),
          preFader: !!s?.preFader,
          pan:Number(s?.pan ?? 0),
        })),
        extraOuts: (Array.isArray(part?.extraOuts) ? part.extraOuts : []).map((o) => ({
          pairIndex: Number(o?.pairIndex ?? 1),pan:Number(o?.pan||0),sendLevel:Number(o?.sendLevel||0),sendReturn:o?.sendReturn||"",label:o?.label||"",
          gain: Number(o?.gain ?? 1),
        })),
        outputChannels: Number(part?.outputChannels ?? 0),
        outputPair: Number(part?.outputPair ?? 0),
        latencyMs: Number(part?.latencyMs ?? 0),
        liveInput: part?.liveInput === true,
        inputTrimDb: Number(part?.inputTrimDb ?? 0),
        channelStrip: part?.liveInput ? {
          highPass:false,highPassHz:80,gate:false,gateDb:-50,equalizer:false,compressor:false,thresholdDb:-18,ratio:4,
          bands:[100,500,2500,10000].map(hz=>({hz,gain:0})), ...part.channelStrip,
        } : null,
        hardware: part?.hardware === true,
        midiConnection: String(part?.midiConnection ?? ''),
        activeMidiOutputId: String(part?.activeMidiOutputId ?? ''),
        midiOutputId: String(part?.midiOutputId ?? ''),
        midiOutputName: String(part?.midiOutputName ?? ''),
        midiOutChannel: Number(part?.midiOutChannel ?? 1),
        inputConnection: String(part?.inputConnection ?? ''),
        audioReturnChannel: Number(part?.audioReturnChannel ?? -1),
        audioReturnStereo: part?.audioReturnStereo !== false,
        programBank: Number(part?.programBank ?? -1),
        programNumber: Number(part?.programNumber ?? -1),
        midiOutError: String(part?.midiOutError ?? ''),
        // A software part's plug-in MIDI output: off until a port is named.
        producesMidi: part?.producesMidi === true,
        pluginMidiOutputId: String(part?.pluginMidiOutputId ?? ''),
        pluginMidiOutputName: String(part?.pluginMidiOutputName ?? ''),
        activePluginMidiOutputId: String(part?.activePluginMidiOutputId ?? ''),
        pluginMidiOutError: String(part?.pluginMidiOutError ?? ''),
        microtuningEnabled: part?.microtuningEnabled === true,
        microtuningError: String(part?.microtuningError ?? ''),
        // Where the part's MIDI comes from: '' is the keyboard, else another part's chain.
        midiSourcePartId: String(part?.midiSourcePartId ?? ''),
        panelName: String(part?.panelName ?? ""),
        readableDumps: Array.isArray(part?.readableDumps) ? part.readableDumps : [],
        profileReadStatus: String(part?.profileReadStatus ?? ""),
        panelProfileName: String(part?.panelProfileName ?? ""),
        deviceProfileId: String(part?.deviceProfileId ?? ''),
        // Total recall: the name and size of the captured patch, never the patch. The bytes
        // are opaque manufacturer data of unbounded length — nothing here can read them, and
        // carrying a bank dump on every state push would be a cost for no reader.
        hardwarePatchName: String(part?.hardwarePatchName ?? ''),
        hardwarePatchBytes: Number(part?.hardwarePatchBytes ?? 0),
        hardwareRestore: ['ask', 'always', 'never'].includes(part?.hardwareRestore)
          ? part.hardwareRestore : 'ask',
        // How the synth answers what it is sent, and what that comes to on this port.
        hardwareHandshake: normalizeHandshakeSetting(part?.hardwareHandshake),
        hardwareHandshakeResolved: normalizeHandshakeResolved(part?.hardwareHandshakeResolved),
        // Where this synth's patches are filed in the library (hw:<profile or port>).
        hardwarePatchTarget: String(part?.hardwarePatchTarget
          ?? (part?.hardware === true ? `hw:${String(part?.midiOutputName ?? '').trim().toLowerCase()}` : '')),
        arp: normalizeArp(part?.arp),
        midiFx: normalizeMidiFx(part?.midiFx),
        midiChain: (Array.isArray(part?.midiChain) ? part.midiChain : []).map(normalizeMidiSlot),
        // The song key; modules that follow it (fx.followSongKey) read it instead of their own.
        keyRoot: clampInt(part?.keyRoot, 0, 11, clampInt(part?.midiFx?.scaleRoot, 0, 11, 0)),
        keyScale: String(part?.keyScale ?? part?.midiFx?.scaleType ?? 'major'),
        enabled: part?.enabled !== false,
        mute: part?.mute === true,
        solo: part?.solo === true,
        volume: Number(part?.volume ?? 1),
        pan: Number(part?.pan ?? 0),
      })),
    },
  };
}

/** Case-insensitive name/vendor filter for the browser column. */
// Instruments and effects are the same shape — a catalogue class with a name and a vendor —
// so they filter the same way. Two names for one rule, because "filterInstruments(effects)"
// would read as a mistake at every call site.
function filterPluginClasses(classes, query) {
  const q = String(query ?? '').trim().toLowerCase();
  if (!q) return classes;
  return classes.filter(
    (i) => i.name.toLowerCase().includes(q) || i.vendor.toLowerCase().includes(q)
  );
}

export function filterInstruments(instruments, query) {
  return filterPluginClasses(instruments, query);
}

export function filterEffects(effects, query) {
  return filterPluginClasses(effects, query);
}

/** The browser-only demo catalogue and rack. */
/** A stable, non-zero seed derived from a pattern id, mirroring how the native side mints one.
    The value is not expected to equal native's — nothing compares them — but the properties are
    the ones that matter: distinct per pattern, the same on every reload, and never zero. */
function mockPatternSeed(patternId) {
  let h = 2166136261;
  for (let i = 0; i < patternId.length; i += 1) {
    h ^= patternId.charCodeAt(i);
    h = Math.imul(h, 16777619);
  }
  return (Math.abs(h) % 0x7ffffffe) + 1;
}

export function mockHostState() {
  return normalizeHostState({
    // The native list, mirrored so the browser preview's picker has something in it.
    hardwareHandshakes: [
      { id: 'amyboard', name: 'AMYboard', note: 'Asks for the patch on capture, waits for AK after every frame, reports a sketch error (X).', recognised: true, asksForPatch: true },
      { id: 'korg', name: 'Korg (data load completed / error)', note: 'Waits for DATA LOAD COMPLETED or WRITE COMPLETED; stops on an error.' },
      { id: 'universal', name: 'Universal ACK / NAK / WAIT', note: 'MIDI Sample Dump and File Dump handshake; a NAK resends the message.' },
    ],
    instruments: [
      { ceId: 'mock-analog', name: 'Analog One', vendor: 'Mock Audio', version: '1.4' },
      { ceId: 'mock-keys', name: 'Stage Keys', vendor: 'Mock Audio', version: '2.0' },
      { ceId: 'mock-strings', name: 'String Machine', vendor: 'Tape Labs', version: '1.1' },
    ],
    effectClasses: [
      ...Object.entries(BUILT_IN_EFFECTS).map(([ceId, own]) => ({ ceId, name: own.name, vendor: 'HoSTage', category: own.category, builtIn: true })),
      { ceId: 'mock-reverb', name: 'Sweet Reverb', vendor: 'Mock Audio', version: '1.0', category: 'Fx|Reverb' },
      { ceId: 'mock-comp', name: 'Big Comp', vendor: 'Tape Labs', version: '2.2', category: 'Fx|Dynamics' },
    ],
    modules: [
      { path: 'C:\\Program Files\\Common Files\\VST3\\MockAudio.vst3', numClasses: 2, numInstruments: 2 },
      { path: 'C:\\Program Files\\Common Files\\VST3\\TapeLabs.vst3', numClasses: 3, numInstruments: 1 },
      { path: 'C:\\Program Files\\Common Files\\VST3\\Rusty.vst3', quarantined: true, failureCount: 2, lastFailureReason: 'scanner exited with code 3', numClasses: 0, unavailableReason: 'quarantined (scanner exited with code 3)' },
      { path: 'C:\\Program Files (x86)\\Common Files\\VST3\\Vintage.vst3', numClasses: 1, architectures: ['x86'], unavailableReason: 'built for x86, this host is x86_64' },
    ],
    noticedModules: [],
    scanPaths: [],
    rack: {
      performanceId: 'mock-performance',
      focusedPartId: 'mock-part-1',
      presetAudition: { enabled: false, phrase: 'chord', rootNote: 60,
                        velocity: 100, noteLengthMs: 360, gapMs: 90 },
      soundComparison: { active: false, index: -1, count: 0 },
      parts: [
        { partId: 'mock-part-1', pluginCeId: 'mock-keys', pluginName: 'Stage Keys', pluginVendor: 'Mock Audio', hasInstrument: true,
          // The two modules a migrated part carries, so the demo shows a real chain.
          midiChain: [{ slotId: 'mock-slot-fx', type: 'fx' }, { slotId: 'mock-slot-arp', type: 'arp' }] },
        { partId: 'mock-part-2', pluginCeId: '', pluginName: '' },
      ],
    },
    product: {
      daw: {
        hostSync: false, followingHost: false, latencySamples: 0, tailSeconds: 0,
        outputPairs: 1, masterLevel: 1,
        exposedMacros: Array.from({ length: 16 }, (_, i) => ({
          index: i, name: `Macro ${i + 1}`, value: 0, bound: false,
        })),
      },
      restore: { degraded: false, missingInstruments: [], missingEffects: [], notes: [] },
      platform: {
        name: 'Browser preview',
        supported: true,
        rows: [
          { id: 'data-directory', description: 'A writable per-user data directory', required: true, present: true, detail: '(mock)' },
          { id: 'midi', description: 'A MIDI stack that enumerates', required: true, present: true, detail: '(mock)' },
          { id: 'format-vst3', description: 'VST3 hosting', required: true, present: true, detail: '(mock)' },
        ],
      },
      hardware: { owner: 'nobody', owned: false },
      activeHostingIncidents: [],
      surfaceProfiles: ['akai-ctrl49'],
    },
    licence: {
      edition: 'free',
      editionLabel: 'Free',
      state: 'unlicensed',
      detail: 'No licence installed. Everything the keyboard does works; one plug-in can be '
            + 'loaded at a time.',
      maxLoadedParts: 1,
      loadedParts: 1,
      runnable: true,
      updatesIncluded: true,
      features: [
        { feature: 'patternEngine', allowed: false },
        { feature: 'scenesAndSetlists', allowed: false },
        { feature: 'advancedRouting', allowed: false },
        { feature: 'advancedScripting', allowed: false },
      ],
      neverGated: [
        'Full supported-hardware display communication',
        'Normal control pages',
        'VST3 hosting',
        'Preset browsing',
        'Editable mappings',
        'Basic splits, layers and multis',
        'Saving and recalling complete setups',
        'Running the application at all, whatever the update entitlement says',
      ],
    },
    reliability: {
      safeMode: { level: 'normal', suspects: [] },
      refusedThisRun: [],
      recovery: {
        interrupted: false, lastOperation: '', lastOperationDetail: '',
        preservedStateFile: '', hasLastKnownGood: false, lastKnownGoodAt: '',
      },
      damagedState: [],
      automaticFailover: {
        isolationAvailable: false, enabled: true, maxAttempts: 3, retryDelayMs: 500, events: [],
      },
      // The demo keyboard has two things wrong with it, so the Health panel's MIDI block can
      // be seen without a broken cable to hand.
      midi: {
        inputs: [{ name: 'Mock Keys 61', present: true, messages: 1204, lastAgoMs: 32000, heldNotes: 1 }],
        issues: [
          { kind: 'stuckNote', key: 'stuck:Mock Keys 61:1:48', device: 'Mock Keys 61', channel: 1,
            note: 48, noteName: 'C3', agoMs: 32000,
            text: 'C3 on channel 1 from Mock Keys 61 has been down for 32 s and the keyboard has sent nothing since: a lost note-off.',
            parts: [{ partId: 'mock-part-1', name: 'Stage Keys', hasInstrument: true }] },
          { kind: 'programChange', key: 'pc:Mock Keys 61:1:12', device: 'Mock Keys 61', channel: 1,
            program: 12, count: 2, agoMs: 95000,
            text: 'Mock Keys 61 sent program change 12 on channel 1 (2×, last 95 s ago). The zone passes it on, so an instrument on that channel changes sound without a preset being chosen here — usually a preset knob on the keyboard.',
            parts: [{ partId: 'mock-part-1', name: 'Stage Keys', hasInstrument: true }] },
        ],
      },
    },
    performance: {
      transport: { tempo: 120, numerator: 4, denominator: 4, defaultQuantize: 'bar' },
      grooves: factoryGrooveTemplates,
      gestureShapes: factoryGestureShapes,
      patterns: [{
        patternId: 'mock-pattern-1',
        seed: mockPatternSeed('mock-pattern-1'),
        name: 'Riff',
        lanes: [{
          laneId: 'mock-lane-1',
          type: 'note',
          name: 'Notes',
          targetPartId: 'mock-part-1',
          targetName: 'Stage Keys',
          resolved: true,
          stepCount: 16,
          stepsPerBeat: 4,
          steps: Array.from({ length: 16 }, (_, i) => ({
            active: i % 4 === 0, note: 60 + (i % 4) * 3, velocity: 100, gate: 0.5,
          })),
        }],
      }],
      // A small song form rather than a single clip, so the follow graph has something to draw
      // and every edge kind is in the preview: a named target, a Next that walks document
      // order, a Random fan, and an end. It is deliberately a CORRECT form — the graph's
      // warnings are exercised by tests with fixtures of their own, not by shipping a broken
      // demo for people to copy.
      clips: [
        { clipId: 'mock-clip-1', name: 'Riff', patternId: 'mock-pattern-1',
          launchQuantize: 'bar', loop: true,
          followAction: 'clip', followClipId: 'mock-clip-2', followAfterLoops: 2 },
        { clipId: 'mock-clip-2', name: 'Verse', patternId: 'mock-pattern-1',
          launchQuantize: 'bar', loop: true, followAction: 'next', followAfterLoops: 4 },
        { clipId: 'mock-clip-3', name: 'Chorus', patternId: 'mock-pattern-1',
          launchQuantize: 'bar', loop: true, followAction: 'random', followAfterLoops: 2 },
        { clipId: 'mock-clip-4', name: 'Outro', patternId: 'mock-pattern-1',
          launchQuantize: 'bar', loop: true, followAction: 'stop', followAfterLoops: 1 },
      ],
      scenes: [],
      setlist: { items: [], currentIndex: -1 },
      arrangement: {
        items: [], loop: false, playing: false, currentIndex: -1, queuedIndex: -1,
        ending: false, progress: 0, bar: 0,
      },
      scales: ['chromatic', 'major', 'minor', 'dorian', 'pentatonic minor'],
    },
    // The preview stands in for CONspire's tab, which is the creator: it has programs to build
    // from, and no Inno Setup, so a build is a folder.
    creator: { available: true, standalone: true, vst3: true, helpers: true, installer: false },
  });
}

/** A part's morph as state carries it: two records of its plug-in and where the part sits
    between them, or null when it has none. `live` is whether riding it moves a sound right
    now; `refusal` is the native side's word on why not, when it could not. */
export function normalizeMorph(morph) {
  if (!morph || typeof morph !== 'object' || !morph.recordIdB) return null;
  return {
    recordIdA: String(morph.recordIdA ?? ''),
    nameA: String(morph.nameA ?? ''),
    recordIdB: String(morph.recordIdB ?? ''),
    nameB: String(morph.nameB ?? ''),
    amount: Math.max(0, Math.min(1, Number(morph.amount ?? 0) || 0)),
    live: morph.live === true,
    refusal: String(morph.refusal ?? ''),
  };
}

/** The native virtualParameterName rule, mirrored for the mock's bindings and chips. */
function mockBindingName(parameterId, rack) {
  const id = String(parameterId ?? '');
  if (id === '@gain') return 'Level';
  if (id === '@pan') return 'Pan';
  if (id === '@morph') return 'Morph';
  if (id.startsWith('@send:'))
    return `Send — ${rack.returns.find((r) => r.returnId === id.slice(6))?.name ?? 'gone'}`;
  return id.replace(/^./, (c) => c.toUpperCase());
}

function writeMockVirtualTarget(rack, targetId, parameterId, value) {
  const normalized = Math.max(0, Math.min(1, Number(value) || 0));
  if (parameterId === '@macro') {
    const macro = rack.macros.find((candidate) => candidate.macroId === targetId);
    if (!macro) return;
    macro.value = normalized;
    const destinations = new Set();
    for (const route of rack.modulationRoutes)
      if (route.sourceType === 'macro' && route.sourceId === targetId) {
        route.sourceValue = normalized;
        destinations.add(`${route.targetId}\n${route.parameterId}`);
      }
    for (const destination of destinations) {
      const [nextTargetId, nextParameterId] = destination.split('\n');
      applyMockModulationTarget(rack, nextTargetId, nextParameterId);
    }
    return;
  }
  const part = rack.parts.find((candidate) => candidate.partId === targetId);
  if (!part) return;
  if (parameterId === '@gain') part.volume = normalized * 2;
  else if (parameterId === '@pan') part.pan = normalized * 2 - 1;
  else if (parameterId === '@morph') { if (part.morph) part.morph = { ...part.morph, amount: normalized }; }
  else if (parameterId.startsWith('@send:')) {
    const returnId = parameterId.slice(6);
    let send = part.sends.find((candidate) => candidate.returnId === returnId);
    if (!send) part.sends.push((send = { returnId, level: 0 }));
    send.level = normalized * 2;
  }
}

function applyMockModulationTarget(rack, targetId, parameterId) {
  const routes = rack.modulationRoutes.filter(
    (route) => route.targetId === targetId && route.parameterId === parameterId);
  if (routes.length === 0 || !parameterId.startsWith('@')) return;
  const contribution = routes.filter((route) => route.enabled && route.resolved)
    .reduce((sum, route) => sum + route.amount
      * (route.sourceType === 'pitchBend' ? route.sourceValue * 2 - 1 : route.sourceValue), 0);
  writeMockVirtualTarget(rack, targetId, parameterId, routes[0].baseValue + contribution);
}

function mockMidiLfoShape(lfo, phase, cycle) {
  if (lfo.shape === 'triangle') return 1 - Math.abs(phase * 2 - 1);
  if (lfo.shape === 'sawUp') return phase;
  if (lfo.shape === 'sawDown') return 1 - phase;
  if (lfo.shape === 'square') return phase < 0.5 ? 0 : 1;
  if (lfo.shape === 'sampleHold') {
    let hash = 2166136261;
    for (const ch of `${lfo.lfoId}:${cycle}`) {
      hash ^= ch.charCodeAt(0);
      hash = Math.imul(hash, 16777619);
    }
    return (hash >>> 8) / 0xffffff;
  }
  return 0.5 - 0.5 * Math.cos(Math.PI * 2 * phase);
}

/** Advances browser-preview LFOs without pretending to transmit hardware MIDI. Native uses
 *  the shared transport; this pure mirror lets tests and localhost exercise the same shapes,
 *  ranges and matrix destinations. */
export function advanceMockMidiLfos(state, elapsedSeconds) {
  const next = normalizeHostState(state);
  const elapsed = Math.max(0, Math.min(1, Number(elapsedSeconds) || 0));
  const tempo = Math.max(20, Math.min(300, Number(next.performance?.transport?.tempo ?? 120) || 120));
  const destinations = new Set();
  for (const lfo of next.rack.midiLfos) {
    if (lfo.enabled) {
      const cyclesPerSecond = lfo.sync ? tempo / (60 * lfo.syncBeats) : lfo.rateHz;
      lfo._cycles += elapsed * cyclesPerSecond;
      const withOffset = lfo._cycles + lfo.phaseOffset;
      lfo.phase = ((withOffset % 1) + 1) % 1;
      const shaped = mockMidiLfoShape(lfo, lfo.phase, Math.floor(withOffset));
      lfo.value = Math.max(0, Math.min(1, lfo.minimum + shaped * (lfo.maximum - lfo.minimum)));
    } else {
      lfo.value = 0;
    }
    for (const route of next.rack.modulationRoutes)
      if (route.sourceType === 'lfo' && route.sourceId === lfo.lfoId) {
        route.sourceValue = lfo.value;
        route.resolved = true;
        destinations.add(`${route.targetId}\n${route.parameterId}`);
      }
  }
  for (const destination of destinations) {
    const [targetId, parameterId] = destination.split('\n');
    applyMockModulationTarget(next.rack, targetId, parameterId);
  }
  return next;
}

function mockEnvelopeShape(progress, curve, falling) {
  const p = Math.max(0, Math.min(1, progress));
  const exponent = 4 ** Math.max(-1, Math.min(1, curve));
  return falling ? 1 - ((1 - p) ** exponent) : p ** exponent;
}

/** Pure browser mirror of the native ADSR control-rate engine. */
export function advanceMockEnvelopes(state, elapsedSeconds) {
  const next = normalizeHostState(state);
  const elapsed = Math.max(0, Math.min(1, Number(elapsedSeconds) || 0));
  const destinations = new Set();
  for (const envelope of next.rack.envelopes) {
    if (!envelope.enabled) {
      envelope.stage = 'idle';
      envelope.stageProgress = 0;
      envelope._stageElapsed = 0;
      envelope.value = 0;
      envelope.gate = false;
    } else {
      let remaining = elapsed;
      for (let transitions = 0; transitions < 5; transitions += 1) {
        if (envelope.stage === 'idle') {
          envelope.value = 0;
          envelope.stageProgress = 0;
          break;
        }
        if (envelope.stage === 'sustain') {
          envelope.value = envelope._peak * envelope.sustain;
          envelope.stageProgress = 1;
          break;
        }
        const duration = 0.001 * (envelope.stage === 'attack' ? envelope.attackMs
          : envelope.stage === 'decay' ? envelope.decayMs : envelope.releaseMs);
        if (duration <= 0) envelope.stageProgress = 1;
        else {
          const consumed = Math.min(remaining, Math.max(0, duration - envelope._stageElapsed));
          envelope._stageElapsed += consumed;
          remaining -= consumed;
          envelope.stageProgress = Math.max(0, Math.min(1, envelope._stageElapsed / duration));
        }
        if (envelope.stage === 'attack') {
          const shaped = mockEnvelopeShape(envelope.stageProgress, envelope.curve, false);
          envelope.value = envelope._stageStartValue
            + (envelope._peak - envelope._stageStartValue) * shaped;
          if (envelope.stageProgress >= 1) {
            envelope.value = envelope._peak;
            envelope.stage = 'decay';
            envelope._stageElapsed = 0;
            envelope._stageStartValue = envelope._peak;
            envelope.stageProgress = 0;
            continue;
          }
        } else if (envelope.stage === 'decay') {
          const target = envelope._peak * envelope.sustain;
          const shaped = mockEnvelopeShape(envelope.stageProgress, envelope.curve, true);
          envelope.value = envelope._stageStartValue + (target - envelope._stageStartValue) * shaped;
          if (envelope.stageProgress >= 1) {
            envelope.value = target;
            envelope.stage = envelope.gate ? 'sustain' : 'release';
            envelope._stageElapsed = 0;
            envelope._stageStartValue = envelope.value;
            envelope.stageProgress = 0;
            continue;
          }
        } else {
          const shaped = mockEnvelopeShape(envelope.stageProgress, envelope.curve, true);
          envelope.value = envelope._stageStartValue * (1 - shaped);
          if (envelope.stageProgress >= 1) {
            envelope.value = 0;
            envelope.stage = 'idle';
            envelope._stageElapsed = 0;
            envelope.stageProgress = 0;
            continue;
          }
        }
        break;
      }
    }
    envelope.value = Math.max(0, Math.min(1, envelope.value));
    for (const route of next.rack.modulationRoutes)
      if (route.sourceType === 'envelope' && route.sourceId === envelope.envelopeId) {
        route.sourceValue = envelope.value;
        route.resolved = true;
        destinations.add(`${route.targetId}\n${route.parameterId}`);
      }
  }
  for (const destination of destinations) {
    const [targetId, parameterId] = destination.split('\n');
    applyMockModulationTarget(next.rack, targetId, parameterId);
  }
  return next;
}

function mockMsegValue(mseg, phase) {
  if (mseg.points.length === 0) return 0;
  let value = mseg.points[0].value;
  for (let index = 1; index < mseg.points.length; index += 1) {
    const left = mseg.points[index - 1];
    const right = mseg.points[index];
    if (phase > right.position) {
      value = right.value;
      continue;
    }
    const span = right.position - left.position;
    if (span <= 0.000001) return right.value;
    const progress = Math.max(0, Math.min(1, (phase - left.position) / span));
    const shaped = progress ** (4 ** right.curve);
    return Math.max(0, Math.min(1, left.value + (right.value - left.value) * shaped));
  }
  return Math.max(0, Math.min(1, value));
}

/** Advances browser-preview MSEGs using the same curved-segment interpolation as native. */
export function advanceMockMsegs(state, elapsedSeconds) {
  const next = normalizeHostState(state);
  const elapsed = Math.max(0, Math.min(1, Number(elapsedSeconds) || 0));
  const tempo = Math.max(20, Math.min(300, Number(next.performance?.transport?.tempo ?? 120) || 120));
  const destinations = new Set();
  for (const mseg of next.rack.msegs) {
    if (mseg.enabled) {
      const cyclesPerSecond = mseg.sync ? tempo / (60 * mseg.syncBeats) : mseg.rateHz;
      mseg._cycles += elapsed * cyclesPerSecond;
      mseg.phase = ((mseg._cycles + mseg.phaseOffset) % 1 + 1) % 1;
      mseg.value = mockMsegValue(mseg, mseg.phase);
    } else {
      mseg.value = 0;
    }
    for (const route of next.rack.modulationRoutes)
      if (route.sourceType === 'mseg' && route.sourceId === mseg.msegId) {
        route.sourceValue = mseg.value;
        route.resolved = true;
        destinations.add(`${route.targetId}\n${route.parameterId}`);
      }
  }
  for (const destination of destinations) {
    const [targetId, parameterId] = destination.split('\n');
    applyMockModulationTarget(next.rack, targetId, parameterId);
  }
  return next;
}

/** Stable 24-bit unit random matching the native xorshift hash. */
export function deterministicRandomUnit(seed, step, salt = 0) {
  let x = ((Number(seed) >>> 0) ^ (Number(salt) >>> 0)
    ^ Math.imul(Number(step) >>> 0, 0x9e3779b9)) >>> 0;
  x = (x ^ (x << 13)) >>> 0;
  x = (x ^ (x >>> 17)) >>> 0;
  x = (x ^ (x << 5)) >>> 0;
  return (x & 0x00ffffff) / 16777215;
}

function resetMockRandomRuntime(random, keepCycles = false) {
  if (!keepCycles) random._cycles = 0;
  random.step = -1;
  random.phase = 0;
  random._previous = 0.5;
  random._target = 0.5;
  random._chaosValue = 0.5;
  random._walkValue = 0.5;
  random._initialized = false;
  random.value = 0;
}

/** Advances seeded browser-preview random modulators with native-equivalent decisions. */
export function advanceMockRandomModulators(state, elapsedSeconds) {
  const next = normalizeHostState(state);
  const elapsed = Math.max(0, Math.min(1, Number(elapsedSeconds) || 0));
  const tempo = Math.max(20, Math.min(300,
    Number(next.performance?.transport?.tempo ?? 120) || 120));
  const destinations = new Set();
  for (const random of next.rack.randomModulators) {
    if (random.enabled) {
      if (!random._initialized) {
        random._initialized = true;
        random._chaosValue = 0.05
          + 0.9 * deterministicRandomUnit(random.seed, 0, 0x68bc21eb);
      }
      const decisionsPerSecond = random.sync
        ? tempo / (60 * random.syncBeats) : random.rateHz;
      random._cycles += elapsed * decisionsPerSecond;
      const stepIndex = Math.floor(Math.max(0, random._cycles));
      random.phase = Math.max(0, random._cycles) - stepIndex;

      if (stepIndex < random.step || random.step < stepIndex - 4096) {
        random.step = Math.max(-1, stepIndex - 4096);
        random._previous = random._target = 0.5;
        random._walkValue = 0.5;
        random._chaosValue = 0.05 + 0.9 * deterministicRandomUnit(
          random.seed, random.step + 1, 0x68bc21eb);
      }
      while (random.step < stepIndex) {
        const nextStep = random.step + 1;
        const decision = deterministicRandomUnit(random.seed, nextStep, 0xa341316c);
        const changes = random.probability >= 1 || decision < random.probability;
        if (random.mode === 'smoothRandom') {
          random._previous = random._target;
          if (changes)
            random._target = deterministicRandomUnit(random.seed, nextStep, 0xc8013ea4);
        } else if (random.mode === 'chaos') {
          if (changes) {
            const intensity = 3.57 + 0.43 * random.chaos;
            random._chaosValue = Math.max(0.0001, Math.min(0.9999,
              intensity * random._chaosValue * (1 - random._chaosValue)));
            random._target = random._chaosValue;
          }
          random._previous = random._target;
        } else if (random.mode === 'randomWalk') {
          if (changes) {
            const direction = deterministicRandomUnit(
              random.seed, nextStep, 0xad90777d) * 2 - 1;
            let walked = random._walkValue + direction * random.stepSize;
            if (walked < 0) walked = -walked;
            if (walked > 1) walked = 2 - walked;
            random._walkValue = Math.max(0, Math.min(1, walked));
            random._target = random._walkValue;
          }
          random._previous = random._target;
        } else {
          if (changes)
            random._target = deterministicRandomUnit(random.seed, nextStep, 0xc8013ea4);
          random._previous = random._target;
        }
        random.step = nextStep;
      }

      let normalized = random._target;
      if (random.mode === 'smoothRandom') {
        let progress = random.smoothing <= 0 ? 1
          : Math.max(0, Math.min(1, random.phase / Math.max(0.0001, random.smoothing)));
        progress = progress * progress * (3 - 2 * progress);
        normalized = random._previous + (random._target - random._previous) * progress;
      }
      random.value = random.minimum + Math.max(0, Math.min(1, normalized))
        * (random.maximum - random.minimum);
    } else {
      random.value = 0;
    }
    for (const route of next.rack.modulationRoutes)
      if (route.sourceType === 'random' && route.sourceId === random.randomId) {
        route.sourceValue = random.value;
        route.resolved = true;
        destinations.add(`${route.targetId}\n${route.parameterId}`);
      }
  }
  for (const destination of destinations) {
    const [targetId, parameterId] = destination.split('\n');
    applyMockModulationTarget(next.rack, targetId, parameterId);
  }
  return next;
}

/** Linear snapshot interpolation is deliberately boring and predictable: all destinations
 * share one progress value, so a multi-control move arrives as one performance gesture. */
export function snapshotMorphValue(startValue, endValue, progress) {
  const start = Math.max(0, Math.min(1, Number(startValue) || 0));
  const end = Math.max(0, Math.min(1, Number(endValue) || 0));
  const position = Math.max(0, Math.min(1, Number(progress) || 0));
  return start + (end - start) * position;
}

function captureMockSnapshot(scene, state) {
  scene.slots = state.rack.parts.map((part) => ({
    partId: part.partId, enabled: part.enabled, mute: part.mute,
    volume: part.volume, applyVolume: true, pan: part.pan, applyPan: true,
  }));
  scene.macros = state.rack.macros.map((macro) => ({
    macroId: macro.macroId, value: macro.value,
  }));
  const seen = new Set();
  scene.parameters = state.rack.pages.flatMap((page) => page.slots).flatMap((slot) => {
    const address = `${slot.partId}\n${slot.parameterId}`;
    if (!slot.assigned || !slot.resolved || seen.has(address)
        || ['@gain', '@pan', '@macro'].includes(slot.parameterId)) return [];
    seen.add(address);
    return [{
      targetId: slot.partId,
      targetCeId: state.rack.parts.find((part) => part.partId === slot.partId)?.pluginCeId ?? '',
      parameterId: slot.parameterId,
      value: slot.value,
    }];
  });
  scene.numSlots = scene.slots.length;
  scene.numMacros = scene.macros.length;
  scene.numParameters = scene.parameters.length;
}

function applyMockSnapshot(scene, state) {
  for (const slot of scene.slots) {
    const target = state.rack.parts.find((part) => part.partId === slot.partId);
    if (!target) continue;
    target.enabled = slot.enabled;
    target.mute = slot.mute;
    if (slot.applyVolume) target.volume = slot.volume;
    if (slot.applyPan) target.pan = slot.pan;
  }
  for (const macro of scene.macros)
    writeMockVirtualTarget(state.rack, macro.macroId, '@macro', macro.value);
  for (const parameter of scene.parameters) {
    if (parameter.parameterId.startsWith('@')) {
      writeMockVirtualTarget(state.rack, parameter.targetId, parameter.parameterId, parameter.value);
      continue;
    }
    const target = state.rack.parts.find((part) => part.partId === parameter.targetId);
    if (!target || target.pluginCeId !== parameter.targetCeId) continue;
    for (const page of state.rack.pages)
      for (const slot of page.slots)
        if (slot.partId === parameter.targetId && slot.parameterId === parameter.parameterId)
          slot.value = parameter.value;
  }
}

/** The mock reducer: applies one command to a normalized state, so the browser-only app
 *  behaves instead of stalling. Deliberately mirrors the native semantics the tests pin. */
/** The mock keeps the host's rule: a song's sections are its own, and what plays is the
    current song's (or the show-wide list with no song current). Edits name the song. */
function mockSectionsFor(perf, songId) {
  if (songId) {
    const song = perf.setlist.items.find((item) => item.itemId === songId);
    if (!song) return null;
    song.sections ??= [];
    return { items: song.sections, setLoop: (loop) => { song.sectionsLoop = loop; } };
  }
  perf.showArrangement ??= { items: [...perf.arrangement.items], loop: perf.arrangement.loop };
  const show = perf.showArrangement;
  return { items: show.items, setLoop: (loop) => { show.loop = loop; } };
}
function mockIsPlaying(perf, songId) {
  return (perf.arrangement.songId ?? '') === (songId ?? '');
}
function mockShowPlaying(perf) {
  const song = perf.setlist.items[perf.setlist.currentIndex];
  const show = perf.showArrangement ?? { items: perf.arrangement.items, loop: perf.arrangement.loop };
  perf.arrangement.items = (song ? song.sections ?? [] : show.items).map((item) => ({ ...item }));
  perf.arrangement.loop = song ? song.sectionsLoop === true : show.loop;
  perf.arrangement.songId = song?.itemId ?? '';
}

// The preview's shows live in memory for as long as the page does: enough to save, switch and go
// back, which is what the Shows utility is for. A file to import or export needs the host.
const mockShowRigs = new Map();
const mockGigs = new Map();
export const MOCK_SHOW_COMMANDS = new Set([
  'captureGig', 'compareGig', 'exportGig', 'saveShow', 'newShow', 'openShow', 'revertShow', 'deleteShow', 'setShowChanges', 'refreshShows', 'importShow', 'exportShow',
]);
const mockShowFile = (name) => {
  const legal = String(name).replace(/["#@,;:<>*^|?\\/]/g, '').trim().replace(/^\.+/, '').trim();
  return legal ? `${legal}.hostageshow` : '';
};
const mockRig = (state) => JSON.parse(JSON.stringify({ rack: state.rack, performance: state.performance }));

// Saved racks, by record: the rack alone, as the host keeps it.
const mockRackRigs = new Map();
function noteMockRackChange(before, after) {
  const { parts: a, name, recordId } = before.rack, { parts: b } = after.rack;
  if (after.rack.changed || name !== after.rack.name || recordId !== after.rack.recordId) return after;
  const changed = JSON.stringify(a) !== JSON.stringify(b);
  return changed ? { ...after, rack: { ...after.rack, changed } } : after;
}
function mockSaveRack(name) {
  const lib = get(hostLibrary);
  const own = lib.records.find((r) => r.type === 'rack' && !r.factory && r.name.toLowerCase() === name.toLowerCase());
  const record = own ?? { recordId: nextMockId('lib-user'), type: 'rack', sourceType: 'rackCapture', name, available: true };
  if (!own) hostLibrary.set(normalizeHostLibrary({ ...lib, records: [...lib.records, record],
    counts: { ...lib.counts, total: lib.counts.total + 1, racks: Number(lib.counts.racks ?? 0) + 1 } }));
  mockRackRigs.set(record.recordId, JSON.parse(JSON.stringify(get(hostState).rack)));
  hostRackCaptures.set(get(hostLibrary).records.filter((r) => r.type === 'rack'));
  return record;
}
function mockRackCommand(payload) {
  const save = (name) => {
    const named = String(name ?? '').trim() || get(hostState).rack.name;
    if (!named) { hostLastError.set('Give the rack a name to save it.'); return false; }
    const saved = mockSaveRack(named);
    hostState.update((st) => ({ ...st, rack: { ...st.rack, name: named, recordId: saved.recordId, changed: false } }));
    showLibrarySaved({ name: named });
    return true;
  };
  if (payload.cmd === 'saveRack') { save(payload.name); return; }
  if (payload.saveFirst && !save(payload.saveName)) return;
  const record = payload.cmd === 'openRack' ? get(hostLibrary).records.find((r) => r.recordId === payload.recordId) : null;
  hostState.update((st) => {
    const rack = record && mockRackRigs.has(record.recordId) ? JSON.parse(JSON.stringify(mockRackRigs.get(record.recordId)))
      : normalizeHostState({ rack: { performanceId: st.rack.performanceId, parts: [] } }).rack;
    return { ...st, rack: { ...rack, name: record?.name ?? '', recordId: record?.recordId ?? '', changed: false } };
  });
}

function applyMockShowCommand(next, payload) {
  const cmd = payload.cmd;
  const shows = next.shows;
  if (payload.saveFirst) next = applyMockShowCommand(next, { cmd: 'saveShow', name: payload.saveName });
  if (cmd === 'newShow') {
    next.shows.current = null;
    next.shows.changed = false;
    next.performance = { ...next.performance, setlist: { ...next.performance.setlist, items: [], currentIndex: -1 }, scenes: [], clips: [], patterns: [], performanceTakes: [] };
    return next;
  }
  if (['captureGig','compareGig','exportGig'].includes(cmd)) {
    if (!shows.current || payload.show!==shows.current.file) return next;
    const entries=mockGigs.get(payload.show) ?? [];
    if (cmd==='captureGig' && String(payload.name).trim()) {
      const row={name:payload.name.trim(),savedAtMs:Date.now(),file:crypto.randomUUID()+'.hostageshow'};
      entries.unshift({row,rig:mockRig(next)});
      mockGigs.set(payload.show,entries);
      shows.gigs=entries.map(e=>e.row);
      shows.comparedGig='';
    } else if (cmd==='compareGig') {
      const saved=entries.find(e=>e.row.file===payload.file);
      if (saved) {
        shows.comparedGig=payload.file;
        shows.gigChanges=Object.entries(mockRig(next)).filter(([k,v])=>JSON.stringify(v)!==JSON.stringify(saved.rig[k])).map(([k])=>k+' changed');
      }
    }
    return next;
  }
  const restore = (file) => {
    const rig = mockShowRigs.get(file);
    if (!rig) return false;
    shows.gigs=(mockGigs.get(file) ?? []).map(e=>e.row);
    shows.comparedGig='';
    const copy = JSON.parse(JSON.stringify(rig));
    next.rack = copy.rack;
    next.performance = copy.performance;
    return true;
  };
  if (cmd === 'setShowChanges') {
    shows.changes = payload.mode === 'save' ? 'save' : 'keep';
    if (shows.changes === 'save' && shows.changed && shows.current) {
      mockShowRigs.set(shows.current.file, mockRig(next));
      shows.changed = false;
    }
    return next;
  }
  if (cmd === 'saveShow') {
    const named = String(payload.name ?? '').trim();
    const name = named || shows.current?.name || '';
    const file = named ? mockShowFile(named) : shows.current?.file ?? '';
    if (!file || !name) return next;
    mockShowRigs.set(file, mockRig(next));
    shows.list = [...shows.list.filter((row) => row.file !== file),
      { name: file.replace(/\.hostageshow$/, ''), file, builtIn: false, savedAtMs: Date.now() }]
      .sort((a, b) => a.name.localeCompare(b.name));
    shows.gigs=(mockGigs.get(file) ?? []).map(e=>e.row);
    shows.comparedGig='';
    shows.current = { name, file, builtIn: false };
    shows.changed = false;
    return next;
  }
  if (cmd === 'openShow' || cmd === 'revertShow') {
    const file = cmd === 'openShow' ? String(payload.file ?? '') : shows.current?.file ?? '';
    const row = shows.list.find((entry) => entry.file === file);
    if (!row || !restore(file)) return next;
    shows.current = { name: cmd === 'revertShow' ? shows.current.name : row.name, file, builtIn: row.builtIn };
    shows.changed = false;
    shows.missing = [];
    return next;
  }
  if (cmd === 'deleteShow') {
    const file = String(payload.file ?? '');
    if (shows.list.some((row) => row.file === file && row.builtIn)) return next;
    mockShowRigs.delete(file);
    shows.list = shows.list.filter((row) => row.file !== file);
    if (shows.current?.file === file) {
      shows.current = null;
      shows.changed = false;
    }
    return next;
  }
  return next;
}

/** As the host notes a save: a command that moved the rig moves the show on from its file — or,
 *  when changes go into the show, into it. */
export function noteMockShowChange(before, after, payload) {
  if (!after.shows.current || MOCK_SHOW_COMMANDS.has(payload?.cmd)) return after;
  if (JSON.stringify([before.rack, before.performance]) === JSON.stringify([after.rack, after.performance])) return after;
  if (after.shows.changes === 'save') {
    mockShowRigs.set(after.shows.current.file, mockRig(after));
    return after;
  }
  return after.shows.changed ? after : { ...after, shows: { ...after.shows, changed: true } };
}

export function applyMockCommand(state, payload) {
  const next=applyMockEdit(state,payload);
  if(!next.rack?.parts) return next;
  const banks=(next.rack.shortcutBanks??[]).map(bank=>{
    const part=next.rack.parts.find(p=>p.partId===bank.partId);
    return {...bank, partId:part?.partId??'',name:bank.customName || part?.pluginName || bank.name};
  }).filter(bank=>bank.partId || next.rack.controllerNavigation.some(r=>r.shortcut>=0 && Math.floor(r.shortcut/5)===bank.index && next.rack.pages.some(p=>p.pageId===r.id)));
  next.rack.shortcutBanks=banks;
  for(const part of next.rack.parts) {
    if(part.hardware || !part.pluginCeId || banks.some(b=>b.partId===part.partId)) continue;
    const used=new Set(controllerPages(next).filter(r=>r.group===0 && r.shortcut>=0).map(r=>Math.floor(r.shortcut/5)));
    banks.forEach(b=>used.add(b.index));
    let index=0;
    while(index<200 && used.has(index)) index++;
    if(index<200) banks.push({index,partId:part.partId,customName:'',name:part.pluginName});
  }
  return next;
}

function applyMockEdit(state, payload) {
  const cmd = payload?.cmd;
  const next = normalizeHostState(state);
  const part = (id) => next.rack.parts.find((p) => p.partId === id);
  const setDockedEditors = (ids) => {
    next.editorOpenPartIds = [...new Set(ids.map(String).filter(Boolean))];
    next.editorOpenPartId = next.editorOpenPartIds.at(-1) ?? '';
  };

  if (cmd === 'setStageLock') {
    if (payload?.enabled === true) next.stageLocked = true;
    else if (payload?._unlockAuthorized === true) next.stageLocked = false;
    return next;
  }
  if (cmd === 'beginStageUnlock' || cmd === 'cancelStageUnlock') return next;
  if (!stageCommandAllowed(next.stageLocked, cmd)) return next;
  if (cmd === 'setTryAsPlayer') {
    if (!next.playerInstalled) next.player = payload?.on === undefined ? !next.player : payload.on === true;
    return next;
  }
  if (next.player && editorOnlyCommand(payload)) return next;
  if (cmd === 'captureCommandSequence') {
    next.sequenceCapturing = payload.enabled;
    if (payload.enabled) next.sequenceCapture = [];
    return next;
  }
  if (cmd === 'setCommandSequence') {
    const {ownerKind,ownerId,songId,index,layer} = payload;
    const songs = next.performance.setlist.items;
    let dest;
    if (ownerKind === 'song') dest = songs.find(s=>s.itemId===ownerId);
    if (ownerKind === 'scene') dest = next.performance.scenes.find(s=>s.sceneId===ownerId);
    if (ownerKind === 'section') dest = (songId ? songs.find(s=>s.itemId===songId)?.sections : next.performance.arrangement.items)?.find(s=>s.itemId===ownerId);
    if (ownerKind === 'switch') {
      const page = next.rack.pages.find(p=>p.pageId===ownerId);
      dest = page?.slots.find(s=>s.kind==='switch' && s.index===index);
      if (page && !dest && index >= 1 && index <= 8) {dest={slotId:surfaceSlotId('switch',index),kind:'switch',index,layer:0}; page.slots.push(dest);}
    }
    if (ownerKind === 'pad') {
      const page = next.rack.pages.find(p=>p.pageId===ownerId);
      dest = page?.slots.find(s=>s.kind==='pad' && s.index===index && s.layer===layer);
      if (page && !dest) {dest={slotId:surfaceSlotId('pad',index,layer),kind:'pad',index,layer}; page.slots.push(dest);}
    }
    if(dest) dest.commandSteps=payload.steps;
    return next;
  }
  if (cmd === 'testCommandSequence') {
    let result = next;
    for (const step of payload.steps) {
      if (step.when && step.when !== 'now') break;
      const action = performancePayload(step.action,step.target,step.value);
      if(action) result = applyMockCommand(result,action);
    }
    return result;
  }
  if (next.sequenceCapturing) {
    const def=performanceCommands.find(d=>d.cmd===cmd && (!d.valueField || payload[d.valueField]!==undefined)
      && Object.entries(d.defaults ?? {}).every(([k,v])=>k==='final' || payload[k]===v));
    if(def) {
      const step={action:def.id,when:'now'};
      if(def.target) step.target=payload[def.targetField];
      if(def.valueField) step.value=payload[def.valueField]/def.scale;
      const last=next.sequenceCapture.at(-1);
      if(def.valueField && last?.action===step.action && last.target===step.target) next.sequenceCapture=next.sequenceCapture.slice(0,-1);
      if(next.sequenceCapture.length<64) next.sequenceCapture=[...next.sequenceCapture,step];
    }
  }
  if (MOCK_SHOW_COMMANDS.has(cmd)) return applyMockShowCommand(next, payload);

  if (cmd === 'startPerformanceRecording') {
    if (next.performance.performanceReplay.state !== 'idle') return next;
    next.performance.performanceRecorder = {
      recording: true,
      name: String(payload.name || `Performance ${next.performance.performanceTakes.length + 1}`),
      elapsedSeconds: 0, midiEventCount: 0, actionCount: 0, truncated: false,
    };
    return next;
  }
  if (cmd === 'cancelPerformanceRecording') {
    next.performance.performanceRecorder = {
      recording: false, name: '', elapsedSeconds: 0, midiEventCount: 0,
      actionCount: 0, truncated: false,
    };
    return next;
  }
  if (cmd === 'finishPerformanceRecording') {
    const recorder = next.performance.performanceRecorder;
    if (!recorder.recording) return next;
    next.performance.performanceTakes.push({
      takeId: nextMockId('mock-performance-take'),
      name: recorder.name,
      createdAt: new Date().toISOString(),
      durationSeconds: Math.max(0.1, recorder.elapsedSeconds),
      midiEventCount: recorder.midiEventCount,
      actionCount: recorder.actionCount,
      truncated: recorder.truncated,
    });
    next.performance.performanceRecorder = {
      recording: false, name: '', elapsedSeconds: 0, midiEventCount: 0,
      actionCount: 0, truncated: false,
    };
    return next;
  }
  if (cmd === 'removePerformanceTake') {
    next.performance.performanceTakes = next.performance.performanceTakes
      .filter((take) => take.takeId !== payload.takeId);
    if (next.performance.performanceReplay.takeId === payload.takeId)
      next.performance.performanceReplay = {
        state: 'idle', takeId: '', name: '', progress: 0, degraded: false,
      };
    return next;
  }
  if (cmd === 'replayPerformanceTake') {
    const take = next.performance.performanceTakes.find(
      (candidate) => candidate.takeId === payload.takeId);
    if (!take || next.performance.performanceRecorder.recording) return next;
    next.performance.performanceReplay = {
      state: 'playing', takeId: take.takeId, name: take.name, progress: 0, degraded: false,
    };
    return next;
  }
  if (cmd === 'stopPerformanceReplay') {
    next.performance.performanceReplay = {
      state: 'idle', takeId: '', name: '', progress: 0, degraded: false,
    };
    return next;
  }

  if (cmd === 'setPluginArtwork' || cmd === 'clearPluginArtwork') {
    // The mock cannot read a file off disk, so it models the one thing the UI reacts to: who
    // is showing a picture of their own. Enough for the buttons to be exercised in a browser.
    const custom = cmd === 'setPluginArtwork';
    for (const list of [next.instruments, next.effectClasses])
      for (const record of list)
        if (record.ceId === payload.ceId) {
          record.artworkSource = custom ? 'custom' : '';
          record.snapshotUrl = custom ? `/plugin-snapshot/mock-${record.ceId}` : '';
        }
    return next;
  }
  if (cmd === 'setCanvasPosition') {
    const positions = next.rack.canvasPositions.filter((c) => c.nodeId !== payload.nodeId);
    positions.push({ nodeId: String(payload.nodeId), x: Number(payload.x) || 0, y: Number(payload.y) || 0 });
    next.rack.canvasPositions = positions;
    return next;
  }
  if (cmd === 'clearCanvasPositions') {
    next.rack.canvasPositions = [];
    return next;
  }
  if (cmd === 'addLiveInput') {
    const partId = nextMockId('mock-part');
    next.rack.parts.push(normalizeHostState({rack:{parts:[{partId, liveInput:true, mute:true,
      audioReturnChannel:0, audioReturnStereo:false, midiChain:[]}]}}).rack.parts[0]);
    next.rack.focusedPartId = partId;
    return next;
  }
  if (cmd === 'listenStrip') {
    const ids = next.product.daw.listenStrips ?? [];
    next.product.daw.listenStrips = !payload.strip ? [] : ids.includes(payload.strip)
      ? ids.filter(id=>id!==payload.strip) : [...ids,payload.strip];
    return next;
  }
  if (cmd === 'setGroupSwitch') {
    const group=next.rack.buses.find(b=>b.busId===payload.strip) ?? next.rack.returns.find(r=>r.returnId===payload.strip);
    if (group && ['mute','solo'].includes(payload.field) && typeof payload.on==='boolean') group[payload.field]=payload.on;
    return next;
  }
  if (cmd === 'clearSolos') {
    for (const p of [...next.rack.parts,...next.rack.buses,...next.rack.returns]) p.solo = false;
    return next;
  }
  if (cmd === 'muteInputs') {
    for (const input of next.rack.parts.filter(p => p.liveInput)) input.mute = true;
    return next;
  }
  if (cmd === 'mapNamedMidi') {
    const target=part(payload.partId);
    if (target?.hardware) {
      target.midiConnection=payload.name;
      for (const p of next.rack.parts.filter(p=>p.midiConnection===payload.name)) {
        p.activeMidiOutputId=payload.port;
        p.midiOutputId=payload.port;
        p.midiOutError=payload.port?'':'Not mapped';
      }
    }
    return next;
  }
  if (cmd === 'mapNamedOutput') {
    const routes = next.product.daw.outputRoutes ??= [];
    routes[payload.slot] = {name:payload.name,physical:payload.slot===0 && payload.physical<0 ? 0 : payload.physical};
    return next;
  }
  if (cmd === 'mapNamedInput') {
    const target = part(payload.partId);
    if (target) {
      target.inputConnection = String(payload.name || '').trim();
      for (const strip of next.rack.parts)
        if (strip.inputConnection === target.inputConnection) strip.audioReturnChannel = payload.channel;
    }
    return next;
  }
  if (cmd === 'setInputChannelStrip') {
    const input = part(payload.partId);
    if (input?.liveInput) {
      const {trimDb,...settings} = payload.settings;
      if (trimDb !== undefined) input.inputTrimDb=trimDb;
      input.channelStrip = {...input.channelStrip,...settings};
    }
    return next;
  }
  if (cmd === 'configureLiveInput') {
    const input = part(payload.partId);
    if (input?.liveInput) {
      input.audioReturnChannel = payload.channel ?? input.audioReturnChannel;
      input.audioReturnStereo = payload.stereo ?? input.audioReturnStereo;
      input.inputTrimDb = payload.trimDb ?? input.inputTrimDb;
    }
    return next;
  }
  if (cmd === 'addPart') {
    const partId = nextMockId('mock-part');
    // A new part starts with the same two modules the native side mints, both idle.
    next.rack.parts.push(normalizeHostState({ rack: { parts: [{ partId, midiChain: [
      { slotId: `${partId}-fx`, type: 'fx' }, { slotId: `${partId}-arp`, type: 'arp' },
    ] }] } }).rack.parts[0]);
    if (!next.rack.focusedPartId) next.rack.focusedPartId = partId;
    return next;
  }
  if (cmd === 'editSelectedParts') {
    const ids = [...new Set(payload.partIds || [])];
    if (ids.some(id => !part(id))) return next;
    if (payload.field === 'effect')
      return ids.reduce((state,chainId) => applyMockCommand(state,{cmd:'addEffect',chainId,ceId:payload.value}),next);
    if (payload.field === 'duplicate') {
      for (const id of ids) {
        const index = next.rack.parts.findIndex(p => p.partId === id);
        const copy = JSON.parse(JSON.stringify(next.rack.parts[index]));
        copy.partId = nextMockId('part');
        for (const effect of copy.effects || []) effect.effectId = nextMockId('effect');
        for (const module of copy.midiChain || []) module.slotId = nextMockId('module');
        next.rack.parts.splice(index + 1, 0, copy);
      }
      return next;
    }
    const fields = {channel:'setPartMidiRules', transpose:'setPartMidiRules', output:'setPartOutputPair', remove:'removePart'};
    if (!Object.hasOwn(fields, payload.field)) return next;
    return ids.reduce((state, partId) => applyMockCommand(state, {cmd:fields[payload.field], partId,
      [payload.field === 'output' ? 'pair' : payload.field]:payload.value}), next);
  }
  if (cmd === 'transferChainBlock') {
    const inserts = payload.kind === 'insert';
    const chains = new Map(next.rack.parts.map(p => [p.partId, inserts ? p.effects : p.midiChain]));
    if (inserts) {
      chains.set('master',next.rack.masterEffects);
      for (const bus of next.rack.buses) chains.set(bus.busId,bus.effects);
      for (const ret of next.rack.returns) chains.set(ret.returnId,ret.effects);
    }
    const from = chains.get(payload.source), to = chains.get(payload.destination);
    const key = inserts ? 'effectId' : 'slotId';
    const index = from?.findIndex(block => block[key] === payload.id) ?? -1;
    if (index < 0 || !to || (!inserts && (to.length >= 8 || to === from)) || (to === from && !payload.copy)) return next;
    const block = payload.copy ? {...from[index],[key]:nextMockId(key)} : from.splice(index,1)[0];
    to.push(block);
    return next;
  }
  if (cmd === 'movePart') {
    const from = next.rack.parts.findIndex((p) => p.partId === payload.partId);
    if (from < 0) return next;
    const to = Math.max(0, Math.min(next.rack.parts.length - 1,
      Math.round(Number(payload.index) || 0)));
    const [moved] = next.rack.parts.splice(from, 1);
    next.rack.parts.splice(to, 0, moved);
    return next;
  }
  if (cmd === 'removePart') {
    next.rack.parts = next.rack.parts.filter((p) => p.partId !== payload.partId);
    // Dependents go back to the keyboard rather than staying wired to nothing.
    for (const p of next.rack.parts)
      if (p.midiSourcePartId === payload.partId) p.midiSourcePartId = '';
    next.rack.layerGroups = next.rack.layerGroups.map((group) => ({
      ...group, members: group.members.filter((member) => member.partId !== payload.partId),
    })).filter((group) => group.members.length >= 2);
    if (next.rack.focusedPartId === payload.partId)
      next.rack.focusedPartId = next.rack.parts[0]?.partId ?? '';
    setDockedEditors(next.editorOpenPartIds.filter((id) => id !== payload.partId));
    return next;
  }
  if (cmd === 'focusPart') {
    if (part(payload.partId)) {
      next.rack.focusedPartId = payload.partId;
      // The docked editor stack is explicit; focus does not add or replace cards.
    }
    return next;
  }
  if (cmd === 'openEditor') {
    if (part(payload.partId)?.hasInstrument) {
      setDockedEditors([...next.editorOpenPartIds, payload.partId]);
      // One editor per processor: docking pulls a floating part back in.
      next.floatingEditorPartIds = next.floatingEditorPartIds.filter((id) => id !== payload.partId);
    }
    return next;
  }
  if (cmd === 'saveModulePreset' || cmd === 'removeModulePreset') {
    const type = canonicalSlotType(String(payload.type ?? ''));
    const name = String(payload.name ?? '').trim().slice(0, 80);
    if (!name || !midiSlotTypes.includes(type)) return next;
    const kept = (next.modulePresets ?? []).filter((p) => !(p.type === type && p.name === name));
    next.modulePresets = cmd === 'saveModulePreset'
      ? [...kept, { type, name, settings: JSON.parse(JSON.stringify(payload.settings ?? {})) }] : kept;
    return next;
  }
  if (cmd === 'setPartKey') {
    const target = part(payload.partId);
    if (!target) return next;
    if ('root' in payload) target.keyRoot = clampInt(payload.root, 0, 11, target.keyRoot);
    if ('scale' in payload) target.keyScale = String(payload.scale);
    return next;
  }
  if (cmd === 'saveResponseProfile' || cmd === 'removeResponseProfile') {
    const name = String(payload.name ?? '').trim().slice(0, 80);
    if (!name) return next;
    const kept = (next.responseProfiles ?? []).filter((profile) => profile.name !== name);
    next.responseProfiles = cmd === 'saveResponseProfile'
      ? [...kept, normalizeResponseProfile({ ...payload, name })]
      : kept;
    return next;
  }
  if (cmd === 'floatEditor') {
    const effectTargets = [...next.rack.masterEffects,
                           ...next.rack.parts.flatMap((p) => p.effects),
                           ...next.rack.returns.flatMap((r) => r.effects)];
    const isLiveEffect = effectTargets.some((e) => e.effectId === payload.partId && e.hasProcessor);
    if (part(payload.partId)?.hasInstrument || isLiveEffect) {
      setDockedEditors(next.editorOpenPartIds.filter((id) => id !== payload.partId));
      if (!next.floatingEditorPartIds.includes(payload.partId))
        next.floatingEditorPartIds = [...next.floatingEditorPartIds, payload.partId];
    }
    return next;
  }
  if (cmd === 'closeEditorWindow') {
    next.floatingEditorPartIds = next.floatingEditorPartIds.filter((id) => id !== payload.partId);
    return next;
  }
  if (cmd === 'closeEditor') {
    setDockedEditors(payload.partId
      ? next.editorOpenPartIds.filter((id) => id !== payload.partId)
      : []);
    return next;
  }
  if (cmd === 'loadInstrument') {
    let target = part(payload.partId);
    // The native rule, mirrored: no part named means "into a new part", so the first click an
    // empty rack sees actually does something. An explicit unknown id is still a stale UI.
    if (!target && !payload.partId) {
      target = {
        partId: `mock-part-${next.rack.parts.length + 1}`,
        pluginCeId: '', pluginName: '', pluginVendor: '', hasInstrument: false,
        unresolved: false, outputPair: 0,
        enabled: true, mute: false, solo: false, volume: 1, pan: 0,
        midi: { channel: 0, lowNote: 0, highNote: 127, lowVelocity: 1, highVelocity: 127, transpose: 0 },
        midiFx: { transpose: 0, constrainToScale: false, scaleType: 'major', scaleRoot: 0,
                  chordMode: 'off', velocityScale: 1, fixedVelocity: 0 },
        arp: { enabled: false, mode: 'up', rate: 4, gate: 0.8, octaves: 1, swing: 0, latch: false },
        effects: [], sends: [], extraOuts: [],
      };
      next.rack.parts.push(target);
      next.rack.focusedPartId = target.partId;
    }
    const instrument = next.instruments.find((i) => i.ceId === payload.ceId);
    if (target && instrument) {
      target.pluginCeId = instrument.ceId;
      target.pluginName = instrument.name;
      target.pluginVendor = instrument.vendor;
      applyRackPlacement(next.rack.parts, target, payload.placement);
      target.hasInstrument = true;
      target.unresolved = false;
    }
    return next;
  }
  if (cmd === 'unloadInstrument') {
    const target = part(payload.partId);
    if (target) { target.hasInstrument = false; target.unresolved = target.pluginCeId !== ''; }
    setDockedEditors(next.editorOpenPartIds.filter((id) => id !== payload.partId));
    return next;
  }
  if (cmd === 'setPartMixer') {
    const target = part(payload.partId);
    if (target)
      for (const key of ['enabled', 'mute', 'solo', 'volume', 'pan', 'insertBlend', 'duckSourcePartId', 'duckDepthDb'])
        if (payload[key] !== undefined) target[key] = payload[key];
    return next;
  }
  if (cmd === 'setControlScreenSkin') {
    next.surfacePages.skin = payload.skin;
    return next;
  }
  if (cmd === 'soundcheckOnSurface' || cmd === 'layersOnSurface' || cmd === 'discoverOnSurface' || cmd === 'cueOnSurface'
      || cmd === 'changesOnSurface' || cmd === 'metersOnSurface' || cmd === 'liveOnSurface') {
    const key = { soundcheckOnSurface: 'soundcheck', layersOnSurface: 'layers', discoverOnSurface: 'discover',
                  cueOnSurface: 'cue', changesOnSurface: 'changes', metersOnSurface: 'meters',
                  liveOnSurface: 'live' }[cmd];
    next.surfacePages[key] = payload.on === undefined ? !next.surfacePages[key] : payload.on === true;
    if (key === 'soundcheck' && next.surfacePages.soundcheck) return applyMockCommand(next, { cmd: 'checkSetlistSoundcheck' });
    return next;
  }
  if (cmd === 'checkSetlistSoundcheck') {
    // References only, as the host checks them: a song is ready unless its rig or scene is gone.
    const now = Date.now();
    const kept = new Map(next.soundcheck.entries.map((row) => [row.itemId, row]));
    next.soundcheck.entries = next.performance.setlist.items.map((item) => ({
      measured: false, measuredAt: 0, peak: 0, rms: 0, seconds: 0, error: '',
      ...kept.get(item.itemId),
      itemId: item.itemId, checkedAt: now, basis: 'Current rig at check time',
      issues: item.missing ? ['Rack capture is missing from the Library.'] : [],
    }));
    return next;
  }
  if (cmd === 'setPartMidiRules') {
    const target = part(payload.partId);
    if (target)
      for (const key of ['channel', 'keyLow', 'keyHigh', 'velocityLow', 'velocityHigh', 'transpose'])
        if (payload[key] !== undefined) target[key] = Number(payload[key]);
    return next;
  }
  if (cmd === 'importScalaTuning') {
    try {
      const imported = parseScalaTuning(payload.text, payload.sourceName);
      const current = next.rack.microtuning;
      next.rack.microtuning = normalizeMicrotuning({ ...imported,
        rootMidiNote: current.rootMidiNote,
        referenceMidiNote: current.referenceMidiNote,
        referenceFrequency: current.referenceFrequency,
        mtsDeviceId: current.mtsDeviceId,
        mtsProgram: current.mtsProgram,
      });
      for (const target of next.rack.parts) target.microtuningError = '';
    } catch { /* The native app reports the parser error; browser preview keeps the old table. */ }
    return next;
  }
  if (cmd === 'resetMicrotuning') {
    const { mtsDeviceId, mtsProgram } = next.rack.microtuning;
    next.rack.microtuning = normalizeMicrotuning({ mtsDeviceId, mtsProgram });
    for (const target of next.rack.parts) target.microtuningError = '';
    return next;
  }
  if (cmd === 'setMicrotuning') {
    next.rack.microtuning = normalizeMicrotuning({ ...next.rack.microtuning, ...payload,
      degreesCents: next.rack.microtuning.degreesCents,
    });
    for (const target of next.rack.parts) target.microtuningError = '';
    return next;
  }
  if (cmd === 'setPartMicrotuning') {
    const target = part(payload.partId);
    if (target) {
      target.microtuningEnabled = payload.enabled === true;
      target.microtuningError = target.microtuningEnabled && next.rack.microtuning.enabled
        && ((!target.hardware && !target.hasInstrument)
          || (target.hardware && !target.midiOutputId))
        ? (target.hardware ? 'Choose a MIDI output before sending this tuning.'
                           : 'Load an instrument before sending this tuning.') : '';
    }
    return next;
  }
  if (cmd === 'sendMicrotuning') {
    const targets = payload.partId ? [part(payload.partId)].filter(Boolean)
      : next.rack.parts.filter((target) => target.microtuningEnabled);
    for (const target of targets) {
      target.microtuningError = !target.microtuningEnabled
        ? 'Microtuning is not enabled for that part.'
        : target.hardware && !target.midiOutputId
        ? 'Choose a MIDI output before sending this tuning.'
        : !target.hardware && !target.hasInstrument
        ? 'Load an instrument before sending this tuning.' : '';
    }
    return next;
  }
  if (cmd === 'clearQuarantine') {
    const module = next.modules.find((m) => m.path === payload.modulePath);
    if (module) { module.quarantined = false; module.failureCount = 0; module.lastFailureReason = ''; }
    return next;
  }
  if (cmd === 'addScanPath') {
    if (payload.path && !next.scanPaths.includes(payload.path)) next.scanPaths.push(payload.path);
    return next;
  }
  if (cmd === 'browseScanPath') {
    // No native dialog in a plain browser; stand in with a fixed choice so the flow demos.
    if (!next.scanPaths.includes('D:\\Browsed VST3s')) next.scanPaths.push('D:\\Browsed VST3s');
    return next;
  }
  if (cmd === 'addEffect') {
    const effectClass = next.effectClasses.find((c) => c.ceId === payload.ceId);
    if (!effectClass) return next;
    const slot = normalizeHostState({ rack: { masterEffects: [{
      effectId: nextMockId('mock-fx'),
      pluginCeId: effectClass.ceId, pluginName: effectClass.name, pluginVendor: effectClass.vendor,
      hasProcessor: true, builtIn: effectClass.builtIn,
      mix: next.rack.returns.some((r) => r.returnId === payload.chainId) ? 1 : BUILT_IN_EFFECTS[effectClass.ceId]?.mix ?? 1,
    }] } }).rack.masterEffects[0];
    if (payload.chainId === 'master') next.rack.masterEffects.push(slot);
    else if (part(payload.chainId)) part(payload.chainId).effects.push(slot);
    else if (next.rack.returns.some((r) => r.returnId === payload.chainId))
      next.rack.returns.find((r) => r.returnId === payload.chainId).effects.push(slot);
    // A bus is an effect chain too, as it is in the host (InstrumentRackHost::chainFor).
    else next.rack.buses.find((b) => b.busId === payload.chainId)?.effects.push(slot);
    if (Number.isInteger(payload.index))
      return applyMockCommand(next, {cmd:'moveEffect',effectId:slot.effectId,index:payload.index});
    return next;
  }
  if (cmd === 'openEffectEditor') {
    const effects = [next.rack.masterEffects, ...next.rack.parts.map((p) => p.effects),
                     ...next.rack.returns.map((r) => r.effects), ...next.rack.buses.map((b) => b.effects)].flat();
    if (effects.some((effect) => effect.effectId === payload.effectId && effect.hasProcessor)) {
      setDockedEditors([...next.editorOpenPartIds, payload.effectId]);
      next.floatingEditorPartIds = next.floatingEditorPartIds
        .filter((id) => id !== payload.effectId);
    }
    return next;
  }
  if (cmd === 'setInsertLane') {
    for (const part of next.rack.parts) {
      const effect = part.effects.find(e => e.effectId === payload.effectId);
      if (effect) effect.laneB = payload.laneB === true;
    }
    return next;
  }
  if (cmd === 'removeEffect' || cmd === 'setEffectMix' || cmd === 'setEffectFailSilent' || cmd === 'setEffectBypassed' || cmd === 'moveEffect') {
    const chains = [next.rack.masterEffects, ...next.rack.parts.map((p) => p.effects),
                    ...next.rack.returns.map((r) => r.effects), ...next.rack.buses.map((b) => b.effects)];
    for (const chain of chains) {
      const index = chain.findIndex((e) => e.effectId === payload.effectId);
      if (index < 0) continue;
      if (cmd === 'removeEffect') {
        chain.splice(index, 1);
        setDockedEditors(next.editorOpenPartIds.filter((id) => id !== payload.effectId));
        next.floatingEditorPartIds = next.floatingEditorPartIds
          .filter((id) => id !== payload.effectId);
      }
      else if (cmd === 'setEffectMix') chain[index].mix = payload.mix;
      else if (cmd === 'setEffectFailSilent') chain[index].failSilent = payload.silent === true;
      else if (cmd === 'setEffectBypassed') chain[index].bypassed = payload.bypassed === true;
      else chain.splice(Math.max(0, Math.min(chain.length - 1, Number(payload.index ?? 0))), 0,
                        ...chain.splice(index, 1));
      break;
    }
    return next;
  }
  if (cmd === 'addReturn') {
    next.rack.returns.push(normalizeHostState({ rack: { returns: [{
      returnId: nextMockId('mock-return'),
      name: payload.name || `Return ${next.rack.returns.length + 1}`,
    }] } }).rack.returns[0]);
    return next;
  }
  if (cmd === 'removeReturn') {
    next.rack.returns = next.rack.returns.filter((r) => r.returnId !== payload.returnId);
    // The native rule, mirrored: stranded sends are dropped, never kept dangling.
    for (const p of next.rack.parts)
      p.sends = p.sends.filter((s) => s.returnId !== payload.returnId);
    return next;
  }
  if (cmd === 'renameReturn') {
    const ret = next.rack.returns.find((r) => r.returnId === payload.returnId);
    if (ret) ret.name = String(payload.name ?? ret.name);
    return next;
  }
  if (cmd === 'setReturnOutput') {
    const chain = next.rack.returns.find(r => r.returnId === payload.returnId);
    if (chain) chain.outputPair = payload.pair;
    return next;
  }
  if (cmd === 'setPreFaderSend') {
    const target = part(payload.partId);
    if (!target) return next;
    const send = target.sends.find(s => s.returnId === payload.returnId);
    if (send) send.preFader = payload.pre;
    else target.sends.push({returnId:payload.returnId,level:0,preFader:payload.pre});
    return next;
  }
  if (cmd === 'setReturnLevel') {
    const ret = next.rack.returns.find((r) => r.returnId === payload.returnId);
    if (ret) ret.level = Math.min(2, Math.max(0, Number(payload.level ?? 1)));
    return next;
  }
  if (cmd === 'setMonitorPan') {
    const target=part(payload.partId);
    const chain=next.rack.returns.find(r=>r.returnId===payload.returnId);
    if (!target || !(chain?.outputPair>0) || !Number.isFinite(payload.pan) || Math.abs(payload.pan)>1) return next;
    const send=target.sends.find(s=>s.returnId===chain.returnId);
    if (send) Object.assign(send,{pan:payload.pan,preFader:true});
    else target.sends.push({returnId:chain.returnId,level:0,preFader:true,pan:payload.pan});
    return next;
  }
  if (cmd === 'setSendLevel') {
    const target = part(payload.partId);
    const chain = next.rack.returns.find(r => r.returnId === payload.returnId);
    if (!target || !chain || (payload.monitorMix && !(chain.outputPair > 0))) return next;
    const level = Math.min(2, Math.max(0, Number(payload.level ?? 0)));
    const send = target.sends.find((s) => s.returnId === payload.returnId);
    if (send) {
      send.level = level;
      if (payload.monitorMix) send.preFader = true;
    } else target.sends.push({ returnId: payload.returnId, level, preFader: !!payload.monitorMix });
    return next;
  }
  if (cmd === 'setExtraOut') {
    const target = part(payload.partId);
    const pairIndex = Number(payload.pairIndex ?? 0);
    if (!target || pairIndex < 1) return next;
    const gain = Math.min(2, Math.max(0, Number(payload.gain ?? 1)));
    const extra = target.extraOuts.find((o) => o.pairIndex === pairIndex);
    if (extra) {extra.gain=gain;for(const key of ["label","pan","sendLevel","sendReturn"])if(key in payload)extra[key]=payload[key];}
    else target.extraOuts.push({ pairIndex, gain });
    return next;
  }
  if (cmd === 'removeExtraOut') {
    const target = part(payload.partId);
    if (target) target.extraOuts = target.extraOuts.filter((o) => o.pairIndex !== Number(payload.pairIndex));
    return next;
  }
  if (cmd === 'setHardwareConfig') {
    const target = part(payload.partId);
    if (!target) return next;
    target.hardware = true;
    target.hasInstrument = false;
    for (const key of ['midiOutputId', 'midiOutputName', 'deviceProfileId'])
      if (payload[key] !== undefined) target[key] = String(payload[key]);
    for (const key of ['midiOutChannel', 'audioReturnChannel', 'programBank', 'programNumber'])
      if (payload[key] !== undefined) target[key] = Number(payload[key]);
    if (payload.audioReturnStereo !== undefined) target.audioReturnStereo = payload.audioReturnStereo === true;
    // Where this synth's patches are filed, as native derives it: the profile, else the port.
    target.hardwarePatchTarget = `hw:${String(target.deviceProfileId || target.midiOutputName || '').trim().toLowerCase()}`;
    // The port-gone diagnostic, mirrored against the mock device list.
    target.midiOutError = target.midiOutputId
      && !['mock-out-1', 'mock-out-2'].includes(target.midiOutputId)
      ? 'No such MIDI output.' : '';
    return next;
  }
  if (cmd === 'setPluginMidiOutput') {
    const target = part(payload.partId);
    if (!target || target.hardware || target.liveInput) return next;
    target.pluginMidiOutputId = String(payload.midiOutputId ?? '');
    target.pluginMidiOutputName = target.pluginMidiOutputId ? String(payload.midiOutputName ?? '') : '';
    const known = ['mock-out-1', 'mock-out-2'].includes(target.pluginMidiOutputId);
    target.activePluginMidiOutputId = known ? target.pluginMidiOutputId : '';
    target.pluginMidiOutError = target.pluginMidiOutputId && !known ? 'No such MIDI output.' : '';
    return next;
  }
  if (cmd === 'clearHardware') {
    const target = part(payload.partId);
    if (target) { target.hardware = false; target.midiOutError = ''; target.hardwarePatchTarget = ''; }
    return next;
  }
  if (cmd === 'sendHardwareProgram') {
    return next; // nothing observable in the browser — the port lives with the native side
  }
  if (cmd === 'finishHardwarePatchCapture') {
    const target = part(payload.partId);
    if (target && mockPatchBytes > 0) {
      target.hardwarePatchName = String(payload.name || 'Captured patch');
      target.hardwarePatchBytes = mockPatchBytes;
    }
    return next;
  }
  if (cmd === 'clearHardwarePatch') {
    const target = part(payload.partId);
    if (target) { target.hardwarePatchName = ''; target.hardwarePatchBytes = 0; }
    return next;
  }
  if (cmd === 'setHardwareRestorePolicy') {
    const target = part(payload.partId);
    if (target && ['ask', 'always', 'never'].includes(payload.policy))
      target.hardwareRestore = payload.policy;
    return next;
  }
  if (cmd === 'setHardwareHandshake') {
    const target = part(payload.partId);
    if (!target?.hardware) return next;
    const setting = normalizeHandshakeSetting(payload);
    target.hardwareHandshake = setting;
    // The preview cannot hear a synth; it resolves the way the native side does, by name.
    const preset = (id) => next.hardwareHandshakes.find((h) => h.id === id);
    const portName = String(target.midiOutputName ?? '').toLowerCase();
    let resolved = { active: false, id: '', name: '', source: 'none' };
    if (setting.mode === 'custom' && (setting.ack.length || setting.refuse.length))
      resolved = { active: true, id: 'custom', name: 'Custom', source: 'custom' };
    else if (setting.mode === 'auto' && portName.includes('amyboard') && preset('amyboard'))
      resolved = { active: true, id: 'amyboard', name: preset('amyboard').name, source: 'auto' };
    else if (preset(setting.mode))
      resolved = { active: true, id: setting.mode, name: preset(setting.mode).name, source: 'chosen' };
    const amy = resolved.id === 'amyboard';
    resolved.asksForPatch = amy || (setting.mode === 'custom' && setting.dumpRequest !== '');
    resolved.converts = amy;
    target.hardwareHandshakeResolved = resolved;
    return next;
  }
  if (cmd === 'captureHardwarePatch' || cmd === 'cancelHardwarePatchCapture'
      || cmd === 'sendHardwarePatch') {
    return next; // the sysex itself only exists natively; the arming lives in the store
  }
  if (cmd === 'movePartLayerGroup') {
    const target = part(payload.partId);
    const groups = next.rack.layerGroups;
    const destination = groups.find(g=>g.layerGroupId===payload.layerGroupId);
    if (!target || target.liveInput || target.midiSourcePartId || (payload.layerGroupId && !destination)) return next;
    const source = groups.find(g=>g.members.some(m=>m.partId===target.partId));
    if (source===destination || destination?.members.length>=8) return next;
    if (destination) destination.members.push({partId:target.partId,partName:target.pluginName,
      minimum:0,maximum:1,crossfade:0,resolved:true});
    if (source) {
      source.members=source.members.filter(m=>m.partId!==target.partId);
      if (source.members.length<2) next.rack.layerGroups=groups.filter(g=>g!==source);
    }
    return next;
  }
  if (cmd === 'addLayerGroup') {
    if (next.rack.layerGroups.length >= 32) return next;
    const claimed = new Set(next.rack.layerGroups.flatMap(
      (group) => group.members.map((member) => member.partId)));
    const requested = Array.isArray(payload.partIds) ? payload.partIds.map(String) : [];
    const eligible = (requested.length > 0 ? requested
      : next.rack.parts.map((candidate) => candidate.partId))
      .filter((partId, index, all) => all.indexOf(partId) === index && !claimed.has(partId)
        && part(partId) && !part(partId).liveInput && !part(partId).midiSourcePartId).slice(0, 8);
    if (eligible.length < 2) return next;
    const method = payload.method;
    if (method && (eligible.length !== 2 || !['key','velocity','controller','turns'].includes(method))) return next;
    const blend = method && method !== 'turns';
    next.rack.layerGroups.push(normalizeHostState({ rack: { layerGroups: [{
      layerGroupId: nextMockId('mock-layer'),
      name: payload.name || `Layer ${next.rack.layerGroups.length + 1}`,
      allocation: method === 'turns' ? 'roundRobin' : 'all',
      source: method === 'controller' ? 'cc' : method === 'key' ? 'key' : 'velocity', controller: method==='controller' ? 1 : 11,
      members: eligible.slice(0, requested.length > 0 ? 8 : 2).map((partId,index) => ({
        partId, partName: part(partId)?.pluginName || 'Empty part', minimum: blend && index === 1 ? .5 : 0, maximum: blend && index === 0 ? .5 : 1, crossfade:blend ? .06 : 0,
      })),
    }] } }).rack.layerGroups[0]);
    return next;
  }
  if (cmd === 'removeLayerGroup') {
    next.rack.layerGroups = next.rack.layerGroups.filter(
      (group) => group.layerGroupId !== payload.layerGroupId);
    return next;
  }
  if (cmd === 'setLayerGroup') {
    const group = next.rack.layerGroups.find(
      (candidate) => candidate.layerGroupId === payload.layerGroupId);
    if (!group) return next;
    if (payload.name !== undefined) group.name = String(payload.name).slice(0, 80);
    if (payload.enabled !== undefined) group.enabled = payload.enabled === true;
    if (['all', 'roundRobin', 'leastBusy'].includes(payload.allocation))
      group.allocation = payload.allocation;
    if (['velocity', 'key', 'cc', 'expression', 'macro'].includes(payload.source))
      group.source = payload.source;
    if (payload.controller !== undefined)
      group.controller = Math.max(0, Math.min(127, Math.round(Number(payload.controller) || 0)));
    if (payload.macroId !== undefined) group.macroId = String(payload.macroId);
    if (group.source !== 'macro') group.macroId = '';
    return next;
  }
  if (cmd === 'addLayerMember') {
    const group = next.rack.layerGroups.find(
      (candidate) => candidate.layerGroupId === payload.layerGroupId);
    const target = part(payload.partId);
    const claimedElsewhere = next.rack.layerGroups.some((candidate) => candidate !== group
      && candidate.members.some((member) => member.partId === payload.partId));
    if (!group || !target || target.midiSourcePartId || claimedElsewhere
        || group.members.some((member) => member.partId === payload.partId)
        || group.members.length >= 8) return next;
    group.members.push({ partId: target.partId, partName: target.pluginName || 'Empty part',
                         minimum: 0, maximum: 1, crossfade: 0, resolved: true });
    return next;
  }
  if (cmd === 'removeLayerMember' || cmd === 'setLayerMember') {
    const group = next.rack.layerGroups.find(
      (candidate) => candidate.layerGroupId === payload.layerGroupId);
    const member = group?.members.find((candidate) => candidate.partId === payload.partId);
    if (!group || !member) return next;
    if (cmd === 'removeLayerMember') {
      group.members = group.members.filter((candidate) => candidate.partId !== payload.partId);
      if (group.members.length < 2)
        next.rack.layerGroups = next.rack.layerGroups.filter((candidate) => candidate !== group);
      return next;
    }
    if (['velocity','key'].includes(payload.playedSource)) Object.assign(group,{source:payload.playedSource,macroId:''});
    if (payload.minimum !== undefined)
      member.minimum = Math.max(0, Math.min(1, Number(payload.minimum) || 0));
    if (payload.maximum !== undefined)
      member.maximum = Math.max(0, Math.min(1, Number(payload.maximum) || 0));
    if (member.minimum > member.maximum)
      [member.minimum, member.maximum] = [member.maximum, member.minimum];
    if (payload.crossfade !== undefined)
      member.crossfade = Math.max(0, Math.min(0.5, Number(payload.crossfade) || 0));
    return next;
  }
  if (cmd === 'addMacro') {
    next.rack.macros.push(normalizeHostState({ rack: { macros: [{
      macroId: nextMockId('mock-macro'),
      name: payload.name || `Macro ${next.rack.macros.length + 1}`,
    }] } }).rack.macros[0]);
    return next;
  }
  if (cmd === 'removeMacro') {
    next.rack.macros = next.rack.macros.filter((m) => m.macroId !== payload.macroId);
    for (const group of next.rack.layerGroups)
      if (group.source === 'macro' && group.macroId === payload.macroId)
        Object.assign(group, { source: 'velocity', macroId: '' });
    const destinations = new Set();
    for (const route of next.rack.modulationRoutes)
      if ((route.sourceType === 'macro' && route.sourceId === payload.macroId)
          || (route.targetId === payload.macroId && route.parameterId === '@macro')) {
        route.sourceValue = 0;
        route.resolved = false;
        if (route.sourceType === 'macro')
          destinations.add(`${route.targetId}\n${route.parameterId}`);
      }
    for (const destination of destinations) {
      const [targetId, parameterId] = destination.split('\n');
      applyMockModulationTarget(next.rack, targetId, parameterId);
    }
    return next;
  }
  if (cmd === 'renameMacro') {
    const macro = next.rack.macros.find((m) => m.macroId === payload.macroId);
    if (macro) macro.name = String(payload.name ?? macro.name);
    return next;
  }
  if (cmd === 'setMacroValue') {
    const macro = next.rack.macros.find((m) => m.macroId === payload.macroId);
    if (macro) {
      const value = Math.min(1, Math.max(0, Number(payload.value ?? 0)));
      const incoming = next.rack.modulationRoutes.filter(
        (route) => route.targetId === macro.macroId && route.parameterId === '@macro');
      for (const route of incoming) route.baseValue = value;
      if (incoming.length > 0) applyMockModulationTarget(next.rack, macro.macroId, '@macro');
      else writeMockVirtualTarget(next.rack, macro.macroId, '@macro', value);
    }
    return next;
  }
  if (cmd === 'addMacroTarget' || cmd === 'removeMacroTarget' || cmd === 'setMacroTargetOptions') {
    const macro = next.rack.macros.find((m) => m.macroId === payload.macroId);
    if (!macro) return next;
    if (cmd === 'removeMacroTarget') {
      macro.targets = macro.targets.filter(
        (t) => !(t.targetId === payload.targetId && t.parameterId === payload.parameterId));
    } else if (cmd === 'setMacroTargetOptions') {
      const target = macro.targets.find(
        (t) => t.targetId === payload.targetId && t.parameterId === payload.parameterId);
      if (target) {
        if (payload.rangeMin !== undefined)
          target.rangeMin = Math.max(0, Math.min(1, Number(payload.rangeMin) || 0));
        if (payload.rangeMax !== undefined)
          target.rangeMax = Math.max(0, Math.min(1, Number(payload.rangeMax) || 0));
        if (payload.inverted !== undefined) target.inverted = payload.inverted === true;
        if (target.rangeMin > target.rangeMax)
          [target.rangeMin, target.rangeMax] = [target.rangeMax, target.rangeMin];
      }
    } else if (!macro.targets.some((t) => t.targetId === payload.targetId && t.parameterId === payload.parameterId)) {
      macro.targets.push({
        targetId: String(payload.targetId ?? ''),
        parameterId: String(payload.parameterId ?? ''),
        targetName: part(payload.targetId)?.pluginName
          ?? [...next.rack.masterEffects, ...next.rack.parts.flatMap((p) => p.effects),
              ...next.rack.returns.flatMap((r) => r.effects)]
               .find((e) => e.effectId === payload.targetId)?.pluginName
          ?? '',
        displayName: mockBindingName(payload.parameterId, next.rack),
        rangeMin: 0, rangeMax: 1, inverted: false, resolved: true,
      });
    }
    return next;
  }
  if (cmd === 'addMidiLfo') {
    if (next.rack.midiLfos.length >= 32) return next;
    next.rack.midiLfos.push(normalizeHostState({ rack: { midiLfos: [{
      lfoId: nextMockId('mock-lfo'),
      name: String(payload.name ?? '') || `LFO ${next.rack.midiLfos.length + 1}`,
    }] } }).rack.midiLfos[0]);
    return advanceMockMidiLfos(next, 0);
  }
  if (cmd === 'setMidiLfo' || cmd === 'resetMidiLfo') {
    const lfo = next.rack.midiLfos.find((candidate) => candidate.lfoId === payload.lfoId);
    if (!lfo) return next;
    if (cmd === 'resetMidiLfo') {
      lfo._cycles = 0;
      lfo.phase = lfo.phaseOffset;
      return advanceMockMidiLfos(next, 0);
    }
    if (payload.name !== undefined && String(payload.name).trim()) lfo.name = String(payload.name).trim();
    if (payload.shape !== undefined
        && ['sine', 'triangle', 'sawUp', 'sawDown', 'square', 'sampleHold'].includes(payload.shape))
      lfo.shape = payload.shape;
    if (payload.enabled !== undefined) lfo.enabled = payload.enabled === true;
    if (payload.sync !== undefined) lfo.sync = payload.sync === true;
    if (payload.rateHz !== undefined) lfo.rateHz = Math.max(0.01, Math.min(40, Number(payload.rateHz) || 1));
    if (payload.syncBeats !== undefined) lfo.syncBeats = Math.max(0.03125, Math.min(64, Number(payload.syncBeats) || 1));
    if (payload.phaseOffset !== undefined) lfo.phaseOffset = Math.max(0, Math.min(1, Number(payload.phaseOffset) || 0));
    if (payload.minimum !== undefined) lfo.minimum = Math.max(0, Math.min(1, Number(payload.minimum) || 0));
    if (payload.maximum !== undefined) lfo.maximum = Math.max(0, Math.min(1, Number(payload.maximum) || 0));
    if (lfo.minimum > lfo.maximum) [lfo.minimum, lfo.maximum] = [lfo.maximum, lfo.minimum];
    return advanceMockMidiLfos(next, 0);
  }
  if (cmd === 'removeMidiLfo') {
    next.rack.midiLfos = next.rack.midiLfos.filter((lfo) => lfo.lfoId !== payload.lfoId);
    const destinations = new Set();
    for (const route of next.rack.modulationRoutes)
      if (route.sourceType === 'lfo' && route.sourceId === payload.lfoId) {
        route.sourceValue = 0;
        route.resolved = false;
        destinations.add(`${route.targetId}\n${route.parameterId}`);
      }
    for (const destination of destinations) {
      const [targetId, parameterId] = destination.split('\n');
      applyMockModulationTarget(next.rack, targetId, parameterId);
    }
    return next;
  }
  if (cmd === 'addMidiLfoOutput') {
    const lfo = next.rack.midiLfos.find((candidate) => candidate.lfoId === payload.lfoId);
    const target = part(payload.targetPartId);
    if (!lfo || !target?.hardware || lfo.outputs.length >= 32) return next;
    const type = ['cc', 'nrpn', 'sysex'].includes(payload.type) ? payload.type : 'cc';
    lfo.outputs.push({
      outputId: nextMockId('mock-lfo-out'),
      type,
      targetPartId: String(payload.targetPartId),
      targetName: target.midiOutputName || target.pluginName || 'Hardware part',
      channel: Math.max(1, Math.min(16, Number(payload.channel ?? 1) || 1)),
      number: Math.max(0, Math.min(type === 'nrpn' ? 16383 : 127,
                                  Number(payload.number ?? 1) || 0)),
      sysexTemplate: String(payload.sysexTemplate ?? 'F0 7D {value7} F7'),
      enabled: false,
      resolved: true,
    });
    return next;
  }
  if (cmd === 'setMidiLfoOutput' || cmd === 'removeMidiLfoOutput') {
    const lfo = next.rack.midiLfos.find((candidate) => candidate.lfoId === payload.lfoId);
    if (!lfo) return next;
    if (cmd === 'removeMidiLfoOutput') {
      lfo.outputs = lfo.outputs.filter((output) => output.outputId !== payload.outputId);
      return next;
    }
    const output = lfo.outputs.find((candidate) => candidate.outputId === payload.outputId);
    if (!output) return next;
    if (payload.type !== undefined && ['cc', 'nrpn', 'sysex'].includes(payload.type)) output.type = payload.type;
    if (payload.targetPartId !== undefined) output.targetPartId = String(payload.targetPartId);
    if (payload.channel !== undefined) output.channel = Math.max(1, Math.min(16, Number(payload.channel) || 1));
    if (payload.number !== undefined) output.number = Math.max(0, Math.min(output.type === 'nrpn' ? 16383 : 127,
                                                                          Number(payload.number) || 0));
    if (payload.sysexTemplate !== undefined) output.sysexTemplate = String(payload.sysexTemplate);
    if (payload.enabled !== undefined) output.enabled = payload.enabled === true;
    const target = part(output.targetPartId);
    output.resolved = target?.hardware === true;
    output.targetName = target?.midiOutputName || target?.pluginName || '';
    return next;
  }
  if (cmd === 'addEnvelope') {
    if (next.rack.envelopes.length >= 32) return next;
    next.rack.envelopes.push(normalizeHostState({ rack: { envelopes: [{
      envelopeId: nextMockId('mock-envelope'),
      name: String(payload.name ?? '') || `Envelope ${next.rack.envelopes.length + 1}`,
    }] } }).rack.envelopes[0]);
    return next;
  }
  if (cmd === 'setEnvelope') {
    const envelope = next.rack.envelopes.find((candidate) => candidate.envelopeId === payload.envelopeId);
    if (!envelope) return next;
    if (payload.name !== undefined && String(payload.name).trim()) envelope.name = String(payload.name).trim();
    if (payload.enabled !== undefined) envelope.enabled = payload.enabled === true;
    if (payload.channel !== undefined) envelope.channel = Math.max(0, Math.min(16, Number(payload.channel) || 0));
    if (payload.noteLow !== undefined) envelope.noteLow = Math.max(0, Math.min(127, Number(payload.noteLow) || 0));
    if (payload.noteHigh !== undefined) envelope.noteHigh = Math.max(0, Math.min(127, Number(payload.noteHigh) || 0));
    if (envelope.noteLow > envelope.noteHigh)
      [envelope.noteLow, envelope.noteHigh] = [envelope.noteHigh, envelope.noteLow];
    if (payload.retrigger !== undefined) envelope.retrigger = payload.retrigger === true;
    if (payload.attackMs !== undefined) envelope.attackMs = Math.max(0, Math.min(60000, Number(payload.attackMs) || 0));
    if (payload.decayMs !== undefined) envelope.decayMs = Math.max(0, Math.min(60000, Number(payload.decayMs) || 0));
    if (payload.sustain !== undefined) envelope.sustain = Math.max(0, Math.min(1, Number(payload.sustain) || 0));
    if (payload.releaseMs !== undefined) envelope.releaseMs = Math.max(0, Math.min(60000, Number(payload.releaseMs) || 0));
    if (payload.curve !== undefined) envelope.curve = Math.max(-1, Math.min(1, Number(payload.curve) || 0));
    if (payload.velocityAmount !== undefined)
      envelope.velocityAmount = Math.max(0, Math.min(1, Number(payload.velocityAmount) || 0));
    if (!envelope.enabled) {
      envelope.stage = 'idle'; envelope.value = 0; envelope.gate = false;
      envelope.stageProgress = 0; envelope._stageElapsed = 0;
    }
    return advanceMockEnvelopes(next, 0);
  }
  if (cmd === 'triggerEnvelope') {
    const envelope = next.rack.envelopes.find((candidate) => candidate.envelopeId === payload.envelopeId);
    if (!envelope || !envelope.enabled) return next;
    const gate = payload.gate !== false;
    if (gate) {
      const wasGated = envelope.gate;
      envelope.gate = true;
      if (envelope.retrigger || !wasGated) {
        envelope.stage = 'attack';
        envelope.stageProgress = 0;
        envelope._stageElapsed = 0;
        envelope._stageStartValue = envelope.value;
        const velocity = Math.max(0, Math.min(1, Number(payload.velocity ?? 1) || 0));
        envelope._peak = 1 - envelope.velocityAmount + envelope.velocityAmount * velocity;
      }
    } else {
      envelope.gate = false;
      if (!['idle', 'release'].includes(envelope.stage)) {
        envelope.stage = 'release';
        envelope.stageProgress = 0;
        envelope._stageElapsed = 0;
        envelope._stageStartValue = envelope.value;
      }
    }
    return advanceMockEnvelopes(next, 0);
  }
  if (cmd === 'resetEnvelope') {
    const envelope = next.rack.envelopes.find((candidate) => candidate.envelopeId === payload.envelopeId);
    if (!envelope) return next;
    envelope.stage = 'idle'; envelope.value = 0; envelope.gate = false;
    envelope.stageProgress = 0; envelope._stageElapsed = 0; envelope._stageStartValue = 0;
    return advanceMockEnvelopes(next, 0);
  }
  if (cmd === 'removeEnvelope') {
    next.rack.envelopes = next.rack.envelopes.filter(
      (envelope) => envelope.envelopeId !== payload.envelopeId);
    const destinations = new Set();
    for (const route of next.rack.modulationRoutes)
      if (route.sourceType === 'envelope' && route.sourceId === payload.envelopeId) {
        route.sourceValue = 0;
        route.resolved = false;
        destinations.add(`${route.targetId}\n${route.parameterId}`);
      }
    for (const destination of destinations) {
      const [targetId, parameterId] = destination.split('\n');
      applyMockModulationTarget(next.rack, targetId, parameterId);
    }
    return next;
  }
  if (cmd === 'addMseg') {
    if (next.rack.msegs.length >= 32) return next;
    const suffix = nextMockSuffix();
    next.rack.msegs.push({
      msegId: `mock-mseg-${suffix}`,
      name: String(payload.name ?? '').trim() || `MSEG ${next.rack.msegs.length + 1}`,
      enabled: true, sync: true, rateHz: 0.5, syncBeats: 4, phaseOffset: 0,
      phase: 0, value: 0, _cycles: 0,
      points: [[0, 0], [0.25, 1], [0.5, 0.2], [0.75, 0.8], [1, 0]].map(
        ([position, value], index) => ({
          pointId: `mock-mseg-point-${suffix}-${index + 1}`, position, value, curve: 0,
        })),
    });
    return advanceMockMsegs(next, 0);
  }
  if (cmd === 'setMseg') {
    const mseg = next.rack.msegs.find((candidate) => candidate.msegId === payload.msegId);
    if (!mseg) return next;
    if (payload.name !== undefined && String(payload.name).trim()) mseg.name = String(payload.name).trim();
    if (payload.enabled !== undefined) mseg.enabled = payload.enabled === true;
    if (payload.sync !== undefined) mseg.sync = payload.sync === true;
    if (payload.rateHz !== undefined) mseg.rateHz = Math.max(0.01, Math.min(40, Number(payload.rateHz) || 0.01));
    if (payload.syncBeats !== undefined)
      mseg.syncBeats = Math.max(0.03125, Math.min(64, Number(payload.syncBeats) || 0.03125));
    if (payload.phaseOffset !== undefined)
      mseg.phaseOffset = Math.max(0, Math.min(1, Number(payload.phaseOffset) || 0));
    if (payload.points !== undefined && Array.isArray(payload.points)
        && payload.points.length >= 2 && payload.points.length <= 64) {
      const seen = new Set();
      const points = payload.points.map((point, index) => {
        let pointId = String(point?.pointId ?? '');
        if (!pointId) pointId = nextMockId('mock-mseg-point');
        if (seen.has(pointId)) return null;
        seen.add(pointId);
        return {
          pointId,
          position: Math.max(0, Math.min(1, Number(point?.position ?? 0) || 0)),
          value: Math.max(0, Math.min(1, Number(point?.value ?? 0) || 0)),
          curve: Math.max(-1, Math.min(1, Number(point?.curve ?? 0) || 0)),
        };
      }).filter(Boolean).sort((a, b) => a.position - b.position);
      if (points.length >= 2) {
        points[0].position = 0;
        points[points.length - 1].position = 1;
        mseg.points = points;
      }
    }
    if (!mseg.enabled) mseg.value = 0;
    return advanceMockMsegs(next, 0);
  }
  if (cmd === 'resetMseg') {
    const mseg = next.rack.msegs.find((candidate) => candidate.msegId === payload.msegId);
    if (!mseg) return next;
    mseg._cycles = 0;
    return advanceMockMsegs(next, 0);
  }
  if (cmd === 'removeMseg') {
    next.rack.msegs = next.rack.msegs.filter((mseg) => mseg.msegId !== payload.msegId);
    const destinations = new Set();
    for (const route of next.rack.modulationRoutes)
      if (route.sourceType === 'mseg' && route.sourceId === payload.msegId) {
        route.sourceValue = 0;
        route.resolved = false;
        destinations.add(`${route.targetId}\n${route.parameterId}`);
      }
    for (const destination of destinations) {
      const [targetId, parameterId] = destination.split('\n');
      applyMockModulationTarget(next.rack, targetId, parameterId);
    }
    return next;
  }
  if (cmd === 'addRandomModulator') {
    if (next.rack.randomModulators.length >= 32) return next;
    const ordinal = next.rack.randomModulators.length + 1;
    const mode = ['sampleHold', 'smoothRandom', 'chaos', 'randomWalk'].includes(payload.mode)
      ? payload.mode : 'sampleHold';
    const seed = (Math.floor(Date.now() + ordinal * 2654435761) % 0x7ffffffe) + 1;
    next.rack.randomModulators.push(normalizeHostState({ rack: { randomModulators: [{
      randomId: nextMockId('mock-random'),
      name: String(payload.name ?? '').trim() || `Random ${ordinal}`,
      mode, seed,
    }] } }).rack.randomModulators[0]);
    return advanceMockRandomModulators(next, 0);
  }
  if (cmd === 'setRandomModulator') {
    const random = next.rack.randomModulators.find(
      (candidate) => candidate.randomId === payload.randomId);
    if (!random) return next;
    if (payload.name !== undefined && String(payload.name).trim())
      random.name = String(payload.name).trim();
    if (payload.mode !== undefined
        && ['sampleHold', 'smoothRandom', 'chaos', 'randomWalk'].includes(payload.mode))
      random.mode = payload.mode;
    if (payload.enabled !== undefined) random.enabled = payload.enabled === true;
    if (payload.sync !== undefined) random.sync = payload.sync === true;
    if (payload.rateHz !== undefined)
      random.rateHz = Math.max(0.01, Math.min(40, Number(payload.rateHz) || 0.01));
    if (payload.syncBeats !== undefined)
      random.syncBeats = Math.max(0.03125,
        Math.min(64, Number(payload.syncBeats) || 0.03125));
    if (payload.seed !== undefined)
      random.seed = Math.max(1, Math.min(0x7fffffff,
        Math.floor(Number(payload.seed) || 1)));
    for (const field of ['probability', 'smoothing', 'stepSize', 'chaos', 'minimum', 'maximum'])
      if (payload[field] !== undefined)
        random[field] = Math.max(0, Math.min(1, Number(payload[field]) || 0));
    if (random.minimum > random.maximum)
      [random.minimum, random.maximum] = [random.maximum, random.minimum];
    resetMockRandomRuntime(random);
    return advanceMockRandomModulators(next, 0);
  }
  if (cmd === 'resetRandomModulator') {
    const random = next.rack.randomModulators.find(
      (candidate) => candidate.randomId === payload.randomId);
    if (!random) return next;
    resetMockRandomRuntime(random);
    return advanceMockRandomModulators(next, 0);
  }
  if (cmd === 'removeRandomModulator') {
    next.rack.randomModulators = next.rack.randomModulators.filter(
      (random) => random.randomId !== payload.randomId);
    const destinations = new Set();
    for (const route of next.rack.modulationRoutes)
      if (route.sourceType === 'random' && route.sourceId === payload.randomId) {
        route.sourceValue = 0;
        route.resolved = false;
        destinations.add(`${route.targetId}\n${route.parameterId}`);
      }
    for (const destination of destinations) {
      const [targetId, parameterId] = destination.split('\n');
      applyMockModulationTarget(next.rack, targetId, parameterId);
    }
    return next;
  }
  if (cmd === 'addModulationRoute') {
    const target = part(payload.targetId);
    const effects = [...next.rack.masterEffects, ...next.rack.parts.flatMap((p) => p.effects),
                     ...next.rack.returns.flatMap((r) => r.effects),
                     ...next.rack.buses.flatMap((b) => b.effects)];
    const effect = effects.find((e) => e.effectId === payload.targetId);
    const sourceType = String(payload.sourceType ?? 'velocity');
    const macro = next.rack.macros.find((m) => m.macroId === payload.sourceId);
    const lfo = next.rack.midiLfos.find((candidate) => candidate.lfoId === payload.sourceId);
    const envelope = next.rack.envelopes.find((candidate) => candidate.envelopeId === payload.sourceId);
    const mseg = next.rack.msegs.find((candidate) => candidate.msegId === payload.sourceId);
    const random = next.rack.randomModulators.find(
      (candidate) => candidate.randomId === payload.sourceId);
    const targetMacro = next.rack.macros.find((candidate) => candidate.macroId === payload.targetId);
    const existing = next.rack.modulationRoutes.find(
      (r) => r.targetId === payload.targetId && r.parameterId === payload.parameterId);
    const baseValue = existing?.baseValue
      ?? (payload.parameterId === '@macro' ? (targetMacro?.value ?? 0)
        : payload.parameterId === '@gain' ? (target?.volume ?? 1) / 2
        : payload.parameterId === '@pan' ? ((target?.pan ?? 0) + 1) / 2 : 0.5);
    next.rack.modulationRoutes.push({
      routeId: nextMockId('mock-mod'),
      sourceType,
      sourceId: ['macro', 'lfo', 'envelope', 'mseg', 'random'].includes(sourceType) ? String(payload.sourceId ?? '') : '',
      sourceChannel: ['macro', 'lfo', 'envelope', 'mseg', 'random'].includes(sourceType) ? 0
        : Math.max(0, Math.min(16, Number(payload.sourceChannel ?? 0) || 0)),
      sourceNumber: ['macro', 'lfo', 'envelope', 'mseg', 'random'].includes(sourceType) ? 0
        : Math.max(0, Math.min(127, Number(payload.sourceNumber ?? 0) || 0)),
      sourceValue: sourceType === 'macro' ? (macro?.value ?? 0)
        : sourceType === 'lfo' ? (lfo?.value ?? 0)
        : sourceType === 'envelope' ? (envelope?.value ?? 0)
        : sourceType === 'mseg' ? (mseg?.value ?? 0)
        : sourceType === 'random' ? (random?.value ?? 0)
        : sourceType === 'pitchBend' ? 0.5 : 0,
      targetId: String(payload.targetId ?? ''),
      parameterId: String(payload.parameterId ?? ''),
      targetName: target?.pluginName || effect?.pluginName || '',
      displayName: mockBindingName(payload.parameterId, next.rack),
      amount: Math.max(-1, Math.min(1, Number(payload.amount ?? 0.25) || 0)),
      baseValue,
      enabled: true,
      resolved: Boolean((target || effect
          || (['lfo', 'envelope', 'mseg', 'random'].includes(sourceType) && targetMacro))
        && (sourceType !== 'macro' || macro) && (sourceType !== 'lfo' || lfo)
        && (sourceType !== 'envelope' || envelope) && (sourceType !== 'mseg' || mseg)
        && (sourceType !== 'random' || random)),
    });
    applyMockModulationTarget(next.rack, String(payload.targetId ?? ''),
                              String(payload.parameterId ?? ''));
    return next;
  }
  if (cmd === 'setModulationRoute') {
    const route = next.rack.modulationRoutes.find((r) => r.routeId === payload.routeId);
    if (!route) return next;
    if (payload.amount !== undefined)
      route.amount = Math.max(-1, Math.min(1, Number(payload.amount) || 0));
    if (payload.enabled !== undefined) route.enabled = payload.enabled === true;
    if (payload.sourceChannel !== undefined)
      route.sourceChannel = Math.max(0, Math.min(16, Number(payload.sourceChannel) || 0));
    if (payload.sourceNumber !== undefined)
      route.sourceNumber = Math.max(0, Math.min(127, Number(payload.sourceNumber) || 0));
    if (payload.sourceType !== undefined) {
      route.sourceType = String(payload.sourceType);
      if (!['macro', 'lfo', 'envelope', 'mseg', 'random'].includes(route.sourceType)) route.sourceId = '';
    }
    if (payload.sourceId !== undefined) route.sourceId = String(payload.sourceId);
    if (['macro', 'lfo', 'envelope', 'mseg', 'random'].includes(route.sourceType)) {
      route.sourceChannel = 0;
      route.sourceNumber = 0;
    }
    const macro = next.rack.macros.find((m) => m.macroId === route.sourceId);
    const lfo = next.rack.midiLfos.find((candidate) => candidate.lfoId === route.sourceId);
    const envelope = next.rack.envelopes.find((candidate) => candidate.envelopeId === route.sourceId);
    const mseg = next.rack.msegs.find((candidate) => candidate.msegId === route.sourceId);
    const random = next.rack.randomModulators.find(
      (candidate) => candidate.randomId === route.sourceId);
    route.sourceValue = route.sourceType === 'macro' ? (macro?.value ?? 0)
      : route.sourceType === 'lfo' ? (lfo?.value ?? 0)
      : route.sourceType === 'envelope' ? (envelope?.value ?? 0)
      : route.sourceType === 'mseg' ? (mseg?.value ?? 0)
      : route.sourceType === 'random' ? (random?.value ?? 0)
      : route.sourceType === 'pitchBend' ? 0.5 : route.sourceValue;
    applyMockModulationTarget(next.rack, route.targetId, route.parameterId);
    return next;
  }
  if (cmd === 'removeModulationRoute') {
    const removed = next.rack.modulationRoutes.find((r) => r.routeId === payload.routeId);
    next.rack.modulationRoutes = next.rack.modulationRoutes.filter((r) => r.routeId !== payload.routeId);
    if (removed) {
      if (next.rack.modulationRoutes.some(
        (r) => r.targetId === removed.targetId && r.parameterId === removed.parameterId))
        applyMockModulationTarget(next.rack, removed.targetId, removed.parameterId);
      else
        writeMockVirtualTarget(next.rack, removed.targetId, removed.parameterId, removed.baseValue);
    }
    return next;
  }
  if (cmd === 'clearModulationRoutes') {
    const firstByTarget = new Map();
    for (const route of next.rack.modulationRoutes) {
      const key = `${route.targetId}\n${route.parameterId}`;
      if (!firstByTarget.has(key)) firstByTarget.set(key, route);
    }
    next.rack.modulationRoutes = [];
    for (const route of firstByTarget.values())
      writeMockVirtualTarget(next.rack, route.targetId, route.parameterId, route.baseValue);
    return next;
  }
  if (cmd === 'setControllerNavigation') {
    if(Array.isArray(payload.rows)) next.rack.controllerNavigation=payload.rows;
    else next.rack.shortcutBanks=next.rack.shortcutBanks.map(b=>{
      if(b.index!==payload.bankIndex || b.partId!==payload.partId) return b;
      const customName=String(payload.name??'').trim().slice(0,48);
      return {...b,customName,name:customName || part(b.partId)?.pluginName || ''};
    });
    return next;
  }
  if (cmd === 'setMasterEq') {
    next.rack.masterEq = { ...next.rack.masterEq, ...Object.fromEntries(
      ['enabled','output','bands','mode','eqBank','graphicGain','graphicPreset','user1','user2'].filter(key => key in payload).map(key => [key, payload[key]])) };
    const eq=next.rack.masterEq;
    if ([4,8,16,32].includes(payload.bandCount) && payload.bandCount!==eq.bandCount) {
      const count=payload.bandCount;
      const saved=eq.sizeHistory.find(row=>row.count===count);
      const history=eq.sizeHistory.filter(row=>row.count!==count && row.count!==eq.bandCount);
      history.push({count:eq.bandCount,gain:eq.graphicGain,user1:eq.user1,user2:eq.user2,preset:eq.graphicPreset});
      const convert=curve=>resizeCurve(curve,eq.bandCount,count);
      Object.assign(eq,{graphicGain:saved?.gain??convert(eq.graphicGain),user1:saved?.user1??convert(eq.user1),
        user2:saved?.user2??convert(eq.user2),graphicPreset:saved?.preset??eq.graphicPreset,
        bandCount:count,eqBank:0,sizeHistory:history});
    }
    if (Number.isInteger(payload.graphicBand)) {
      eq.graphicGain=[...eq.graphicGain]; eq.graphicGain[payload.graphicBand]=payload.gainDb; eq.graphicPreset=-1;
    }
    if ('loadGraphicPreset' in payload) {
      const curves=[Array(8).fill(0),[3,2,1,0,0,-1,-2,-2],[-2,-1,0,0,1,2,3,1],eq.user1,eq.user2];
      eq.graphicPreset=payload.loadGraphicPreset; eq.graphicGain=eq.graphicPreset<3 ? resizeCurve(curves[eq.graphicPreset],8,eq.bandCount) : [...curves[eq.graphicPreset]];
    }
    if ('saveGraphicPreset' in payload) {
      eq.graphicPreset=payload.saveGraphicPreset;eq[eq.graphicPreset===3?'user1':'user2']=[...eq.graphicGain];
    }
    return next;
  }
  if (cmd === 'addControlPage') {
    const pageId = nextMockId('mock-page');
    next.rack.pages.push(normalizeHostState({ rack: { pages: [{
      pageId,
      envelopeLayout: payload.envelopeLayout === true,
      name: payload.name || `Surface - ${next.rack.pages.length + 1}`,
      slots: Array.from({ length: 8 }, (_, i) => ({ slotId: `s${i + 1}` })),
    }] } }).rack.pages[0]);
    return next;
  }
  if (cmd === 'removeControlPage') {
    next.rack.pages = next.rack.pages.filter((p) => p.pageId !== payload.pageId);
    next.rack.controllerNavigation=next.rack.controllerNavigation.filter(r=>r.id!==payload.pageId);
    return next;
  }
  if (cmd === 'generateControlPages') {
    const target = part(payload.partId);
    if (!target?.hasInstrument) return next;
    // Mirrors the native rule: replace this part's generated pages, keep everything else.
    next.rack.pages = next.rack.pages.filter((p) => !(p.generated && p.generatedForPartId === payload.partId));
    const page = normalizeHostState({ rack: { pages: [{
      pageId: `mock-auto-${payload.partId}`,
      name: target.pluginName || 'Auto',
      generated: true,
      slots: Array.from({ length: 8 }, (_, i) => {
        const params = ['cutoff', 'wave', 'drive'];
        return i < params.length
          ? { slotId: `s${i + 1}`, assigned: true, partId: payload.partId, parameterId: params[i],
              displayName: params[i].replace(/^./, (c) => c.toUpperCase()),
              partName: target.pluginName, resolved: true }
          : { slotId: `s${i + 1}` };
      }),
    }] } }).rack.pages[0];
    page.generatedForPartId = payload.partId;
    next.rack.pages.push(page);
    return next;
  }
  if (cmd === 'renameControlPage') {
    const page = next.rack.pages.find((p) => p.pageId === payload.pageId);
    if (page) page.name = String(payload.name ?? page.name);
    return next;
  }
  if (cmd === 'copySwitchesToAllPages') {
    const source = next.rack.pages.find((p) => p.pageId === payload.pageId);
    if (!source) return next;
    const used = (slot) => slot && (slot.assigned || (slot.commandSteps?.length ?? 0) > 0);
    for (const page of next.rack.pages) {
      if (page === source) continue;
      for (let index = 1; index <= 8; index += 1) {
        const from = source.slots.find((s) => s.kind === 'switch' && s.index === index);
        let to = page.slots.find((s) => s.kind === 'switch' && s.index === index);
        if (!to && used(from)) {
          to = { ...from, slotId: surfaceSlotId('switch', index) };
          page.slots.push(to);
        } else if (to) {
          Object.assign(to, used(from) ? { ...from, slotId: to.slotId, latched: false }
            : { assigned: false, partId: '', parameterId: '', displayName: '', shortLabel: '', commandSteps: [] });
        }
        if (to) to.commandSteps = used(from) ? JSON.parse(JSON.stringify(from.commandSteps ?? [])) : [];
      }
    }
    return next;
  }
  if (cmd === 'setScreenLayout') {
    const page = next.rack.pages.find((p) => p.pageId === payload.pageId);
    if (page) page.screenLayout = sanitizeLayout(payload.layout);
    return next;
  }
  if (cmd === 'assignControlSlot' || cmd === 'clearControlSlot' || cmd === 'setControlSlotOptions') {
    const page = next.rack.pages.find((p) => p.pageId === payload.pageId);
    const slot = page?.slots.find((s) => s.slotId === payload.slotId);
    if (!slot) return next;
    if (cmd === 'clearControlSlot') {
      Object.assign(slot, { assigned: false, partId: '', parameterId: '', label: '',
                            displayName: '', partName: '', rangeMin: 0, rangeMax: 1,
                            inverted: false, bipolar: false, resolved: false });
    } else if (cmd === 'assignControlSlot') {
      const target = part(payload.partId);
      const virtual = String(payload.parameterId ?? '').startsWith('@');
      // Mirrors the native rule: a plug-in address needs the live instrument; a mixer
      // address needs only its part.
      if (!target || (!virtual && !target.hasInstrument)) return next;
      Object.assign(slot, {
        assigned: true,
        partId: payload.partId,
        parameterId: String(payload.parameterId ?? ''),
        displayName: mockBindingName(payload.parameterId, next.rack),
        partName: target.pluginName || (target.hardware ? target.midiOutputName : ''),
        resolved: true,
      });
    } else {
      for (const key of ['rangeMin', 'rangeMax', 'inverted', 'bipolar', 'toggle', 'label', 'midiPickup', 'midiRelative', 'midiRelativeFormat', 'steps', 'colour'])
        if (payload[key] !== undefined) slot[key] = payload[key];
      slot.pickupDirection = 0;
      if (payload.label !== undefined && payload.label) slot.displayName = String(payload.label);
    }
    return next;
  }
  if (cmd === 'quickLearnParameter') {
    const target = part(payload.partId);
    if (!target) return next;
    // Find the first empty slot anywhere; mint a MIDI page when there is none — then the
    // mock 'hears' a knob at once, like its slot-row learn does. The page-add returns a
    // NEW state, so everything after works on whichever state actually holds the page.
    let working = next;
    let page = working.rack.pages.find((p) => p.slots.some((s) => !s.assigned));
    if (!page) {
      working = applyMockCommand(working, { cmd: 'addControlPage', name: 'MIDI' });
      page = working.rack.pages.at(-1);
    }
    const slot = page.slots.find((s) => !s.assigned);
    const index = page.slots.indexOf(slot);
    Object.assign(slot, {
      assigned: true, partId: payload.partId,
      parameterId: String(payload.parameterId ?? ''),
      displayName: mockBindingName(payload.parameterId, working.rack),
      toggle: payload.gesture === 'stomp', rangeMin: 0, rangeMax: payload.gesture === 'throw' ? 0.5 : 1,
      partName: target.pluginName || '', resolved: true,
      midiCc: 20 + index, midiChannel: 1,
    });
    return working;
  }
  if (cmd === 'setFaderLayers' || cmd === 'setFaderActiveLayer') {
    // Mirrors ControlPage::setFaderLayerCount / setActiveFaderLayer.
    const page = next.rack.pages.find((p) => p.pageId === payload.pageId);
    if (!page) return next;
    let { count, active } = page.faderLayers ?? { count: 1, active: 0 };
    if (cmd === 'setFaderLayers') {
      count = Math.max(1, Math.min(MAX_PAD_LAYERS, Number(payload.count) || 1));
      if (active >= count) active = 0;
    } else {
      const layer = Number(payload.layer);
      if (!Number.isInteger(layer) || layer < 0 || layer >= count) return next;
      active = layer;
    }
    page.faderLayers = { count, active };
    return next;
  }
  if (cmd === 'setPadLayers' || cmd === 'setPadActiveLayer') {
    // Mirrors ControlPage::setPadLayerCount / setActivePadLayer: 1..4 layers, a pad never
    // left playing one it no longer has, and a single-layer pad not listed at all.
    const page = next.rack.pages.find((p) => p.pageId === payload.pageId);
    const index = Number(payload.index);
    if (!page || !Number.isInteger(index) || index < 0) return next;
    const current = padLayers(page, index);
    let { count, active } = current;
    if (cmd === 'setPadLayers') {
      count = Math.max(1, Math.min(MAX_PAD_LAYERS, Number(payload.count) || 1));
      if (active >= count) active = 0;
    } else {
      const layer = Number(payload.layer);
      if (!Number.isInteger(layer) || layer < 0 || layer >= count) return next;
      active = layer;
    }
    page.padLayers = (page.padLayers ?? []).filter((l) => l.index !== index);
    if (count > 1 || active > 0) page.padLayers.push({ index, count, active });
    return next;
  }
  if (cmd === 'assignSurfaceControl' || cmd === 'learnSurfaceControl') {
    // The drawing names the control; the slot is minted here the first time, then the
    // ordinary slot command does the rest — exactly the native shape.
    const kind = String(payload.kind ?? '');
    const index = Number(payload.index);
    if (!['encoder', 'fader', 'pad', 'button', 'switch'].includes(kind) || !Number.isInteger(index) || index < 0)
      return next;
    // No page named and none to land on: the first drop mints one, as native does. The
    // page-add returns a NEW state, so everything after works on whichever holds the page.
    let working = next;
    if (!payload.pageId && working.rack.pages.length === 0)
      working = applyMockCommand(working, { cmd: 'addControlPage' });
    const page = working.rack.pages.find((p) => p.pageId === payload.pageId)
      ?? (payload.pageId ? null : working.rack.pages[0]);
    if (!page) return working;
    const layer = Number.isInteger(payload.layer) ? payload.layer
      : kind === 'pad' ? padLayers(page, index).active
        : kind === 'fader' ? (page.faderLayers?.active ?? 0) : 0;
    if (layer > 0 && kind !== 'pad' && kind !== 'fader') return working;
    if (layer < 0 || layer >= MAX_PAD_LAYERS) return working;
    let slot = surfaceControlSlot(page, { kind, index }, layer);
    if (!slot) {
      slot = normalizeHostState({ rack: { pages: [{ pageId: 'x', slots: [
        { slotId: surfaceSlotId(kind, index, layer), kind, index, layer },
      ] }] } }).rack.pages[0].slots[0];
      page.slots.push(slot);
    }
    return applyMockCommand(working, {
      ...payload,
      pageId: page.pageId,
      cmd: cmd === 'assignSurfaceControl' ? 'assignControlSlot' : 'learnControlSlotMidi',
      slotId: slot.slotId,
    });
  }
  if (cmd === 'learnControlSlotMidi' || cmd === 'clearControlSlotMidi') {
    const page = next.rack.pages.find((p) => p.pageId === payload.pageId);
    const slot = page?.slots.find((s) => s.slotId === payload.slotId);
    if (!slot) return next;
    if (cmd === 'clearControlSlotMidi') {
      Object.assign(slot, { midiCc: -1, midiChannel: 0 });
    } else {
      // No hardware in the browser, so the mock 'hears' a knob at once: CC 20+slot on
      // channel 1, stealing it from any slot that already had it — the native rule.
      const index = page.slots.indexOf(slot);
      const cc = 20 + index;
      for (const p of next.rack.pages)
        for (const other of p.slots)
          if (other.midiCc === cc && other.midiChannel === 1) Object.assign(other, { midiCc: -1, midiChannel: 0 });
      Object.assign(slot, { midiCc: cc, midiChannel: 1 });
    }
    return next;
  }
  if (cmd === 'learnControlSlotParameter' || cmd === 'cancelLearnControlSlotParameter') {
    // No plug-in window to wiggle in the browser, so the mock 'hears' the first parameter of
    // the focused part at once — enough to exercise the arming, the assignment and the badge.
    if (cmd === 'cancelLearnControlSlotParameter') return next;
    const page = next.rack.pages.find((p) => p.pageId === payload.pageId);
    const slot = page?.slots.find((s) => s.slotId === payload.slotId);
    const part = next.rack.parts.find((p) => p.partId === next.rack.focusedPartId);
    if (!slot || !part?.hasInstrument) return next;
    const first = mockHostParameters(part.partId).parameters[0];
    if (!first) return next;
    Object.assign(slot, { assigned: true, partId: part.partId, parameterId: first.id,
                          displayName: first.name, partName: part.pluginName, resolved: true });
    return next;
  }
  if (cmd === 'learnKeyChord' || cmd === 'clearKeyChord') {
    // Which module: the slot named, else the part's first Chords slot, else the part-level
    // block — InstrumentHostService::editChordModule's order.
    const target = part(payload.partId);
    if (!target) return next;
    const slot = payload.slotId
      ? target.midiChain.find((s) => s.slotId === payload.slotId)
      : target.midiChain.find((s) => s.type === 'chord');
    if (payload.slotId && !slot) return next;
    const fx = slot ? slot.fx : target.midiFx;
    if (cmd === 'learnKeyChord') {
      // No keys to hear in the browser: the mock captures a C-major triad onto middle C at
      // once, enough to demo the set, the map and the clear.
      const notes = [60, 64, 67];
      let index = fx.chordSet.findIndex((c) => c.notes.join() === notes.join());
      if (index < 0) {
        if (fx.chordSet.length >= MAX_SET_CHORDS) return next;
        fx.chordSet.push(normalizeSetChord({ notes }));
        index = fx.chordSet.length - 1;
      }
      fx.keyMap = [...fx.keyMap.filter((m) => m.key !== 60), { key: 60, chord: index }]
        .sort((a, b) => a.key - b.key);
      fx.chordKeyMap = true;
    } else {
      fx.keyMap = fx.keyMap.filter((m) => m.key !== Number(payload.key));
    }
    if (!slot) {
      const mirror = target.midiChain.find((s) => !['arp', 'sequencer'].includes(s.type));
      if (mirror) mirror.fx = { ...fx };
    }
    return next;
  }
  if (cmd === 'walkPartPreset') {
    const target = part(payload.partId || next.rack.focusedPartId);
    if (!target?.hasInstrument) return next;
    // The browser has no real library to walk, so the mock cycles a fixed factory list —
    // enough to demo the cursor, the wrap, and the name in the part header.
    const sounds = ['Init', 'Bright', 'Dark'];
    const position = sounds.indexOf(target.presetName);
    const delta = Number(payload.delta) < 0 ? -1 : 1;
    const nextIndex = position < 0 ? (delta > 0 ? 0 : sounds.length - 1)
                                   : (position + delta + sounds.length) % sounds.length;
    target.presetName = sounds[nextIndex];
    target.presetRecordId = `mock-preset-${nextIndex}`;
    return next;
  }
  if (cmd === 'addBus') {
    next.rack.buses.push(normalizeHostState({ rack: { buses: [{
      busId: nextMockId('mock-bus'),
      name: payload.name || `Bus ${next.rack.buses.length + 1}`,
    }] } }).rack.buses[0]);
    return next;
  }
  if (cmd === 'removeBus') {
    next.rack.buses = next.rack.buses.filter((b) => b.busId !== payload.busId);
    // A removed group puts its instruments back on the master, never into silence.
    for (const p of next.rack.parts)
      if (p.destinationBusId === payload.busId) p.destinationBusId = '';
    for (const b of next.rack.buses)
      if (b.destinationBusId === payload.busId) b.destinationBusId = '';
    return next;
  }
  if (cmd === 'renameBus' || cmd === 'setBusLevel' || cmd === 'setBusDestination') {
    const bus = next.rack.buses.find((b) => b.busId === payload.busId);
    if (!bus) return next;
    if (cmd === 'renameBus') bus.name = String(payload.name ?? bus.name);
    else if (cmd === 'setBusLevel') bus.level = Math.min(2, Math.max(0, Number(payload.level ?? 1)));
    else {
      // Mirrors the native refusal: a loop is rejected where it is made.
      const destination = String(payload.destinationBusId ?? '');
      if (destination === bus.busId) return next;
      let at = destination;
      for (let hops = 0; at && hops <= next.rack.buses.length; hops++) {
        const hop = next.rack.buses.find((b) => b.busId === at);
        if (!hop) break;
        if (hop.destinationBusId === bus.busId) return next;
        at = hop.destinationBusId;
      }
      bus.destinationBusId = destination;
    }
    return next;
  }
  if (cmd === 'setPartMidiSource') {
    const target = part(payload.partId);
    const sourceId = String(payload.sourcePartId ?? '');
    if (!target || (sourceId && !part(sourceId)) || (target.liveInput && part(sourceId)?.liveInput)) return next;
    if (midiSourceWouldLoop(next.rack, payload.partId, sourceId)) {
      hostLastError.set(sourceId === payload.partId
        ? 'A part cannot take its MIDI from itself.'
        : 'That would loop — the source already takes its MIDI from this part.');
      return next;
    }
    if (sourceId && next.rack.layerGroups.some(
      (group) => group.members.some((member) => member.partId === payload.partId))) {
      hostLastError.set('Remove that part from its layer before giving it another MIDI source.');
      return next;
    }
    target.midiSourcePartId = sourceId;
    return next;
  }
  if (cmd === 'setPartDestination') {
    const target = part(payload.partId);
    const busId = String(payload.busId ?? '');
    if (!target || (busId && !next.rack.buses.some((b) => b.busId === busId))) return next;
    target.destinationBusId = busId;
    return next;
  }
  if (cmd === 'removeScanPath') {
    next.scanPaths = next.scanPaths.filter((p) => p !== payload.path);
    return next;
  }

  // --- Stage 6: the performance system ----------------------------------------------------
  const perf = next.performance;
  const pattern = (id) => perf.patterns.find((p) => p.patternId === id);
  const lane = (patternId, laneId) => pattern(patternId)?.lanes.find((l) => l.laneId === laneId);
  const effect = (id) => [...next.rack.masterEffects,
    ...next.rack.parts.flatMap((candidate) => candidate.effects),
    ...next.rack.returns.flatMap((candidate) => candidate.effects),
    ...next.rack.buses.flatMap((candidate) => candidate.effects)]
    .find((candidate) => candidate.effectId === id);


  // The song, as the host keeps it: play starts at its cursor, stop goes back there, and stop
  // once more goes to its beginning.
  if (cmd === 'moveSong' || ((cmd === 'transportPlay' || cmd === 'transportStop') && (payload.songId || perf.arrangement.playing || next.stageLocked || perf.setlist.items.some((item) => item.sections?.length)))) {
    const show = perf.arrangement;
    const place = songPlace(perf, payload.songId);
    const startAt = (bars) => {
      const at = perf.setlist.items.findIndex((item) => item.itemId === place.songId);
      let state = next;
      if (at >= 0 && at !== perf.setlist.currentIndex) state = applyMockCommand(state, { cmd: 'setlistGo', index: at });
      const song = state.performance.arrangement;
      const { index, into } = sectionAt(song.items, bars);
      if (!song.items[index]) return state;
      state = applyMockCommand(state, { cmd: 'startArrangement', index });
      Object.assign(state.performance.arrangement, { cursorSongId: place.songId, placed: { into } });
      return state;
    };
    if (cmd === 'transportStop' && show.playing) {
      const state = applyMockCommand(next, { cmd: 'stopArrangement' });
      state.performance.transport.playing = false;
      return state;
    }
    if (place.bars > 0) {
      const last = place.bars - 1;
      if (cmd === 'transportPlay') {
        if (place.playing) return next;
        const from = payload.fromTop || next.stageLocked ? 0 : place.cursor;
        const state = startAt(from);
        state.performance.arrangement.cursor = from;
        return state;
      }
      const to = Math.max(0, Math.min(last, cmd === 'transportStop' ? 0 : payload.by !== undefined ? place.cursor + Number(payload.by) : Math.floor(Number(payload.bars) || 0)));
      if (cmd === 'transportStop' && perf.transport.playing) perf.transport.playing = false;
      else Object.assign(show, { cursor: to, cursorSongId: place.songId });
      return show.playing ? startAt(to) : next;
    }
    if (cmd === 'moveSong') return next;
  }
  if (cmd === 'transportPlay' || cmd === 'transportStop' || cmd === 'transportContinue') {
    perf.transport.playing = cmd !== 'transportStop';
    if (cmd === 'transportPlay') { perf.transport.positionPpq = 0; perf.transport.bar = 1; perf.transport.beat = 1; }
    return next;
  }
  if (cmd === 'setTempo') {
    perf.transport.tempo = Math.min(300, Math.max(20, Number(payload.tempo ?? 120)));
    return next;
  }
  if (cmd === 'setTimeSignature') {
    perf.transport.numerator = Math.min(32, Math.max(1, Number(payload.numerator ?? 4)));
    perf.transport.denominator = Math.min(16, Math.max(2, Number(payload.denominator ?? 4)));
    return next;
  }
  if (cmd === 'setTransportPosition') {
    perf.transport.positionPpq = Math.max(0, Number(payload.ppq ?? 0));
    return next;
  }
  if (cmd === 'setExternalClock') {
    perf.transport.externalClock = payload.enabled === true;
    return next;
  }
  if (cmd === 'importGrooveTemplate') {
    if (perf.grooves.length >= 32) return next;
    const imported = normalizeGrooveTemplate({
      grooveId: nextMockId('mock-groove'),
      name: payload.name,
      source: 'imported',
      stepsPerBeat: payload.stepsPerBeat,
      timingOffsets: payload.timingOffsets,
      velocityMultipliers: payload.velocityMultipliers,
    });
    if (imported.timingOffsets.length >= 2) perf.grooves.push(imported);
    return next;
  }
  if (cmd === 'extractGrooveTemplate') {
    if (perf.grooves.length >= 32) return next;
    const target = pattern(payload.patternId);
    if (!target) return next;
    const read = grooveFromPatternLane(target, payload.laneId, payload.name);
    if (read.timingOffsets.length < 2) return next;
    perf.grooves.push(normalizeGrooveTemplate({ ...read, grooveId: nextMockId('mock-groove') }));
    return next;
  }
  if (cmd === 'removeGrooveTemplate') {
    perf.grooves = perf.grooves.filter((groove) =>
      groove.grooveId !== payload.grooveId || groove.source === 'factory');
    return next;
  }
  if (cmd === 'applyGrooveTemplate') {
    const target = pattern(payload.patternId);
    const groove = perf.grooves.find((candidate) => candidate.grooveId === payload.grooveId);
    if (target && groove)
      applyGrooveToPattern(target, groove, payload.amount, payload.applyVelocity !== false);
    return next;
  }
  if (cmd === 'importGestureShape') {
    if (perf.gestureShapes.length >= 32) return next;
    const imported = normalizeGestureShape({
      gestureId: nextMockId('mock-gesture'),
      name: payload.name,
      source: 'imported',
      points: payload.points,
    });
    if (imported.points.length >= 2) perf.gestureShapes.push(imported);
    return next;
  }
  if (cmd === 'extractGestureShape') {
    if (perf.gestureShapes.length >= 32) return next;
    const target = pattern(payload.patternId);
    if (!target) return next;
    const read = gestureFromPatternLane(target, payload.laneId, payload.name);
    if (read.points.length < 2) return next;
    perf.gestureShapes.push(normalizeGestureShape({ ...read, gestureId: nextMockId('mock-gesture') }));
    return next;
  }
  if (cmd === 'removeGestureShape') {
    perf.gestureShapes = perf.gestureShapes.filter((shape) =>
      shape.gestureId !== payload.gestureId || shape.source === 'factory');
    return next;
  }
  if (cmd === 'applyGestureShape') {
    const target = pattern(payload.patternId);
    const shape = perf.gestureShapes.find((candidate) => candidate.gestureId === payload.gestureId);
    // A gesture goes on ONE named lane, unlike a groove, which is the timing of a whole pattern:
    // a filter sweep is a movement of one thing.
    if (target && shape) applyGestureToLane(target, shape, payload.laneId, payload.amount);
    return next;
  }
  if (cmd === 'addPattern') {
    const patternId = nextMockId('mock-pattern');
    perf.patterns.push(normalizePerformance({ patterns: [{
      patternId,
      seed: mockPatternSeed(patternId),
      name: payload.name || `Pattern ${perf.patterns.length + 1}`,
      lanes: payload.kind==='drums' ? [36,38,42,46,39,45,49,51].map((drumNote,i)=>({
        laneId:`${patternId}-drum-${i}`,type:'drum',channel:10,drumNote,
        name:['Bass Drum','Snare','Closed Hi-Hat','Open Hi-Hat','Hand Clap','Tom','Crash','Ride'][i],
        resolved:!!next.rack.focusedPartId,targetPartId:next.rack.focusedPartId,stepCount:16,stepsPerBeat:4,
        steps:Array.from({length:16},()=>({}))
      })) : [{ laneId: `${patternId}-lane-1`, type: 'note', name: 'Notes',
                targetPartId: next.rack.focusedPartId, resolved: true,
                targetName: part(next.rack.focusedPartId)?.pluginName ?? '',
                stepCount: 16, stepsPerBeat: 4,
                steps: Array.from({ length: 16 }, () => ({})) }],
    }] }).patterns[0]);
    return next;
  }
  if (cmd === 'createPatternVariations') {
    const selected = pattern(payload.patternId);
    if (!selected) return next;
    let source = selected;
    if (selected.variationSourcePatternId && selected.variationSourcePatternId !== selected.patternId)
      source = pattern(selected.variationSourcePatternId) ?? selected;

    const amount = Math.max(0, Math.min(1, Number(payload.amount ?? 0.55)));
    const groupId = source.variationGroupId
      || nextMockId(`mock-variation-group-${source.patternId}`);
    source.variationGroupId = groupId;
    source.variationLabel = 'A';
    source.variationSourcePatternId = source.patternId;
    source.variationAmount = amount;

    for (const label of ['B', 'C', 'D']) {
      const existingIndex = perf.patterns.findIndex((candidate) =>
        candidate.variationGroupId === groupId && candidate.variationLabel === label);
      const existingId = existingIndex >= 0 ? perf.patterns[existingIndex].patternId : '';
      const variation = makePatternVariation(source, label, amount,
        existingId || nextMockId(`mock-variation-${source.patternId}-${label}`));
      variation.variationGroupId = groupId;
      if (existingIndex >= 0) perf.patterns[existingIndex] = variation;
      else perf.patterns.push(variation);
    }
    const defaultFill = perf.patterns.find((candidate) =>
      candidate.variationGroupId === groupId && candidate.variationLabel === 'D');
    for (const clip of perf.clips)
      if (clip.patternId === source.patternId && !clip.fillPatternId)
        clip.fillPatternId = defaultFill?.patternId ?? '';
    return next;
  }
  if (cmd === 'createSceneVariations') {
    const source = perf.scenes.find((scene) => scene.sceneId === payload.sceneId);
    if (!source) return next;

    const amount = Math.max(0, Math.min(1, Number(payload.amount ?? 0.55)));
    const groupId = source.variationGroupId || source.sceneId;
    source.variationGroupId = groupId;
    source.variationLabel = 'A';
    source.variationSourceSceneId = groupId;
    source.variationAmount = amount;
    const authored = JSON.parse(JSON.stringify(source));

    // Whether a plug-in parameter has a midpoint, from whatever inventory the browser is
    // currently holding. Everything else is held — a parameter left where it was is never wrong.
    const inventory = get(hostParameters);
    const isContinuous = (targetId, parameterId) => {
      if (targetId !== inventory.partId) return false;
      const descriptor = inventory.parameters.find((d) => d.id === parameterId);
      return Boolean(descriptor) && !descriptor.discrete && !descriptor.boolean;
    };

    for (const label of ['B', 'C', 'D']) {
      const existingIndex = perf.scenes.findIndex((scene) =>
        scene.variationGroupId === groupId && scene.variationLabel === label);
      const variation = makeSceneVariation(authored, label, amount,
        perf.patterns, perf.clips, isContinuous);
      variation.variationGroupId = groupId;
      variation.variationSourceSceneId = groupId;
      if (existingIndex >= 0) {
        // Keep the id, so a setlist item or an arranger block naming this scene still names it.
        variation.sceneId = perf.scenes[existingIndex].sceneId;
        perf.scenes[existingIndex] = variation;
      } else {
        perf.scenes.push(variation);
      }
    }
    return next;
  }
  if (cmd === 'removePattern') {
    perf.patterns = perf.patterns.filter((p) => p.patternId !== payload.patternId);
    perf.clips = perf.clips.filter((c) => c.patternId !== payload.patternId);
    for (const clip of perf.clips)
      if (clip.fillPatternId === payload.patternId) {
        clip.fillPatternId = '';
        clip.fillActive = false;
      }
    return next;
  }
  if (cmd === 'renamePattern') {
    const target = pattern(payload.patternId);
    if (target) target.name = String(payload.name ?? target.name);
    return next;
  }
  if(cmd==='doubleBuildPattern') {
    const p=pattern(payload.patternId);
    if(p?.lanes.length && p.lanes.every(l=>l.stepCount<=32)){
      for(const l of p.lanes){l.steps.push(...l.steps.map(s=>normalizeStep(s)));l.stepCount*=2;}
      p.lengthPpq=Math.max(...p.lanes.map(l=>l.stepCount/l.stepsPerBeat));
    }
    return next;
  }
  if(cmd==='setPatternEnergy'){
    const p=pattern(payload.patternId);if(p)p.energy=Math.max(-100,Math.min(100,Number(payload.energy)));
    return next;
  }
  if (cmd === 'setPatternOptions') {
    const target = pattern(payload.patternId);
    if(target)for(const field of ['kitMode','kitFull','kitDrum','kitVelocity','kitRate','energyDonor'])
      if(payload[field]!==undefined)target[field]=payload[field];
    if (target && payload.swing !== undefined)
      target.swing = Math.min(0.75, Math.max(0, Number(payload.swing)));
    // Clamped exactly as the native side does (jmax (1, ...) in setPatternOptions): a seed of
    // zero would roll every event the same way, so the two must agree or the browser build
    // rehearses a performance the app will not reproduce.
    if (target && payload.seed !== undefined)
      target.seed = Math.max(1, Math.floor(Number(payload.seed)) || 1);
    return next;
  }
  if (cmd === 'addLane') {
    const target = pattern(payload.patternId);
    if (!target) return next;
    const type = String(payload.type ?? 'note');
    target.lanes.push(normalizePerformance({ patterns: [{ patternId: 'x', lanes: [{
      laneId: nextMockId('mock-lane'),
      type,
      name: payload.name || type.charAt(0).toUpperCase() + type.slice(1),
      targetPartId: payload.targetPartId ?? next.rack.focusedPartId,
      targetName: part(payload.targetPartId ?? next.rack.focusedPartId)?.pluginName ?? '',
      resolved: type !== 'parameter',
      stepCount: 16, stepsPerBeat: 4,
      steps: Array.from({ length: 16 }, () => ({})),
    }] }] }).patterns[0].lanes[0]);
    return next;
  }
  if (cmd === 'removeLane') {
    const target = pattern(payload.patternId);
    if (target) target.lanes = target.lanes.filter((l) =>
      l.laneId !== payload.laneId && l.lockSourceLaneId !== payload.laneId);
    return next;
  }
  if (cmd === 'setLaneOptions') {
    const target = lane(payload.patternId, payload.laneId);
    if (!target) return next;
    for (const key of ['name', 'targetPartId', 'targetId', 'parameterId'])
      if (payload[key] !== undefined) target[key] = String(payload[key]);
    for (const key of ['channel', 'ccNumber', 'drumNote', 'stepsPerBeat'])
      if (payload[key] !== undefined) target[key] = Number(payload[key]);
    for (const key of ['muted', 'glide'])
      if (payload[key] !== undefined) target[key] = payload[key] === true;
    if (payload.targetPartId !== undefined)
      target.targetName = part(payload.targetPartId)?.pluginName ?? '';
    if (payload.stepCount !== undefined) {
      target.stepCount = Math.min(128, Math.max(1, Number(payload.stepCount)));
      while (target.steps.length < target.stepCount) target.steps.push(normalizeStep({}));
      target.steps.length = target.stepCount;
    }
    const owner = pattern(payload.patternId);
    for (const lockLane of owner?.lanes.filter((l) => l.lockSourceLaneId === target.laneId) ?? []) {
      lockLane.stepCount = target.stepCount;
      lockLane.stepsPerBeat = target.stepsPerBeat;
      lockLane.muted = target.muted;
      while (lockLane.steps.length < lockLane.stepCount) lockLane.steps.push(normalizeStep({}));
      lockLane.steps.length = lockLane.stepCount;
    }
    if (owner) owner.lanes = owner.lanes.filter((candidate) =>
      candidate.lockSourceLaneId !== target.laneId
      || candidate.steps.some((step) => step.active));
    return next;
  }
  if (cmd === 'clearLane') {
    const target = lane(payload.patternId, payload.laneId);
    if (target) {
      target.steps = target.steps.map(() => normalizeStep({}));
      target.euclidPulses = 0;
      const owner = pattern(payload.patternId);
      owner.lanes = owner.lanes.filter((l) => l.lockSourceLaneId !== target.laneId);
    }
    return next;
  }
  if (cmd === 'euclidFill') {
    const target = lane(payload.patternId, payload.laneId);
    if (!target) return next;
    const steps = target.stepCount;
    const pulses = Math.min(steps, Math.max(0, Number(payload.pulses ?? 0)));
    const rotation = Number(payload.rotation ?? 0);
    target.euclidPulses = pulses;
    let bucket = 0;
    const hits = [];
    for (let i = 0; i < steps; i += 1) {
      bucket += pulses;
      const hit = bucket >= steps;
      if (hit) bucket -= steps;
      hits.push(hit);
    }
    target.steps = target.steps.map((step, i) => ({
      ...step,
      active: hits[((i + rotation) % steps + steps) % steps],
      note: step.note || 60,
    }));
    return next;
  }
  if (cmd === 'setSteps') {
    let all = next;
    for (const each of payload.lanes ?? []) all = applyMockCommand(all, { cmd, patternId: payload.patternId, ...each });
    for (const step of payload.steps ?? [])
      all = applyMockCommand(all, { cmd: 'setStep', patternId: payload.patternId, laneId: payload.laneId, ...step });
    return all;
  }
  if (cmd === 'setStep' || cmd === 'toggleStep') {
    const target = lane(payload.patternId, payload.laneId);
    const step = target?.steps[Number(payload.index ?? -1)];
    if (!step) return next;
    if (cmd === 'toggleStep') {
      step.active = !step.active;
      if (step.active && !step.note) step.note = 60;
      return next;
    }
    for (const key of ['note', 'velocity', 'value', 'gate', 'microtiming', 'probability',
                       'ratchets', 'every', 'offset'])
      if (payload[key] !== undefined) step[key] = Number(payload[key]);
    for (const key of ['active', 'tie'])
      if (payload[key] !== undefined) step[key] = payload[key] === true;
    if (Array.isArray(payload.chord)) step.chordNotes = payload.chord.map(Number);
    for (const lockLane of pattern(payload.patternId)?.lanes
      .filter((l) => l.lockSourceLaneId === target.laneId) ?? []) {
      const lockStep = lockLane.steps[Number(payload.index ?? -1)];
      if (lockStep?.active) {
        lockStep.microtiming = step.microtiming;
        lockStep.probability = step.probability;
        lockStep.every = step.every;
        lockStep.offset = step.offset;
      }
    }
    return next;
  }
  if (cmd === 'setStepParameterLock' || cmd === 'setStepCcLock'
      || cmd === 'removeStepLock' || cmd === 'clearStepLocks') {
    const owner = pattern(payload.patternId);
    const source = lane(payload.patternId, payload.laneId);
    const index = Number(payload.index ?? -1);
    const sourceStep = source?.steps[index];
    if (!owner || !source || source.lockSourceLaneId) return next;

    const pruneEmpty = () => {
      owner.lanes = owner.lanes.filter((candidate) => !candidate.lockSourceLaneId
        || candidate.steps.some((candidateStep) => candidateStep.active));
    };
    if (cmd === 'clearStepLocks') {
      if (payload.index === undefined) {
        owner.lanes = owner.lanes.filter((candidate) => candidate.lockSourceLaneId !== source.laneId);
      } else if (sourceStep) {
        for (const lockLane of owner.lanes.filter((candidate) =>
          candidate.lockSourceLaneId === source.laneId))
          lockLane.steps[index] = normalizeStep({});
        pruneEmpty();
      }
      return next;
    }
    if (!sourceStep) return next;
    if (cmd === 'removeStepLock') {
      const lockLane = owner.lanes.find((candidate) => candidate.laneId === payload.lockLaneId
        && candidate.lockSourceLaneId === source.laneId);
      if (lockLane) lockLane.steps[index] = normalizeStep({});
      pruneEmpty();
      return next;
    }

    let lockLane;
    if (cmd === 'setStepParameterLock') {
      lockLane = owner.lanes.find((candidate) => candidate.type === 'parameter'
        && candidate.lockSourceLaneId === source.laneId
        && candidate.targetId === String(payload.targetId ?? '')
        && candidate.parameterId === String(payload.parameterId ?? ''));
      if (!lockLane) {
        lockLane = normalizePerformance({ patterns: [{ patternId: 'lock', lanes: [{
          laneId: nextMockId('mock-lock'),
          type: 'parameter',
          name: `Lock — ${mockBindingName(payload.parameterId, next.rack)}`,
          targetId: String(payload.targetId ?? ''),
          parameterId: String(payload.parameterId ?? ''),
          targetName: part(payload.targetId)?.pluginName ?? effect(payload.targetId)?.pluginName
            ?? next.rack.macros.find((macro) => macro.macroId === payload.targetId)?.name ?? '',
          resolved: true,
          lockSourceLaneId: source.laneId,
          stepCount: source.stepCount,
          stepsPerBeat: source.stepsPerBeat,
          muted: source.muted,
          glide: false,
          steps: Array.from({ length: source.stepCount }, () => ({})),
        }] }] }).patterns[0].lanes[0];
        owner.lanes.push(lockLane);
      }
    } else {
      const targetPartId = String(payload.targetPartId ?? source.targetPartId);
      const channel = Number(payload.channel ?? source.channel ?? 1);
      const ccNumber = Number(payload.ccNumber ?? 74);
      lockLane = owner.lanes.find((candidate) => candidate.type === 'cc'
        && candidate.lockSourceLaneId === source.laneId
        && candidate.targetPartId === targetPartId
        && candidate.channel === channel && candidate.ccNumber === ccNumber);
      if (!lockLane) {
        lockLane = normalizePerformance({ patterns: [{ patternId: 'lock', lanes: [{
          laneId: nextMockId('mock-lock'),
          type: 'cc',
          name: `Lock — CC${ccNumber}`,
          targetPartId,
          targetName: part(targetPartId)?.pluginName ?? '',
          resolved: true,
          channel,
          ccNumber,
          lockSourceLaneId: source.laneId,
          stepCount: source.stepCount,
          stepsPerBeat: source.stepsPerBeat,
          muted: source.muted,
          glide: false,
          steps: Array.from({ length: source.stepCount }, () => ({})),
        }] }] }).patterns[0].lanes[0];
        owner.lanes.push(lockLane);
      }
    }
    lockLane.steps[index] = normalizeStep({
      active: true,
      value: Math.min(1, Math.max(0, Number(payload.value ?? 0))),
      microtiming: sourceStep.microtiming,
      probability: sourceStep.probability,
      every: sourceStep.every,
      offset: sourceStep.offset,
    });
    return next;
  }
  if (cmd === 'addClip') {
    const source = pattern(payload.patternId);
    if (!source) return next;
    perf.clips.push(normalizePerformance({ clips: [{
      clipId: nextMockId('mock-clip'),
      name: payload.name || source.name,
      patternId: source.patternId,
      launchQuantize: perf.transport.defaultQuantize,
      fillPatternId: perf.patterns.find((candidate) =>
        candidate.variationGroupId && candidate.variationGroupId === source.variationGroupId
        && candidate.variationLabel === 'D' && candidate.patternId !== source.patternId)?.patternId ?? '',
    }] }).clips[0]);
    return next;
  }
  if (cmd === 'removeClip') {
    const removed = perf.clips.find((c) => c.clipId === payload.clipId);
    perf.clips = perf.clips.filter((c) => c.clipId !== payload.clipId);
    if ((removed?.looperLayer || removed?.gestureClip || removed?.frozenMidi)
        && !perf.clips.some((c) => c.patternId === removed.patternId))
      perf.patterns = perf.patterns.filter((p) => p.patternId !== removed.patternId);
    for (const scene of perf.scenes)
      scene.clipIds = scene.clipIds.filter((id) => id !== payload.clipId);
    for (const clip of perf.clips)
      if (clip.followClipId === payload.clipId) {
        clip.followClipId = '';
        if (clip.followAction === 'clip') {
          clip.followAction = 'none';
          clip.followAfterLoops = 0;
        }
      }
    return next;
  }
  if (cmd === 'setClipOptions') {
    const clip = perf.clips.find((c) => c.clipId === payload.clipId);
    if (!clip) return next;
    for (const key of ['name', 'launchQuantize', 'followClipId', 'followAction',
      'fillPatternId', 'fillQuantize'])
      if (payload[key] !== undefined) clip[key] = String(payload[key]);
    if (payload.followClipId !== undefined && payload.followAction === undefined)
      clip.followAction = String(payload.followClipId) ? 'clip' : 'none';
    if (payload.loop !== undefined) clip.loop = payload.loop === true;
    if (payload.followAfterLoops !== undefined) clip.followAfterLoops = Number(payload.followAfterLoops);
    if (payload.fillCc !== undefined)
      clip.fillCc = Math.max(-1, Math.min(127, Number(payload.fillCc)));
    if (payload.fillChannel !== undefined)
      clip.fillChannel = Math.max(0, Math.min(16, Number(payload.fillChannel)));
    return next;
  }
  if (cmd === 'launchClip' || cmd === 'stopClip' || cmd === 'stopAllClips') {
    // The mock has no clock, so a launch takes effect at once — the native side waits for the
    // quantization boundary and the UI shows `pending` until it lands.
    for (const clip of perf.clips) {
      if (cmd === 'stopAllClips') {
        clip.active = false;
        clip.fillActive = false;
      } else if (clip.clipId === payload.clipId) {
        clip.active = cmd === 'launchClip';
        if (!clip.active) clip.fillActive = false;
      }
    }
    return next;
  }
  if (cmd === 'setPerformanceFill') {
    const clip = perf.clips.find((candidate) => candidate.clipId === payload.clipId);
    if (!clip) return next;
    if (payload.active === true && (!clip.active || !clip.fillPatternId)) return next;
    clip.fillActive = payload.active === true;
    clip.fillPending = false;
    return next;
  }
  if (cmd === 'armCapture') {
    perf.capture = { ...perf.capture, armed: true,
      clipId: String(payload.clipId ?? ''), laneId: String(payload.laneId ?? '') };
    return next;
  }
  if (cmd === 'disarmCapture') {
    perf.capture = { ...perf.capture, armed: false, clipId: '', laneId: '' };
    return next;
  }
  if (cmd === 'captureRecentMidi') {
    // The browser mock has no MIDI device, so give the control a small, visible phrase. The
    // native host replaces this with the actual rolling journal and preserves its timing.
    const suffix = nextMockSuffix();
    const patternId = `mock-retro-pattern-${suffix}`;
    const laneId = `mock-retro-lane-${suffix}`;
    const clipId = `mock-retro-clip-${suffix}`;
    const notes = [60, 64, 67, 72];
    const steps = Array.from({ length: 16 }, (_, index) => normalizeStep(
      index % 4 === 0
        ? { active: true, note: notes[index / 4], velocity: 104, gate: 0.72,
            microtiming: index === 4 ? 0.08 : 0 }
        : {}));
    const captured = normalizePerformance({ patterns: [{
      patternId, name: 'Retrospective preview',
      lanes: [{ laneId, type: 'chord', name: 'Captured notes',
                targetPartId: next.rack.parts[0]?.partId ?? '', channel: 1,
                stepCount: 16, stepsPerBeat: 4, steps }],
    }], clips: [{
      clipId, patternId, name: 'Retrospective preview', launchQuantize: 'bar',
    }] });
    perf.patterns.push(captured.patterns[0]);
    perf.clips.push(captured.clips[0]);
    perf.capture = {
      ...perf.capture,
      historySeconds: Math.min(120, Number(payload.seconds ?? 30)),
      historyEvents: 8,
      historyHasNotes: true,
      historyCapacitySeconds: 120,
      lastPatternId: patternId,
      lastClipId: clipId,
      lastNoteCount: 4,
      lastStepCount: 16,
      lastSeconds: 4,
      lastTrimmed: false,
    };
    return next;
  }
  if (cmd === 'freezeMidiClip') {
    const sourceClip = perf.clips.find((clip) => clip.clipId === payload.clipId);
    const sourcePattern = sourceClip
      && perf.patterns.find((pattern) => pattern.patternId === sourceClip.patternId);
    if (!sourceClip || !sourcePattern || sourceClip.frozenMidi) return next;
    const cycles = Math.max(1, Math.min(8, Number(payload.cycles ?? 1)));
    const resultPpq = sourcePattern.lengthPpq * cycles;
    const suffix = nextMockSuffix();
    let noteCount = 0;
    const lanes = sourcePattern.lanes.filter((lane) => lane.type !== 'parameter').map((lane, laneIndex) => {
      const stepCount = Math.min(128, Math.max(1, Math.round(resultPpq * lane.stepsPerBeat)));
      const steps = Array.from({ length: stepCount }, (_, index) => {
        const source = lane.steps[index % Math.max(1, lane.steps.length)] ?? {};
        if (source.active) noteCount += Math.max(1, source.chordNotes?.length || 1);
        return normalizeStep({ ...source, probability: 100, every: 1, offset: 0, ratchets: 1 });
      });
      return { ...lane, laneId: `mock-frozen-lane-${suffix}-${laneIndex}`,
        name: `Frozen — ${lane.name || `Lane ${laneIndex + 1}`}`, stepCount, steps };
    });
    if (!noteCount || !lanes.length) return next;
    const patternId = `mock-frozen-pattern-${suffix}`;
    const clipId = `mock-frozen-clip-${suffix}`;
    const frozen = normalizePerformance({ patterns: [{
      patternId, name: `${sourceClip.name} (Frozen MIDI)`, lengthPpq: resultPpq, lanes,
    }], clips: [{
      clipId, patternId, name: `${sourceClip.name} (Frozen MIDI)`,
      launchQuantize: sourceClip.launchQuantize, loop: true, frozenMidi: true,
      frozenFromClipId: sourceClip.clipId, frozenCycles: cycles, frozenNoteCount: noteCount,
    }] });
    perf.patterns.push(frozen.patterns[0]);
    perf.clips.push(frozen.clips[0]);
    return next;
  }
  if (cmd === 'startMidiLoop') {
    perf.looper = {
      ...perf.looper,
      recording: true,
      overdubbing: Boolean(payload.clipId),
      targetClipId: String(payload.clipId ?? ''),
      elapsedSeconds: 0,
    };
    perf.transport.playing = true;
    return next;
  }
  if (cmd === 'cancelMidiLoop') {
    perf.looper = { ...perf.looper, recording: false, overdubbing: false,
                    targetClipId: '', elapsedSeconds: 0 };
    return next;
  }
  if (cmd === 'finishMidiLoop') {
    if (!perf.looper.recording) return next;
    if (perf.looper.overdubbing) {
      const target = perf.clips.find((clip) => clip.clipId === perf.looper.targetClipId);
      if (target?.looperLayer) target.overdubPasses += 1;
    } else {
      const suffix = nextMockSuffix();
      const layerNumber = perf.clips.filter((clip) => clip.looperLayer).length + 1;
      const patternId = `mock-loop-pattern-${suffix}`;
      const laneId = `mock-loop-lane-${suffix}`;
      const clipId = `mock-loop-clip-${suffix}`;
      const steps = Array.from({ length: 16 }, (_, index) => normalizeStep(
        [0, 3, 8, 11].includes(index)
          ? { active: true, note: [60, 67, 64, 72][[0, 3, 8, 11].indexOf(index)],
              velocity: 106, gate: 0.7 }
          : {}));
      const layer = normalizePerformance({ patterns: [{
        patternId, name: `Loop layer ${layerNumber}`,
        lanes: [{ laneId, type: 'chord', name: 'Captured notes',
                  targetPartId: next.rack.parts[0]?.partId ?? '', channel: 1,
                  stepCount: 16, stepsPerBeat: 4, steps }],
      }], clips: [{
        clipId, patternId, name: `Loop layer ${layerNumber}`, launchQuantize: 'immediate',
        loop: true, looperLayer: true, overdubPasses: 0, active: true,
      }] });
      perf.patterns.push(layer.patterns[0]);
      perf.clips.push(layer.clips[0]);
    }
    perf.looper = { ...perf.looper, recording: false, overdubbing: false,
                    targetClipId: '', elapsedSeconds: 0 };
    return next;
  }
  if (cmd === 'removeMidiLoop') {
    const target = perf.clips.find((clip) => clip.clipId === payload.clipId && clip.looperLayer);
    if (!target) return next;
    perf.clips = perf.clips.filter((clip) => clip.clipId !== target.clipId);
    if (!perf.clips.some((clip) => clip.patternId === target.patternId))
      perf.patterns = perf.patterns.filter((pattern) => pattern.patternId !== target.patternId);
    for (const scene of perf.scenes)
      scene.clipIds = scene.clipIds.filter((id) => id !== target.clipId);
    return next;
  }
  if (cmd === 'startGestureRecording') {
    perf.gestures = {
      ...perf.gestures,
      recording: true,
      mode: payload.clipId ? (payload.mode === 'replace' ? 'replace' : 'overdub') : 'new',
      targetClipId: String(payload.clipId ?? ''),
      pointCount: 0,
      targetCount: 0,
      elapsedSeconds: 0,
      truncated: false,
    };
    perf.transport.playing = true;
    return next;
  }
  if (cmd === 'cancelGestureRecording') {
    perf.gestures = { ...perf.gestures, recording: false, mode: 'new', targetClipId: '',
                      pointCount: 0, targetCount: 0, elapsedSeconds: 0, truncated: false };
    return next;
  }
  if (cmd === 'finishGestureRecording') {
    if (!perf.gestures.recording) return next;
    const suffix = nextMockSuffix();
    const makePreviewLane = (stepCount = 16, stepsPerBeat = 4) => ({
      laneId: `mock-gesture-lane-${suffix}`,
      type: 'parameter',
      name: 'Level',
      targetId: next.rack.parts[0]?.partId ?? '',
      parameterId: '@gain',
      targetName: next.rack.parts[0]?.name ?? 'Part',
      resolved: true,
      stepCount,
      stepsPerBeat,
      glide: true,
      steps: Array.from({ length: stepCount }, (_, index) => normalizeStep(
        [0, 4, 8, 12].includes(index)
          ? { active: true, value: [0.3, 0.82, 0.48, 0.7][index / 4] }
          : {})),
    });

    if (perf.gestures.targetClipId) {
      const target = perf.clips.find((clip) => clip.clipId === perf.gestures.targetClipId);
      const targetPattern = target && perf.patterns.find((p) => p.patternId === target.patternId);
      if (target && targetPattern) {
        const existing = targetPattern.lanes.find((lane) => lane.type === 'parameter'
          && !lane.lockSourceLaneId
          && lane.targetId === (next.rack.parts[0]?.partId ?? '') && lane.parameterId === '@gain');
        if (existing && perf.gestures.mode === 'replace') {
          const replacement = makePreviewLane(existing.stepCount, existing.stepsPerBeat);
          existing.steps = replacement.steps;
          existing.glide = true;
        } else if (!existing) {
          const source = targetPattern.lanes[0];
          targetPattern.lanes.push(makePreviewLane(source?.stepCount ?? 16,
                                                    source?.stepsPerBeat ?? 4));
        }
        target.gesturePasses += 1;
        perf.gestures.lastClipId = target.clipId;
      }
    } else {
      const gestureNumber = perf.clips.filter((clip) => clip.gestureClip).length + 1;
      const patternId = `mock-gesture-pattern-${suffix}`;
      const clipId = `mock-gesture-clip-${suffix}`;
      const recorded = normalizePerformance({ patterns: [{
        patternId, name: `Gesture ${gestureNumber}`, lanes: [makePreviewLane()],
      }], clips: [{
        clipId, patternId, name: `Gesture ${gestureNumber}`, launchQuantize: 'immediate',
        loop: true, gestureClip: true, gesturePasses: 1, active: true,
      }] });
      perf.patterns.push(recorded.patterns[0]);
      perf.clips.push(recorded.clips[0]);
      perf.gestures.lastClipId = clipId;
    }
    perf.gestures = { ...perf.gestures, recording: false, mode: 'new', targetClipId: '',
                      pointCount: 0, targetCount: 0, elapsedSeconds: 0 };
    return next;
  }
  if (cmd === 'clearGestureLanes') {
    const target = perf.clips.find((clip) => clip.clipId === payload.clipId);
    const targetPattern = target && perf.patterns.find((p) => p.patternId === target.patternId);
    if (!target || !targetPattern) return next;
    const sourceIds = new Set(targetPattern.lanes
      .filter((lane) => lane.type === 'parameter' && !lane.lockSourceLaneId)
      .map((lane) => lane.laneId));
    targetPattern.lanes = targetPattern.lanes.filter((lane) =>
      !sourceIds.has(lane.laneId) && !sourceIds.has(lane.lockSourceLaneId));
    target.gesturePasses = 0;
    return next;
  }
  if (cmd === 'addScene') {
    const scene = normalizePerformance({ scenes: [{
      sceneId: nextMockId('mock-scene'),
      name: payload.name || `Scene ${perf.scenes.length + 1}`,
      clipIds: perf.clips.filter((c) => c.active).map((c) => c.clipId),
      launchQuantize: perf.transport.defaultQuantize,
    }] }).scenes[0];
    captureMockSnapshot(scene, next);
    perf.scenes.push(scene);
    return next;
  }
  if (cmd === 'removeScene') {
    perf.scenes = perf.scenes.filter((s) => s.sceneId !== payload.sceneId);
    perf.setlist.items = perf.setlist.items.filter((i) => i.sceneId !== payload.sceneId);
    perf.arrangement.items = perf.arrangement.items.filter((i) => i.sceneId !== payload.sceneId);
    return next;
  }
  if (cmd === 'renameScene' || cmd === 'captureScene' || cmd === 'setSceneOptions'
      || cmd === 'setSceneClip') {
    const scene = perf.scenes.find((s) => s.sceneId === payload.sceneId);
    if (!scene) return next;
    if (cmd === 'renameScene') scene.name = String(payload.name ?? scene.name);
    else if (cmd === 'captureScene') {
      scene.clipIds = perf.clips.filter((c) => c.active).map((c) => c.clipId);
      captureMockSnapshot(scene, next);
    } else if (cmd === 'setSceneClip') {
      const included = payload.included === true;
      scene.clipIds = scene.clipIds.filter((id) => id !== payload.clipId);
      if (included) scene.clipIds.push(String(payload.clipId));
    } else {
      if (payload.launchQuantize !== undefined) scene.launchQuantize = String(payload.launchQuantize);
      if (payload.stopOtherClips !== undefined) scene.stopOtherClips = payload.stopOtherClips === true;
      if (payload.tempo !== undefined) scene.tempo = Number(payload.tempo);
      if (payload.pageId !== undefined) scene.pageId = String(payload.pageId);
      if (Array.isArray(payload.midiCues)) scene.midiCues = payload.midiCues;
      if (Array.isArray(payload.oscCues)) scene.oscCues = payload.oscCues;
      if (payload.morphBeats !== undefined)
        scene.morphBeats = Math.max(0, Math.min(32, Number(payload.morphBeats) || 0));
    }
    return next;
  }
  if (cmd === 'launchScene') {
    const scene = perf.scenes.find((s) => s.sceneId === payload.sceneId);
    if (!scene) return next;
    for (const clip of perf.clips) {
      const inScene = scene.clipIds.includes(clip.clipId);
      if (inScene) clip.active = true;
      else if (scene.stopOtherClips) clip.active = false;
    }
    if (scene.tempo > 0) perf.transport.tempo = scene.tempo;
    applyMockSnapshot(scene, next);
    perf.currentSceneId = scene.sceneId;
    perf.snapshotMorph = {
      active: false, sceneId: scene.sceneId, name: scene.name,
      durationBeats: scene.morphBeats, progress: 1,
      targetCount: scene.slots.reduce((count, slot) => count
        + (slot.applyVolume ? 1 : 0) + (slot.applyPan ? 1 : 0), 0)
        + scene.macros.length + scene.parameters.length,
    };
    return next;
  }
  if (cmd === 'addSetlistItem') {
    const scene = perf.scenes.find((s) => s.sceneId === payload.sceneId);
    perf.setlist.items.push({
      itemId: nextMockId('mock-item'),
      name: payload.name || scene?.name || `Item ${perf.setlist.items.length + 1}`,
      sceneId: String(payload.sceneId ?? ''),
      rackRecordId: String(payload.rackRecordId ?? ''),
      pageId: String(payload.pageId ?? scene?.pageId ?? ''),
      sceneName: scene?.name ?? '',
      missing: !!payload.sceneId && !scene,
      notes: '',
      tempo: 0,
      plannedSeconds: 0,
      sections: [],
      tracks: payload.tracks ? next.rack.parts.filter((p) => !p.liveInput && p.pluginName)
        .map((p) => ({ trackId: nextMockId('mock-track'), name: p.pluginName, partId: p.partId, kind: 'notes' })) : [],
      sectionsLoop: false,
    });
    return next;
  }
  if (cmd === 'setSetlistOptions') {
    if (payload.transpose !== undefined) perf.setlist.transpose = clampNumber(payload.transpose,-24,24,0);
    if (payload.preloadAhead !== undefined)
      perf.setlist.preloadAhead = Math.max(0, Math.min(2, Number(payload.preloadAhead ?? 0)));
    return next;
  }
  if (cmd === 'removeSetlistItem' || cmd === 'setSetlistItem' || cmd === 'moveSetlistItem') {
    const index = perf.setlist.items.findIndex((i) => i.itemId === payload.itemId);
    if (index < 0) return next;
    // As natively: the current song stays current as others move; removing it leaves none.
    const currentId = perf.setlist.items[perf.setlist.currentIndex]?.itemId ?? '';
    if (cmd === 'removeSetlistItem') {
      perf.setlist.items.splice(index, 1);
      perf.setlist.currentIndex = perf.setlist.items.findIndex((i) => i.itemId === currentId);
      mockShowPlaying(perf);
    } else if (cmd === 'moveSetlistItem') {
      const [item] = perf.setlist.items.splice(index, 1);
      perf.setlist.items.splice(Math.min(perf.setlist.items.length,
                                         Math.max(0, Number(payload.index ?? index))), 0, item);
      perf.setlist.currentIndex = perf.setlist.items.findIndex((i) => i.itemId === currentId);
    } else {
      const item = perf.setlist.items[index];
      for (const key of ['name', 'notes', 'rackRecordId', 'pageId'])
        if (payload[key] !== undefined) item[key] = String(payload[key]);
      if (payload.transpose !== undefined) item.transpose = clampNumber(payload.transpose,-24,24,0);
      if (payload.tempo !== undefined) item.tempo = Number(payload.tempo);
      if (Array.isArray(payload.midiCues)) item.midiCues = payload.midiCues;
      if (Array.isArray(payload.backing)) item.backing = payload.backing;
      if (Array.isArray(payload.oscCues)) item.oscCues = payload.oscCues;
      if (payload.plannedSeconds !== undefined)
        item.plannedSeconds = Math.max(0, Math.min(3600, Math.round(Number(payload.plannedSeconds)) || 0));
      if (payload.sceneId !== undefined) {
        item.sceneId = String(payload.sceneId);
        const scene = perf.scenes.find((s) => s.sceneId === item.sceneId);
        item.sceneName = scene?.name ?? '';
        item.missing = !!item.sceneId && !scene;
      }
    }
    return next;
  }
  if (cmd === 'resetSetlistClock') {
    if (perf.setlist.currentIndex >= 0) perf.setlist.startedAtMs = perf.setlist.songStartedAtMs = Date.now();
    return next;
  }
  if (cmd === 'setlistGo' || cmd === 'setlistNext' || cmd === 'setlistPrev') {
    const target = cmd === 'setlistGo' ? Number(payload.index ?? 0)
      : cmd === 'setlistNext' ? perf.setlist.currentIndex + 1 : perf.setlist.currentIndex - 1;
    const item = perf.setlist.items[target];
    // The native rule, mirrored: an item whose scene is gone leaves the rig where it was.
    if (!item || item.missing) return next;
    // The stage's clocks, as the host keeps them: the song starts now, and so does the set
    // when this is its first song or the set is starting over at song 1.
    const now = Date.now();
    if (perf.setlist.currentIndex < 0 || target === 0 || !perf.setlist.startedAtMs) perf.setlist.startedAtMs = now;
    perf.setlist.songStartedAtMs = now;
    if (perf.arrangement.playing) { perf.arrangement.playing = false; perf.arrangement.currentIndex = -1; }
    perf.setlist.currentIndex = target;
    perf.setlist.loadingIndex = -1;
    mockShowPlaying(perf);
    const sections = item.sections ?? [];
    if (sections.length > 0 && perf.transport.playing) return applyMockCommand(next, { cmd: 'startArrangement', index: 0 });
    const opening = item.sceneId || sections[0]?.sceneId;
    if (opening) return applyMockCommand(next, { cmd: 'launchScene', sceneId: opening });
    return next;
  }
  if (cmd === 'exportSong' || cmd === 'closeSongExport') {
    const song = perf.setlist.items.find((item) => item.itemId === payload.itemId);
    perf.songExport = song ? { phase: 'saved', songId: song.itemId, name: song.name, file: `Music/${song.name}.${payload.as === 'wav' ? 'wav' : 'mid'}`, dropouts: 0 }
      : { phase: '', songId: '', name: '', file: '', dropouts: 0 };
    return next;
  }
  if (SONG_COMMANDS.includes(cmd)) {
    songCommand(perf, payload, normalizePerformance, nextMockId);
    mockShowPlaying(perf);
    return next;
  }
  if (cmd === 'addArrangementItem') {
    const scene = perf.scenes.find((s) => s.sceneId === payload.sceneId);
    const target = mockSectionsFor(perf, payload.songId);
    if (!scene || !target || (perf.arrangement.playing && mockIsPlaying(perf, payload.songId))) return next;
    target.items.push({
      itemId: nextMockId('mock-arrangement'),
      name: String(payload.name || scene.name),
      sceneId: scene.sceneId,
      sceneName: scene.name,
      missing: false,
      bars: Math.max(1, Math.min(128, Number(payload.bars ?? 4))),
    });
    mockShowPlaying(perf);
    return next;
  }
  if (cmd === 'removeArrangementItem' || cmd === 'setArrangementItem'
      || cmd === 'moveArrangementItem') {
    const target = mockSectionsFor(perf, payload.songId);
    if (!target || (perf.arrangement.playing && mockIsPlaying(perf, payload.songId))) return next;
    const index = target.items.findIndex((i) => i.itemId === payload.itemId);
    if (index < 0) return next;
    if (cmd === 'removeArrangementItem') {
      target.items.splice(index, 1);
      dropUnusedSongScenes(perf);
    } else if (cmd === 'moveArrangementItem') {
      const [item] = target.items.splice(index, 1);
      target.items.splice(Math.min(target.items.length,
        Math.max(0, Number(payload.index ?? index))), 0, item);
    } else {
      const item = target.items[index];
      if (payload.chart !== undefined) item.chart = String(payload.chart);
      if (payload.name !== undefined) {
        item.name = String(payload.name);
        const own = perf.scenes.find((s) => s.sceneId === item.sceneId && s.songId);
        if (own) {
          own.name = item.name;
          for (const other of target.items) if (other.sceneId === own.sceneId) other.name = item.name;
        }
      }
      if (payload.bars !== undefined)
        item.bars = Math.max(1, Math.min(128, Number(payload.bars)));
      if (payload.sceneId !== undefined) {
        const scene = perf.scenes.find((s) => s.sceneId === payload.sceneId);
        if (!scene) return next;
        item.sceneId = scene.sceneId;
        item.sceneName = scene.name;
        item.missing = false;
      }
    }
    mockShowPlaying(perf);
    return next;
  }
  if (cmd === 'setArrangementOptions') {
    const target = mockSectionsFor(perf, payload.songId);
    if (target && payload.loop !== undefined) target.setLoop(payload.loop === true);
    mockShowPlaying(perf);
    return next;
  }
  if (cmd === 'startArrangement') {
    const index = Math.max(0, Number(payload.index ?? 0));
    const item = perf.arrangement.items[index];
    if (!item || item.missing) return next;
    perf.arrangement.playing = true;
    perf.arrangement.currentIndex = index;
    perf.arrangement.queuedIndex = -1;
    perf.arrangement.ending = false;
    perf.arrangement.progress = 0;
    perf.arrangement.bar = 1;
    perf.transport.playing = true;
    return applyMockCommand(next, { cmd: 'launchScene', sceneId: item.sceneId });
  }
  if (cmd === 'goToSection') {
    const index = Number(payload.index ?? 0);
    if (!perf.arrangement.playing || perf.arrangement.queuedIndex === index) return applyMockCommand(next, { cmd: 'startArrangement', index });
    if (perf.arrangement.items[index]) Object.assign(perf.arrangement, { queuedIndex: index, staying: false });
    return next;
  }
  if (cmd === 'stayInSection') {
    perf.arrangement.staying = perf.arrangement.playing && (payload.on ?? !perf.arrangement.staying) === true;
    if (perf.arrangement.staying) perf.arrangement.queuedIndex = -1;
    return next;
  }
  if (cmd === 'setTrackByHand') {
    for (const song of perf.setlist.items) for (const track of song.tracks ?? [])
      if (track.trackId === payload.trackId) track.byHand = payload.on === true;
    return next;
  }
  if (cmd === 'stopArrangement') {
    perf.arrangement.staying = false;
    perf.arrangement.playing = false;
    perf.arrangement.currentIndex = -1;
    perf.arrangement.queuedIndex = -1;
    perf.arrangement.ending = false;
    perf.arrangement.progress = 0;
    perf.arrangement.bar = 0;
    for (const clip of perf.clips) clip.active = false;
    return next;
  }
  if (cmd === 'hostNote') {
    // Nothing to hear in a browser — the mock accepts the note so the keys still light.
    return next;
  }
  if (cmd === 'setMasterLevel') {
    next.product.daw.masterLevel = Math.min(2, Math.max(0, Number(payload.level ?? 1)));
    return next;
  }
  if (cmd === 'setOutputLevel') {
    const levels = next.product.daw.outputLevels ??= Array(8).fill(1);
    if (payload.pair >= 0 && payload.pair < 8) levels[payload.pair] = Math.min(2,Math.max(0,payload.level));
    return next;
  }
  if (cmd === 'setOutputPairs') {
    next.product.daw.outputPairs = Math.min(8, Math.max(1, Number(payload.pairs ?? 1)));
    return next;
  }
  if (cmd === 'setPartOutputPair') {
    const target = part(payload.partId);
    if (target)
      target.outputPair = Math.min(next.product.daw.outputPairs - 1,
                                   Math.max(0, Number(payload.pair ?? 0)));
    return next;
  }
  if (cmd === 'claimHardwareSurface' || cmd === 'releaseHardwareSurface') {
    const owned = cmd === 'claimHardwareSurface';
    next.product.hardware = { owner: owned ? 'this instance' : 'nobody', owned };
    return next;
  }
  if (cmd === 'clearActiveHostingIncidents') {
    next.product.activeHostingIncidents = [];
    return next;
  }
  if (cmd === 'adoptLegacyData' || cmd === 'declineLegacyData') {
    // As the host: a choice only while there is something on offer; bringing it over happens
    // at the next start, which a browser preview never has.
    if (['offered', 'pending'].includes(next.product.data.legacy))
      next.product.data = { ...next.product.data, legacy: cmd === 'adoptLegacyData' ? 'pending' : 'declined' };
    return next;
  }
  if (cmd === 'setSafeMode') {
    const level = ['normal', 'skipSuspects', 'noThirdParty'].includes(payload.level)
      ? payload.level
      : 'normal';
    next.reliability.safeMode.level = level;
    return next;
  }
  if (cmd === 'clearSafeModeSuspect') {
    const safe = next.reliability.safeMode;
    safe.suspects = safe.suspects.filter((s) => s.modulePath !== payload.modulePath);
    // The native rule, mirrored: skipSuspects with nothing to skip is a warning light nobody
    // can turn off, so it drops back. A safe mode the user chose is left alone.
    if (safe.suspects.length === 0 && safe.level === 'skipSuspects') safe.level = 'normal';
    return next;
  }
  if (cmd === 'clearAllSafeModeSuspects') {
    const safe = next.reliability.safeMode;
    safe.suspects = [];
    if (safe.level === 'skipSuspects') safe.level = 'normal';
    return next;
  }
  if (cmd === 'installLicence' || cmd === 'removeLicence'
      || cmd === 'activateLicenceHere' || cmd === 'deactivateLicenceHere') {
    // The browser preview has no public key and no crypto, so it cannot verify a licence and
    // does not pretend to. Reporting "installed" here would make the mock the one place in the
    // product where an unsigned file is accepted, which is exactly the wrong thing to mock.
    if (cmd === 'removeLicence') {
      next.licence = { ...emptyLicence(), loadedParts: next.licence.loadedParts };
      return next;
    }
    next.licence = {
      ...next.licence,
      detail: 'Licences are verified by the native side. This browser preview has no key to '
            + 'check one against, so nothing was installed.',
    };
    return next;
  }
  if (cmd === 'acknowledgeRecovery') {
    // Clears the notice, never the standing offer — the known-good is a state, not a message.
    Object.assign(next.reliability.recovery, {
      interrupted: false, lastOperation: '', lastOperationDetail: '', preservedStateFile: '',
    });
    return next;
  }
  if (cmd === 'restoreLastKnownGood') {
    if (!next.reliability.recovery.hasLastKnownGood) return next;
    Object.assign(next.reliability.recovery, {
      interrupted: false, lastOperation: '', lastOperationDetail: '', preservedStateFile: '',
    });
    next.reliability.damagedState = [];
    return next;
  }
  if (cmd === 'setAutomaticFailover') {
    const failover = next.reliability.automaticFailover;
    if (Object.hasOwn(payload, 'enabled')) failover.enabled = payload.enabled === true;
    if (Object.hasOwn(payload, 'maxAttempts'))
      failover.maxAttempts = Math.max(1, Math.min(5, Math.round(Number(payload.maxAttempts) || 3)));
    if (Object.hasOwn(payload, 'retryDelayMs'))
      failover.retryDelayMs = Math.max(100, Math.min(10000,
        Math.round(Number(payload.retryDelayMs) || 500)));
    if (failover.enabled) {
      for (const event of failover.events) {
        if (event.state === 'failed' || event.state === 'bypassed') {
          event.state = 'waiting';
          event.attempts = 0;
        }
      }
    } else {
      for (const event of failover.events) {
        if (event.state === 'waiting') {
          event.state = 'bypassed';
          event.nextAttemptMs = 0;
        }
      }
    }
    return next;
  }
  if (cmd === 'retryFailedProcessor') {
    const event = next.reliability.automaticFailover.events
      .find((candidate) => candidate.targetId === payload.targetId);
    if (event) {
      event.state = 'recovered';
      event.attempts = 1;
      event.error = '';
      event.nextAttemptMs = 0;
    }
    return next;
  }
  if (cmd === 'dismissFailoverEvent') {
    next.reliability.automaticFailover.events = next.reliability.automaticFailover.events
      .filter((event) => event.targetId !== payload.targetId);
    return next;
  }
  if (cmd === 'addMidiSlot' || cmd === 'splitLegacyShaping' || cmd === 'removeMidiSlot' || cmd === 'moveMidiSlot'
      || cmd === 'setMidiSlotBypassed' || cmd === 'setMidiSlotOptions') {
    const target = part(payload.partId);
    if (!target) return next;
    const chain = target.midiChain;
    const index = chain.findIndex((s) => s.slotId === payload.slotId);

    if (cmd === 'addMidiSlot') {
      const type = canonicalSlotType(payload.type);
      if (!midiSlotTypes.includes(type) || chain.length >= 8) return next;
      // A module added now follows the part's song key, as MidiSlot::create does.
      chain.push(normalizeMidiSlot({ slotId: nextMockId('mock-slot'), type, fx: { followSongKey: true } }));
      return next;
    }
    if (index < 0) return next;
    if (cmd === 'splitLegacyShaping') {
      const original = chain[index];
      if (original.type !== 'fx') return next;
      const types = ['velocity', 'key', 'chord'];
      if (original.fx.drumNotes?.length) types.unshift('drumMap');
      if (chain.length - 1 + types.length > 8) return next;
      chain.splice(index, 1, ...types.map(type => normalizeMidiSlot({
        ...original, type, slotId: type === 'chord' ? original.slotId : nextMockId('mock-slot'),
      })));
    } else if (cmd === 'removeMidiSlot') {
      chain.splice(index, 1);
    } else if (cmd === 'moveMidiSlot') {
      const to = Math.max(0, Math.min(chain.length - 1, Number(payload.index ?? index)));
      chain.splice(to, 0, ...chain.splice(index, 1));
    } else if (cmd === 'setMidiSlotBypassed') {
      chain[index].bypassed = payload.bypassed === true;
    } else {
      // Which settings block a module edits follows its type, exactly as the native side
      // decides it: the arp has its own, the later note modules share `mod`, everything else is
      // a note shaper.
      const laterModules = ['echo', 'strum', 'humanize', 'chance', 'length', 'latch', 'mpe',
                            'articulation'];
      const block = ['arp', 'sequencer'].includes(chain[index].type) ? chain[index].arp
        : laterModules.includes(chain[index].type) ? chain[index].mod
        : chain[index].fx;
      for (const [key, value] of Object.entries(payload)) {
        if (['cmd', 'partId', 'slotId'].includes(key) || !(key in block)) continue;
        block[key] = OBJECT_ARRAY_FIELDS.includes(key)
          ? (Array.isArray(value) ? value.map((entry) => ({ ...entry })) : block[key])
          : typeof block[key] === 'boolean' ? value === true
          : typeof block[key] === 'number' ? Number(value)
          : Array.isArray(block[key]) ? (Array.isArray(value) ? value.map(Number) : block[key])
          : String(value);
      }
      if (block === chain[index].fx) applyLegacyChordField(block, payload);
      if ('amount' in payload) chain[index].amount = clampNumber(payload.amount, 0, 1, 1);
      // The arp's scale lives in its fx block, as on the native side.
      if (['arp', 'sequencer'].includes(chain[index].type))
        for (const key of ['followSongKey', 'scaleType', 'scaleRoot'])
          if (key in payload) chain[index].fx[key] = key === 'followSongKey' ? payload[key] === true
            : key === 'scaleRoot' ? Number(payload[key]) : String(payload[key]);
      if (chain[index].type === 'strum') {
        if ('strumDown' in payload && !('strumPattern' in payload))
          block.strumPattern = payload.strumDown === true ? 'descending' : 'ascending';
        if ('strumPattern' in payload)
          block.strumDown = payload.strumPattern === 'descending';
      }
      // Native commands clamp and order calibration ranges immediately. Re-normalize the
      // edited slot here too, so localhost never previews an impossible device profile.
      chain[index] = normalizeMidiSlot(chain[index]);
    }
    return next;
  }
  if (cmd === 'setPartArp' || cmd === 'setPartMidiFx') {
    const target = part(payload.partId);
    if (!target) return next;
    const block = cmd === 'setPartArp' ? target.arp : target.midiFx;
    for (const [key, value] of Object.entries(payload)) {
      if (key === 'cmd' || key === 'partId' || !(key in block)) continue;
      block[key] = OBJECT_ARRAY_FIELDS.includes(key)
        ? (Array.isArray(value) ? value.map((entry) => ({ ...entry })) : block[key])
        : typeof block[key] === 'boolean' ? value === true
        : typeof block[key] === 'number' ? Number(value)
        : Array.isArray(block[key]) ? (Array.isArray(value) ? value.map(Number) : block[key])
        : String(value);
    }
    if (cmd === 'setPartMidiFx') applyLegacyChordField(block, payload);
    // The part-level setters are doors onto the chain's first slot of that family, exactly
    // as the native side treats them — mirroring here keeps one truth on screen.
    const wantsArp = cmd === 'setPartArp';
    let slot = target.midiChain.find((s) => ['arp', 'sequencer'].includes(s.type) === wantsArp);
    if (!slot) {
      slot = normalizeMidiSlot({ slotId: nextMockId('mock-slot'), type: wantsArp ? 'arp' : 'fx' });
      target.midiChain[wantsArp ? 'push' : 'unshift'](slot);
    }
    if (wantsArp) slot.arp = { ...block };
    else slot.fx = { ...block };
    return next;
  }

  return next; // getState / scan / panic mutate nothing mockable
}

let initialized = false;
let mockLfoTimer = 0;

/** Wires the bridge listeners (or seeds mock state) and asks for the first snapshot.
 *  Idempotent; the workspace calls it on mount. */
export function initInstrumentHostBridge() {
  if (initialized) return;
  initialized = true;

  if (!isHostAvailable()) {
    hostState.set(mockHostState());
    hostAudioDevices.set(mockAudioDevices());
    hostProject.set(mockHostProject());
    let lastLfoTick = globalThis.performance?.now?.() ?? Date.now();
    mockLfoTimer = window.setInterval(() => {
      const now = globalThis.performance?.now?.() ?? Date.now();
      const elapsed = (now - lastLfoTick) / 1000;
      lastLfoTick = now;
      hostState.update((state) => {
        let next = state;
        if (next.rack.midiLfos.length > 0) next = advanceMockMidiLfos(next, elapsed);
        if (next.rack.envelopes.length > 0) next = advanceMockEnvelopes(next, elapsed);
        if (next.rack.msegs.length > 0) next = advanceMockMsegs(next, elapsed);
        if (next.rack.randomModulators.length > 0)
          next = advanceMockRandomModulators(next, elapsed);
        receivePlayhead(songPlayhead(next.performance, elapsed));
        return next;
      });
    }, 50);
    return;
  }

  onInstrumentHostPractice(packet => hostPractice.update(previous => ({...previous, ...packet,
    run: packet.options ? packet.run : previous.run})));
  onInstrumentHostLineCheck(payload=>hostLineCheck.set(payload));
  onInstrumentHostMidiPortLearn(payload=>hostMidiPortLearn.set(payload || {}));
  onInstrumentHostInputLearn(payload=>hostInputLearn.set(payload || {}));
  onInstrumentHostAudioDevices((payload) => hostAudioDevices.set(normalizeAudioDevices(payload)));
  onInstrumentHostProject((payload) => hostProject.set(normalizeHostProject(payload)));
  onInstrumentHostBuildProgress((payload) => hostBuild.update((b) => applyBuildProgress(b, payload)));
  onInstrumentHostParameters((payload) => {
    const partId = String(payload?.partId ?? '');
    parameterRequestsInFlight.delete(partId);
    hostParameters.set(normalizeHostParameters(payload));
    if (parameterRequestsPending.delete(partId)) requestParameters(partId);
  });
  onInstrumentHostParamValues((payload) => {
    hostParameters.update((r) => applyParamValues(r, payload));
    hostState.update((state) => applyControlSlotValues(state, payload));
  });
  onInstrumentHostMeters(receiveHostMeters);
  onInstrumentHostLibrary((payload) => {
    const normalized = normalizeHostLibrary(payload);
    if (payload?.consumer === 'assignments') {
      assignmentSounds.set({query:payload.query || '',records:normalized.records});
      return;
    }
    if (payload?.consumer === 'palette') {
      hostPaletteSounds.set({ query: payload.query || '', records: normalized.records });
      return;
    }
    if (payload?.consumer === 'setlist') {
      hostRackCaptures.set(normalized.records.filter((record) => record.type === 'rack'));
      return;
    }
    hostLibrary.update((previous) => mergeLibraryPage(previous, normalized));
  });
  onInstrumentHostVersionDiff((payload) => hostVersionDiff.set(normalizeVersionDiff(payload)));
  onTouchedPageCandidates(rows => touchedPageCandidates.set(Array.isArray(rows) ? rows : []));
  onRecordingMatches(p => {
    if (String(p.requestId).startsWith('preview-')) recordingPreviewError.set({requestId:p.requestId,error:p.error || ''});
    else recordingMatches.set({requestId:p.requestId,matches:(p.matches || []).map(normalizeMatch),error:p.error || ''});
  });
  onInstrumentHostSimilar((payload) => hostSimilar.set(normalizeSimilar(payload)));
  onInstrumentHostUnplayed((payload) => hostUnplayed.set(normalizeUnplayed(payload)));
  onInstrumentHostRecordFamily((payload) => hostRecordFamily.set(normalizeRecordFamily(payload)));
  onInstrumentHostSubstitutes((payload) => hostSubstitutes.set(normalizeSubstitutes(payload)));
  onInstrumentHostSurfaceBrowse((payload) => hostSurfaceBrowse.set(normalizeSurfaceBrowse(payload)));
  onInstrumentHostAudition((payload) => hostAudition.update((was) => ({
    recordId: String(payload?.recordId ?? ''),
    // A 'phrase' answer is the setting changing, not a sound starting — it must not blank the
    // indicator for whatever is currently playing.
    stage: payload?.stage === 'phrase' ? was.stage : String(payload?.stage ?? ''),
    detail: payload?.stage === 'phrase' ? was.detail : String(payload?.detail ?? ''),
    phrase: String(payload?.phrase ?? was.phrase),
    bars: Number(payload?.bars ?? was.bars),
  })));
  onInstrumentHostAnalysisProgress((payload) => hostAnalysis.set({
    done: Number(payload?.done ?? 0),
    total: Number(payload?.total ?? 0),
    what: String(payload?.what ?? ''),
    running: payload?.running === true,
  }));
  onInstrumentHostSupportBundle((payload) => hostSupportBundle.set(normalizeSupportBundle(payload)));
  onInstrumentHostLicenceReceipt((payload) => hostLicenceReceipt.set(String(payload?.receipt ?? '')));
  onInstrumentHostMidiHealth((payload) => hostState.update((state) => ({
    ...state,
    reliability: { ...state.reliability, midi: normalizeMidiHealth(payload) },
  })));
  onInstrumentHostLayerNote(payload => hostLayerNote.set(payload));
  onInstrumentHostMidiActivity((payload) => hostMidiActivity.update((a) => ({
    device: String(payload?.device ?? ''),
    text: String(payload?.text ?? ''),
    // -1 for anything that was not a controller, so the surface drawing cannot light a knob
    // because a note-on happened to arrive.
    cc: Number.isInteger(payload?.cc) ? payload.cc : -1,
    // -1 unless a note: the drawing lights a pad the same way it lights a knob.
    note: Number.isInteger(payload?.note) ? payload.note : -1,
    channel: Number(payload?.channel ?? 0),
    value: Number(payload?.value ?? 0),
    attack: payload?.attack ?? null,
    // Every touch since the last tick ([kind, a, b]): 0 note-on (note, velocity), 1 controller
    // (number, value), 2 channel pressure (-, value), 3 poly aftertouch (note, value).
    touch: (Array.isArray(payload?.touch) ? payload.touch : [])
      .filter((t) => Array.isArray(t) && t.length === 3).map((t) => t.map(Number)),
    seq: a.seq + 1,
  })));
  onInstrumentHostSurface((payload) => hostSurface.set(normalizeHostSurface(payload)));
  onInstrumentHostSurfaceLayout((payload) => hostSurfaceLayout.set(normalizeSurfaceLayout(payload)));
  onInstrumentHostSurfaceScreen((payload) => hostSurfaceScreen.set(normalizeSurfaceScreen(payload)));
  onInstrumentHostMidiLearn((payload) => hostMidiLearn.set(normalizeMidiLearn(payload)));
  onInstrumentHostParamLearn((payload) => hostParamLearn.set({
    armed: payload?.armed === true,
    pageId: String(payload?.pageId ?? ''),
    slotId: String(payload?.slotId ?? ''),
    parameterId: String(payload?.parameterId ?? ''),
  }));
  onInstrumentHostArpStep((payload) => hostArpStep.update((steps) => ({
    ...steps,
    [String(payload?.partId ?? '')]: Number.isInteger(payload?.step) ? payload.step : -1,
  })));
  onInstrumentHostLfoActivity((payload) => hostState.update((state) => {
    const values = new Map((Array.isArray(payload?.lfos) ? payload.lfos : []).map((lfo) => [
      String(lfo?.lfoId ?? ''),
      {
        phase: Math.max(0, Math.min(1, Number(lfo?.phase ?? 0) || 0)),
        value: Math.max(0, Math.min(1, Number(lfo?.value ?? 0) || 0)),
      },
    ]));
    const macroValues = new Map((Array.isArray(payload?.macros) ? payload.macros : []).map((macro) => [
      String(macro?.macroId ?? ''),
      Math.max(0, Math.min(1, Number(macro?.value ?? 0) || 0)),
    ]));
    if (values.size === 0) return state;
    return {
      ...state,
      rack: {
        ...state.rack,
        midiLfos: state.rack.midiLfos.map((lfo) => ({ ...lfo, ...(values.get(lfo.lfoId) ?? {}) })),
        macros: state.rack.macros.map((macro) => macroValues.has(macro.macroId)
          ? { ...macro, value: macroValues.get(macro.macroId) } : macro),
        modulationRoutes: state.rack.modulationRoutes.map((route) => route.sourceType === 'lfo'
          && values.has(route.sourceId)
          ? { ...route, sourceValue: values.get(route.sourceId).value }
          : route),
      },
    };
  }));
  onInstrumentHostEnvelopeActivity((payload) => hostState.update((state) => {
    const values = new Map((Array.isArray(payload?.envelopes) ? payload.envelopes : []).map((envelope) => [
      String(envelope?.envelopeId ?? ''),
      {
        stage: ['idle', 'attack', 'decay', 'sustain', 'release'].includes(envelope?.stage)
          ? envelope.stage : 'idle',
        stageProgress: Math.max(0, Math.min(1, Number(envelope?.progress ?? 0) || 0)),
        value: Math.max(0, Math.min(1, Number(envelope?.value ?? 0) || 0)),
        gate: envelope?.gate === true,
      },
    ]));
    const macroValues = new Map((Array.isArray(payload?.macros) ? payload.macros : []).map((macro) => [
      String(macro?.macroId ?? ''),
      Math.max(0, Math.min(1, Number(macro?.value ?? 0) || 0)),
    ]));
    if (values.size === 0) return state;
    return {
      ...state,
      rack: {
        ...state.rack,
        envelopes: state.rack.envelopes.map((envelope) => ({
          ...envelope, ...(values.get(envelope.envelopeId) ?? {}),
        })),
        macros: state.rack.macros.map((macro) => macroValues.has(macro.macroId)
          ? { ...macro, value: macroValues.get(macro.macroId) } : macro),
        modulationRoutes: state.rack.modulationRoutes.map((route) => route.sourceType === 'envelope'
          && values.has(route.sourceId)
          ? { ...route, sourceValue: values.get(route.sourceId).value }
          : route),
      },
    };
  }));
  onInstrumentHostMsegActivity((payload) => hostState.update((state) => {
    const values = new Map((Array.isArray(payload?.msegs) ? payload.msegs : []).map((mseg) => [
      String(mseg?.msegId ?? ''),
      {
        phase: Math.max(0, Math.min(1, Number(mseg?.phase ?? 0) || 0)),
        value: Math.max(0, Math.min(1, Number(mseg?.value ?? 0) || 0)),
      },
    ]));
    const macroValues = new Map((Array.isArray(payload?.macros) ? payload.macros : []).map((macro) => [
      String(macro?.macroId ?? ''),
      Math.max(0, Math.min(1, Number(macro?.value ?? 0) || 0)),
    ]));
    if (values.size === 0) return state;
    return {
      ...state,
      rack: {
        ...state.rack,
        msegs: state.rack.msegs.map((mseg) => ({ ...mseg, ...(values.get(mseg.msegId) ?? {}) })),
        macros: state.rack.macros.map((macro) => macroValues.has(macro.macroId)
          ? { ...macro, value: macroValues.get(macro.macroId) } : macro),
        modulationRoutes: state.rack.modulationRoutes.map((route) => route.sourceType === 'mseg'
          && values.has(route.sourceId)
          ? { ...route, sourceValue: values.get(route.sourceId).value }
          : route),
      },
    };
  }));
  onInstrumentHostRandomModulatorActivity((payload) => hostState.update((state) => {
    const values = new Map((Array.isArray(payload?.randomModulators)
      ? payload.randomModulators : []).map((random) => [
        String(random?.randomId ?? ''),
        {
          phase: Math.max(0, Math.min(1, Number(random?.phase ?? 0) || 0)),
          value: Math.max(0, Math.min(1, Number(random?.value ?? 0) || 0)),
          step: Math.floor(Number(random?.step ?? -1) || 0),
        },
      ]));
    const macroValues = new Map((Array.isArray(payload?.macros) ? payload.macros : []).map((macro) => [
      String(macro?.macroId ?? ''),
      Math.max(0, Math.min(1, Number(macro?.value ?? 0) || 0)),
    ]));
    if (values.size === 0) return state;
    return {
      ...state,
      rack: {
        ...state.rack,
        randomModulators: state.rack.randomModulators.map((random) => ({
          ...random, ...(values.get(random.randomId) ?? {}),
        })),
        macros: state.rack.macros.map((macro) => macroValues.has(macro.macroId)
          ? { ...macro, value: macroValues.get(macro.macroId) } : macro),
        modulationRoutes: state.rack.modulationRoutes.map((route) => route.sourceType === 'random'
          && values.has(route.sourceId)
          ? { ...route, sourceValue: values.get(route.sourceId).value }
          : route),
      },
    };
  }));
  onInstrumentHostPlayhead((payload) => {
    receivePlayhead(payload);
    const bar = Number(payload?.bar ?? 0), beat = Number(payload?.beat ?? 0);
    const { transport } = get(hostState).performance;
    if (transport.bar !== bar || transport.beat !== beat)
      hostState.update((state) => ({ ...state, performance: { ...state.performance, transport: { ...state.performance.transport, bar, beat } } }));
  });
  onInstrumentHostSongPlace((payload) => {
    hostSongChords.set({ chord: payload?.chord ?? [], nextChord: payload?.nextChord ?? [] });
    hostState.update((state) => ({ ...state, performance: { ...state.performance,
      transport: { ...state.performance.transport, bar: Number(payload?.bar ?? 0), beat: Number(payload?.beat ?? 0) },
      arrangement: { ...state.performance.arrangement, bar: Number(payload?.sectionBar ?? 0), progress: Number(payload?.progress ?? 0) },
    } }));
  });
  onInstrumentHostDawValues((payload) => hostState.update((state) => {
    const values = new Map((Array.isArray(payload?.macros) ? payload.macros : []).map((macro) => [
      String(macro?.macroId ?? ''), Math.max(0, Math.min(1, Number(macro?.value) || 0)),
    ]));
    const masterLevel = Math.min(2, Math.max(0, Number(payload?.masterLevel ?? 1)));
    return {
      ...state,
      rack: {
        ...state.rack,
        macros: state.rack.macros.map((macro) => (values.has(macro.macroId)
          ? { ...macro, value: values.get(macro.macroId) } : macro)),
      },
      product: { ...state.product, daw: { ...state.product.daw, masterLevel } },
    };
  }));
  onInstrumentHostModuleActivity((payload) => hostModuleActivity.update((all) => ({
    ...all,
    [String(payload?.partId ?? '')]: Object.fromEntries(Object.entries(payload?.slots ?? {})
      .map(([slotId, count]) => [slotId, Number(count) || 0])),
  })));
  onInstrumentHostChordsLive((payload) => hostChordsLive.update((all) => ({
    ...all,
    [String(payload?.partId ?? '')]: {
      chord: Number.isInteger(payload?.chord) ? payload.chord : -1,
      step: Number.isInteger(payload?.step) ? payload.step : 0,
      pads: Number(payload?.pads ?? 0) >>> 0,
    },
  })));
  onInstrumentHostChordLearn((payload) => hostChordLearn.set({
    armed: payload?.armed === true,
    partId: String(payload?.partId ?? ''),
    stage: String(payload?.stage ?? ''),
    key: Number.isInteger(payload?.key) ? payload.key : -1,
  }));
  onInstrumentHostHardwarePatchCapture((payload) => hostPatchCapture.set({
    armed: payload?.armed === true,
    partId: String(payload?.partId ?? ''),
    messages: Number(payload?.messages ?? 0),
    bytes: Number(payload?.bytes ?? 0),
    // HoSTage asked the synth for its patch, and the synth has said it is all there.
    requested: payload?.requested === true,
    complete: payload?.complete === true,
  }));
  onInstrumentHostHardwarePatchSend((payload) => hostPatchSends.update((sends) => {
    const partId = String(payload?.partId ?? '');
    if (!partId) return sends;
    const rest = { ...sends };
    const next = normalizePatchSend(payload);
    // A finished send leaves the map rather than sitting in it at 100%: "nothing here" is
    // how the UI knows nothing is going out. One the synth refused, or did not answer, stays
    // as its result until the next send, because that is the thing somebody needs to read.
    if (next.done && !patchSendWorthReporting(next)) { delete rest[partId]; return rest; }
    return { ...rest, [partId]: next };
  }));
  onInstrumentHostPatchCompare((payload) => hostPatchCompare.set(normalizePatchCompare(payload)));
  onInstrumentHostHardwarePatchPrompt((payload) => hostPatchPrompt.set(
    (Array.isArray(payload?.parts) ? payload.parts : []).map((p) => ({
      partId: String(p?.partId ?? ''),
      patchName: String(p?.patchName ?? ''),
    })).filter((p) => p.partId),
  ));
  onInstrumentHostPageLayout(payload=>layoutDraft.set(payload));
  onInstrumentHostState((payload) => {
    const next = normalizeHostState(payload);
    if (next.rack.performanceId !== get(hostState).rack.performanceId) { resetHostMeters(); hostLayerNote.set(null); }
    const refresh = registryStaleAfterState(get(hostState), next, get(hostParameters).partId);
    hostState.set(next);
    if (refresh) requestParameters(refresh);
    if (payload.confirmRackReady && next.rack.performanceId)
      send({ cmd: 'confirmRackReady', performanceId: next.rack.performanceId });
  });
  onInstrumentHostScanProgress((payload) => {
    hostScanLog.update((lines) => [...lines.slice(-49), String(payload?.line ?? '')]);
    // done means the catalogue changed on the scan thread; the fresh snapshot has to come
    // through the normal command path (see InstrumentHostService.cpp, runScanNow).
    if (payload?.done === true) send({ cmd: 'getState' });
  });
  onInstrumentHostError((payload) => {
    // The error channel is not request-addressed. Release outstanding reads so the next
    // explicit request can retry instead of leaving a failed target stuck forever.
    parameterRequestsInFlight.clear();
    parameterRequestsPending.clear();
    clearSaveNotice();
    hostLastError.set(String(payload?.message ?? ''));
  });
  onInstrumentHostPluginLimit(() => hostProOffer.set(true));
  onInstrumentHostLibrarySaved(showLibrarySaved);
  onInstrumentHostShowSaved(showShowSaved);
  onInstrumentHostSaved(showSaved);
  onInstrumentHostPlayerCreated(showPlayerCreated);
  onInstrumentHostProductBuilt(showProductBuilt);
  onInstrumentHostLibraryLoad((payload) => hostLibraryLoad.set(normalizeLibraryLoad(payload)));
  send({ cmd: 'getState' });
}

// Favourites live in the host's own folder natively, keyed by plug-in class. The browser
// preview has neither, so it keeps them here for the session — enough to exercise the star,
// the pinning and the ordering without pretending to persist anything.
const mockFavourites = new Set();

// Replaces one part with a changed copy, new array and all. The mock used to mutate parts in
// place and return `{ ...state }`, which the store accepted and Svelte's keyed each ignored:
// same part reference, no re-render — the preset name showed up only after refocusing the
// part. A new object per changed part is what the reactivity is keyed on.
function withPart(state, partId, change) {
  return {
    ...state,
    rack: {
      ...state.rack,
      parts: state.rack.parts.map((p) => (p.partId === partId ? { ...p, ...change(p) } : p)),
    },
  };
}

// The browser preview has no MIDI in, so a capture has nothing to hear. Rather than leave the
// counter at zero — which is what a synth that never answered looks like, and would make the
// preview indistinguishable from a broken cable — it stands in a plausible dump the moment
// capture is armed. Nothing about the real path is faked: the bytes never exist here.
const mockPatchBytes = 296;

// The controller the owner described, in the browser preview only. Native keeps it in the
// data directory; here it lasts the session, which is all a preview needs.
let mockOwnSurface = null;
let mockSurfaceLearning = false;
let mockSurfaceHeard = 0;
let mockStageUnlockStartedAt = 0;

const mockOwnSurfaceFields = () => ({
  userSurface: mockOwnSurface?.name ?? '',
  userEncoders: mockOwnSurface?.encoders ?? 0,
  userFaders: mockOwnSurface?.faders ?? 0,
  userPads: mockOwnSurface?.pads ?? 0,
  learning: mockSurfaceLearning,
  heard: mockSurfaceHeard,
});

/** The same schematic buildGenericLayout draws natively: families in their own bands, sized
    from the count so a row always fits and nothing can overlap. */
function mockGenericLayout(own) {
  const controls = [];
  const place = (kind, prefix, count, perRow, left, right, top, bottom, addressable) => {
    if (count <= 0) return;
    const columns = Math.max(1, Math.min(perRow, count));
    const rows = Math.ceil(count / columns);
    const cellW = (right - left) / columns;
    const cellH = (bottom - top) / rows;
    const w = cellW * 0.7;
    const h = cellH * 0.7;
    for (let i = 0; i < count; i += 1) {
      const column = i % columns;
      const row = Math.floor(i / columns);
      controls.push({ controlId: `${prefix}${i + 1}`, kind, label: String(i + 1),
                      x: left + column * cellW + (cellW - w) / 2,
                      y: top + row * cellH + (cellH - h) / 2,
                      w, h, index: addressable ? i : -1 });
    }
  };
  place('fader', 'fader-', own.faders, 9, 0.03, 0.34, 0.07, 0.31, true);
  place('encoder', 'encoder-', own.encoders, 8, 0.40, 0.97, 0.07, 0.31, true);
  place('pad', 'pad-', own.pads, 8, 0.40, 0.97, 0.35, 0.53, true);
  controls.push({ controlId: 'keys', kind: 'keys', label: 'Keys',
                  x: 0.02, y: 0.57, w: 0.96, h: 0.40, index: -1 });
  return { profileId: 'user', displayName: own.name, vendor: 'Described by you',
           aspect: 2.3, controls };
}

export const markPartSound = partId => send({ cmd: 'markPartSound', partId });
export const holdPartSound = (partId, held) => send({ cmd: 'holdPartSound', partId, held });
const mockPartMarks = new Map();
let mockWorkingRegistry;

export const setCommandSequence = (owner, steps) => send({cmd:'setCommandSequence', ...owner, steps});
export const testCommandSequence = steps => send({cmd:'testCommandSequence', steps});
export const captureCommandSequence = enabled => send({cmd:'captureCommandSequence', enabled});

export function runPerformanceCommand(id, target, value) {
  const payload = performancePayload(id, target, value);
  if (payload) send(payload);
}

function send(payload) {
  if (['saveUserPreset', 'saveChainToLibrary', 'saveRack'].includes(payload?.cmd)) {
    clearSaveNotice();
    hostLastError.set('');
  }
  if (!isHostAvailable()) {
    if (mockWorkingRegistry && !payload.cmd.startsWith('get') && !['hostNote','holdPartSound'].includes(payload.cmd))
      holdPartSound(get(hostState).heldSoundPart, false);
    if (payload.cmd === 'setParameter' || payload.cmd === 'setMacroValue') {
      const targetId = payload.partId || payload.macroId, parameterId = payload.id || '@macro';
      const key = JSON.stringify([targetId,parameterId]), state = get(hostState);
      const prev = mockPageTouches.get(key);
      if (!state.player && !state.stageLocked && (!prev || prev.value !== payload.value)) {
        const part = state.rack.parts.find(p => p.partId === targetId);
        const macro = state.rack.macros.find(m => m.macroId === targetId);
        const label = macro?.name || get(hostParameters).parameters.find(p => p.id === parameterId)?.name || parameterId;
        mockPageTouches.set(key,{targetId,parameterId,classId:part?.pluginCeId || '',label,
          targetName:part?.pluginName || macro?.name || '',count:(prev?.count || 0)+1,last:++mockTouchSequence,value:payload.value});
      }
    }
    if (payload.cmd === 'getTouchedPageCandidates') {
      touchedPageCandidates.set(Array.from(mockPageTouches.values()).sort((a,b)=>b.count-a.count || b.last-a.last));
      return;
    }
    if (payload.cmd === 'createTouchedPage') {
      const state = get(hostState);
      if (state.player || state.stageLocked || !payload.name?.trim() || !Array.isArray(payload.rows)
          || !payload.rows.length || payload.rows.length>8) return;
      const keys = payload.rows.map(row => JSON.stringify([row.targetId,row.parameterId]));
      if (new Set(keys).size !== keys.length || keys.some(key => !mockPageTouches.has(key))) return;
      let next = applyMockCommand(state,{cmd:'addControlPage',name:payload.name});
      const pageId = next.rack.pages.at(-1).pageId;
      for (const [i,row] of payload.rows.entries())
        next = applyMockCommand(next,{cmd:'assignControlSlot',pageId,slotId:'s'+(i+1),partId:row.targetId,parameterId:row.parameterId});
      hostState.set(next);
      send({cmd:'showControlPage',pageId});
      return;
    }
    if (payload.cmd === 'matchRecording') {
      recordingMatches.set({requestId:payload.requestId,matches:[],error:'Recording analysis requires the HoSTage audio engine.'});
      return;
    }
    if (['startRangeCapture','nextRangeCapture','finishRangeCapture','cancelRangeCapture'].includes(payload.cmd)) {
      const state = get(hostState);
      const capture = payload.cmd === 'startRangeCapture' ? {...payload} : state.rangeCapture;
      if (!capture) return;
      const macro = state.rack.macros.find(m => m.macroId === capture.macroId);
      const page = state.rack.pages.find(p => p.pageId === capture.pageId);
      const binding = macro ? macro.targets.find(t => t.targetId === capture.targetId && t.parameterId === capture.parameterId)
        : page?.slots.find(slot => slot.slotId === capture.slotId);
      if (!binding || payload.cmd === 'cancelRangeCapture') { hostState.update(s => ({...s,rangeCapture:null})); return; }
      if (payload.cmd === 'startRangeCapture') {
        hostState.update(s => ({...s,rangeCapture:{...capture,name:binding.displayName,parameterId:binding.parameterId,targetId:binding.targetId ?? binding.partId}}));
        return;
      }
      const p = state.rack.parts.find(p => p.partId === capture.targetId);
      const value = capture.parameterId === '@gain' ? (p?.volume ?? 1)/2 : capture.parameterId === '@pan' ? ((p?.pan ?? 0)+1)/2 :
        get(hostParameters).parameters.find(row => row.id === capture.parameterId)?.value ?? .5;
      if (payload.cmd === 'nextRangeCapture') hostState.update(s => ({...s,rangeCapture:{...capture,bottom:value}}));
      else {
        const fields = {rangeMin:Math.min(capture.bottom,value),rangeMax:Math.max(capture.bottom,value),inverted:value<capture.bottom};
        if (macro) setMacroTargetOptions(macro.macroId,capture.targetId,capture.parameterId,fields);
        else setControlSlotOptions(page.pageId,capture.slotId,fields);
        hostState.update(s => ({...s,rangeCapture:null}));
      }
      return;
    }
    if (payload.cmd === 'startMacroLearn') {
      hostState.update(s => s.macroLearning ? s : {...s, macroLearning:true, macroLearnRows:[]});
      return;
    }
    if (['finishMacroLearn','cancelMacroLearn'].includes(payload.cmd)) {
      const {macroLearnRows:rows} = get(hostState);
      hostState.update(s => ({...s,macroLearning:false,macroLearnRows:[]}));
      if (payload.cmd === 'cancelMacroLearn') {
        for (const row of rows) send({cmd:'setParameter',partId:row.targetId,id:row.parameterId,value:row.from});
      } else if (rows.length) {
        send({cmd:'addMacro'});
        const macroId = get(hostState).rack.macros.at(-1).macroId;
        for (const row of rows) {
          const target = {macroId,targetId:row.targetId,parameterId:row.parameterId};
          send({cmd:'addMacroTarget',...target});
          send({cmd:'setMacroTargetOptions',...target,rangeMin:Math.min(row.from,row.to),
            rangeMax:Math.max(row.from,row.to),inverted:row.to < row.from});
        }
        send({cmd:'setMacroValue',macroId,value:1,final:true});
      }
      return;
    }
    if (payload.cmd === 'markPartSound' || payload.cmd === 'holdPartSound') {
      const {partId} = payload;
      const registry = get(hostParameters);
      if (payload.cmd === 'markPartSound') {
        const part = get(hostState).rack.parts.find(p => p.partId === partId);
        if (!part?.hasInstrument) return;
        mockPartMarks.set(partId, registry.partId === partId ? registry : mockHostParameters(partId));
        hostState.update(s => ({...s, hasSoundMark: true}));
      } else if (payload.held && mockPartMarks.has(partId) && !mockWorkingRegistry) {
        const marked = mockPartMarks.get(partId);
        mockWorkingRegistry = registry;
        const working = new Map(registry.parameters.map(p => [p.id,p]));
        const differences = marked.parameters.filter(p => !p.id.startsWith('@') && working.has(p.id) && p.value !== working.get(p.id).value)
          .map(p => ({id:p.id, name:p.name, marked:p.text, working:working.get(p.id).text}));
        hostParameters.set(marked);
        hostState.update(s => ({...s, heldSoundPart:partId, heldSoundDifferences:differences}));
      } else if (!payload.held && mockWorkingRegistry) {
        hostParameters.set(mockWorkingRegistry);
        mockWorkingRegistry = null;
        hostState.update(s => ({...s, heldSoundPart:'', heldSoundDifferences:[]}));
      }
      return;
    }
    if (payload?.cmd === 'chordPad' || payload?.cmd === 'chordStep') {
      const part = (get(hostState)?.rack?.parts ?? []).find((p) => p.partId === payload.partId);
      const slot = part?.midiChain.find((s) => (payload.slotId ? s.slotId === payload.slotId : s.type === 'chord'));
      if (slot) hostChordsLive.update((all) => ({
        ...all, [payload.partId]: applyMockChordsLive(all[payload.partId], slot.fx, payload) }));
      return;
    }
    if (payload?.cmd === 'surfaceInput') {
      mockSurfaceInput(payload.data);
      return;
    }
    if (payload?.cmd === 'getPageLayout') {
      const p=get(hostState).rack.pages.find(p=>p.pageId===payload.pageId);
      layoutDraft.set({pageId:payload.pageId,document:p?.layoutDocument ?? null}); return;
    }
    if (payload?.cmd === 'setPageLayout' || payload?.cmd === 'setLayoutBinding') {
      hostState.update(s=>({...s,rack:{...s.rack,pages:s.rack.pages.map(p=>{
        if(p.pageId!==payload.pageId) return p;
        if(payload.cmd==='setLayoutBinding') return {...p,layoutBindings:{...p.layoutBindings,[payload.control]:payload.binding}};
        return {...p,layoutDocument:payload.document,layoutName:payload.document.name,layoutControls:payload.document.exportParameters,
          layoutBindings:payload.keepBindings?p.layoutBindings:{}};
      })}}));return;
    }
    if (payload?.cmd === 'setKnobsFollow') {
      hostState.update(s => ({ ...s, surfacePages: { ...s.surfacePages, knobsFollow: payload.enabled } }));
      return;
    }
    if (payload?.cmd === 'showSurfaceStagePage') {
      if(payload.kind==='help') return;
      const state = get(hostState);
      const index = mockStagePages(state,payload.kind).indexOf(payload.kind);
      if (index >= 0 || payload.kind === 'performance')
        mockSurfaceCursor.update((c) => ({ ...c, directKind:payload.kind, page: state.rack.pages.length + index + 1, active: 0 }));
      return;
    }
    if (payload?.cmd === 'showControlPage') {
      const index = (get(hostState)?.rack?.pages ?? []).findIndex((p) => p.pageId === payload.pageId);
      if (index >= 0) mockSurfaceCursor.update((c) => ({ ...c, page: index, active: 0 }));
      return;
    }
    if (payload?.cmd === 'beginStageUnlock') {
      if (get(hostState).stageLocked && mockStageUnlockStartedAt <= 0)
        mockStageUnlockStartedAt = Date.now();
      return;
    }
    if (payload?.cmd === 'cancelStageUnlock') {
      mockStageUnlockStartedAt = 0;
      return;
    }
    if (payload?.cmd === 'setStageLock') {
      const requested = payload.enabled === true;
      const unlockAuthorized = !requested && get(hostState).stageLocked
        && mockStageUnlockStartedAt > 0 && Date.now() - mockStageUnlockStartedAt >= 900;
      mockStageUnlockStartedAt = 0;
      if (!requested && get(hostState).stageLocked && !unlockAuthorized) {
        hostLastError.set('Hold Build for one second to leave Stage Lock.');
        return;
      }
      hostState.set(applyMockCommand(get(hostState), {
        ...payload, _unlockAuthorized: unlockAuthorized,
      }));
      return;
    }
    if (!stageCommandAllowed(get(hostState).stageLocked, payload?.cmd)) {
      hostLastError.set(`Stage Lock blocked '${String(payload?.cmd ?? '')}'. Hold Build for one second before changing the rig.`);
      return;
    }
    if (get(hostState).player && editorOnlyCommand(payload)) {
      hostLastError.set(editorOnlyRefusal(String(payload?.cmd ?? '')));
      return;
    }
    if (payload?.cmd === 'setTryAsPlayer' && get(hostState).playerInstalled) {
      hostLastError.set('This is a player: there is no editor to go back to.');
      return;
    }
    if (payload?.cmd === 'importShow' || payload?.cmd === 'exportShow') {
      hostLastError.set('Choosing a file is not available in the browser preview.');
      return;
    }
    if (payload?.cmd === 'createPlayer') {
      hostLastError.set('Making a player copies the HoSTage program, which the browser preview does not have.');
      return;
    }
    if (payload?.cmd === 'saveShow' && !String(payload?.name ?? '').trim() && !get(hostState).shows.current) {
      hostLastError.set('Give the show a name to save it.');
      return;
    }

    if (payload?.cmd === 'importBackingFile') {
      hostLastError.set('Open the installed application to choose a backing file.');
      return;
    }
    // Device commands mutate the device store, everything else the host state.
    if (payload?.cmd === 'configureOscOutput') {
      hostAudioDevices.update(devices => {
        const oscOutputs = { ...devices.oscOutputs };
        if (payload.remove) delete oscOutputs[payload.name];
        else oscOutputs[payload.name] = { host: payload.host, port: payload.port };
        return { ...devices, oscOutputs };
      });
      return;
    }
    if (payload?.cmd === 'setTalkbackInput') {
      hostAudioDevices.update(d=>({...d,talkbackInput:payload.channel}));
      return;
    }
    if (['startFeedbackFinder','stopFeedbackFinder','applyFeedbackNotch','clearFeedbackNotch'].includes(payload?.cmd)) {
      hostState.update(s => {
        const daw = {...s.product.daw};
        const {cmd,target,hz} = payload;
        if (cmd === 'startFeedbackFinder') {
          if (target !== '@master' && !s.rack.returns.some(r=>r.returnId===target && r.outputPair>0)) return s;
          daw.feedbackTarget=target;
          daw.feedbackHz=0;
          daw.feedbackNotchHz=daw.feedbackNotches?.[target] ?? 0;
        } else if (daw.feedbackTarget !== target) return s;
        else if (cmd === 'stopFeedbackFinder') Object.assign(daw,{feedbackTarget:'',feedbackHz:0,feedbackNotchHz:0});
        else {
          if (cmd === 'applyFeedbackNotch' && (!hz || hz!==daw.feedbackHz)) return s;
          daw.feedbackNotchHz = cmd === 'applyFeedbackNotch' ? hz : 0;
          daw.feedbackNotches = {...daw.feedbackNotches,[target]:daw.feedbackNotchHz};
        }
        return {...s,product:{...s.product,daw}};
      });
      return;
    }
    if (payload?.cmd === 'holdTalkback') {
      hostState.update(s=>{
        const daw=s.product.daw;
        if (payload.down && (get(hostAudioDevices).talkbackInput<0 || !s.rack.returns.some(r=>r.returnId===payload.returnId && r.outputPair>0))) return s;
        if (!payload.down && daw.talkOwner!==payload.owner) return s;
        return {...s,product:{...s.product,daw:{...daw,talkbackMix:payload.down?payload.returnId:'',talkOwner:payload.down?payload.owner:''}}};
      });
      return;
    }
    if (payload?.cmd === 'setAudioDevice') {
      hostAudioDevices.update((d) => ({ ...d, current: payload.name ?? d.current,
        clickPair: payload.clickPair ?? d.clickPair, listenPair: payload.listenDevice != null ? -1 : payload.listenPair ?? d.listenPair,
        listenDevice: payload.listenPair != null ? '' : payload.listenDevice ?? d.listenDevice,
        listenReady: payload.listenPair != null ? false : payload.listenDevice != null ? !!payload.listenDevice : d.listenReady,
        inputName: payload.inputName ?? d.inputName, deviceType: payload.deviceType ?? d.deviceType,
        sampleRate: payload.sampleRate ?? d.sampleRate, bufferSize: payload.bufferSize ?? d.bufferSize }));
      return;
    }
    if (payload?.cmd === 'setMackieSection') {
      hostAudioDevices.update((d) => ({ ...d, mackieSection: payload.enabled !== false }));
      return;
    }
    if (payload?.cmd === 'setMidiInputEnabled') {
      hostAudioDevices.update((d) => ({
        ...d,
        midiInputs: d.midiInputs.map((m) =>
          m.id === payload.id ? { ...m, enabled: payload.enabled === true } : m
        ),
      }));
      return;
    }
    if (payload?.cmd === 'getAudioDevices') return;
    if (payload?.cmd === 'getHostProject') return; // seeded by init
    if (payload?.cmd === 'setHostProject') {
      // The native rule, mirrored: authored fields merge, the appId never does.
      hostProject.update((project) => {
        const next = { ...project };
        for (const key of ['productName', 'version', 'publisher'])
          if (payload[key] !== undefined) next[key] = String(payload[key]).trim();
        for (const key of ['includeStandalone', 'includeVst3', 'includeStageNotes'])
          if (payload[key] !== undefined) next[key] = payload[key] === true;
        return next;
      });
      return;
    }
    if (payload?.cmd === 'buildHostProduct') {
      // The preview has no programs to copy and no folder chooser: it prints what the host
      // would, and ends as a build without Inno Setup ends.
      const project = get(hostProject);
      hostBuild.set(applyBuildProgress(emptyHostBuild(), { line: `Building "${project.productName}" ${project.version} (preview)` }));
      hostBuild.update((b) => applyBuildProgress(b, { line: 'Copying the HoSTage programs, the show and the manifest.' }));
      hostBuild.update((b) => applyBuildProgress(b, {
        line: 'Built as a folder, without an installer: Inno Setup 6 was not found. Install it (free, from jrsoftware.org) and build again for one.',
        done: true, ok: true,
      }));
      return;
    }
    if (payload?.cmd === 'installCreatorLicence' || payload?.cmd === 'removeCreatorLicence') {
      hostLastError.set('This CONspire does not ask for a Creator licence; Build product is open.');
      return;
    }
    if (payload?.cmd === 'toggleParameterFavourite') {
      if (mockFavourites.has(payload.parameterId)) mockFavourites.delete(payload.parameterId);
      else mockFavourites.add(payload.parameterId);
      send({ cmd: 'getParameters', partId: payload.partId });
      return;
    }
    if (payload?.cmd === 'getParameters') {
      const state = get(hostState);
      const part = state.rack.parts.find((p) => p.partId === payload.partId);
      if (part) {
        // A part answers with its plug-in rows (when loaded) plus its mixer addresses —
        // the native Stage 5 registry, mirrored.
        const base = part.hasInstrument ? mockHostParameters(payload.partId).parameters : [];
        const mixer = [
          { id: '@gain', name: 'Level', group: 'Mixer', value: part.volume / 2,
            text: part.volume.toFixed(2), defaultValue: 0.5 },
          { id: '@pan', name: 'Pan', group: 'Mixer', value: (part.pan + 1) / 2,
            text: part.pan.toFixed(2), defaultValue: 0.5 },
          ...state.rack.returns.map((r) => ({
            id: `@send:${r.returnId}`, name: `Send — ${r.name}`, group: 'Mixer',
            value: (part.sends.find((s) => s.returnId === r.returnId)?.level ?? 0) / 2,
            text: (part.sends.find((s) => s.returnId === r.returnId)?.level ?? 0).toFixed(2),
            defaultValue: 0,
          })),
          // And the morph, when the part has one: this list is where a macro goes shopping.
          ...(part.morph ? [{
            id: '@morph', name: `Morph — ${part.morph.nameA} ↔ ${part.morph.nameB}`, group: 'Morph',
            value: part.morph.amount, text: mockMorphText(part.morph), defaultValue: 0,
          }] : []),
        ];
        hostParameters.set(normalizeHostParameters({
          partId: payload.partId,
          parameters: [...base, ...mixer],
          favourites: [...mockFavourites],
        }));
        return;
      }
      const effect = [...state.rack.masterEffects, ...state.rack.parts.flatMap((p) => p.effects),
                      ...state.rack.returns.flatMap((r) => r.effects),
                      ...state.rack.buses.flatMap((b) => b.effects)]
        .find((e) => e.effectId === payload.partId);
      hostParameters.set(effect?.hasProcessor
        ? normalizeHostParameters({ partId: payload.partId, parameters: effect.builtIn ? builtInParameters(effect.pluginCeId) : [
            { id: 'wet', index: 0, name: 'Wet', value: 1, text: '1.00', defaultValue: 1 }] })
        : emptyHostParameters());
      return;
    }
    if (payload?.cmd === 'setParameterText') {
      hostParameters.update((registry) => {
        if (registry.partId !== payload.partId) return registry;
        return {
          ...registry,
          parameters: registry.parameters.map((d) => {
            if (d.id !== payload.id) return d;
            // The native side lets the plug-in parse; the mock does the two obvious reads —
            // a value-text by name, else a plain number over the normalized range.
            const byName = d.valueTexts.findIndex(
              (t) => t.toLowerCase() === String(payload.text ?? '').trim().toLowerCase());
            const value = byName >= 0 && d.numSteps > 1
              ? byName / (d.numSteps - 1)
              : Math.min(1, Math.max(0, Number.parseFloat(payload.text) || 0));
            return { ...d, value, text: mockParamText(d, value, mockCeId(payload.partId)) };
          }),
        };
      });
      return;
    }
    if (payload?.cmd === 'setParameter' || payload?.cmd === 'resetParameter') {
      if (get(hostState).macroLearning) {
        const registry = get(hostParameters);
        const p = registry.partId === payload.partId && registry.parameters.find(p => p.id === payload.id);
        if (p) hostState.update(state => {
          const rows = [...state.macroLearnRows];
          const ix = rows.findIndex(r => r.targetId === payload.partId && r.parameterId === p.id);
          const from = ix < 0 ? p.value : rows[ix].from;
          const to = payload.cmd === 'resetParameter' ? p.defaultValue : Number(payload.value);
          if (ix >= 0) rows.splice(ix,1);
          if (from !== to) rows.push({targetId:payload.partId,parameterId:p.id,name:p.name,from,to});
          return {...state,macroLearnRows:rows};
        });
      }
      hostParameters.update((registry) => {
        if (registry.partId !== payload.partId) return registry;
        return {
          ...registry,
          parameters: registry.parameters.map((d) => {
            if (d.id !== payload.id) return d;
            const value = payload.cmd === 'resetParameter'
              ? d.defaultValue
              : Math.min(1, Math.max(0, Number(payload.value ?? 0)));
            return { ...d, value, text: mockParamText(d, value, mockCeId(payload.partId)) };
          }),
        };
      });
      // Virtual addresses write the rack itself; the demo mirrors the visible half.
      const id = String(payload.id ?? '');
      if (id === '@gain' || id === '@pan') {
        const value = Math.min(1, Math.max(0, Number(payload.value ?? 0)));
        hostState.set(applyMockCommand(get(hostState), {
          cmd: 'setPartMixer', partId: payload.partId,
          ...(id === '@gain' ? { volume: value * 2 } : { pan: value * 2 - 1 }),
        }));
      } else if (id.startsWith('@send:')) {
        const value = Math.min(1, Math.max(0, Number(payload.value ?? 0)));
        hostState.set(applyMockCommand(get(hostState), {
          cmd: 'setSendLevel', partId: payload.partId,
          returnId: id.slice(6), level: value * 2,
        }));
      } else if (id === '@morph') {
        const value = payload.cmd === 'resetParameter' ? 0 : Math.min(1, Math.max(0, Number(payload.value ?? 0)));
        hostState.update((st) => withPart(st, payload.partId,
          (part) => (part.morph ? { morph: { ...part.morph, amount: value } } : {})));
      }
      return;
    }
    if (payload?.cmd === 'beginParameterGesture' || payload?.cmd === 'endParameterGesture') return;
    if (payload?.cmd === 'getSurfaceLayout') {
      const authored = { ...mockSurfaceLayout(), profileId: 'mock-ctrl49' };
      const useOwn = mockOwnSurface && !payload.profileId;
      hostSurfaceLayout.set(normalizeSurfaceLayout({
        ...(useOwn ? { ...mockGenericLayout(mockOwnSurface), profileId: 'user' } : authored),
        ...mockOwnSurfaceFields(),
        own: !!useOwn,
        profiles: [{ profileId: 'mock-ctrl49', displayName: authored.displayName, vendor: authored.vendor }],
      }));
      return;
    }
    // Describing a controller: the browser preview has no hardware and no data directory, so
    // it keeps the description for the session and builds the same generic drawing the native
    // side does — enough to exercise the form, the counts and the picture.
    if (payload?.cmd === 'setUserSurface') {
      mockOwnSurface = { name: String(payload.name ?? '').trim(),
                         encoders: Number(payload.encoders) || 0,
                         faders: Number(payload.faders) || 0,
                         pads: Number(payload.pads) || 0 };
      if (!mockOwnSurface.name
          || mockOwnSurface.encoders + mockOwnSurface.faders + mockOwnSurface.pads === 0) {
        mockOwnSurface = null;
        hostLastError.set('Describe a controller with a name and at least one control.');
        return;
      }
      mockSurfaceLearning = false;
      send({ cmd: 'getSurfaceLayout' });
      return;
    }
    if (payload?.cmd === 'clearUserSurface') {
      mockOwnSurface = null;
      mockSurfaceLearning = false;
      send({ cmd: 'getSurfaceLayout' });
      return;
    }
    if (payload?.cmd === 'learnUserSurface') {
      // Nothing to sweep in a browser, so the mock 'hears' eight at once.
      mockSurfaceLearning = true;
      mockSurfaceHeard = 8;
      send({ cmd: 'getSurfaceLayout' });
      return;
    }
    if (payload?.cmd === 'finishUserSurfaceLearn') {
      mockSurfaceLearning = false;
      mockOwnSurface = { name: String(payload.name ?? '').trim() || 'My controller',
                         encoders: mockSurfaceHeard, faders: 0, pads: 0 };
      send({ cmd: 'getSurfaceLayout' });
      return;
    }
    if (payload?.cmd === 'getLibrary' || payload?.cmd === 'scanLibrary') {
      const requestedView = payload.cmd === 'getLibrary' ? normalizeLibraryQuery(payload)
                                                         : mockLibraryView;
      if (!payload.consumer) mockLibraryView = requestedView;
      const page = { offset: payload.offset, limit: payload.limit };
      const library = mockHostLibrary(requestedView, '', payload.cmd === 'getLibrary' ? page : {});
      if (payload.consumer === 'assignments')
        assignmentSounds.set({query:payload.query || '',records:library.records});
      else if (payload.consumer === 'palette')
        hostPaletteSounds.set({ query: payload.query || '', records: library.records });
      else if (payload.consumer === 'setlist')
        hostRackCaptures.set(library.records.filter((record) => record.type === 'rack'));
      else
        hostLibrary.update((previous) => mergeLibraryPage(previous, library));
      return;
    }
    if (payload?.cmd === 'analyseLibrary') {
      // The demo has no plug-ins to play, so it measures the one record that has no profile and
      // reports the same shape the native side does — enough for the browser's own behaviour
      // (the button, the progress, the "nothing left" answer) to be exercised without the program.
      const before = get(hostLibrary);
      const todo = before.counts.measurable;
      if (todo === 0 && payload.all !== true) {
        hostAnalysis.set({ done: 0, total: 0, what: 'Nothing left to measure.', running: false });
        return;
      }
      hostAnalysis.set({ done: todo, total: todo, what: `Done — ${todo} measured.`, running: false });
      mockMeasuredEverything = true;
      hostLibrary.set(mockHostLibrary(mockLibraryView));
      return;
    }
    if (payload?.cmd === 'browseOnSurface' || payload?.cmd === 'browseTurn'
        || payload?.cmd === 'browsePad') {
      // Eight, matching what the real surface reports: the browser rides the knob page's eight
      // labelled slots, so eight rows is what a screen can show rather than a guess at it.
      const rows = 8;
      const caps = { encoders: 8, pads: 8, hasDisplay: true, displayRows: rows,
                     displayColumns: 16 };
      const results = get(hostLibrary).records;
      const state = get(hostSurfaceBrowse);
      let { index, browsing } = { index: state.index, browsing: state.browsing };
      let firstVisible = Math.max(0, Math.min(state.index - 1, results.length - rows));

      if (payload.cmd === 'browseOnSurface') {
        browsing = payload.on === undefined ? !browsing : payload.on === true;
        index = 0;
        firstVisible = 0;
      } else if (payload.cmd === 'browseTurn' && payload.encoder === 0) {
        index = Math.max(0, Math.min(results.length - 1, index + Number(payload.delta ?? 0)));
        firstVisible = Math.max(0, Math.min(index - 1, results.length - rows));
      } else if (payload.cmd === 'browsePad') {
        const record = results[Number(payload.pad ?? 0)];
        if (!record) { hostLastError.set(`Pad ${Number(payload.pad ?? 0) + 1} holds nothing.`); return; }
        applyMockCommand(get(hostState), { cmd: 'auditionRecord', recordId: record.recordId });
        send({ cmd: 'auditionRecord', recordId: record.recordId });
      } else if (payload.cmd === 'browseTurn') {
        hostLastError.set('That encoder is not part of the browser.');
        return;
      }

      const window = results.slice(Math.max(0, firstVisible), Math.max(0, firstVisible) + rows);
      hostSurfaceBrowse.set(normalizeSurfaceBrowse({
        browsing,
        title: `SOUNDS · ${results.length ? `${index + 1}/${results.length}` : 'none'}`,
        index, total: results.length, limitations: '',
        rows: window.map((r, i) => ({
          name: r.name.length > 16 ? `${r.name.slice(0, 15)}.` : r.name,
          detail: (r.type === 'rack' ? 'RACK' : r.type === 'chain' ? 'CHAIN'
                   : r.instrument || '').toUpperCase(),
          current: Math.max(0, firstVisible) + i === index,
          available: r.available, instant: r.instant,
        })),
        encoders: [{ role: 'scroll', label: 'SCROLL',
                     value: results.length ? `${index + 1}/${results.length}` : 'none' },
                   ...['TYPE', 'CHARACTER', 'INSTRUMENT', 'MAKER', 'SOURCE']
                     .map((label) => ({ role: 'facet', label, value: 'any' })),
                   { role: '', label: '—', value: '' },
                   { role: '', label: '—', value: '' }],
        pads: results.slice(0, caps.pads).map((r) => ({
          name: r.name.length > 12 ? `${r.name.slice(0, 11)}.` : r.name, available: r.available })),
        surface: caps,
      }));
      return;
    }
    if (payload?.cmd === 'recordFamily') {
      const all = get(hostLibrary).records;
      const start = all.find((r) => r.recordId === payload.recordId);
      if (!start) { hostLastError.set('Unknown library record.'); return; }

      // Mirrors recordFamily in CE/src/InstrumentHost/Library.cpp, which is the authority —
      // including the guards, because the browser build reads the same kind of file the app
      // does and a malformed one must truncate here too rather than hang the tab.
      const byId = new Map(all.map((r) => [r.recordId, r]));
      let truncated = false;

      let root = start;
      const seen = new Set([root.recordId]);
      for (let step = 0; step < 64; step += 1) {
        const parent = root.branchedFrom && byId.get(root.branchedFrom);
        if (!parent) break;
        if (seen.has(parent.recordId)) { truncated = true; break; }
        seen.add(parent.recordId);
        root = parent;
      }
      if (root.branchedFrom && byId.get(root.branchedFrom) && !seen.has(root.branchedFrom))
        truncated = true;

      const childrenOf = new Map();
      for (const r of all)
        if (r.branchedFrom)
          childrenOf.set(r.branchedFrom, [...(childrenOf.get(r.branchedFrom) ?? []), r]);

      const nodes = [];
      const placed = new Set();
      const queue = [{ record: root, parentRecordId: '', depth: 0 }];
      while (queue.length) {
        const { record, parentRecordId, depth } = queue.shift();
        if (placed.has(record.recordId)) { truncated = true; continue; }
        if (nodes.length >= 200) { truncated = true; break; }
        placed.add(record.recordId);
        nodes.push({ recordId: record.recordId, name: record.name, parentRecordId, depth });
        if (depth >= 64) {
          if (childrenOf.has(record.recordId)) truncated = true;
          continue;
        }
        for (const child of childrenOf.get(record.recordId) ?? [])
          queue.push({ record: child, parentRecordId: record.recordId, depth: depth + 1 });
      }

      hostRecordFamily.set(normalizeRecordFamily({
        recordId: start.recordId, rootRecordId: root.recordId, truncated, nodes }));
      return;
    }
    if (payload?.cmd === 'similarSounds') {
      const all = get(hostLibrary).records;
      const to = all.find((r) => r.recordId === payload.recordId);
      if (!to) { hostLastError.set('Unknown library record.'); return; }
      const matches = all
        .filter((r) => r.recordId !== to.recordId && r.sonic && !r.sonic.silent && r.available)
        .map((r) => ({ record: r, distance: mockSonicDistance(to.sonic, r.sonic) }))
        .sort((x, y) => x.distance - y.distance)
        .slice(0, payload.count ?? 5);
      hostSimilar.set(normalizeSimilar({
        recordId: to.recordId, measured: Boolean(to.sonic),
        matches: to.sonic ? matches.map(({ record, distance }) => ({
          recordId: record.recordId, name: record.name, instrument: record.instrument,
          sourceType: record.sourceType, distance, percent: Math.round(100 * (1 - distance)),
          axes: mockAxisDeltas(to.sonic, record.sonic),
        })) : [],
      }));
      return;
    }
    if (payload?.cmd === 'rememberSubstitute') {
      const key = `${payload.pluginCeId ?? ''}\n${payload.presetName ?? ''}`;
      if (payload.recordId) mockRememberedSubstitutes[key] = String(payload.recordId);
      else delete mockRememberedSubstitutes[key];
      if (payload.rackRecordId) send({ cmd: 'rackSubstitutes', recordId: payload.rackRecordId });
      return;
    }
    if (payload?.cmd === 'rackSubstitutes') {
      const all = get(hostLibrary).records;
      const rack = all.find((r) => r.recordId === payload.recordId);
      if (!rack || rack.type !== 'rack') { hostLastError.set('That library record is not a rack.'); return; }
      // The demo's rack names one plug-in nobody has, which is the case worth showing.
      const wanted = { partId: 'mock-part-1', pluginCeId: 'VST3-gone', pluginName: 'Diva',
                       presetName: 'Warm Choir Pad', installed: false, measured: true,
                       sonic: mockSonic(0.30, 0.75, 0.66, 0.84, 0.10) };
      const candidates = all
        .filter((r) => r.sonic && !r.sonic.silent && r.available && r.type === 'preset')
        .map((r) => ({ record: r, distance: mockSonicDistance(wanted.sonic, r.sonic) }))
        .sort((x, y) => x.distance - y.distance)
        .slice(0, 3)
        .map(({ record, distance }) => ({
          recordId: record.recordId, name: record.name, instrument: record.instrument,
          sourceType: record.sourceType, distance, percent: Math.round(100 * (1 - distance)),
          axes: mockAxisDeltas(wanted.sonic, record.sonic),
        }));

      // The one you chose comes first, whatever the distance says: you have already answered
      // this question once.
      const remembered = mockRememberedSubstitutes[`${wanted.pluginCeId}\n${wanted.presetName}`] ?? '';
      const at = candidates.findIndex((c) => c.recordId === remembered);
      if (at > 0) candidates.unshift(candidates.splice(at, 1)[0]);

      hostSubstitutes.set(normalizeSubstitutes({
        recordId: rack.recordId, name: rack.name, needing: 1,
        parts: [{ ...wanted, candidates, remembered },
                { partId: 'mock-part-2', pluginName: 'Stage Keys', presetName: 'Warm Pad',
                  installed: true, measured: true, candidates: [] }],
      }));
      return;
    }
    if (payload?.cmd === 'commitVersion') {
      const record = get(hostLibrary).records.find((r) => r.recordId === payload.recordId);
      if (!record) { hostLastError.set('Load a sound from the library first.'); return; }
      const now = Date.now();
      if (record.factory) {
        // A vendor record's versions would be the vendor's. Branch instead — the same rule the
        // native side follows, and the reason the demo can show a branched record at all.
        mockBranches.push({
          recordId: `lib-branch-${now}`,
          name: payload.label || `${record.name} (mine)`,
          type: record.type, sourceType: 'userState',
          manufacturer: record.manufacturer, instrument: record.instrument,
          category: record.category, available: true, tags: [...(record.tags ?? [])],
          branchedFrom: record.recordId, branchedFromName: record.name,
          versions: [{ versionId: `v-${now}`, label: payload.label ?? '', savedAtMs: now,
                       origin: false, bytes: 18000 }],
        });
      } else {
        mockVersions[record.recordId] = [...(mockVersions[record.recordId] ?? []),
          { versionId: `v-${now}-${Math.random().toString(36).slice(2, 7)}`,
            label: payload.label ?? '', savedAtMs: now, origin: false, bytes: 18000 }];
      }
      hostLibrary.set(mockHostLibrary(mockLibraryView));
      return;
    }
    if (payload?.cmd === 'applyVersion') {
      const record = get(hostLibrary).records.find((r) => r.recordId === payload.recordId);
      if (!record?.versions.some((v) => v.versionId === payload.versionId)) {
        hostLastError.set('That version is not on this record.');
      }
      return;
    }
    if (payload?.cmd === 'diffVersions') {
      const record = get(hostLibrary).records.find((r) => r.recordId === payload.recordId);
      if (!record) { hostLastError.set('Unknown library record.'); return; }
      if (record.versions.length < 2 && !record.branchedFrom) {
        hostLastError.set('There is nothing to compare this against yet.');
        return;
      }
      hostVersionDiff.set(normalizeVersionDiff({
        recordId: record.recordId, nameA: 'an earlier save', nameB: 'now',
        differing: 2, total: 3, identical: false,
        parameters: [
          { definitionId: 'cutoff', name: 'Cutoff', a: 0.25, b: 0.8,
            aText: '25.0 %', bText: '80.0 %', changed: true },
          { definitionId: 'wave', name: 'Wave', a: 0, b: 0.5,
            aText: 'Saw', bText: 'Square', changed: true },
          { definitionId: 'drive', name: 'Drive', a: 0, b: 0, aText: 'Off', bText: 'Off',
            changed: false },
        ],
      }));
      return;
    }
    if (payload?.cmd === 'morphVersions') return;
    if (payload?.cmd === 'dismissMidiIssue' || payload?.cmd === 'panic') {
      // The native rules, mirrored: dismissing removes the one fact you read; a panic
      // silences a part (or everything) and forgets the notes that reached it, since the
      // keyboard will never send those offs.
      hostState.update((state) => {
        const midi = state.reliability.midi;
        const issues = payload.cmd === 'dismissMidiIssue'
          ? midi.issues.filter((issue) => issue.key !== payload.key)
          : midi.issues.filter((issue) => !(
              (issue.kind === 'stuckNote' || issue.kind === 'heldNote')
              && (!payload.partId || issue.parts.some((part) => part.partId === payload.partId))));
        const inputs = payload.cmd === 'panic'
          ? midi.inputs.map((input) => ({ ...input, heldNotes: 0 }))
          : midi.inputs;
        return { ...state, reliability: { ...state.reliability, midi: { inputs, issues } } };
      });
      return;
    }
    if (payload?.cmd === 'setMorph' || payload?.cmd === 'clearMorph') {
      const state = get(hostState);
      const partId = payload.partId || state.rack.focusedPartId;
      const part = state.rack.parts.find((p) => p.partId === partId);
      if (!part) { hostLastError.set('Unknown rack part.'); return; }
      if (payload.cmd === 'clearMorph') {
        hostState.update((st) => withPart(st, partId, () => ({ morph: null })));
        return;
      }
      const records = get(hostLibrary).records;
      const idA = 'recordIdA' in payload ? String(payload.recordIdA ?? '') : part.presetRecordId;
      const a = records.find((r) => r.recordId === idA);
      const b = records.find((r) => r.recordId === String(payload.recordIdB ?? ''));
      if (!a || !b) {
        hostLastError.set(idA ? 'Unknown library record.'
          : 'Load a sound onto the part first, or name both ends of the morph.');
        return;
      }
      if (a.recordId === b.recordId) { hostLastError.set('A morph needs two different sounds.'); return; }
      for (const end of [a, b]) {
        if (end.type !== 'preset' || end.sourceType === 'hardwarePatch') {
          hostLastError.set(`${end.name} is not a sound a plug-in can be moved between.`);
          return;
        }
        if (!part.pluginCeId || end.targetCeId !== part.pluginCeId) {
          hostLastError.set(`${end.name} is a sound for ${end.instrument}, and this part `
            + `${part.pluginName ? `plays ${part.pluginName}` : 'plays nothing yet'}. `
            + 'Both ends of a morph belong to the part\'s plug-in.');
          return;
        }
      }
      hostState.update((st) => withPart(st, partId, () => ({
        morph: { recordIdA: a.recordId, nameA: a.name, recordIdB: b.recordId, nameB: b.name,
                 amount: 0, live: part.hasInstrument, refusal: '' },
      })));
      return;
    }
    if (payload?.cmd === 'auditionRecord') {
      const record = get(hostLibrary).records.find((r) => r.recordId === payload.recordId);
      if (!record) { hostLastError.set('Unknown library record.'); return; }
      if (!record.available) { hostLastError.set(record.reason || 'Not playable here.'); return; }
      if (record.type === 'rack' || record.sourceType === 'hardwarePatch') {
        hostAudition.update((was) => ({ ...was, recordId: record.recordId, stage: 'silent',
          detail: 'This one loads rather than previews.' }));
        return;
      }
      const phrase = get(hostAudition).phrase;
      const bars = get(hostAudition).bars;
      hostAudition.set({ recordId: record.recordId,
        stage: record.instant ? 'snapshot' : 'loading',
        detail: record.instant ? '' : 'No snapshot yet — loading the plug-in.',
        phrase, bars });
      // The demo has no audio, so the handoff is immediate rather than "when the plug-in
      // lands" — the stages are the same two the native side reports, in the same order.
      hostAudition.update((was) => ({ ...was, stage: 'live',
        detail: phrase === 'recent' ? `Playing your last ${bars} bars.`
              : phrase === 'chord' ? 'Playing a chord.' : 'Playing a note.' }));
      return;
    }
    if (payload?.cmd === 'stopAudition') {
      hostAudition.update((was) => ({ ...was, stage: 'stopped', detail: '' }));
      return;
    }
    if (payload?.cmd === 'setAuditionPhrase') {
      hostAudition.update((was) => ({
        ...was,
        phrase: ['phrase', 'recent'].includes(payload.phrase) ? payload.phrase : was.phrase,
        bars: payload.bars ? Math.min(16, Math.max(1, Number(payload.bars))) : was.bars,
      }));
      return;
    }
    if (payload?.cmd === 'cancelAnalysis') {
      hostAnalysis.set({ done: 0, total: 0, what: 'Stopped.', running: false });
      return;
    }
    if (payload?.cmd === 'saveSmartCollection') {
      const name = String(payload.name ?? '').trim();
      if (!name) { hostLastError.set('A collection needs a name.'); return; }
      setMockSmartCollections([...get(hostLibrary).smartCollections,
        { collectionId: `sc-${Date.now()}`, name,
          query: payload.query ? normalizeLibraryQuery(payload.query) : mockLibraryView }]);
      hostLibrary.set(mockHostLibrary(mockLibraryView));
      return;
    }
    if (payload?.cmd === 'removeSmartCollection') {
      const kept = get(hostLibrary).smartCollections
                     .filter((c) => c.collectionId !== payload.collectionId);
      if (kept.length === get(hostLibrary).smartCollections.length) {
        hostLastError.set('Unknown collection.');
        return;
      }
      setMockSmartCollections(kept);
      hostLibrary.set(mockHostLibrary(mockLibraryView));
      return;
    }
    if (payload.cmd === 'makeSongRigFromSound') {
      const current = get(hostState);
      const song = current.performance.setlist.items.find(s=>s.itemId===payload.itemId);
      const part = current.rack.parts.find(p=>p.partId===payload.partId);
      const sound = get(assignmentSounds).records.find(r=>r.recordId===payload.recordId);
      if (!song || !part || part.hardware || part.liveInput || !sound || current.stageLocked) return;
      const saved = mockSaveRack(song.name+' · '+sound.name);
      if (saved?.type==='rack') {
        send({cmd:'setSetlistItem',itemId:song.itemId,rackRecordId:saved.recordId});
      }
      return;
    }
    if (SAVED_COMMANDS.includes(payload?.cmd)) {
      hostState.update((st) => {
        const next = { ...st, performance: structuredClone(st.performance), rack: structuredClone(st.rack) };
        next.saved = savedCommand(next, payload, nextMockId);
        next.performance = normalizePerformance(next.performance);
        return next;
      });
      if (payload.cmd === 'saveAs') showSaved(get(hostState).saved.marks[payload.id]);
      return;
    }
    if (['saveRack', 'openRack', 'newRack'].includes(payload?.cmd)) {
      mockRackCommand(payload);
      return;
    }
    if (payload?.cmd === 'saveUserPreset' || payload?.cmd === 'saveChainToLibrary') {
      const kind = payload.cmd === 'saveChainToLibrary' ? 'chain' : 'preset';
      const part = get(hostState).rack.parts.find((p) => p.partId === payload.partId);
      // A hardware part saves the patch it captured; with nothing captured there is nothing
      // to save, and the native side refuses aloud — so does this.
      const hardwarePatch = kind === 'preset' && part?.hardware === true;
      if (!part) {
        hostLastError.set('Unknown rack part.');
        return;
      }
      if (!hardwarePatch && !part.hasInstrument) {
        hostLastError.set('That part has no instrument to capture.');
        return;
      }
      if (hardwarePatch && !(part.hardwarePatchBytes > 0)) {
        hostLastError.set('Capture a patch from the synth first — there is nothing to save yet.');
        return;
      }
      const hardwareName = part?.midiOutputName || 'External hardware';
      const fallbackName = { chain: `${part?.pluginName ?? 'Chain'} chain`,
                             preset: hardwarePatch
                               ? (part.hardwarePatchName || `${hardwareName} patch`)
                               : `${part?.pluginName ?? 'Instrument'} preset` }[kind];
      const recordId = nextMockId('lib-user');
      hostLibrary.update((lib) => normalizeHostLibrary({
        ...lib,
        records: [...lib.records, {
          recordId,
          type: kind,
          sourceType: hardwarePatch ? 'hardwarePatch'
            : { chain: 'chainCapture', preset: 'userState' }[kind],
          name: payload.name || fallbackName,
          instrument: hardwarePatch ? hardwareName : (part?.pluginName ?? ''),
          targetCeId: hardwarePatch ? `hw:${hardwareName.trim().toLowerCase()}` : (part?.pluginCeId ?? ''),
          available: true,
        }],
        counts: {
          ...lib.counts,
          total: lib.counts.total + 1,
          [kind === 'preset' ? 'presets' : 'chains']: Number(lib.counts[kind === 'preset' ? 'presets' : 'chains'] ?? 0) + 1,
        },
      }));
      if (kind === 'preset' && part)
        hostState.update((st) => withPart(st, part.partId,
          () => ({ presetRecordId: recordId, presetName: payload.name || fallbackName })));
      showLibrarySaved({ name: payload.name || fallbackName });
      return;
    }
    if (payload?.cmd === 'setLibraryUserMetadata') {
      hostLibrary.update((lib) => {
        const records = lib.records.map((r) => r.recordId === payload.recordId
          ? { ...r,
              favourite: payload.favourite !== undefined ? payload.favourite === true : r.favourite,
              rating: payload.rating !== undefined ? Number(payload.rating) : r.rating,
              notes: payload.notes !== undefined ? String(payload.notes) : r.notes,
              tags: Array.isArray(payload.tags) ? payload.tags.map(String) : r.tags,
              collections: Array.isArray(payload.collections) ? payload.collections.map(String) : r.collections }
          : r);
        // Collections exist because records name them, as they do in the host.
        const counts = new Map();
        for (const r of records) for (const name of r.collections) counts.set(name, (counts.get(name) ?? 0) + 1);
        return { ...lib, records, collections: [...counts].map(([name, count]) => ({ name, count }))
          .sort((x, y) => x.name.localeCompare(y.name)) };
      });
      return;
    }
    if (payload?.cmd === 'unplayedLikeHabits') {
      const all = mockLibraryRecords();
      const { enough, from, matches } = mockUnplayedLikeHabits(all, payload.count ?? 20);
      hostUnplayed.set(normalizeUnplayed({
        enough,
        from,
        matches: matches.map(({ record, distance }) => ({
          recordId: record.recordId, name: record.name, instrument: record.instrument,
          sourceType: record.sourceType, distance, percent: Math.round(100 * (1 - distance)),
        })),
      }));
      return;
    }
    if (payload?.cmd === 'mergeDuplicateSet') {
      // The set is re-derived here rather than taken from the payload, as the native side does
      // it: the page's copy of the sets is as old as its last answer, and folding a stale one
      // would hide sounds that are no longer duplicates of anything.
      const all = mockLibraryRecords();
      const set = mockLibraryDuplicates(all).find((d) => d.keyRecordId === payload.keyRecordId);
      if (!set) { hostLastError.set('Those sounds are no longer a duplicate set.'); return; }
      if (!set.identical) {
        hostLastError.set('Only sounds that are byte-for-byte identical can be folded.');
        return;
      }

      mockMergedCuration = { ...mockMergedCuration,
                             [set.keyRecordId]: mergedDuplicateCuration(all, set) };
      mockHiddenRecords = new Set([...mockHiddenRecords,
                                   ...set.recordIds.filter((id) => id !== set.keyRecordId)]);
      hostLibrary.set(mockHostLibrary(mockLibraryView));
      return;
    }
    if (payload?.cmd === 'setLibraryRecordHidden') {
      const next = new Set(mockHiddenRecords);
      if (payload.hidden === false) next.delete(payload.recordId);
      else next.add(payload.recordId);
      mockHiddenRecords = next;
      hostLibrary.set(mockHostLibrary(mockLibraryView));
      return;
    }
    if (payload?.cmd === 'renameSavedRack' || payload?.cmd === 'duplicateSavedRack') {
      const lib = get(hostLibrary);
      const source = lib.records.find(r => r.recordId === payload.recordId && r.type === 'rack' && !r.factory);
      const name = payload.name?.trim();
      if (!source || !name) { hostLastError.set('Select a saved rack and enter a name.'); return; }
      if (payload.cmd === 'renameSavedRack') {
        hostLibrary.set({ ...lib, records: lib.records.map(r => r === source ? { ...r, name } : r) });
      } else {
        hostLibrary.set({ ...lib, records: [...lib.records, { ...source, recordId: nextMockId('lib-user'), name }],
          counts: { ...lib.counts, racks: lib.counts.racks + 1, total: lib.counts.total + 1 } });
        showLibrarySaved({ name });
      }
      return;
    }
    if (payload?.cmd === 'removeLibraryRecord') {
      hostLibrary.update((lib) => ({
        ...lib,
        records: lib.records.filter((r) => r.recordId !== payload.recordId || r.factory),
      }));
      return;
    }
    if (payload?.cmd === 'setPresetAudition') {
      hostState.update((st) => normalizeHostState({
        ...st,
        rack: {
          ...st.rack,
          presetAudition: { ...st.rack.presetAudition, ...payload, playing: false },
        },
      }));
      return;
    }
    if (payload?.cmd === 'startSoundComparison') {
      const library = get(hostLibrary);
      hostState.update((state) => {
        const next = normalizeHostState(state);
        const target = next.rack.parts.find((p) => p.partId
          === (payload.partId || next.rack.focusedPartId));
        if (!target?.hasInstrument || target.hardware) {
          hostLastError.set('Focus a software instrument before starting Sound Comparison Mode.');
          return next;
        }
        const requested = Array.isArray(payload.recordIds) ? payload.recordIds.map(String) : [];
        const candidates = library.records.filter((record) => record.type === 'preset'
          && record.available && record.sourceType !== 'hardwarePatch'
          && record.targetCeId === target.pluginCeId
          && (requested.length === 0 || requested.includes(record.recordId))).slice(0, 20);
        if (candidates.length < 2) {
          hostLastError.set(`Sound Comparison Mode needs at least two available presets for ${target.pluginName}.`);
          return next;
        }
        const originalRecordId = target.presetRecordId;
        const originalName = target.presetName || 'Original sound';
        let index = candidates.findIndex((record) => record.recordId === target.presetRecordId);
        if (index < 0) index = 0;
        const current = candidates[index];
        Object.assign(target, { presetRecordId: current.recordId, presetName: current.name });
        next.rack.soundComparison = {
          active: true, partId: target.partId, index, count: candidates.length,
          recordId: current.recordId, name: current.name,
          originalRecordId, originalName, recordIds: candidates.map((record) => record.recordId),
        };
        return next;
      });
      return;
    }
    if (payload?.cmd === 'stepSoundComparison') {
      hostState.update((state) => {
        const next = normalizeHostState(state);
        const comparison = next.rack.soundComparison;
        if (!comparison.active || comparison.recordIds.length === 0) return next;
        const delta = Number(payload.delta) < 0 ? -1 : 1;
        const index = (comparison.index + delta + comparison.recordIds.length)
          % comparison.recordIds.length;
        const record = get(hostLibrary).records.find((r) => r.recordId
          === comparison.recordIds[index]);
        const target = next.rack.parts.find((p) => p.partId === comparison.partId);
        if (!record || !target) return next;
        Object.assign(target, { presetRecordId: record.recordId, presetName: record.name });
        Object.assign(comparison, { index, recordId: record.recordId, name: record.name });
        return next;
      });
      return;
    }
    if (payload?.cmd === 'keepSoundComparison' || payload?.cmd === 'cancelSoundComparison') {
      hostState.update((state) => {
        const next = normalizeHostState(state);
        const comparison = next.rack.soundComparison;
        if (!comparison.active) return next;
        const target = next.rack.parts.find((p) => p.partId === comparison.partId);
        if (target && payload.cmd === 'cancelSoundComparison')
          Object.assign(target, { presetRecordId: comparison.originalRecordId,
                                  presetName: comparison.originalName === 'Original sound'
                                    ? '' : comparison.originalName });
        next.rack.soundComparison = normalizeHostState({}).rack.soundComparison;
        return next;
      });
      return;
    }
    if (payload?.cmd === 'loadLibraryRecord' || payload?.cmd === 'auditionLibraryRecord') {
      // Mirrors the visible half: an added part appears; a focused load leaves structure alone.
      const record = get(hostLibrary).records.find((r) => r.recordId === payload.recordId);
      if (!record?.available) return;

      // Counted where the load is accepted, as the native side counts it: reaching for a sound
      // is the signal, and an audition is counted apart because browsing is not playing.
      const audition = payload.cmd === 'auditionLibraryRecord';
      const seen = mockUsage[record.recordId] ?? { loadCount: 0, auditionCount: 0, lastLoadedAtMs: 0 };
      mockUsage = { ...mockUsage, [record.recordId]: audition
        ? { ...seen, auditionCount: seen.auditionCount + 1 }
        : { ...seen, loadCount: seen.loadCount + 1, lastLoadedAtMs: Date.now() } };
      // The rows on screen are NOT refreshed here, and the native side does not refresh them
      // either: loading a sound emits state, not the library. Recomputing every facet of a
      // twelve-thousand-record library on each preset load is work nobody wants during a gig,
      // so the count arrives with the next browse.
      if ((record.type === 'preset' || record.type === 'chain') && payload.action === 'add') {
        const next = applyMockCommand(get(hostState), { cmd: 'addPart' });
        const added = next.rack.parts.at(-1);
        applyRackPlacement(next.rack.parts, added, payload.placement);
        if (record.sourceType === 'hardwarePatch') {
          // The new part becomes a hardware part with the patch on it and no port yet — the
          // port picker is one click away, exactly as native leaves it.
          added.hardware = true;
          added.hasInstrument = false;
          added.hardwarePatchName = record.name;
          added.hardwarePatchBytes = mockPatchBytes;
          added.presetRecordId = record.recordId;
          added.presetName = record.name;
          hostState.set(next);
          return;
        }
        added.pluginName = record.type === 'chain' ? (record.instrument || record.name) : record.name;
        added.pluginVendor = record.manufacturer;
        added.hasInstrument = true;
        if (record.type === 'chain') {
          added.presetRecordId = record.recordId;
          added.presetName = record.name;
        }
        hostState.set(next);
        return;
      }
      if (record.type === 'chain') {
        // A chain replaces the voice: the instrument the record names, and the cursor moves
        // to the chain — the mock shows the visible half, as the preset path does.
        hostState.update((st) => withPart(st, payload.partId || st.rack.focusedPartId, () => ({
          pluginName: record.instrument || record.name,
          pluginVendor: record.manufacturer,
          hasInstrument: true,
          presetRecordId: record.recordId,
          presetName: record.name,
        })));
        return;
      }
      if (record.type === 'preset') {
        // The focused load's visible half is the preset cursor moving on the part.
        hostState.update((st) => {
          const targetId = payload.partId || st.rack.focusedPartId;
          const target = st.rack.parts.find((p) => p.partId === targetId);
          if (!target) return st;
          if (record.sourceType === 'hardwarePatch') {
            if (target.hasInstrument) {
              hostLastError.set(`${record.name} is a hardware patch — load it onto a hardware part.`);
              return st;
            }
            return withPart(st, targetId, () => ({
              hardware: true,
              hardwarePatchName: record.name,
              hardwarePatchBytes: mockPatchBytes,
              presetRecordId: record.recordId,
              presetName: record.name,
            }));
          }
          if (!target.hasInstrument) return st;
          return withPart(st, targetId,
            () => ({ presetRecordId: record.recordId, presetName: record.name }));
        });
      }
      return;
    }
    if (payload?.cmd === 'addLibraryPath' || payload?.cmd === 'removeLibraryPath'
        || payload?.cmd === 'browseLibraryPath') return;
    if (payload?.cmd === 'browseStateFolder' || payload?.cmd === 'addStateFolder' || payload?.cmd === 'removeStateFolder') {
      // The native test load, as far as the demo can tell it: Roland's banks are not a saved
      // state, Sugar Bytes' files are.
      const row = MOCK_PRESET_REPORT.find((r) => r.ceId === payload.ceId);
      if (payload.cmd === 'removeStateFolder') {
        mockStateFolders = mockStateFolders.filter((f) => f.path !== payload.path);
      } else {
        const path = payload.cmd === 'addStateFolder' ? String(payload.path ?? '')
          : row?.candidate?.path ?? `C:\\Presets\\${row?.name ?? 'Plug-in'}`;
        const extension = row?.candidate?.extension ?? 'preset';
        const reads = extension !== 'bin';
        mockStateFolders = [...mockStateFolders.filter((f) => f.path !== path), {
          path, ceId: String(payload.ceId ?? ''), plugin: row?.name ?? '', extension,
          status: reads ? 'ok' : 'refused',
          detail: reads ? '' : `Loading Acid House.${extension} left ${row?.name} as it was, so these are not its presets.`,
          count: reads ? (row?.candidate?.files ?? 3) : 0,
        }];
      }
      hostLibrary.update((previous) => ({
        ...previous,
        stateFolders: normalizeHostLibrary({ stateFolders: mockStateFolders }).stateFolders,
        scanReport: normalizeHostLibrary({ scanReport: mockPresetReport() }).scanReport,
      }));
      return;
    }
    if (payload?.cmd === 'setControlSlotValue') {
      // Mirror the native mapping far enough for the demo: drive the parameter view when the
      // bound part's registry is on screen.
      const page = get(hostState).rack.pages.find((p) => p.pageId === payload.pageId);
      const slot = page?.slots.find((s) => s.slotId === payload.slotId);
      if (!slot?.resolved) return;
      const raw = Math.min(1, Math.max(0, Number(payload.value ?? 0)));
      mockSurfaceCursor.update((c) => ({ ...c, turned: { ...c.turned, [`${payload.pageId}/${payload.slotId}`]: raw } }));
      const positioned = slot.inverted ? 1 - raw : raw;
      const mapped = slot.rangeMin + positioned * (slot.rangeMax - slot.rangeMin);
      hostParameters.update((registry) => {
        if (registry.partId !== slot.partId) return registry;
        return {
          ...registry,
          parameters: registry.parameters.map((d) =>
            d.id === slot.parameterId ? { ...d, value: mapped, text: mockParamText(d, mapped) } : d),
        };
      });
      return;
    }
    const before = get(hostState);
    const stageBefore = mockStagePages(before);
    const after = noteMockRackChange(before, noteMockShowChange(before, applyMockCommand(before, payload), payload));
    if (['loadInstrument','unloadInstrument','removePart'].includes(payload.cmd))
      mockPartMarks.delete(payload.partId);
    if (['openShow','newShow','loadPerformance'].includes(payload.cmd)) mockPartMarks.clear();
    hostState.set({...after, hasSoundMark:mockPartMarks.has(after.rack.focusedPartId)});
    // A stage page switched on is shown at once, as the broker shows it on the keyboard: the
    // switch is how the page is asked for.
    if (String(payload?.cmd ?? '').endsWith('OnSurface')) {
      const state = get(hostState);
      const stage = mockStagePages(state);
      const shown = stage.find((kind) => !stageBefore.includes(kind));
      if (shown) {
        const controlPages = state?.rack?.pages?.length ?? 0;
        mockSurfaceCursor.update((c) => ({ ...c, page: controlPages + 1 + stage.indexOf(shown), active: 0 }));
      }
      else {
        const controlPages = state?.rack?.pages?.length ?? 0;
        mockSurfaceCursor.update(c => {
          const previous = stageBefore[c.page - controlPages - 1];
          if (!previous) return c;
          return { ...c, page: stage.includes(previous) ? controlPages + 1 + stage.indexOf(previous) : controlPages };
        });
      }
    }
    return;
  }
  sendInstrumentHostCommand(payload);
}

export const requestHostState = () => send({ cmd: 'getState' });
export const setStageLock = (enabled) => send({ cmd: 'setStageLock', enabled: enabled === true });
/** The editor runs its show as the player will, to test it before creating one. */
export const setTryAsPlayer = (on) => send({ cmd: 'setTryAsPlayer', on: on === true });
export const beginStageUnlock = () => send({ cmd: 'beginStageUnlock' });
export const cancelStageUnlock = () => send({ cmd: 'cancelStageUnlock' });
export const pollPluginFolders = () => send({cmd:'pollPluginFolders'});
export const scanNoticedModules = () => send({cmd:'scanNoticedModules'});
export const dismissPluginNotice = () => send({cmd:'dismissPluginNotice'});
export const scanForInstruments = () => send({ cmd: 'scan' });
export const jumpHostHistory = (redo,steps) => send({cmd:redo?'redoHostEdit':'undoHostEdit',steps});
export const undoHostEdit = () => send({ cmd: 'undoHostEdit' });
export const redoHostEdit = () => send({ cmd: 'redoHostEdit' });
export const addScanPath = (path) => send({ cmd: 'addScanPath', path });
export const browseScanPath = () => send({ cmd: 'browseScanPath' });
export const removeScanPath = (path) => send({ cmd: 'removeScanPath', path });
export const clearQuarantine = (modulePath) => send({ cmd: 'clearQuarantine', modulePath });
export const measureRoundTrip = () => send({ cmd:'measureRoundTrip' });
export const cancelRoundTrip = () => send({ cmd:'cancelRoundTrip' });
export const addLiveInput = () => send({ cmd:'addLiveInput' });
export const setTalkbackInput = channel => send({cmd:'setTalkbackInput',channel});
export const holdTalkback = (returnId,owner,down) => send({cmd:'holdTalkback',returnId,owner,down});
export const listenStrip = strip => send({cmd:'listenStrip',strip});
export const clearSolos = () => send({cmd: 'clearSolos'});
export const muteInputs = () => send({ cmd:'muteInputs' });
export const beginInputLearn = (partId,name) => send({cmd:'beginInputLearn',partId,name});
export const cancelInputLearn = () => send({cmd:'cancelInputLearn'});
export const requestLineCheck = () => send({cmd:'getLineCheck'});
export const startLineCheck = () => send({cmd:'startLineCheck'});
export const lineCheckAction = (action,index) => send({cmd:'lineCheckAction',action,index});
export const beginMidiPortLearn = (partId,name) => send({cmd:'beginMidiPortLearn',partId,name});
export const cancelMidiPortLearn = () => send({cmd:'cancelMidiPortLearn'});
export const mapNamedMidi = (partId,name,port) => send({cmd:'mapNamedMidi',partId,name,port});
export const mapNamedOutput = (slot,name,physical) => send({cmd:'mapNamedOutput',slot,name,physical});
export const identifyOutput = (physical,confirmMain) => send({cmd:'identifyOutput',physical,confirmMain});
export const mapNamedInput = (partId,name,channel) => send({cmd:'mapNamedInput',partId,name,channel});
export const setInputChannelStrip = (partId,settings) => send({cmd:'setInputChannelStrip',partId,settings});
export const configureLiveInput = (partId, fields) => send({ cmd:'configureLiveInput', partId, ...fields });
export const addRackPart = () => send({ cmd: 'addPart' });
export const editSelectedParts = (partIds, field, value = 0) => send({ cmd: 'editSelectedParts', partIds, field, value });
export const removeRackPart = (partId) => send({ cmd: 'removePart', partId });
export const layoutDraft = writable(null);
export const requestPageLayout = pageId => {layoutDraft.set(null);send({cmd:'getPageLayout',pageId});};
export const setPageLayout = (pageId,document,keepBindings=false) => send({cmd:'setPageLayout',pageId,document,keepBindings});
export const setLayoutBinding = (pageId,control,binding) => send({cmd:'setLayoutBinding',pageId,control,binding});
export const previewPageLayout = pageId => send({cmd:'previewPageLayout',pageId});
export const setKnobsFollow = (enabled) => send({cmd: "setKnobsFollow", enabled});
export const focusRackPart = (partId, fields = {}) => send({ cmd: 'focusPart', partId, ...fields });
export const moveRackPart = (partId, index) => send({ cmd: 'movePart', partId, index });
export const loadInstrument = (partId, ceId, placement) => send({ cmd: 'loadInstrument', partId, ceId, ...(placement ? {placement} : {}) });
export const unloadInstrument = (partId) => send({ cmd: 'unloadInstrument', partId });
export const setPartMixer = (partId, fields) => send({ cmd: 'setPartMixer', partId, ...fields });
export const setPartMidiRules = (partId, fields) => send({ cmd: 'setPartMidiRules', partId, ...fields });
export const importScalaTuning = (text, sourceName = '') =>
  send({ cmd: 'importScalaTuning', text: String(text ?? ''), sourceName });
export const resetMicrotuning = () => send({ cmd: 'resetMicrotuning' });
export const setMicrotuning = (fields) => send({ cmd: 'setMicrotuning', ...fields });
export const setPartMicrotuning = (partId, enabled) =>
  send({ cmd: 'setPartMicrotuning', partId, enabled: enabled === true });
export const sendMicrotuning = (partId = '') =>
  send(partId ? { cmd: 'sendMicrotuning', partId } : { cmd: 'sendMicrotuning' });
export const hostPanic = (partId) => send(partId ? { cmd: 'panic', partId } : { cmd: 'panic' });
/** A MIDI health fact you have read — a program change, a vanished input — goes away. Stuck
    notes are not dismissed: the note-off or a panic ends them. */
export const dismissMidiIssue = (key) => send({ cmd: 'dismissMidiIssue', key });
export const openEditor = (partId) => send({ cmd: 'openEditor', partId });
export const closeEditor = (partId = '') => send(partId
  ? { cmd: 'closeEditor', partId }
  : { cmd: 'closeEditor' });
export const floatEditor = (partId) => send({ cmd: 'floatEditor', partId });
export const closeEditorWindow = (partId) => send({ cmd: 'closeEditorWindow', partId });
export const configureOscOutput = fields => send({cmd:'configureOscOutput', ...fields});
export const setTempoSync = enabled => send({ cmd: 'setTempoSync', enabled });
export const setMidiClockOutput = (id) => send({ cmd: 'setMidiClockOutput', id });
export const requestAudioDevices = () => send({ cmd: 'getAudioDevices' });
export const setAudioDevice = (choice) => send({ cmd: 'setAudioDevice', ...(typeof choice === 'string' ? {name:choice} : choice) });
export const setMidiInputEnabled = (id, enabled) => send({ cmd: 'setMidiInputEnabled', id, enabled });
/** Read Mackie Control / HUI ports as controls (faders, B-buttons, Bank, transport), or hand
    them back to the instruments as plain MIDI. */
export const setMackieSection = (enabled) => send({ cmd: 'setMackieSection', enabled });
/**
 * The part whose parameter list is on screen, when a new state gives it another device profile:
 * its list is then the old one, and nothing else asks again (the list is asked for when the
 * focused part changes, not when the part does). An imported profile left the Controller's
 * parameter column as it was until another part had been looked at. '' when the list still holds.
 */
export function registryStaleAfterState(previous, next, registryPartId) {
  const id = String(registryPartId ?? '');
  if (!id) return '';
  const profileOf = (state) => state?.rack?.parts?.find((part) => part.partId === id)?.panelProfileName ?? '';
  const now = next?.rack?.parts?.find((part) => part.partId === id);
  return now && profileOf(previous) !== profileOf(next) ? id : '';
}
export function requestParameters(partId) {
  const id = String(partId ?? '');
  if (!id) return;
  if (parameterRequestsInFlight.has(id)) {
    parameterRequestsPending.add(id);
    return;
  }
  parameterRequestsInFlight.add(id);
  send({ cmd: 'getParameters', partId: id });
  // The browser mock answers synchronously inside send(); it has no bridge event to clear this.
  if (!isHostAvailable()) {
    parameterRequestsInFlight.delete(id);
    parameterRequestsPending.delete(id);
  }
}
export const setParameter = (partId, id, value) => send({ cmd: 'setParameter', partId, id, value });
export const setParameterText = (partId, id, text) => send({ cmd: 'setParameterText', partId, id, text });
export const quickLearnParameter = (partId, parameterId, gesture = '') =>
  send({ cmd: 'quickLearnParameter', partId, parameterId, gesture });
export const resetParameter = (partId, id) => send({ cmd: 'resetParameter', partId, id });
export const beginParameterGesture = (partId, id) => send({ cmd: 'beginParameterGesture', partId, id });
export const endParameterGesture = (partId, id) => send({ cmd: 'endParameterGesture', partId, id });
export const transferChainBlock = (drag, destination, copy) =>
  send({cmd:'transferChainBlock', id:drag.id, kind:drag.kind, source:drag.source, destination, copy});
export const addEffect = (chainId, ceId, index) => send({ cmd: 'addEffect', chainId, ceId, ...(Number.isInteger(index) ? {index} : {}) });
export const removeEffect = (effectId) => send({ cmd: 'removeEffect', effectId });
export const moveEffect = (effectId, index) => send({ cmd: 'moveEffect', effectId, index });
export const setCanvasPosition = (nodeId, x, y) =>
  send({ cmd: 'setCanvasPosition', nodeId, x: Math.round(x), y: Math.round(y) });
export const clearCanvasPositions = () => send({ cmd: 'clearCanvasPositions' });
/** Opens the native picker; `file` is for tests and scripts, never the UI. */
export const setPluginArtwork = (ceId, file) => send({ cmd: 'setPluginArtwork', ceId, file });
export const clearPluginArtwork = (ceId) => send({ cmd: 'clearPluginArtwork', ceId });
export const setEffectFailSilent = (effectId, silent) => send({cmd:'setEffectFailSilent', effectId, silent});
export const setInsertLane = (effectId, laneB) => send({ cmd: 'setInsertLane', effectId, laneB });
export const setEffectMix = (effectId, mix) => send({ cmd: 'setEffectMix', effectId, mix });
export const setEffectBypassed = (effectId, bypassed) => send({ cmd: 'setEffectBypassed', effectId, bypassed });
export const openEffectEditor = (effectId) => send({ cmd: 'openEffectEditor', effectId });
export const addReturn = (name) => send(name ? { cmd: 'addReturn', name } : { cmd: 'addReturn' });
export const removeReturn = (returnId) => send({ cmd: 'removeReturn', returnId });
export const renameReturn = (returnId, name) => send({ cmd: 'renameReturn', returnId, name });
export const setReturnOutput = (returnId, pair) => send({cmd:'setReturnOutput', returnId, pair});
export const setPreFaderSend = (partId, returnId, pre) => send({cmd:'setPreFaderSend', partId, returnId, pre});
export const setReturnLevel = (returnId, level) => send({ cmd: 'setReturnLevel', returnId, level });
export const addBus = (name) => send(name ? { cmd: 'addBus', name } : { cmd: 'addBus' });
export const removeBus = (busId) => send({ cmd: 'removeBus', busId });
export const renameBus = (busId, name) => send({ cmd: 'renameBus', busId, name });
export const setBusLevel = (busId, level) => send({ cmd: 'setBusLevel', busId, level });
export const setBusDestination = (busId, destinationBusId) =>
  send({ cmd: 'setBusDestination', busId, destinationBusId });
/** One part driving another: '' hands the part back to the keyboard. */
export const setPartMidiSource = (partId, sourcePartId) =>
  send({ cmd: 'setPartMidiSource', partId, sourcePartId: sourcePartId ?? '' });
export const addLayerGroup = (name = '', partIds = [], method = '') => send({
  cmd: 'addLayerGroup', ...(method ? {method} : {}), ...(name ? { name } : {}), ...(partIds.length ? { partIds } : {}),
});
export const removeLayerGroup = (layerGroupId) =>
  send({ cmd: 'removeLayerGroup', layerGroupId });
export const setLayerGroup = (layerGroupId, fields) =>
  send({ cmd: 'setLayerGroup', layerGroupId, ...fields });
export const addLayerMember = (layerGroupId, partId) =>
  send({ cmd: 'addLayerMember', layerGroupId, partId });
export const removeLayerMember = (layerGroupId, partId) =>
  send({ cmd: 'removeLayerMember', layerGroupId, partId });
export const setLayerMember = (layerGroupId, partId, fields) =>
  send({ cmd: 'setLayerMember', layerGroupId, partId, ...fields });
export const setPartDestination = (partId, busId) =>
  send({ cmd: 'setPartDestination', partId, busId });
export const setSendLevel = (partId, returnId, level) =>
  send({ cmd: 'setSendLevel', partId, returnId, level });
export const startFeedbackFinder = target => send({cmd:'startFeedbackFinder',target});
export const stopFeedbackFinder = target => send({cmd:'stopFeedbackFinder',target});
export const applyFeedbackNotch = (target,hz) => send({cmd:'applyFeedbackNotch',target,hz});
export const clearFeedbackNotch = target => send({cmd:'clearFeedbackNotch',target});
export const setGroupSwitch = (strip,field,on) => send({cmd:'setGroupSwitch',strip,field,on});
export const setMonitorPan = (partId,returnId,pan) => send({cmd:'setMonitorPan',partId,returnId,pan});
export const setMonitorSend = (partId, returnId, level) =>
  send({ cmd: 'setSendLevel', partId, returnId, level, monitorMix: true });
export const setExtraOut = (partId, pairIndex, gain,fields={}) =>
  send({ cmd: 'setExtraOut', partId, pairIndex, gain,...fields });
export const removeExtraOut = (partId, pairIndex) => send({ cmd: 'removeExtraOut', partId, pairIndex });
export const setHardwareConfig = (partId, fields) => send({ cmd: 'setHardwareConfig', partId, ...fields });
export const clearHardware = (partId) => send({ cmd: 'clearHardware', partId });
export const setPluginMidiOutput = (partId, midiOutputId, midiOutputName) =>
  send({ cmd: 'setPluginMidiOutput', partId, midiOutputId, midiOutputName });
export const importHardwarePanel = partId => send({cmd:"importHardwarePanel",partId});
export const hardwareOffer = (output,action) => send({cmd:"hardwareOffer",output,action});
export const movePartLayerGroup = (partId,layerGroupId) => send({cmd:'movePartLayerGroup',partId,layerGroupId});
export const swapSurfaceAssignments=(pageId,source,kind,index,layer)=>send({cmd:"swapSurfaceAssignments",pageId,source,kind,index,layer});
export const previewPageCopy=(pageId,source,destination)=>send({cmd:"previewControlPageCopy",pageId,source,destination});
export const finishPageCopy=(token,choices,cancel)=>send({cmd:"copyControlPage",token,choices,cancel});
export const takeOverBandRig = () => send({cmd:"takeOverBandRig"});
export const setBandFollow = (link,standby=false) => send({cmd:"setBandFollow",link,standby});
export const setTabletRemote = enabled => send({cmd:"setTabletRemote",enabled});
export const readHardwareControls = (partId,input,dump) => send({cmd:"readHardwareControls",partId,input,dump});
export const importPanelProfile = partId => send({cmd:"importPanelProfile",partId});
export const openHardwarePanel = partId => send({cmd:"openHardwarePanel",partId});
export const sendHardwareProgram = (partId) => send({ cmd: 'sendHardwareProgram', partId });

// -- hardware total recall ----------------------------------------------------------------
// Capture is armed, never automatic: system-exclusive traffic is indistinguishable from any
// other, so the window is the only thing that says "this dump is the patch".
export const captureHardwarePatch = (partId) => {
  if (!isHostAvailable())
    hostPatchCapture.set({ armed: true, partId, messages: 2, bytes: mockPatchBytes });
  send({ cmd: 'captureHardwarePatch', partId });
};
export const cancelHardwarePatchCapture = () => {
  hostPatchCapture.set({ armed: false, partId: '', messages: 0, bytes: 0 });
  send({ cmd: 'cancelHardwarePatchCapture' });
};
export const finishHardwarePatchCapture = (partId, name) => {
  if (!isHostAvailable())
    hostPatchCapture.set({ armed: false, partId: '', messages: 0, bytes: 0 });
  send({ cmd: 'finishHardwarePatchCapture', partId, name: name ?? '' });
};
export const clearHardwarePatch = (partId) => send({ cmd: 'clearHardwarePatch', partId });
export const sendHardwarePatch = (partId) => send({ cmd: 'sendHardwarePatch', partId });
export const setHardwareRestorePolicy = (partId, policy) =>
  send({ cmd: 'setHardwareRestorePolicy', partId, policy });
/** 'auto', 'none', a preset id, or 'custom' with { ack, refuse, wait, timeoutMs, onTimeout,
 *  onRefuse, retries }. */
export const setHardwareHandshake = (partId, setting) =>
  send({ cmd: 'setHardwareHandshake', partId, ...normalizeHandshakeSetting(setting) });
/** Where the part's captured patch and a library patch differ. */
export const compareHardwarePatch = (partId, recordId) => {
  if (!isHostAvailable()) {
    // No bytes in the browser, so the preview stands in a small, plausible answer: the
    // panel, the counts and the offset list are what is being exercised.
    const part = get(hostState).rack.parts.find((p) => p.partId === partId);
    const record = get(hostLibrary).records.find((r) => r.recordId === recordId);
    if (!part?.hardwarePatchBytes) { hostLastError.set('That part has no captured patch to compare.'); return; }
    if (!record || record.sourceType !== 'hardwarePatch') { hostLastError.set('That library record is not a hardware patch.'); return; }
    const identical = record.name === part.hardwarePatchName;
    hostPatchCompare.set(normalizePatchCompare({
      partId, recordId, nameA: part.hardwarePatchName, nameB: record.name, identical,
      messagesA: 2, messagesB: 2, bytesA: mockPatchBytes, bytesB: mockPatchBytes,
      totalDifferences: identical ? 0 : 3, truncated: false,
      differences: identical ? [] : [
        { message: 0, offset: 7, before: 0x40, after: 0x52 },
        { message: 0, offset: 12, before: 0x00, after: 0x7f },
        { message: 1, offset: 9, before: 0x23, after: 0x21 },
      ],
    }));
    return;
  }
  send({ cmd: 'compareHardwarePatches', partId, recordId });
};
export const clearPatchCompare = () => hostPatchCompare.set(null);
export const rangeCommand = (cmd, target = {}) => send({cmd,...target});
export const startMacroLearn = () => send({cmd:'startMacroLearn'});
export const finishMacroLearn = () => send({cmd:'finishMacroLearn'});
export const cancelMacroLearn = () => send({cmd:'cancelMacroLearn'});
export const addMacro = (name) => send(name ? { cmd: 'addMacro', name } : { cmd: 'addMacro' });
export const removeMacro = (macroId) => send({ cmd: 'removeMacro', macroId });
export const renameMacro = (macroId, name) => send({ cmd: 'renameMacro', macroId, name });
export const setMacroValue = (macroId, value, final = false) =>
  send({ cmd: 'setMacroValue', macroId, value, final });
export const addMacroTarget = (macroId, targetId, parameterId) =>
  send({ cmd: 'addMacroTarget', macroId, targetId, parameterId });
export const removeMacroTarget = (macroId, targetId, parameterId) =>
  send({ cmd: 'removeMacroTarget', macroId, targetId, parameterId });
export const setMacroTargetOptions = (macroId, targetId, parameterId, fields) =>
  send({ cmd: 'setMacroTargetOptions', macroId, targetId, parameterId, ...fields });
export const addModulationRoute = (source, targetId, parameterId, amount = 0.25) =>
  send({ cmd: 'addModulationRoute', ...source, targetId, parameterId, amount });
export const setModulationRoute = (routeId, fields) =>
  send({ cmd: 'setModulationRoute', routeId, ...fields });
export const removeModulationRoute = (routeId) =>
  send({ cmd: 'removeModulationRoute', routeId });
export const clearModulationRoutes = () => send({ cmd: 'clearModulationRoutes' });
export const addMidiLfo = (name = '') => send(name ? { cmd: 'addMidiLfo', name } : { cmd: 'addMidiLfo' });
export const setMidiLfo = (lfoId, fields) => send({ cmd: 'setMidiLfo', lfoId, ...fields });
export const resetMidiLfo = (lfoId) => send({ cmd: 'resetMidiLfo', lfoId });
export const removeMidiLfo = (lfoId) => send({ cmd: 'removeMidiLfo', lfoId });
export const addMidiLfoOutput = (lfoId, fields) => send({ cmd: 'addMidiLfoOutput', lfoId, ...fields });
export const setMidiLfoOutput = (lfoId, outputId, fields) =>
  send({ cmd: 'setMidiLfoOutput', lfoId, outputId, ...fields });
export const removeMidiLfoOutput = (lfoId, outputId) =>
  send({ cmd: 'removeMidiLfoOutput', lfoId, outputId });
export const addEnvelope = (name = '') =>
  send(name ? { cmd: 'addEnvelope', name } : { cmd: 'addEnvelope' });
export const setEnvelope = (envelopeId, fields) =>
  send({ cmd: 'setEnvelope', envelopeId, ...fields });
export const triggerEnvelope = (envelopeId, gate, velocity = 1) =>
  send({ cmd: 'triggerEnvelope', envelopeId, gate, velocity });
export const resetEnvelope = (envelopeId) => send({ cmd: 'resetEnvelope', envelopeId });
export const removeEnvelope = (envelopeId) => send({ cmd: 'removeEnvelope', envelopeId });
export const addMseg = (name = '') => send(name ? { cmd: 'addMseg', name } : { cmd: 'addMseg' });
export const setMseg = (msegId, fields) => send({ cmd: 'setMseg', msegId, ...fields });
export const resetMseg = (msegId) => send({ cmd: 'resetMseg', msegId });
export const removeMseg = (msegId) => send({ cmd: 'removeMseg', msegId });
export const addRandomModulator = (name = '', mode = '') => send({
  cmd: 'addRandomModulator', ...(name ? { name } : {}), ...(mode ? { mode } : {}),
});
export const setRandomModulator = (randomId, fields) =>
  send({ cmd: 'setRandomModulator', randomId, ...fields });
export const resetRandomModulator = (randomId) =>
  send({ cmd: 'resetRandomModulator', randomId });
export const removeRandomModulator = (randomId) =>
  send({ cmd: 'removeRandomModulator', randomId });
export const addEnvelopePage = () => send({ cmd: 'addControlPage', name: 'ADSR', envelopeLayout: true });
export const addControlPage = (name) => send(name ? { cmd: 'addControlPage', name } : { cmd: 'addControlPage' });
export const generateControlPages = (partId) => send({ cmd: 'generateControlPages', partId });
export const removeControlPage = (pageId) => send({ cmd: 'removeControlPage', pageId });
export const renameControlPage = (pageId, name) => send({ cmd: 'renameControlPage', pageId, name });
/** Where a control page's widgets sit on the keyboard's screen (screen/screenLayout.js); null
    puts the page back on the standard eight-knob screen. */
export const setScreenLayout = (pageId, layout) => send({ cmd: 'setScreenLayout', pageId, layout: sanitizeLayout(layout) });
/** Every other page gets this page's eight switches, S1-S8, as they are here. */
export const copySwitchesToAllPages = (pageId) => send({ cmd: 'copySwitchesToAllPages', pageId });
/** What a short press of switch N (1..8) does on a page: go to `targetPageId`, or nothing. */
export const setSwitchPage = (pageId, index, target) => setCommandSequence({ ownerKind: 'switch', ownerId: pageId, index },
  target ? [{ action: 'page', when: 'now', target: target.pageId, targetName: target.name ?? '' }] : []);
export const assignControlSlot = (pageId, slotId, partId, parameterId) =>
  send({ cmd: 'assignControlSlot', pageId, slotId, partId, parameterId });
/** Assign straight onto a physical control — a fader or a pad gets a slot minted for it the
    first time something is dropped there; an encoder's slot already exists.

    A pad takes the layer to land on; without one it lands on the layer it is playing. */
export const assignSurfaceControl = (pageId, kind, index, partId, parameterId, layer) =>
  send({ cmd: 'assignSurfaceControl', pageId, kind, index, partId, parameterId,
         ...(Number.isInteger(layer) ? { layer } : {}) });
/** Arm MIDI learn on a physical control's slot, minting the slot if it has none yet. */
export const learnSurfaceControl = (pageId, kind, index, layer) => {
  if (!isHostAvailable()) hostMidiLearn.set({ armed: false, pageId: '', slotId: '' });
  else hostMidiLearn.set({ armed: true, pageId, slotId: surfaceSlotId(kind, index, layer ?? 0) });
  send({ cmd: 'learnSurfaceControl', pageId, kind, index, ...(Number.isInteger(layer) ? { layer } : {}) });
};
/** How many layers a pad cycles through (1..4), and which one it plays. */
export const setPadLayers = (pageId, index, count) => send({ cmd: 'setPadLayers', pageId, index, count });
export const setPadActiveLayer = (pageId, index, layer) =>
  send({ cmd: 'setPadActiveLayer', pageId, index, layer });
/** How many layers the fader bank has (1..4), and which one the faders play. */
export const setFaderLayers = (pageId, count) => send({ cmd: 'setFaderLayers', pageId, count });
export const setFaderActiveLayer = (pageId, layer) => send({ cmd: 'setFaderActiveLayer', pageId, layer });
export const clearControlSlot = (pageId, slotId) => send({ cmd: 'clearControlSlot', pageId, slotId });
export const setControlSlotOptions = (pageId, slotId, fields) =>
  send({ cmd: 'setControlSlotOptions', pageId, slotId, ...fields });
export const setControlSlotValue = (pageId, slotId, value) => {
  const slot = get(hostState).rack.pages.find(page => page.pageId === pageId)?.slots.find(slot => slot.slotId === slotId);
  if (!slot?.assigned || !slot.resolved || !Number.isFinite(value)) return;
  const position = Math.max(0, Math.min(1, value));
  const mapped = slot.rangeMin + (slot.inverted ? 1 - position : position) * (slot.rangeMax - slot.rangeMin);
  // Reflect a drag immediately; native deltas reconcile quantized values and hardware moves.
  hostState.update(state => applyControlSlotValues(state, { partId: slot.partId,
    changes: [{ id: slot.parameterId, value: mapped }] }));
  send({ cmd: 'setControlSlotValue', pageId, slotId, value: position });
};
export const learnControlSlotMidi = (pageId, slotId) => {
  if (!isHostAvailable()) {
    // The mock binds instantly (no hardware to wait for), so arming never sticks.
    hostMidiLearn.set({ armed: false, pageId: '', slotId: '' });
  } else {
    hostMidiLearn.set({ armed: true, pageId, slotId });
  }
  send({ cmd: 'learnControlSlotMidi', pageId, slotId });
};
export const cancelMidiLearn = () => {
  hostMidiLearn.set({ armed: false, pageId: '', slotId: '' });
  send({ cmd: 'cancelMidiLearn' });
};
export const clearControlSlotMidi = (pageId, slotId) => send({ cmd: 'clearControlSlotMidi', pageId, slotId });
/** Arm a slot, then move the control in the plug-in's own window. */
export const learnControlSlotParameter = (pageId, slotId) =>
  send({ cmd: 'learnControlSlotParameter', pageId, slotId });
export const cancelLearnControlSlotParameter = () => send({ cmd: 'cancelLearnControlSlotParameter' });
export const toggleParameterFavourite = (partId, parameterId) =>
  send({ cmd: 'toggleParameterFavourite', partId, parameterId });
export const walkPartPreset = (partId, delta = 1) => send({ cmd: 'walkPartPreset', partId, delta });
export const setPresetAudition = (fields) => send({ cmd: 'setPresetAudition', ...fields });
export const auditionLibraryRecord = (recordId, action = 'focused', partId) =>
  send(partId ? { cmd: 'auditionLibraryRecord', recordId, action, partId }
              : { cmd: 'auditionLibraryRecord', recordId, action });
export const startSoundComparison = (partId, recordIds = []) =>
  send({ cmd: 'startSoundComparison', partId, recordIds });
export const stepSoundComparison = (delta = 1) => send({ cmd: 'stepSoundComparison', delta });
export const keepSoundComparison = () => send({ cmd: 'keepSoundComparison' });
export const cancelSoundComparison = () => send({ cmd: 'cancelSoundComparison' });
export const learnKeyChord = (partId, slotId = '') =>
  send({ cmd: 'learnKeyChord', partId, ...(slotId ? { slotId } : {}) });
export const cancelKeyChordLearn = () => send({ cmd: 'cancelKeyChordLearn' });
/** Saves (or replaces) a module's settings under a name, for its module type. */
export const saveModulePreset = (type, name, settings) => send({ cmd: 'saveModulePreset', type, name, settings });
export const removeModulePreset = (type, name) => send({ cmd: 'removeModulePreset', type, name });
/** The part's song key: { root?: 0..11, scale?: name }. */
export const setPartKey = (partId, fields) => send({ cmd: 'setPartKey', partId, ...fields });
/** Saves (or replaces, by name) a keyboard's velocity/expression calibration. */
export const saveResponseProfile = (name, portHint, fields) => send({
  cmd: 'saveResponseProfile', name, portHint,
  ...Object.fromEntries(RESPONSE_PROFILE_FIELDS.filter((key) => key in fields).map((key) => [key, fields[key]])),
});
export const removeResponseProfile = (name) => send({ cmd: 'removeResponseProfile', name });
/** Plays (velocity > 0) or releases a pad of a Chords module: bank * 8 + pad. */
export const selectArticulation = (partId, slotId, entryId) =>
  send({ cmd: 'selectArticulation', partId, slotId, entryId });
export const chordPad = (partId, slotId, pad, velocity) =>
  send({ cmd: 'chordPad', partId, pad, velocity, ...(slotId ? { slotId } : {}) });
/** Moves a Chords progression: { step } jumps there, { delta } steps by that much. */
export const chordStep = (partId, slotId, move) =>
  send({ cmd: 'chordStep', partId, ...move, ...(slotId ? { slotId } : {}) });
export const clearKeyChord = (partId, key, slotId = '') =>
  send({ cmd: 'clearKeyChord', partId, key, ...(slotId ? { slotId } : {}) });
/** Ask for a view of the library. Takes either the older (text, type) pair or a whole
    LibraryQuery — the native side reads both, so the two callers can coexist. */
export const requestLibrary = (query = '', type = '') =>
  (typeof query === 'object' && query !== null
    ? send({ cmd: 'getLibrary', ...normalizeLibraryQuery(query) })
    : send({ cmd: 'getLibrary', query, type }));
/** One page of a view: `limit` rows from `offset`. A first page starts the view over; a later
    one continues it (mergeLibraryPage). */
export const requestLibraryPage = (query, offset, limit) =>
  send({ cmd: 'getLibrary', ...normalizeLibraryQuery(query), offset, limit });
export const requestPaletteSounds = (query) => send({ cmd: 'getLibrary', type: 'preset', consumer: 'palette', query });
export const requestRackCaptures = () => send({ cmd: 'getLibrary', type: 'rack', consumer: 'setlist' });

/** Save the view you are looking at as a rail entry. Omitting the query means "what is on
    screen", which is the gesture: filter until the results are right, then name them. */
export const saveSmartCollection = (name, query) =>
  send(query ? { cmd: 'saveSmartCollection', name, query: normalizeLibraryQuery(query) }
             : { cmd: 'saveSmartCollection', name });
export const removeSmartCollection = (collectionId) =>
  send({ cmd: 'removeSmartCollection', collectionId });

/** Play everything once and write down what came out. `all` re-measures what has already been
    measured; without it the auditioner skips anything whose bytes have not changed. */
export const analyseLibrary = (all = false) => send(all ? { cmd: 'analyseLibrary', all: true }
                                                        : { cmd: 'analyseLibrary' });
export const cancelAnalysis = () => send({ cmd: 'cancelAnalysis' });

/** Play a sound now. The rendered snapshot answers immediately where there is one; the plug-in
    loads behind it and takes over when it arrives. `load` false previews without loading. */
export const auditionRecord = (recordId, load = true) =>
  send(load ? { cmd: 'auditionRecord', recordId } : { cmd: 'auditionRecord', recordId, load: false });
export const stopAudition = () => send({ cmd: 'stopAudition' });

/** Keep the part's current sound as another save of the record it came from. A factory preset
    branches into a record of your own instead of being written over. */
export const commitVersion = (recordId, label, partId) =>
  send({ cmd: 'commitVersion', ...(recordId ? { recordId } : {}), ...(label ? { label } : {}),
         ...(partId ? { partId } : {}) });
/** Put one of the saves back on the part — the A/B of a version rail. */
export const applyVersion = (recordId, versionId, partId) =>
  send({ cmd: 'applyVersion', recordId, versionId, ...(partId ? { partId } : {}) });
/** What changed between two saves. Omitting either side means "the origin" and "now". */
export const diffVersions = (recordId, versionIdA, versionIdB) =>
  send({ cmd: 'diffVersions', recordId, ...(versionIdA ? { versionIdA } : {}),
         ...(versionIdB ? { versionIdB } : {}) });
/** The closest measured sounds to this one. */
export const similarSounds = (recordId, count) =>
  send(count ? { cmd: 'similarSounds', recordId, count } : { cmd: 'similarSounds', recordId });
export const recordFamily = (recordId) => send({ cmd: 'recordFamily', recordId });

/** Asks for sounds you own and have never opened, nearest first to what you keep loading. */
export const unplayedLikeHabits = (count = 20) => send({ cmd: 'unplayedLikeHabits', count });

/** A B / C / D version of a whole scene at a given intensity. The pattern half reuses whatever
    createPatternVariations already made, so the two agree rather than minting rival patterns. */
export const createSceneVariations = (sceneId, amount = 0.55) =>
  send({ cmd: 'createSceneVariations', sceneId, amount });

/** The gesture library: the same idea for the shape of a hand movement that the groove library
    is for the timing of notes. */
export const importGestureShape = (name, points) =>
  send({ cmd: 'importGestureShape', name, points });
export const removeGestureShape = (gestureId) => send({ cmd: 'removeGestureShape', gestureId });
/** Reads a movement out of one lane so it can be kept and put somewhere else. */
export const extractGestureShape = (patternId, laneId, name) =>
  send({ cmd: 'extractGestureShape', patternId, ...(laneId ? { laneId } : {}),
         ...(name ? { name } : {}) });
/** Writes one onto a parameter or cc lane at any length; `amount` is its depth. */
export const applyGestureShape = (patternId, gestureId, laneId, amount = 1) =>
  send({ cmd: 'applyGestureShape', patternId, gestureId, laneId, amount });

/** Folds a duplicate set onto its survivor: the curation of every member is gathered there and
    the rest go quiet. Nothing is deleted — see setLibraryRecordHidden for the way back. */
export const mergeDuplicateSet = (keyRecordId) => send({ cmd: 'mergeDuplicateSet', keyRecordId });

/** Folds one record away, or brings it back. The way back matters: a fold nobody can undo is a
    delete with better manners. */
export const setLibraryRecordHidden = (recordId, hidden) =>
  send({ cmd: 'setLibraryRecordHidden', recordId, hidden: hidden !== false });
/** What a captured rack needs before it can play here, and the nearest things you do own. */
export const rackSubstitutes = (recordId) => send({ cmd: 'rackSubstitutes', recordId });
/** Chooses (or with an empty recordId, un-chooses) the substitute for one wanted sound. The
    rack record goes on naming the plug-in it wants — this only decides what is offered first
    next time, and only on this machine. */
export const rememberSubstitute = (pluginCeId, presetName, recordId, rackRecordId) =>
  send({ cmd: 'rememberSubstitute', pluginCeId, presetName, recordId, rackRecordId });

/** Hand the library to the hardware, or take it back. */
export const browseOnSurface = (on) =>
  send(on === undefined ? { cmd: 'browseOnSurface' } : { cmd: 'browseOnSurface', on });
/** An encoder turned. Encoder 0 scrolls; the rest turn whatever filters fit on this surface. */
export const browseTurn = (encoder, delta) => send({ cmd: 'browseTurn', encoder, delta });
/** A pad pressed: the same audition a click would have been. */
export const browsePad = (pad) => send({ cmd: 'browsePad', pad });

export const morphVersions = (recordId, versionIdA, versionIdB, amount) =>
  send({ cmd: 'morphVersions', recordId, amount,
         ...(versionIdA ? { versionIdA } : {}), ...(versionIdB ? { versionIdB } : {}) });
/** Two sounds of the part's plug-in become the ends of its "@morph" address. A missing
    recordIdA means the preset the part is on; B is the neighbour you picked. */
export const setMorph = (partId, recordIdA, recordIdB) =>
  send({ cmd: 'setMorph', partId, recordIdB, ...(recordIdA ? { recordIdA } : {}) });
export const clearMorph = (partId) => send({ cmd: 'clearMorph', partId });
/** How far toward B the part sits, as the native side words it on a slot. */
export function mockMorphText(morph) {
  const pct = Math.round((morph?.amount ?? 0) * 100);
  if (!morph) return `${pct}%`;
  if (pct <= 0) return morph.nameA;
  if (pct >= 100) return morph.nameB;
  return `${pct}% ${morph.nameB}`;
}
export const setAuditionPhrase = (phrase, bars) =>
  send(bars ? { cmd: 'setAuditionPhrase', phrase, bars } : { cmd: 'setAuditionPhrase', phrase });
export const scanLibrary = () => send({ cmd: 'scanLibrary' });
export const browseLibraryPath = () => send({ cmd: 'browseLibraryPath' });
export const removeLibraryPath = (path) => send({ cmd: 'removeLibraryPath', path });
/** Pick a folder of one plug-in's presets; the host test-loads two of them before indexing. */
export const browseStateFolder = (ceId) => send({ cmd: 'browseStateFolder', ceId });
export const addStateFolder = (path, ceId) => send({ cmd: 'addStateFolder', path, ceId });
export const removeStateFolder = (path) => send({ cmd: 'removeStateFolder', path });
export const saveUserPreset = (partId, name) => send({ cmd: 'saveUserPreset', partId, name });
export const renameSavedRack = (recordId, name) => send({ cmd: 'renameSavedRack', recordId, name });
export const duplicateSavedRack = (recordId, name) => send({ cmd: 'duplicateSavedRack', recordId, name });

// The rack and the show are opened and saved apart (HostService_9.cpp): another rack keeps the songs,
// another show brings its own. Each asks first when changes would be lost.
function askFirst(kind, name, unsaved, command) {
  if (!unsaved) send(command);
  else hostSaveFirst.set({ kind, name, go: (extra) => send({ ...command, ...extra }) });
}
const askRack = (command) => {
  const { rack } = get(hostState);
  askFirst('rack', rack.name, rack.changed, command);
};
export const saveRack = (name) => send({ cmd: 'saveRack', name });
export const openRack = (recordId) => askRack({ cmd: 'openRack', recordId });
export const newRack = () => askRack({ cmd: 'newRack' });
/** Whether the show on screen would be lost: changes kept apart from it, or songs in no show at all. */
export const showUnsaved = (state) => (state.shows.current ? state.shows.changed && state.shows.changes === 'keep'
  : state.performance.setlist.items.length > 0);
const askShow = (command) => {
  const state = get(hostState);
  askFirst('show', state.shows.current?.name ?? '', showUnsaved(state), command);
};
/** A file of its own for a song or a piece of one. Opening gives a copy; `place` says where it goes. */
export const saveAs = (kind, id, name) => send({ cmd: 'saveAs', kind, id, name });
export const openSaved = (kind, name, place = {}) => send({ cmd: 'openSaved', kind, name, ...place });
export const deleteSaved = (kind, name) => send({ cmd: 'deleteSaved', kind, name });
export const refreshSaved = () => send({ cmd: 'refreshSaved' });
export const newShow = () => askShow({ cmd: 'newShow' });
export const requestSurfaceLayout = (profileId) =>
  send(profileId ? { cmd: 'getSurfaceLayout', profileId } : { cmd: 'getSurfaceLayout' });
/** Describe the controller on your desk — three numbers and a name. Any controller already
    WORKS; this is only so the drawing knows what is on yours. */
export const setUserSurface = (name, encoders, faders, pads) =>
  send({ cmd: 'setUserSurface', name, encoders, faders, pads });
export const clearUserSurface = () => send({ cmd: 'clearUserSurface' });
/** Or sweep everything you want to use and let it count. */
export const learnUserSurface = () => send({ cmd: 'learnUserSurface' });
export const finishUserSurfaceLearn = (name) => send({ cmd: 'finishUserSurfaceLearn', name });
export const saveChainToLibrary = (partId, name) =>
  send({ cmd: 'saveChainToLibrary', partId, name });
export const setLibraryUserMetadata = (recordId, fields) =>
  send({ cmd: 'setLibraryUserMetadata', recordId, ...fields });
export const removeLibraryRecord = (recordId) => send({ cmd: 'removeLibraryRecord', recordId });
export const loadLibraryRecord = (recordId, action = 'focused', partId, placement) =>
  send(partId ? { cmd: 'loadLibraryRecord', recordId, action, partId }
              : { cmd: 'loadLibraryRecord', recordId, action, ...(placement ? {placement} : {}) });
// --- Stage 6: the performance system -------------------------------------------------------
/** Plays from the place the song is at. `songId` is the song to play; without it, the one that is up, or the patterns. */
export const transportPlay = (songId = '', fromTop = false) => send({ cmd: 'transportPlay', songId, fromTop });
export const transportStop = () => send({ cmd: 'transportStop' });
export const setTempo = (tempo) => send({ cmd: 'setTempo', tempo });
export const setTimeSignature = (numerator, denominator) =>
  send({ cmd: 'setTimeSignature', numerator, denominator });
/** To a bar of the song, { bars } counted from 0, or { by } so many bars on or back. */
export const moveSong = (songId, to) => send({ cmd: 'moveSong', songId, ...to });
export const setExternalClock = (enabled) => send({ cmd: 'setExternalClock', enabled });
export const addPattern = (name,kind) => send({cmd:'addPattern',name,kind});
export const doubleBuildPattern = patternId => send({cmd:'doubleBuildPattern',patternId});
export const removePattern = (patternId) => send({ cmd: 'removePattern', patternId });
export const renamePattern = (patternId, name) => send({ cmd: 'renamePattern', patternId, name });
export const setPatternOptions = (patternId, fields) =>
  send({ cmd: 'setPatternOptions', patternId, ...fields });
export const createPatternVariations = (patternId, amount = 0.55) =>
  send({ cmd: 'createPatternVariations', patternId, amount });
export const importGrooveTemplate = (fields) => send({ cmd: 'importGrooveTemplate', ...fields });
export const removeGrooveTemplate = (grooveId) => send({ cmd: 'removeGrooveTemplate', grooveId });
export const extractGrooveTemplate = (patternId, laneId = '', name = '') =>
  send({ cmd: 'extractGrooveTemplate', patternId, ...(laneId ? { laneId } : {}), ...(name ? { name } : {}) });
export const applyGrooveTemplate = (patternId, grooveId, amount = 1, applyVelocity = true) =>
  send({ cmd: 'applyGrooveTemplate', patternId, grooveId, amount, applyVelocity });
export const addLane = (patternId, fields = {}) => send({ cmd: 'addLane', patternId, ...fields });
export const removeLane = (patternId, laneId) => send({ cmd: 'removeLane', patternId, laneId });
export const setLaneOptions = (patternId, laneId, fields) =>
  send({ cmd: 'setLaneOptions', patternId, laneId, ...fields });
export const clearLane = (patternId, laneId) => send({ cmd: 'clearLane', patternId, laneId });
export const euclidFill = (patternId, laneId, pulses, rotation = 0) =>
  send({ cmd: 'euclidFill', patternId, laneId, pulses, rotation });
export const setStep = (patternId, laneId, index, fields) =>
  send({ cmd: 'setStep', patternId, laneId, index, ...fields });
/** Hear notes on a lane's own part, briefly: what writing them sounds like. */
export const laneNotes = (patternId, laneId, notes) => send({ cmd: 'laneNotes', patternId, laneId, notes });
/** Several steps in one edit, each { index, ...fields }: a moved note is one thing to undo. */
export const setSteps = (patternId, laneId, steps) => send({ cmd: 'setSteps', patternId, laneId, steps });
/** Steps of several lanes as one edit: lanes is [{ laneId, steps }]. */
export const setLaneSteps = (patternId, lanes) => send({ cmd: 'setSteps', patternId, lanes });
export const toggleStep = (patternId, laneId, index) =>
  send({ cmd: 'toggleStep', patternId, laneId, index });
export const setStepParameterLock = (patternId, laneId, index, targetId, parameterId, value) =>
  send({ cmd: 'setStepParameterLock', patternId, laneId, index, targetId, parameterId, value });
export const setStepCcLock = (patternId, laneId, index, targetPartId, channel, ccNumber, value) =>
  send({ cmd: 'setStepCcLock', patternId, laneId, index, targetPartId, channel, ccNumber, value });
export const removeStepLock = (patternId, laneId, index, lockLaneId) =>
  send({ cmd: 'removeStepLock', patternId, laneId, index, lockLaneId });
export const clearStepLocks = (patternId, laneId, index) =>
  send(index === undefined ? { cmd: 'clearStepLocks', patternId, laneId }
                           : { cmd: 'clearStepLocks', patternId, laneId, index });
export const addClip = (patternId, name) =>
  send(name ? { cmd: 'addClip', patternId, name } : { cmd: 'addClip', patternId });
export const removeClip = (clipId) => send({ cmd: 'removeClip', clipId });
export const setClipOptions = (clipId, fields) => send({ cmd: 'setClipOptions', clipId, ...fields });
export const launchClip = (clipId) => send({ cmd: 'launchClip', clipId });
export const stopClip = (clipId) => send({ cmd: 'stopClip', clipId });
export const stopAllClips = () => send({ cmd: 'stopAllClips' });
export const setPerformanceFill = (clipId, active) =>
  send({ cmd: 'setPerformanceFill', clipId, active });
export const armCapture = (clipId, laneId) => send({ cmd: 'armCapture', clipId, laneId });
export const disarmCapture = () => send({ cmd: 'disarmCapture' });
export const captureRecentMidi = (seconds = 30) => send({ cmd: 'captureRecentMidi', seconds });
export const freezeMidiClip = (clipId, cycles = 1) => send({ cmd: 'freezeMidiClip', clipId, cycles });
export const startMidiLoop = (clipId = '') =>
  send(clipId ? { cmd: 'startMidiLoop', clipId } : { cmd: 'startMidiLoop' });
export const finishMidiLoop = () => send({ cmd: 'finishMidiLoop' });
export const cancelMidiLoop = () => send({ cmd: 'cancelMidiLoop' });
export const removeMidiLoop = (clipId) => send({ cmd: 'removeMidiLoop', clipId });
export const startGestureRecording = (clipId = '', mode = 'overdub') =>
  send(clipId ? { cmd: 'startGestureRecording', clipId, mode } : { cmd: 'startGestureRecording' });
export const finishGestureRecording = () => send({ cmd: 'finishGestureRecording' });
export const cancelGestureRecording = () => send({ cmd: 'cancelGestureRecording' });
export const clearGestureLanes = (clipId) => send({ cmd: 'clearGestureLanes', clipId });
export const startRehearsalRun = name => send({cmd:'startPerformanceRecording',name,rehearsal:true});
export const setRehearsalNote = (songId,itemId,note) => send({cmd:'setRehearsalNote',songId,itemId,note});
export const setRehearsalLoop = itemId => send({cmd:'setRehearsalLoop',itemId});
export const startPerformanceRecording = (name = '') =>
  send(name ? { cmd: 'startPerformanceRecording', name } : { cmd: 'startPerformanceRecording' });
export const finishPerformanceRecording = () => send({ cmd: 'finishPerformanceRecording' });
export const cancelPerformanceRecording = () => send({ cmd: 'cancelPerformanceRecording' });
export const removePerformanceTake = (takeId) => send({ cmd: 'removePerformanceTake', takeId });
export const replayPerformanceTake = (takeId) => send({ cmd: 'replayPerformanceTake', takeId });
export const stopPerformanceReplay = () => send({ cmd: 'stopPerformanceReplay' });
export const addScene = (name) => send(name ? { cmd: 'addScene', name } : { cmd: 'addScene' });
export const removeScene = (sceneId) => send({ cmd: 'removeScene', sceneId });
export const renameScene = (sceneId, name) => send({ cmd: 'renameScene', sceneId, name });
export const captureScene = (sceneId) => send({ cmd: 'captureScene', sceneId });
export const setSceneOptions = (sceneId, fields) => send({ cmd: 'setSceneOptions', sceneId, ...fields });
export const setSceneClip = (sceneId, clipId, included) =>
  send({ cmd: 'setSceneClip', sceneId, clipId, included });
export const launchScene = (sceneId) => send({ cmd: 'launchScene', sceneId });
export const addSetlistItem = (sceneId, name) => send({ cmd: 'addSetlistItem', sceneId, name });
/** A song to write: no scene, and a track for every instrument in the rack. */
export const addSong = (name) => send({ cmd: 'addSetlistItem', sceneId: '', name, tracks: true });
export const addSongTrack = (songId, fields) => send({ cmd: 'addSongTrack', songId, ...fields });
export const setSongTrack = (songId, trackId, fields) => send({ cmd: 'setSongTrack', songId, trackId, ...fields });
export const removeSongTrack = (songId, trackId) => send({ cmd: 'removeSongTrack', songId, trackId });
export const moveSongTrack = (songId, trackId, index) => send({ cmd: 'moveSongTrack', songId, trackId, index });
export const addSongSection = (songId, name, bars) => send({ cmd: 'addSongSection', songId, name, bars });
/** A section with everything in it, made again with blocks of its own: of `fromItemId`, or of the one that was copied. */
export const copyOfSongSection = (songId, name, index, fromItemId) =>
  send({ cmd: 'addSongSection', songId, name, index, ...(fromItemId ? { fromItemId } : { copied: true }) });
export const copySongSection = (songId, itemId) => send({ cmd: 'copySongSection', songId, itemId });
/** One block, where a track crosses a section. action: new | put | own | length | remove. */
export const setSongBlock = (songId, trackId, sceneId, action, fields = {}) =>
  send({ cmd: 'setSongBlock', songId, trackId, sceneId, action, ...fields });
/** Several blocks as one edit. blocks: [{ trackId, sceneId, clipId | copied, same? }], a copy of a
    block there or of the nth one copied, or with `same` the block itself; remove: [{ trackId, sceneId }]. */
export const setSongBlocks = (songId, { blocks = [], remove = [] }) => send({ cmd: 'setSongBlocks', songId, blocks, remove });
export const copySongBlocks = (songId, blocks) => send({ cmd: 'copySongBlocks', songId, blocks });
export const removeSetlistItem = (itemId) => send({ cmd: 'removeSetlistItem', itemId });
export const importBackingFile = itemId => send({cmd:'importBackingFile', itemId});
export const setSetlistItem = (itemId, fields) => send({ cmd: 'setSetlistItem', itemId, ...fields });
export const moveSetlistItem = (itemId, index) => send({ cmd: 'moveSetlistItem', itemId, index });
export const setSetlistOptions = (fields) => send({ cmd: 'setSetlistOptions', ...fields });
export const setlistGo = (index) => send({ cmd: 'setlistGo', index });
/** Restart the set and song clocks from now, leaving the song where it is. */
export const resetSetlistClock = () => send({ cmd: 'resetSetlistClock' });
export const setlistNext = () => send({ cmd: 'setlistNext' });
export const setlistPrev = () => send({ cmd: 'setlistPrev' });
// Sections belong to a song: `songId` names it (a setlist item id); left out, the show-wide list.
const withSong = (payload, songId) => (songId ? { ...payload, songId } : payload);
export const addArrangementItem = (sceneId, name, songId, bars) =>
  send(withSong({ cmd: 'addArrangementItem', sceneId, ...(name ? { name } : {}), ...(bars ? { bars } : {}) }, songId));
export const removeArrangementItem = (itemId, songId) => send(withSong({ cmd: 'removeArrangementItem', itemId }, songId));
export const setArrangementItem = (itemId, fields, songId) =>
  send(withSong({ cmd: 'setArrangementItem', itemId, ...fields }, songId));
export const moveArrangementItem = (itemId, index, songId) =>
  send(withSong({ cmd: 'moveArrangementItem', itemId, index }, songId));
export const setArrangementOptions = (fields, songId) => send(withSong({ cmd: 'setArrangementOptions', ...fields }, songId));
/** Goes there when this section ends; asked for twice, at the next bar. */
export const goToSection = (index) => send({ cmd: 'goToSection', index });
export const stayInSection = (on) => send({ cmd: 'stayInSection', on });
export const setTrackByHand = (trackId, on) => send({ cmd: 'setTrackByHand', trackId, on });
/** The notes of the song's chord now and of the one after it, while it plays. */
export const hostSongChords = writable({ chord: [], nextChord: [] });
export const setPartArp = (partId, fields) => send({ cmd: 'setPartArp', partId, ...fields });
export const inputPerformanceTool=(partId,action)=>send({cmd:"inputPerformanceTool",partId,action});
export const previewMidiModule = (partId, type) => send({cmd: "previewMidiModule", partId, type});
export const addMidiSlot = (partId, type, audition=false) => send({ cmd: 'addMidiSlot', partId, type, audition });
export const splitLegacyShaping = (partId, slotId) => send({ cmd: 'splitLegacyShaping', partId, slotId });
export const removeMidiSlot = (partId, slotId) => send({ cmd: 'removeMidiSlot', partId, slotId });
export const moveMidiSlot = (partId, slotId, index) =>
  send({ cmd: 'moveMidiSlot', partId, slotId, index });
export const setMidiSlotBypassed = (partId, slotId, bypassed) =>
  send({ cmd: 'setMidiSlotBypassed', partId, slotId, bypassed });
export const setMidiSlotOptions = (partId, slotId, fields) =>
  send({ cmd: 'setMidiSlotOptions', partId, slotId, ...fields });
export const setPartMidiFx = (partId, fields) => send({ cmd: 'setPartMidiFx', partId, ...fields });

// --- Stage 7: the mature generated product --------------------------------------------------
export const setMasterLevel = (level) => send({ cmd: 'setMasterLevel', level });
export const setOutputLevel = (pair,level) => send({cmd:'setOutputLevel',pair,level});
export const setOutputPairs = (pairs) => send({ cmd: 'setOutputPairs', pairs });
export const setPartOutputPair = (partId, pair) => send({ cmd: 'setPartOutputPair', partId, pair });
export const claimHardwareSurface = () => send({ cmd: 'claimHardwareSurface' });
export const releaseHardwareSurface = () => send({ cmd: 'releaseHardwareSurface' });
export const clearActiveHostingIncidents = () => send({ cmd: 'clearActiveHostingIncidents' });
// Shows (HostShow.h): save the rig with every sound its songs use, open and switch between them,
// bring one in from another computer or write one out for it.
export const saveShow = (name) => send(name ? { cmd: 'saveShow', name } : { cmd: 'saveShow' });
export const openShow = (file, builtIn = false) => askShow({ cmd: 'openShow', file, builtIn: builtIn === true });
export const revertShow = () => send({ cmd: 'revertShow' });
export const deleteShow = (file) => send({ cmd: 'deleteShow', file });
export const importShow = () => send({ cmd: 'importShow' });
export const importShowDocument = (document, sourceName) => send({ cmd:'importShow', document, sourceName });
export const loadPartFile = (partId, name, bytes) => send({ cmd:'loadPartFile', partId, name, bytes });
export const exportShow = () => send({ cmd: 'exportShow' });
export const setShowChanges = (mode) => send({ cmd: 'setShowChanges', mode: mode === 'save' ? 'save' : 'keep' });
export const captureGig = (show,name) => send({cmd:'captureGig',show,name});
export const compareGig = (show,file) => send({cmd:'compareGig',show,file});
export const exportGig = (show,file) => send({cmd:'exportGig',show,file});
export const refreshShows = () => send({ cmd: 'refreshShows' });
// A player: this HoSTage copied into a folder with the chosen shows (PlayerCreator.h). The host
// asks where; shows are { file, builtIn } rows from the list.
export const createPlayer = ({ name, shows = [], standalone = true, vst3 = true, portable = false } = {}) =>
  send({
    cmd: 'createPlayer', name: String(name ?? ''), standalone: standalone === true, vst3: vst3 === true,
    // The standalone keeps its data beside it, so it travels on a USB stick (step 6).
    portable: portable === true && standalone === true,
    shows: shows.map((row) => ({ file: String(row.file), builtIn: row.builtIn === true })),
  });
// The rig an earlier build kept in the folder every product shared: bring it over at the next
// start, or leave it where it is.
export const adoptLegacyData = () => send({ cmd: 'adoptLegacyData' });
export const declineLegacyData = () => send({ cmd: 'declineLegacyData' });

// --- §17: safe startup, recovery and the support bundle --------------------------------------
export const setSafeMode = (level) => send({ cmd: 'setSafeMode', level });
export const clearSafeModeSuspect = (modulePath) => send({ cmd: 'clearSafeModeSuspect', modulePath });
export const clearAllSafeModeSuspects = () => send({ cmd: 'clearAllSafeModeSuspects' });
export const acknowledgeRecovery = () => send({ cmd: 'acknowledgeRecovery' });
export const restoreLastKnownGood = () => send({ cmd: 'restoreLastKnownGood' });
export const setAutomaticFailover = (fields) => send({ cmd: 'setAutomaticFailover', ...fields });
export const retryFailedProcessor = (targetId) => send({ cmd: 'retryFailedProcessor', targetId });
export const dismissFailoverEvent = (targetId) => send({ cmd: 'dismissFailoverEvent', targetId });
export const installLicence = (text) => send({ cmd: 'installLicence', text });
export const removeLicence = () => send({ cmd: 'removeLicence' });
export const activateLicenceHere = () => send({ cmd: 'activateLicenceHere' });
export const deactivateLicenceHere = () => send({ cmd: 'deactivateLicenceHere' });

export const checkWindowsReadiness = () => send({ cmd: 'checkWindowsReadiness' });
export const previewSupportBundle = (options = {}) =>
  send({ cmd: 'previewSupportBundle', ...options });
export const exportSupportBundle = (options = {}) =>
  send({ cmd: 'exportSupportBundle', ...options });

/** The on-screen keyboard. One command both ways: on=true is note-on with the velocity the
 *  key position gave, on=false is the release. Goes through the same native path as hardware
 *  MIDI, so the browser preview can only acknowledge it. */
export const hostNote = (note, velocity, on, channel = 1) =>
  send({ cmd: 'hostNote', note, velocity, on, channel });

export const requestHostProject = () => send({ cmd: 'getHostProject' });
export const setHostProject = (fields) => send({ cmd: 'setHostProject', ...fields });
// The host asks where to build it, and says how it went in instrumentHostBuildProgress lines;
// whether one is running is state.creator.busy, so a build refused before it starts leaves
// nothing waiting.
export const buildHostProduct = () => {
  hostBuild.set(emptyHostBuild());
  send({ cmd: 'buildHostProduct' });
};
export const installCreatorLicence = (text) => send({ cmd: 'installCreatorLicence', text: String(text ?? '') });
export const removeCreatorLicence = () => send({ cmd: 'removeCreatorLicence' });

// Populate after the normalizers and their supporting tables have initialized.
hostState.set(emptyHostState());
