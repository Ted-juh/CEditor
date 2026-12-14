import { writable } from 'svelte/store';
import { normalizeInterfaceZoom } from '../utils/pageZoomGuard.js';
import { setPanelMotionAlways } from '../utils/motionPreference.js';

export const DEFAULT_GENERAL_SETTINGS = {
  reopenLastSession: true,
  autosaveEnabled: true,
  autosaveIntervalSeconds: 20,
  restoreUnsavedWork: true,
  defaultSnapToGrid: true,
  defaultGridSize: 10,
  showRulers: true,
  showGuides: true,
  showDistances: true,
  showPreviewSelectionRing: true,
  // Off: a panel's motion follows the system, as an exported plug-in's does. On, it plays in the
  // editor whatever the system asks: Windows asks for stillness whenever Animation effects is off,
  // which people switch off for Windows' own sake (utils/motionPreference.js).
  playPanelMotionAlways: false,
  // ON. It shipped off while the fold was new and its correctness rested on an argument rather than
  // on tests: a scripted panel folded nothing at all, and the editor's hover-hoisting had never been
  // driven by anything but a person. Both of those are now pinned — sceneryScripts.test.js for the
  // script case, sceneryFold.test.js for "the folded panel paints what the unfolded one paints", and
  // a browser check that bakes a real ground in a real Chromium.
  //
  // What it buys, measured on the panels in this repo: the AN1x renders 492 items instead of 783,
  // the GAIA 237 instead of 413. Preview has always folded, so leaving this off also meant the
  // editor and the preview were doing different work on the same panel.
  foldSceneryInEditor: true,
  backgroundPreviewPreparation: true,
  previewPreparationDelayMs: 800,
  insertOffset: 20,
  duplicateOffset: 20,
  keyboardNudgeSmall: 1,
  keyboardNudgeLarge: 10,
  // OFF: File in Package & Library puts the file in the import box, to read before Import. ON imports
  // it as soon as it is chosen; the owner pressed File, saw the packages listed, and took them for
  // imported.
  importComponentFileAtOnce: false,
  // The size of the whole interface, in percent (utils/pageZoomGuard.js INTERFACE_ZOOM_CHOICES).
  // It was the browser engine's Ctrl+wheel zoom, which took any Ctrl+wheel the canvas did not;
  // that is off, and this is where the size is set. The canvas's own zoom is on top of it.
  interfaceZoom: 100,
  // Visual language assigned to newly created panels. Kept as an id so a built-in can be
  // selected without copying its full definition into the application settings file. The designed
  // Graphite (models/controlSets.js NEW_PANEL_CONTROL_SET_ID; written out so this module stays free
  // of the sets).
  defaultControlSetId: 'graphite-studio',
  // Whether the user picked the default in Settings. Every settings file written before the
  // designed Graphite holds 'graphite', the old default, whether or not anybody chose it; one that
  // was not chosen moves to the new default (appSettingsSchema normalizeGeneralSettings), and a
  // pick made in Settings, Graphite Classic included, is kept from then on.
  defaultControlSetChosen: false,
  // OFF, and this one is a default rather than a preference in the usual sense. Checking for
  // updates sends this machine's IP address to GitHub — unremarkable, and still not something a
  // program should do on its own the first time somebody starts it. Help → Check for Updates works
  // whatever this says, because choosing it IS the consent. See utils/updateCheck.js.
  checkForUpdatesOnStartup: false,

  // --- Export defaults (export plan E5) -----------------------------------------------------
  // A global default each panel inherits and may override in its own Export tab. Empty strings
  // rather than invented values: a plausible-looking vendor name baked into somebody's plugin is
  // worse than a blank field they have to fill, because they never notice the first one.
  //
  // `exportManufacturerCode` is FOUR CHARACTERS because that is what VST/AU take, and the export
  // identity derives from the GUID rather than from this — so a wrong code is cosmetic, not a
  // collision. It is still validated on the way in, because a three-character code silently
  // padded is a plugin that identifies as something else.
  exportVendor: '',
  exportManufacturerCode: '',
  exportOutputDir: '',
  exportDefaultFormat: 'vst3',      // vst3 | standalone | both
  exportBackend: 'auto',            // auto | fast | recompile
};

/** What a manufacturer code may be: exactly four printable ASCII characters, first one upper. */
export function normalizeManufacturerCode(value) {
  const text = String(value ?? '').replace(/[^\x20-\x7E]/g, '').slice(0, 4);
  if (text.length === 0) return '';
  // Padded rather than refused — a partially typed code is the normal state of a text field — but
  // never silently: the editor shows the padded form back, so what is stored is what is seen.
  return (text[0].toUpperCase() + text.slice(1)).padEnd(4, ' ');
}

export const reopenLastSession = writable(DEFAULT_GENERAL_SETTINGS.reopenLastSession);
export const autosaveEnabled = writable(DEFAULT_GENERAL_SETTINGS.autosaveEnabled);
export const autosaveIntervalSeconds = writable(DEFAULT_GENERAL_SETTINGS.autosaveIntervalSeconds);
export const restoreUnsavedWork = writable(DEFAULT_GENERAL_SETTINGS.restoreUnsavedWork);
export const defaultSnapToGrid = writable(DEFAULT_GENERAL_SETTINGS.defaultSnapToGrid);
export const defaultGridSize = writable(DEFAULT_GENERAL_SETTINGS.defaultGridSize);
export const showRulers = writable(DEFAULT_GENERAL_SETTINGS.showRulers);
export const showGuides = writable(DEFAULT_GENERAL_SETTINGS.showGuides);
export const showDistances = writable(DEFAULT_GENERAL_SETTINGS.showDistances);
export const showPreviewSelectionRing = writable(DEFAULT_GENERAL_SETTINGS.showPreviewSelectionRing);
export const playPanelMotionAlways = writable(DEFAULT_GENERAL_SETTINGS.playPanelMotionAlways);
// The renderers do not read this store: they ask utils/motionPreference.js, which is told here, on
// every write, whoever makes it (the settings page, a restored session, an undo).
playPanelMotionAlways.subscribe((value) => setPanelMotionAlways(value === true));
// Off by default. Folding scenery in the EDIT surface means a control you can see is not a control
// that exists, and selection, hover and drag all have to reach it by geometry instead. Preview
// folds unconditionally because nothing there can select anything; this is the half that has to
// earn its place on real panels first.
export const foldSceneryInEditor = writable(DEFAULT_GENERAL_SETTINGS.foldSceneryInEditor);
export const backgroundPreviewPreparation = writable(DEFAULT_GENERAL_SETTINGS.backgroundPreviewPreparation);
export const previewPreparationDelayMs = writable(DEFAULT_GENERAL_SETTINGS.previewPreparationDelayMs);
export const insertOffset = writable(DEFAULT_GENERAL_SETTINGS.insertOffset);
export const duplicateOffset = writable(DEFAULT_GENERAL_SETTINGS.duplicateOffset);
export const keyboardNudgeSmall = writable(DEFAULT_GENERAL_SETTINGS.keyboardNudgeSmall);
export const keyboardNudgeLarge = writable(DEFAULT_GENERAL_SETTINGS.keyboardNudgeLarge);
export const importComponentFileAtOnce = writable(DEFAULT_GENERAL_SETTINGS.importComponentFileAtOnce);
export const interfaceZoom = writable(DEFAULT_GENERAL_SETTINGS.interfaceZoom);
export const defaultControlSetId = writable(DEFAULT_GENERAL_SETTINGS.defaultControlSetId);
export const exportVendor = writable(DEFAULT_GENERAL_SETTINGS.exportVendor);
export const exportManufacturerCode = writable(DEFAULT_GENERAL_SETTINGS.exportManufacturerCode);
export const exportOutputDir = writable(DEFAULT_GENERAL_SETTINGS.exportOutputDir);
export const exportDefaultFormat = writable(DEFAULT_GENERAL_SETTINGS.exportDefaultFormat);
export const exportBackend = writable(DEFAULT_GENERAL_SETTINGS.exportBackend);

export function applyGeneralSettingsToRuntime(settings) {
  reopenLastSession.set(settings.reopenLastSession);
  autosaveEnabled.set(settings.autosaveEnabled);
  autosaveIntervalSeconds.set(settings.autosaveIntervalSeconds);
  restoreUnsavedWork.set(settings.restoreUnsavedWork);
  defaultSnapToGrid.set(settings.defaultSnapToGrid);
  defaultGridSize.set(settings.defaultGridSize);
  showRulers.set(settings.showRulers);
  showGuides.set(settings.showGuides);
  showDistances.set(settings.showDistances);
  showPreviewSelectionRing.set(settings.showPreviewSelectionRing);
  playPanelMotionAlways.set(settings.playPanelMotionAlways === true);
  foldSceneryInEditor.set(settings.foldSceneryInEditor);
  backgroundPreviewPreparation.set(settings.backgroundPreviewPreparation !== false);
  previewPreparationDelayMs.set(settings.previewPreparationDelayMs ?? 800);
  insertOffset.set(settings.insertOffset);
  duplicateOffset.set(settings.duplicateOffset);
  keyboardNudgeSmall.set(settings.keyboardNudgeSmall);
  keyboardNudgeLarge.set(settings.keyboardNudgeLarge);
  importComponentFileAtOnce.set(settings.importComponentFileAtOnce === true);
  interfaceZoom.set(normalizeInterfaceZoom(settings.interfaceZoom));
  defaultControlSetId.set(settings.defaultControlSetId ?? DEFAULT_GENERAL_SETTINGS.defaultControlSetId);
  exportVendor.set(settings.exportVendor ?? '');
  exportManufacturerCode.set(normalizeManufacturerCode(settings.exportManufacturerCode));
  exportOutputDir.set(settings.exportOutputDir ?? '');
  exportDefaultFormat.set(settings.exportDefaultFormat ?? 'vst3');
  exportBackend.set(settings.exportBackend ?? 'auto');
}
