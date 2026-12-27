// recordReads.mjs — loaded into every browser check's process by runAll.mjs (NODE_OPTIONS --import),
// to write down what the check read: the files and folders it opened through `node:fs`, the modules
// it loaded, and the files it wrote (which are its output, not its input). checkDeps.mjs turns that
// into the list of things whose change can change the check's answer. Without CONSPIRE_CHECK_RECORD
// in the environment it does nothing.
//
// A check reads what it tests from three places, and this catches two of them: the panels and
// fixtures it opens from disk, and the built pages a check of dist-scenery serves to its browser
// (its own little HTTP server reads them with readFile). The third, the editor's modules from a dev
// server, is the server's to record: sharedDevServer.mjs does it for the server runAll.mjs shares,
// and a check that starts a server of its own reads the sources here, through Vite.
//
// It patches `fs` and then syncs the ESM view of the builtins, so that `import { readFile } from
// 'node:fs/promises'`, which a check evaluates after this, gets the patched function too. The lines
// are kept in memory and written once, as the process exits; a check that is killed has failed and
// is run again whatever it read.
import fs from 'node:fs';
import { register, syncBuiltinESMExports } from 'node:module';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const OUT = process.env.CONSPIRE_CHECK_RECORD;

if (OUT) {
  // The original, kept before the patching, or the record would record itself.
  const appendFileSync = fs.appendFileSync;
  const lines = new Set();
  const asPath = (target) => {
    if (typeof target === 'number') return null; // a descriptor: its open was recorded
    if (target instanceof URL) return target.protocol === 'file:' ? fileURLToPath(target) : null;
    if (Buffer.isBuffer(target)) return path.resolve(target.toString());
    if (typeof target === 'string') return target.startsWith('file:') ? fileURLToPath(target) : path.resolve(target);
    return null;
  };
  const note = (kind, target) => {
    try {
      const file = asPath(target);
      if (file) lines.add(`${kind} ${file}`);
    } catch { /* not a path we can name */ }
  };
  const wrap = (owner, name, kind) => {
    const original = owner[name];
    if (typeof original !== 'function') return;
    owner[name] = function recorded(target, ...rest) {
      note(kind, target);
      return original.call(this, target, ...rest);
    };
  };
  for (const name of ['readFileSync', 'readFile', 'createReadStream']) wrap(fs, name, 'r');
  // A folder listed by a dev server's file watcher is not an input: the watcher walks the whole web
  // folder (dist-scenery, test, the docs) to see what changes, and a check is not the answer to it.
  // Vite bundles chokidar, which lists through readdirp's _exploreDir. Every other listing counts.
  const wrapListing = (owner, name) => {
    const original = owner[name];
    if (typeof original !== 'function') return;
    owner[name] = function recorded(target, ...rest) {
      if (!/\b_exploreDir\b|ReaddirpStream/.test(new Error().stack ?? '')) note('d', target);
      return original.call(this, target, ...rest);
    };
  };
  for (const name of ['readdirSync', 'readdir', 'opendirSync', 'opendir']) wrapListing(fs, name);
  for (const name of ['writeFileSync', 'writeFile', 'appendFileSync', 'appendFile', 'createWriteStream']) wrap(fs, name, 'w');
  // An open is a read or a write by its flags ('r' when none are given).
  const wrapOpen = (owner, name) => {
    const original = owner[name];
    if (typeof original !== 'function') return;
    owner[name] = function recorded(target, flags, ...rest) {
      note(typeof flags === 'string' && /[wa+]/.test(flags) ? 'w' : 'r', target);
      return original.call(this, target, flags, ...rest);
    };
  };
  wrapOpen(fs, 'openSync');
  wrapOpen(fs, 'open');
  wrapOpen(fs.promises, 'open');
  wrap(fs.promises, 'readFile', 'r');
  wrapListing(fs.promises, 'readdir');
  wrapListing(fs.promises, 'opendir');
  wrap(fs.promises, 'writeFile', 'w');
  wrap(fs.promises, 'appendFile', 'w');
  syncBuiltinESMExports();

  // The modules it loads, which the loader reads without going through the patched `fs`: the check
  // itself and the helpers it imports. Recorded in the loader's own thread, straight to the file.
  register('./recordReadsHooks.mjs', import.meta.url, { data: { out: OUT } });

  const writeOut = () => {
    const text = [...lines].join('\n');
    if (!text) return;
    try { appendFileSync(OUT, `${text}\n`); } catch { /* nowhere to say it */ }
    lines.clear();
  };
  process.on('exit', writeOut);
}
