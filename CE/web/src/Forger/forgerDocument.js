// forgerDocument.js — Forger's one open component: the document, where it lives, and its files.
//
// Forger keeps one component open at a time (Michael, on the hub's FORGER.md). It is a document of
// the editor's component workspace (CE_Application/stores/componentWorkspace.js), so every edit the
// shared surface makes lands on it, the editor's undo history keeps it, and its modified flag is the
// unsaved flag. Opening or making another replaces it. What is kept here besides is where it was
// read from or saved to, and the name and version it is saved under.
//
// Files are the component package the library uses (`<name>-<version>.mo-component.json`,
// utils/customComponentPackage.js), so a component saved here opens in CONspire as one exported there.

import { derived, get, writable } from 'svelte/store';
import {
  activeComponentControl,
  activeComponentDocumentId,
  componentDocuments,
  createComponentDocument,
  markComponentDocumentSaved,
} from '../CE_Application/stores/componentWorkspace.js';
import { activeEditorTab } from '../CE_Application/stores/panels.js';
import { clearHistory, markContextSaved } from '../CE_Application/stores/history.js';
import {
  createCustomComponentExportEnvelope,
  instantiateCustomComponentPackageControl,
} from '../CE_Application/utils/customComponentPackage.js';
import { componentExportFileName, componentExportVersion } from '../CE_Application/utils/componentExport.js';
import { refreshSettingDefaultsPatch } from '../CE_Application/utils/componentSettings.js';
import { relinkCustomComponentPatch } from '../CE_Application/utils/customComponentSourceLink.js';
import { applyPatchObject } from '../CE_Application/stores/controlTreeUtils.js';
import { applyControlPatch } from '../CE_Application/stores/controls.js';
import { customComponentLibrary } from '../CE_Application/stores/customComponentLibrary.js';
import { packagesInText } from '../CE_Application/stores/componentLibraryFolder.js';
import { deepClone } from '../CE_Application/utils/deepClone.js';

/** Where the open component lives: `filePath` ('' until saved), and the version it is saved as. */
export const forgerFile = writable({ filePath: '', version: '1.0.0' });

/** The open document: `{ id, name, modified, control }`, or null before the first one. */
export const forgerDocument = derived(
  [componentDocuments, activeComponentDocumentId],
  ([$documents, $id]) => $documents.find((document) => document.id === $id) ?? null,
);

/** True while the open component has changes not saved to its file (or to the library). */
export const forgerModified = derived(forgerDocument, ($document) => $document?.modified === true);

export const forgerControl = activeComponentControl;

function controlName(control) {
  return String(control?._children?.Core?.name ?? '').trim() || 'Custom Component';
}

/** Puts `make()`'s document in place of the open one, with a history of its own, clean. */
function replaceDocument(make) {
  const previous = get(componentDocuments);
  componentDocuments.set([]);
  for (const document of previous) clearHistory({ kind: 'component', id: document.id });
  const document = make();
  if (!document) {
    componentDocuments.set(previous);
    if (previous.length) activeComponentDocumentId.set(previous.at(-1).id);
    return null;
  }
  activeEditorTab.set({ type: 'component', id: document.id });
  markComponentDocumentSaved(document.control?._children?.Core?.id);
  markContextSaved({ kind: 'component', id: document.id });
  return document;
}

/** File › New: a component from one of the starters (utils/customComponentFactory.js). */
export function newComponent(starterId = 'starter.blankCanvas') {
  const document = replaceDocument(() => createComponentDocument({ starterId, name: '' }));
  if (document) {
    // A starter names itself (its patch sets Core.name); the document follows it.
    const name = controlName(document.control);
    componentDocuments.update((list) => list.map((entry) => (entry.id === document.id ? { ...entry, name } : entry)));
    forgerFile.set({ filePath: '', version: '1.0.0' });
  }
  return document;
}

/**
 * Opens a component file's text (`filePath` where it was read from, if anywhere). A library file
 * holding several opens its first. Returns `{ ok, document, error }`.
 */
export function openComponentText(text, filePath = '') {
  const [envelope] = packagesInText(text);
  if (!envelope) return { ok: false, document: null, error: 'It holds no component.' };
  const control = instantiateCustomComponentPackageControl(envelope, {
    id: `ctrl_component_${Date.now().toString(36)}_${Math.random().toString(36).slice(2, 7)}`,
    name: envelope.metadata?.name,
  });
  if (!control) return { ok: false, document: null, error: 'Its component could not be read.' };
  const document = replaceDocument(() => createComponentDocument({ name: controlName(control), control }));
  if (!document) return { ok: false, document: null, error: 'Its component could not be opened.' };
  forgerFile.set({ filePath, version: String(envelope.metadata?.version || '1.0.0') });
  return { ok: true, document, error: '' };
}

/**
 * The open component as a package, as it is to be saved: every setting's default taken from how
 * the component looks now (as CONspire's Export does), named and versioned.
 */
export function componentPackage({ name, version } = {}) {
  const control = get(activeComponentControl);
  if (!control) return null;
  const exported = deepClone(control);
  applyPatchObject(exported, refreshSettingDefaultsPatch(control));
  const metadata = {
    name: String(name ?? '').trim() || controlName(control),
    version: String(version ?? '').trim() || get(forgerFile).version || '1.0.0',
  };
  exported._children.Core.name = metadata.name;
  return { control: exported, metadata, envelope: createCustomComponentExportEnvelope(exported, metadata) };
}

/** The file name a component is saved under: `<name>-<version>.mo-component.json`. */
export function componentFileName(metadata) {
  return componentExportFileName(metadata?.name, metadata?.version);
}

/** The package's text, as written to a file. */
export function componentFileText(envelope) {
  return `${JSON.stringify(envelope, null, 2)}\n`;
}

/** After a save to `filePath`: the document is clean, and Save writes there from now on. */
export function markSavedTo(filePath, version) {
  const id = get(activeComponentControl)?._children?.Core?.id;
  if (id) markComponentDocumentSaved(id);
  const documentId = get(activeComponentDocumentId);
  if (documentId != null) markContextSaved({ kind: 'component', id: documentId });
  forgerFile.update((file) => ({ filePath: filePath || file.filePath, version: version || file.version }));
}

/**
 * Save to library: the component into this program's library, at a version the library does not
 * hold yet under its name, and linked to it (so CONspire's copies of it can be told there is an
 * update). Existing panels are not changed: their copies update only when the person asks there.
 * Returns `{ ok, entry, envelope, fileName, bumped }`; the caller writes `envelope` into the library
 * folder as `fileName`.
 */
export function saveToLibrary({ name, version } = {}) {
  const control = get(activeComponentControl);
  if (!control) return { ok: false, error: 'There is no component open.' };
  const wanted = String(name ?? '').trim() || controlName(control);
  const entries = get(customComponentLibrary) ?? [];
  let chosen = String(version ?? '').trim() || get(forgerFile).version || '1.0.0';
  const taken = entries.some((entry) => String(entry?.name ?? '').trim().toLowerCase() === wanted.toLowerCase()
    && String(entry?.version ?? '') === chosen);
  const bumped = taken ? componentExportVersion(control, entries, wanted).version : '';
  if (bumped) chosen = bumped;

  const pkg = componentPackage({ name: wanted, version: chosen });
  const entry = customComponentLibrary.saveControl(pkg.control, pkg.metadata);
  if (!entry) return { ok: false, error: 'The library did not take it.' };
  const id = control._children.Core.id;
  applyControlPatch(id, { ...relinkCustomComponentPatch(pkg.control, entry), 'Core.name': wanted });
  // Its work is kept in the library now; a component with a file of its own still has that to save.
  if (!get(forgerFile).filePath) markSavedTo('', chosen);
  else forgerFile.update((file) => ({ ...file, version: chosen }));
  return { ok: true, entry, envelope: entry.envelope, fileName: componentFileName(pkg.metadata), bumped };
}
