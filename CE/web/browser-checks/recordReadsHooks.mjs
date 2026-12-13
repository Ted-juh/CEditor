// recordReadsHooks.mjs — the module loader's half of recordReads.mjs: every file a browser check's
// process loads as a module (the check, behaviourKit.mjs, whatever else it imports), written to the
// check's record as it loads. It runs in the loader's own thread, where the patched `fs` is not.
import { appendFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';

let out = '';

export function initialize(data) {
  out = data?.out ?? '';
}

export async function load(url, context, nextLoad) {
  if (out && url.startsWith('file:')) {
    try { appendFileSync(out, `r ${fileURLToPath(url)}\n`); } catch { /* nowhere to say it */ }
  }
  return nextLoad(url, context);
}
