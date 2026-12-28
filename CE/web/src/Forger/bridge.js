// bridge.js — Forger's page and its program (CE/forger/src/Main.cpp), over window.__conspire__.
//
// Each request is an event to the program, and its answer an event back:
//   openComponent {}                              -> componentOpened { ok, cancelled, filePath, text }
//   saveComponent { filePath, text }              -> componentSaved { ok, filePath }
//   saveComponentAs { suggestedName, text }       -> componentSaved { ok, cancelled, filePath }
//   saveComponentToLibrary { fileName, text }     -> componentLibrarySaved { ok, filePath }
//   askDiscard { name }                           -> discardAnswer { discard }
//   setTitle { title }
// and the window's close button comes in as closeRequested, answered by closeAck at once and
// closeNow once the person agrees. In a plain browser there is no program: files are downloaded
// and picked by the browser, and the questions are the browser's own.

import { hostBackend, isHostAvailable } from '../shared/hostBridge.js';

export { isHostAvailable };

/** Sends `name` and resolves with the payload of the next `answer` event. */
function request(name, payload, answer) {
  const backend = hostBackend();
  return new Promise((resolve) => {
    const token = backend.addEventListener(answer, (result) => {
      backend.removeEventListener(token);
      resolve(result ?? {});
    });
    backend.emitEvent(name, payload);
  });
}

function download(text, fileName) {
  const url = URL.createObjectURL(new Blob([text], { type: 'application/json' }));
  const link = document.createElement('a');
  link.href = url;
  link.download = fileName;
  document.body.appendChild(link);
  link.click();
  link.remove();
  setTimeout(() => URL.revokeObjectURL(url), 10000);
}

function pickFileInBrowser() {
  return new Promise((resolve) => {
    const input = document.createElement('input');
    input.type = 'file';
    input.accept = '.json,application/json';
    input.onchange = async () => {
      const file = input.files?.[0];
      resolve(file ? { ok: true, filePath: '', text: await file.text() } : { ok: false, cancelled: true });
    };
    input.click();
  });
}

export function openComponentFile() {
  return isHostAvailable() ? request('openComponent', {}, 'componentOpened') : pickFileInBrowser();
}

export function saveComponentFile(filePath, text) {
  return request('saveComponent', { filePath, text }, 'componentSaved');
}

export function saveComponentFileAs(suggestedName, text) {
  if (!isHostAvailable()) {
    download(text, suggestedName);
    return Promise.resolve({ ok: true, filePath: '', downloaded: true });
  }
  return request('saveComponentAs', { suggestedName, text }, 'componentSaved');
}

/** Into the library folder CONspire reads (CE/conspire/src/ComponentLibrary.h). */
export function saveComponentToLibraryFolder(fileName, text) {
  if (!isHostAvailable()) return Promise.resolve({ ok: false, filePath: '' });
  return request('saveComponentToLibrary', { fileName, text }, 'componentLibrarySaved');
}

/** "Discard the changes to `name`?", in the system's own dialog. Resolves true to discard. */
export async function askDiscard(name) {
  const question = `${name || 'This component'} has unsaved changes. Discard them?`;
  if (!isHostAvailable()) return typeof window.confirm === 'function' ? window.confirm(question) : true;
  const answer = await request('askDiscard', { name: name || 'This component' }, 'discardAnswer');
  return answer.discard === true;
}

export function setWindowTitle(title) {
  if (typeof document !== 'undefined') document.title = title;
  if (isHostAvailable()) hostBackend().emitEvent('setTitle', { title });
}

/** The window's close button: `decide()` resolves true to close. Returns the unsubscribe. */
export function onCloseRequested(decide) {
  if (!isHostAvailable()) return () => {};
  const backend = hostBackend();
  const token = backend.addEventListener('closeRequested', async () => {
    backend.emitEvent('closeAck', {});
    if (await decide()) backend.emitEvent('closeNow', {});
  });
  return () => backend.removeEventListener(token);
}
