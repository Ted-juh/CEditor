// checkDeps.mjs — which browser checks a change can have touched, for `runAll.mjs --changed`.
//
// The suite was run whole after every change, and a run is half an hour on CI. Most changes touch
// little of what most checks use. So each check's run is recorded: every file it had the browser
// load from the shared dev server (sharedDevServer.mjs), and every file and folder its own process
// read (recordReads.mjs) — the panels it opens, the built pages it serves, the modules it imports.
// When it passes, those are kept here with a fingerprint of each. With --changed, a check runs
// again only when one of them has changed since, or it has never passed here, or it passed longer
// ago than MAX_AGE_DAYS.
//
// Fingerprints are of content, not of commits: no history is needed, and a state is good on any
// branch and any machine of the same kind, whatever happened in between. Which is why CI can keep
// it in its cache and a pull request can start from main's.
//
// A file a check loaded counts in one of two ways. If the check ran code in it (a function called:
// the kit records each script's coverage, behaviourKit.mjs), or it is all data, or it is not a
// script, every change to it counts. If the check loaded it and never called into it, only its top
// level can have mattered (what it imports, its constants and stores, any code that runs as it
// loads), so only a change there counts: a `shape:` dependency, the file with its function bodies
// left out. Which files a check loaded says little on its own: the editor loads 1,062 of its 1,355
// whichever check drives it. Which it ran code in says more: about 450, of which 15 to 25 are that
// check's own (a renderer's body runs only where that control is drawn).
//
// What it cannot see, it does not skip on: a check whose record is missing or unreadable, a file
// that has gone, anything in GLOBAL_DEPS (the configs and the machinery that runs every check), the
// browser and Node themselves. What it can still miss is an input none of those is — a check whose
// answer depends on a file nothing read through `fs` or the dev server. MAX_AGE_DAYS bounds how long
// such a miss can last, and a full run (no --changed) runs everything and records it all afresh.
import { createHash } from 'node:crypto';
import { existsSync, mkdirSync, readFileSync, readdirSync, realpathSync, renameSync, statSync, writeFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { parseAst } from 'rollup/parseAst';
import { PREINSTALLED_CHROMIUM } from './chromiumLaunch.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url));
export const REPO_ROOT = path.resolve(HERE, '..', '..', '..');
export const STATE_DIR = path.resolve(process.env.CONSPIRE_CHECK_STATE_DIR || path.join(HERE, '.state'));
const STATE_FILE = path.join(STATE_DIR, 'state.json');
const STATE_VERSION = 2;
export const MAX_AGE_DAYS = Number(process.env.CONSPIRE_CHECK_MAX_AGE_DAYS) || 7;

/**
 * What every check depends on through how it is run, whether or not it reads it. Not runAll.mjs:
 * it changes whenever a check is added, and a check that is new has no pass to be skipped on.
 */
export const GLOBAL_DEPS = [
  'CE/web/package.json',
  'CE/web/package-lock.json',
  'CE/web/vite.config.js',
  'CE/web/svelte.config.js',
  'CE/web/browser-checks/vite.config.mjs',
  'CE/web/browser-checks/sharedDevServer.mjs',
  'CE/web/browser-checks/checkDeps.mjs',
  'CE/web/browser-checks/recordReads.mjs',
  'CE/web/browser-checks/recordReadsHooks.mjs',
  'env:node',
  'env:browser',
];

/** A path as the state names it (relative to the repository, forward slashes), or null if it is not an input. */
export function depName(file) {
  const rel = path.relative(REPO_ROOT, path.resolve(file));
  if (!rel || rel.startsWith('..') || path.isAbsolute(rel)) return null;
  const name = rel.split(path.sep).join('/');
  const parts = name.split('/');
  if (parts.includes('node_modules') || parts.includes('.git')) return null;
  if (name.startsWith('CE/web/browser-checks/.state')) return null;
  if (name.startsWith('work/')) return null; // the component harness's output
  return name;
}

/** Where the dev server serves a file from, as the coverage names it. */
function servedPath(name) {
  if (name.startsWith('CE/web/')) return `/${name.slice('CE/web/'.length)}`;
  return `/@fs/${path.join(REPO_ROOT, name).split(path.sep).join('/').replace(/^\//, '')}`;
}

/**
 * What a check read, from its record (recordReads.mjs's lines, and the kit's coverage lines) and the
 * files the dev server served it; those a worker's script reaches count whole, since the page's
 * coverage cannot see what runs in a worker.
 */
export function depsOf(recordText, servedFiles = [], workerFiles = []) {
  const inWorker = new Set(workerFiles.map(depName).filter(Boolean));
  const read = new Set();
  const written = new Set();
  const coverage = new Map();
  for (const line of String(recordText ?? '').split('\n')) {
    const kind = line[0];
    if (line[1] !== ' ') continue;
    if (kind === 'c') {
      const [, ran, count, ...rest] = line.split(' ');
      const where = rest.join(' ');
      const before = coverage.get(where);
      coverage.set(where, { ran: before?.ran || ran === 'ran', functions: Math.max(before?.functions ?? 0, Number(count) || 0) });
      continue;
    }
    const name = depName(line.slice(2));
    if (!name) continue;
    if (kind === 'w') written.add(name);
    else if (kind === 'r') read.add(name);
    else if (kind === 'd') read.add(`dir:${name}`);
  }
  for (const file of servedFiles) {
    const name = depName(file);
    if (name) read.add(name);
  }
  for (const name of written) read.delete(name);
  const deps = new Set(GLOBAL_DEPS);
  for (const name of read) {
    const script = name.startsWith('dir:') ? null : coverage.get(servedPath(name));
    deps.add(script && !script.ran && script.functions > 0 && !inWorker.has(name) ? `shape:${name}` : name);
  }
  return [...deps].sort();
}

/** The import sources of some JavaScript, sorted: what loading it loads. */
const importSources = (code) => [...new Set([...code.matchAll(/\bimport\s*(?:[\w*${}\s,]+?\s*from\s*)?['"]([^'"]+)['"]/g)]
  .map((match) => match[1]))].sort();

/**
 * A file with its function bodies left out: all a check that loaded it without calling into it can
 * have been touched by. JavaScript keeps its top-level statements, each function's body emptied, and
 * its imports as the sorted list of what it loads; a Svelte component keeps its module script and
 * the imports of its instance script (its markup, scoped styles and instance code matter only when
 * it is drawn), and any style block with a `:global` rule, which the dev server injects as the
 * module loads. Anything it cannot read that way is taken whole.
 */
export function shapeOf(file, source) {
  if (file.endsWith('.svelte')) {
    const blocks = [...source.matchAll(/<script\b([^>]*)>([\s\S]*?)<\/script>/g)];
    const isModule = (attrs) => /\bmodule\b|context\s*=\s*["']module["']/.test(attrs);
    return JSON.stringify({
      module: blocks.filter(([, attrs]) => isModule(attrs)).map(([, , body]) => body.trim()),
      imports: importSources(blocks.map(([, , body]) => body).join('\n')),
      global: [...source.matchAll(/<style\b[^>]*>([\s\S]*?)<\/style>/g)].map(([, css]) => css).filter((css) => css.includes(':global')),
    });
  }
  if (!/\.m?js$/.test(file)) return null;
  let ast;
  try { ast = parseAst(source); } catch { return null; }
  const statements = [];
  const imports = [];
  for (const node of ast.body) {
    if (node.type === 'ImportDeclaration') { imports.push(node.source.value); continue; }
    const cut = [];
    const walk = (value) => {
      if (Array.isArray(value)) { value.forEach(walk); return; }
      if (!value || typeof value !== 'object' || typeof value.type !== 'string') return;
      if (/^(FunctionDeclaration|FunctionExpression|ArrowFunctionExpression)$/.test(value.type)) {
        cut.push([value.body.start, value.body.end]);
        return;
      }
      for (const [key, child] of Object.entries(value)) if (key !== 'type' && key !== 'start' && key !== 'end') walk(child);
    };
    walk(node);
    let text = '';
    let at = node.start;
    for (const [start, end] of cut.sort((a, b) => a[0] - b[0])) {
      if (start < at) continue;
      text += `${source.slice(at, start)}{}`;
      at = end;
    }
    statements.push(text + source.slice(at, node.end));
  }
  return JSON.stringify({ imports: [...new Set(imports)].sort(), statements });
}

const digest = (data) => createHash('sha1').update(data).digest('base64url').slice(0, 16);

/** The fingerprint of one input as it is now. */
export function fingerprint(dep) {
  if (dep === 'env:node') return `${process.version} ${process.platform} ${process.arch}`;
  if (dep === 'env:browser') {
    // The browser chromiumLaunch.mjs would start (on Windows, Edge or Playwright's own, whose version
    // package-lock.json fixes), and on GitHub's runners the image, which fixes every browser on it.
    const browsers = process.env.CHROMIUM_PATH ? [process.env.CHROMIUM_PATH]
      : process.platform === 'win32' ? [process.env['ProgramFiles(x86)'], process.env.ProgramFiles].filter(Boolean)
        .map((dir) => path.join(dir, 'Microsoft', 'Edge', 'Application', 'msedge.exe'))
        : [PREINSTALLED_CHROMIUM];
    const seen = browsers.map((browser) => {
      try {
        const { size, mtimeMs } = statSync(browser);
        return `${realpathSync(browser)} ${size} ${Math.round(mtimeMs)}`;
      } catch { return `${browser} ?`; }
    });
    return [process.env.ImageOS, process.env.ImageVersion, ...seen].filter(Boolean).join(' | ');
  }
  const [kind, rest] = /^(dir|shape):/.test(dep) ? [dep.slice(0, dep.indexOf(':')), dep.slice(dep.indexOf(':') + 1)] : ['file', dep];
  const file = path.join(REPO_ROOT, rest);
  try {
    if (kind === 'dir') return digest(readdirSync(file).sort().join('\n'));
    if (!statSync(file).isFile()) return 'not a file';
    const data = readFileSync(file);
    if (kind === 'shape') {
      const shape = shapeOf(file, data.toString('utf8'));
      return shape === null ? digest(data) : `s${digest(shape)}`;
    }
    return digest(data);
  } catch { return 'missing'; }
}

/**
 * The state: for each check that passed, when, and what it read with each thing's fingerprint; and
 * how long each check last took, passed or not (`seconds`), so the longest can start first.
 */
export function loadState() {
  try {
    const saved = JSON.parse(readFileSync(STATE_FILE, 'utf8'));
    if (saved.version !== STATE_VERSION) return { checks: {}, seconds: {} };
    const checks = {};
    for (const [name, entry] of Object.entries(saved.checks ?? {})) {
      checks[name] = { at: entry.at, deps: Object.fromEntries(entry.deps.map(([index, print]) => [saved.names[index], print])) };
    }
    return { checks, seconds: saved.seconds ?? {} };
  } catch { return { checks: {}, seconds: {} }; }
}

/** Written whole after every check, so a run that is stopped keeps what it found. */
export function saveState(state) {
  const names = [];
  const index = new Map();
  const at = (name) => {
    if (!index.has(name)) { index.set(name, names.length); names.push(name); }
    return index.get(name);
  };
  const checks = {};
  for (const [name, entry] of Object.entries(state.checks).sort(([a], [b]) => a.localeCompare(b))) {
    checks[name] = { at: entry.at, deps: Object.entries(entry.deps).map(([dep, print]) => [at(dep), print]) };
  }
  mkdirSync(STATE_DIR, { recursive: true });
  const temp = `${STATE_FILE}.${process.pid}.tmp`;
  writeFileSync(temp, JSON.stringify({ version: STATE_VERSION, names, checks, seconds: state.seconds ?? {} }));
  renameSync(temp, STATE_FILE);
}

/** A check passed, having read `deps`. */
export function recordPass(state, name, deps) {
  state.checks[name] = { at: new Date().toISOString(), deps: Object.fromEntries(deps.map((dep) => [dep, fingerprint(dep)])) };
}

/** A check failed, or did not run to the end: it runs next time whatever changed. */
export function forget(state, name) {
  delete state.checks[name];
}

/**
 * Why a check runs, or null when nothing it read has changed since it passed. `now` caches the
 * fingerprints taken for this selection, so a file that thirty checks read is read once.
 *
 * A `refresh` is a check nothing it reads has changed for: only the browser or Node it ran on, or
 * the time since (MAX_AGE_DAYS). It runs only in what is left of a run's budget, oldest first, and
 * one the budget does not reach is carried to the next run rather than failing this one: a new
 * runner image changes every check's browser at once, and all 106 do not fit in one CI job. A check
 * with a changed input, or none recorded, always runs.
 */
export function whyRun(state, name, now = new Map(), { maxAgeDays = MAX_AGE_DAYS, today = Date.now() } = {}) {
  const entry = state.checks[name];
  if (!entry) return { reason: 'has not passed here', refresh: false };
  const changed = [];
  let environment = false;
  for (const [dep, print] of Object.entries(entry.deps)) {
    if (!now.has(dep)) now.set(dep, fingerprint(dep));
    if (now.get(dep) === print) continue;
    if (dep.startsWith('env:')) environment = true;
    else changed.push(dep);
  }
  if (changed.length) {
    const shown = changed.slice(0, 2).map((dep) => dep.replace(/^(shape:|dir:)?CE\/web\//, '$1')).join(', ');
    return { reason: changed.length > 2 ? `${shown} and ${changed.length - 2} more changed` : `${shown} changed`, refresh: false };
  }
  if (environment) return { reason: 'the browser or Node is not the one it passed on', refresh: true };
  const days = (today - Date.parse(entry.at)) / 86400000;
  if (!(days <= maxAgeDays)) return { reason: `last passed ${Math.floor(days)} days ago`, refresh: true };
  return null;
}

/** Where a check's process writes its record. */
export function recordFile(name) {
  const dir = path.join(STATE_DIR, 'records');
  mkdirSync(dir, { recursive: true });
  return path.join(dir, `${name}.txt`);
}

export const readRecord = (file) => (existsSync(file) ? readFileSync(file, 'utf8') : null);
