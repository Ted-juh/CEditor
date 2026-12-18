// manualOcr.js — the recogniser the Designer's "From the manual" screen reads pictures of pages with
// (manualScan.js says what is done with what it reads). Tesseract, compiled to WebAssembly, through
// tesseract.js, with its English model: Apache-2.0, chosen in docs/design/open-source-landscape.md.
//
// Everything it needs is carried with the editor and nothing is fetched from elsewhere. tesseract.js
// otherwise loads its worker, its engine and its language from a CDN, so each is named here: the
// worker and the engine as files of the build, and the English model (the "best_int" one, LSTM only,
// 2.9 MB) as a file the worker fetches by a name it builds itself, `<langPath>/eng.traineddata.gz`,
// which is why vite.config.js keeps that one file's name. The language cannot be handed over as bytes
// instead: tesseract.js 7 initialises the engine with the bytes where the language's name belongs.
//
// All of it loads the first time a page is read, in a worker of its own: not with the editor, not
// with the Designer, and not in the player or the plug-ins, which never import this file.

import Tesseract from 'tesseract.js/dist/tesseract.esm.min.js';
import workerUrl from 'tesseract.js/dist/worker.min.js?url';
// The SIMD build: WebView2 and WebKitGTK both run WebAssembly SIMD, and it reads a page in about
// half the time of the plain one.
import coreUrl from 'tesseract.js-core/tesseract-core-simd-lstm.wasm.js?url';
import langUrl from '@tesseract.js-data/eng/4.0.0_best_int/eng.traineddata.gz?url';
import { tesseractEngine } from './manualScan.js';

const absolute = (url) => new URL(url, globalThis.location?.href).href;

/**
 * A recogniser, started: `{ engine, stop }`. `engine` is manualScan.js's; `stop()` ends the worker.
 * `onProgress(status, fraction)` hears it load and read.
 */
export async function startRecogniser({ onProgress = null } = {}) {
  const lang = absolute(langUrl);
  const worker = await Tesseract.createWorker('eng', Tesseract.OEM.LSTM_ONLY, {
    workerPath: absolute(workerUrl),
    corePath: absolute(coreUrl),
    langPath: lang.slice(0, lang.lastIndexOf('/')),
    // A worker started from its own file, not from a blob that imports it: the editor's pages may
    // not start workers from blobs, and a file of the build needs no such detour.
    workerBlobURL: false,
    // It is a file beside the editor: nothing to keep a copy of.
    cacheMethod: 'none',
    gzip: true,
    // Given or not given at all: tesseract.js calls whatever `logger` holds, undefined included.
    ...(onProgress ? { logger: (m) => onProgress(m.status, m.progress) } : {}),
  });
  return { engine: tesseractEngine(worker, Tesseract.PSM), stop: () => worker.terminate() };
}
