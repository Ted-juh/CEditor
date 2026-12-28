// forgerHost.js — what the component design surface and the Animation tab ask of the program they
// are in (Modus Operandi plan, step 11; the hub's FORGER.md).
//
// The same surface runs in two programs. In CONspire it edits the custom component selected on a
// panel, or one open in a tab of its own, and the panel's selection and undo decide what it edits.
// In Forger (src/Forger/) it edits the one component Forger has open, and nothing else exists.
// Neither the surface nor the Animation tab knows which: each asks its host, given to it as a
// Svelte context by the program's root, for
//
//   currentControl          a store of the control being designed (null when there is none)
//   animationFollowsControl true when the Animation tab always targets that control (Forger); false
//                           when it stays on the control it was armed with (CONspire)
//   applyControlPatch, updateControlProperty, removeControlNode
//                           the edits, by control id and section path
//   beginUndoGroup / commitUndoGroup
//                           several edits as one undo step
//   library                 the component library store (stores/customComponentLibrary.js)
//   files.exportComponent   the way out to the library and to a file
//
// Without a host given (CONspire, and every test that mounts a view on its own), the CONspire host
// is used, built from the editor's own stores as before.

import { getContext, setContext } from 'svelte';
import { derived } from 'svelte/store';
import { activeEditorTab } from './stores/panels.js';
import { applyControlPatch, removeControlNode, selectedControl, updateControlProperty } from './stores/controls.js';
import { activeComponentControl } from './stores/componentWorkspace.js';
import { beginHistoryTransaction, commitHistoryTransaction } from './stores/history.js';
import { customComponentLibrary } from './stores/customComponentLibrary.js';
import { openComponentExport } from './stores/componentExport.js';

const HOST_KEY = Symbol.for('ce.forgerHost');

/** The edits and the undo groups every host shares: the stores route them to the open document. */
function sharedOperations() {
  return {
    applyControlPatch,
    updateControlProperty,
    removeControlNode,
    beginUndoGroup: beginHistoryTransaction,
    commitUndoGroup: commitHistoryTransaction,
    library: customComponentLibrary,
  };
}

/** CONspire's host: a component tab's control, else the panel selection, as EditorCanvas chose. */
export function createConspireForgerHost() {
  return {
    program: 'conspire',
    ...sharedOperations(),
    currentControl: derived(
      [activeEditorTab, activeComponentControl, selectedControl],
      ([$tab, $component, $selected]) => ($tab?.type === 'component' ? $component : $selected) ?? null,
    ),
    animationFollowsControl: false,
    files: { exportComponent: openComponentExport },
  };
}

/**
 * Forger's host: its one document's control, and its own file actions
 * (`files.exportComponent` and any others the program offers).
 */
export function createForgerHost({ files = {} } = {}) {
  return {
    program: 'forger',
    ...sharedOperations(),
    currentControl: activeComponentControl,
    animationFollowsControl: true,
    files: { exportComponent: () => {}, ...files },
  };
}

let conspireHost = null;

/** At the root of a program, while it is being created: the host every view below it uses. */
export function provideForgerHost(host) {
  setContext(HOST_KEY, host);
  return host;
}

/** In a view, while it is being created: its program's host, or CONspire's when none was given. */
export function useForgerHost() {
  let host = null;
  try {
    host = getContext(HOST_KEY) ?? null;
  } catch {
    host = null; // outside a component (a plain module, a test): CONspire's
  }
  return host ?? (conspireHost ??= createConspireForgerHost());
}
