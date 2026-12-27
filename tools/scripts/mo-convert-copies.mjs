// One-time owner tool. Keep the old input spellings here and in the fixtures during step 5.
// node tools/scripts/mo-convert-copies.mjs <source-folder> <new-destination-folder>
// Use an existing parent and a fresh destination outside the source. Install CE/web
// dependencies first (npm ci there) for ZIP packages. Run on your own files only.
// Each JSON line reports one copy or excluded directory. Review unrecognised entries before using it.
// On error, leave the incomplete output aside and retry with a new destination.
import { createHash } from 'node:crypto';
import os from 'node:os';
import fs from 'node:fs';
import path from 'node:path';
import { createRequire } from 'node:module';
import { pathToFileURL } from 'node:url';

const webRequire = createRequire(new URL('../../CE/web/package.json', import.meta.url));
const suffixes = new Map([
  ['.cepanelpkg', '.conspirepkg'], ['.cepanel', '.conspire'],
  ['.ceditor-device.json', '.mo-device.json'], ['.ceditor-component.json', '.mo-component.json'],
  ['.ceditor-controlset.json', '.mo-controlset.json'], ['.ceanim', '.mo-anim'],
]);
const formats = new Map([
  ['ceditor-animation-preset', 'mo-animation-preset'], ['ceditor-preset-bank', 'mo-preset-bank'],
  ['ceditor-controlset', 'mo-controlset'], ['ceditor-component', 'mo-component'],
  ['ceditor-component-library', 'mo-component-library'], ['ceditor-panel', 'mo-panel'],
]);
const references = /^(?:file|filename|path|src|source|panel|profile|device|component|animation|controlset|asset|ref|paths|files|.*(?:File|FileName|Path|Files|Paths|Ref))$/;
const marker = /CEditor|ceditor|Tedjuh|Tdjh|\.cepanel|\.ceanim/;
const reserved = /^(?:con|prn|aux|nul|clock\$|conin\$|conout\$|(?:com|lpt)[1-9¹²³]) *(?:\.|$)/i;

export function rename(name) {
  for (const [from, to] of suffixes)
    if (name.endsWith(from)) return name.slice(0, -from.length) + to;
  return name;
}

function checkPart(part) {
  if (!part || reserved.test(part) || /[. ]$|[<>:"/\\|?*\x00-\x1f]/.test(part))
    throw new Error(`Reserved or invalid Windows name: ${part}`);
}

function claim(seen, name) {
  const key = name.normalize('NFC').toLowerCase();
  if (seen.has(key)) throw new Error(`Destination name collision: ${name}`);
  seen.add(key);
}

function count(table, label) {
  table[label] = (table[label] ?? 0) + 1;
}

function replacement(key, value, report) {
  let next = value;
  if (key === 'format' || key === 'kind' || key === 'type') next = formats.get(value) ?? value;
  else if (key === 'manufacturerCode' && value === 'Tdjh') next = 'MdOp';
  else if (key === 'vendor' && ['Tedjuh-inc', 'Tedjuh'].includes(value)) next = 'Modus Operandi';
  else if (['author', 'manufacturer'].includes(key) && value === 'CEditor') next = 'CONspire';
  else if (references.test(key) && !/[:][/][/]|[\r\n]/.test(value)) next = rename(value);
  if (next !== value) count(report.changes, `${key}: ${value} -> ${next}`);
  else if (marker.test(value)) count(report.unrecognised, `unchanged text in ${key}`);
  return next;
}

// Validate the full document, then edit only JSON string tokens. Preserve formatting,
// escaped scripts, embedded assets and numbers outside JS's safe integer range.
function jsonCopy(bytes, report, known) {
  let text, root;
  try {
    text = new TextDecoder('utf-8', { fatal: true, ignoreBOM: true }).decode(bytes);
    root = JSON.parse(text.replace(/^\uFEFF/, ''));
  } catch (error) {
    if (known) throw error;
    count(report.unrecognised, 'unreadable JSON copied unchanged');
    return bytes;
  }
  if (!known && !formats.has(root?.format) && !formats.has(root?.kind) && !formats.has(root?.type)) {
    count(report.unrecognised, 'unknown JSON copied unchanged');
    return bytes;
  }
  if (!root || typeof root !== 'object') throw new Error('Expected a saved JSON document');
  const colon = /\s*:/y;
  const stack = [];
  let key = '';
  const updated = text.replace(/"(?:[^"\\]|\\.)*"|[{}[\],]/g, (token, offset) => {
    if (token === '{' || token === '[') {
      stack.push({ key, array: token === '[', keys: new Set() });
      key = token === '[' ? key : '';
    } else if (token === '}' || token === ']') {
      key = stack.pop().key;
    } else if (token === ',') {
      key = stack.at(-1)?.array ? stack.at(-1).key : '';
    } else if (token.startsWith('"')) {
      colon.lastIndex = offset + token.length;
      const isKey = colon.test(text);
      if (!isKey && !marker.test(token) && !token.includes('\\')) return token;
      const value = JSON.parse(token);
      if (isKey) {
        key = value;
        const name = key === 'minCEditorVersion' ? 'minVersion' : key;
        const keys = stack.at(-1).keys;
        if (keys.has(name)) throw new Error(`Duplicate or conflicting JSON key: ${name}`);
        keys.add(name);
        if (name !== key) {
          count(report.changes, 'minCEditorVersion -> minVersion');
          return JSON.stringify(name);
        }
        if (marker.test(key)) count(report.unrecognised, `unchanged key ${key}`);
      } else {
        const next = replacement(key, value, report);
        if (next !== value) return JSON.stringify(next);
      }
    }
    return token;
  });
  return Buffer.from(updated);
}

function zipCopy(bytes, report) {
  const { unzipSync, zipSync } = webRequire('fflate');
  const output = Object.create(null);
  const seen = new Set();
  const entries = unzipSync(bytes, { filter({ name }) {
    for (const part of name.replace(/\/$/, '').split('/')) checkPart(part);
    if (name === '__proto__') throw new Error('Unsupported ZIP entry name');
    claim(seen, name.endsWith('/') ? name.slice(0, -1) : rename(name));
    return true;
  } });
  report.entries = [];
  for (const [name, data] of Object.entries(entries)) {
    if (name.endsWith('/')) output[name] = data;
    else {
      const result = convertFile(name, data, true);
      output[result.report.to] = result.data;
      report.entries.push(result.report);
    }
  }
  return zipSync(output);
}

function convertFile(name, bytes, insideZip = false) {
  const report = { from: name, to: rename(name), changes: {}, unrecognised: {} };
  let data = bytes;
  if (name.endsWith('.cepanelpkg') && bytes[0] === 80 && bytes[1] === 75) {
    if (insideZip) throw new Error('Nested ZIP package requires manual review');
    data = zipCopy(bytes, report);
  } else if (name !== report.to || name.endsWith('.json')) {
    data = jsonCopy(bytes, report, name !== report.to || (insideZip && path.posix.basename(name) === 'manifest.json'));
  } else count(report.unrecognised, 'unknown file copied unchanged');
  return { data, report };
}

// Only the application's own data root has disposable downloads and browser data.
export function excludedDirectories(source, { platform, env, home }) {
  const windows = platform === 'win32';
  const config = windows ? env.APPDATA || path.join(home, 'AppData/Roaming') : env.XDG_CONFIG_HOME || path.join(home, '.config');
  if (path.relative(path.join(config, 'CEditor'), source)) return [];
  return windows ? ['toolchains', 'WebView2'] : ['toolchains'];
}

function plan(source, excluded, log, relative = '', output = []) {
  const seen = new Set();
  for (const entry of fs.readdirSync(path.join(source, relative), { withFileTypes: true })) {
    const from = path.join(relative, entry.name);
    if (!relative && entry.isDirectory() && excluded.some(name => !path.relative(path.join(source, name), path.join(source, entry.name)))) {
      log(JSON.stringify({ skipped: from, reason: 'Downloaded tools or browser data' }));
      continue;
    }
    const to = entry.isDirectory() ? from : rename(from);
    checkPart(path.basename(to));
    claim(seen, to);
    if (!entry.isDirectory() && !entry.isFile()) throw new Error(`Unsupported link or special file: ${from}`);
    output.push({ from, to, directory: entry.isDirectory() });
    if (entry.isDirectory()) plan(source, excluded, log, from, output);
  }
  return output;
}

export const receipt = '.mo-conversion.json';
export const digest = bytes => createHash('sha256').update(bytes).digest('hex');

export function convertCopies(source, destination, log = console.log, context = { platform: process.platform, env: process.env, home: os.homedir() }) {
  const src = fs.realpathSync(source);
  if (!destination) throw new Error('Destination must be a new folder');
  const dest = path.resolve(destination);
  const parent = fs.realpathSync(path.dirname(dest));
  const target = path.join(parent, path.basename(dest));
  const rel = path.relative(src, target);
  if (!rel || (!path.isAbsolute(rel) && rel !== '..' && !rel.startsWith('..' + path.sep)))
    throw new Error('Destination must be outside the source folder');
  checkPart(path.basename(target));
  if (fs.existsSync(target)) throw new Error('Destination must be a new folder');
  const items = plan(src, excludedDirectories(src, context), log);
  if (items.some(item => item.to.toLowerCase() === receipt)) throw new Error('Reserved converter report name');
  const copies = [];
  fs.mkdirSync(target);
  let files = 0, renamed = 0, edited = 0, review = 0;
  for (const { from, to, directory } of items) {
    const out = path.join(target, to);
    if (directory) { fs.mkdirSync(out); continue; }
    try {
      const original = fs.readFileSync(path.join(src, from));
      const { data, report } = convertFile(from, original);
      fs.writeFileSync(out, data, { flag: 'wx' });
      copies.push({ from, to, original: digest(original), copy: digest(data) });
      log(JSON.stringify(report));
      ++files;
      if (from !== to) ++renamed;
      const rows = [report, ...(report.entries ?? [])];
      if (rows.some(row => Object.keys(row.changes).length)) ++edited;
      if (rows.some(row => Object.keys(row.unrecognised).length)) ++review;
    } catch (error) {
      throw new Error(`${from}: ${error.message}. Destination incomplete. Originals unchanged.`);
    }
  }
  // Write last. An incomplete run cannot authorize removal.
  fs.writeFileSync(path.join(target, receipt), JSON.stringify({ version: 1, source: src, destination: target, copies }, null, 2), { flag: 'wx' });
  return { files, renamed, edited, review };
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  try {
    if (process.argv.length !== 4) throw new Error('Usage: node tools/scripts/mo-convert-copies.mjs <source-folder> <new-destination-folder>');
    console.log(JSON.stringify(convertCopies(process.argv[2], process.argv[3])));
  } catch (error) {
    console.error(error.message);
    process.exitCode = 1;
  }
}
