// componentLibraryFolder.js — the component library on disk, shared by CONspire and Forger.
//
// The page's own library lives in its web view's database (customComponentLibrary.js), and each
// program has a web view of its own. So a component Forger saves to the library is also written as a
// file into the library folder (CE/conspire/src/ComponentLibrary.h), and each program reads that
// folder at start and adds every package its library does not hold yet. Adding one changes no panel:
// a copy on a panel is updated only when the person asks (the Component tab's Update).

import { get } from 'svelte/store';
import { hostBackend, isHostAvailable } from '../../shared/hostBridge.js';
import { customComponentLibrary } from './customComponentLibrary.js';
import {
  customComponentPackageId,
  normalizeCustomComponentEnvelope,
  normalizeCustomComponentLibraryEnvelope,
} from '../utils/customComponentPackage.js';

/** The packages in a component file's text: one, or each of a library file. */
export function packagesInText(text) {
  let parsed;
  try {
    parsed = JSON.parse(String(text ?? ''));
  } catch {
    return [];
  }
  const library = normalizeCustomComponentLibraryEnvelope(parsed);
  if (library?.packages?.length) return library.packages;
  const one = normalizeCustomComponentEnvelope(parsed);
  return one ? [one] : [];
}

/**
 * The packages of a `componentLibrary` answer ({ packages: [{ fileName, text }] }) that `held`
 * (the library's entries) does not have, by package id (name and version).
 */
export function newPackagesFromFolder(answer, held = []) {
  const ids = new Set((held ?? []).map((entry) => entry.id));
  const fresh = [];
  for (const file of answer?.packages ?? []) {
    for (const envelope of packagesInText(file?.text)) {
      const id = customComponentPackageId(envelope);
      if (ids.has(id)) continue;
      ids.add(id);
      fresh.push(envelope);
    }
  }
  return fresh;
}

/**
 * Ask the program for the library folder and add what is new to the library. Resolves to
 * `{ added, folder }`; with no program (a plain browser, a test) to `{ added: 0, folder: '' }`.
 */
export function loadComponentLibraryFolder() {
  if (!isHostAvailable()) return Promise.resolve({ added: 0, folder: '' });
  const backend = hostBackend();
  return new Promise((resolve) => {
    const token = backend.addEventListener('componentLibrary', async (answer) => {
      backend.removeEventListener(token);
      await customComponentLibrary.ready?.();
      const fresh = newPackagesFromFolder(answer, get(customComponentLibrary));
      const { imported } = fresh.length ? customComponentLibrary.importEnvelopes(fresh) : { imported: [] };
      resolve({ added: imported.length, folder: String(answer?.folder ?? '') });
    });
    backend.emitEvent('listComponentLibrary', {});
  });
}
