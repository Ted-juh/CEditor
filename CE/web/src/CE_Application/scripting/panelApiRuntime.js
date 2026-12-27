// panelApiRuntime.js — what a running panel asks of the scripting API's contract.
//
// panelApi.js is the contract: every module, member and event, with the words the reference, the
// picker and the hover cards show. Most of it is those words. The parameter descriptions, examples
// and notes were 435 kB of the chunk the editor shares with the exported player and the instrument
// host, which show none of them and parse all of them at every start. So a running panel gets the
// contract in two halves:
//
//   panelApiIndex.generated.js  the contract without its words, written from panelApi.js by
//                               scripts/generate-panel-api-index.mjs (`npm run gen:panel-api-index`;
//                               test/panelApiIndex.test.js fails when it is stale);
//   this file                   everything a runtime asks of that index: the module registry and the
//                               installed extensions, gating, the scan of a panel's scripts for the
//                               modules they use, the option checks, the handler names. And the
//                               constants the contract is written in terms of, which the runtime
//                               reads too: the runtimes, the languages, the scopes.
//
// panelApi.js imports this file and, when it loads, puts each entry's words back onto this file's
// own objects, so the editor sees one set of entries with everything on them. What the player, the
// host and whatever they import must not do is import panelApi.js, or its words come back with it:
// test/panelApiIndex.test.js walks their imports and fails if any path reaches it.
//
// Nothing here reads a summary, an example, notes or a snippet. Where it needs something a member
// says, the index has it: the signature (whether a member is a value, and what a refused call
// answers), the parameters' names and types, and the fields of an options table.

import { controlsInTree } from './scriptPanelExport.js';
import {
  MODULES as INDEX_MODULES, MODULE_MEMBERS, MEMBERS as INDEX_MEMBERS, EVENTS as INDEX_EVENTS,
  VALUE_ACCESSOR_IDS,
} from './panelApiIndex.generated.js';

/* ------------------------------------------------------------------ languages */

export const SCRIPT_LANGUAGES = [
  {
    id: 'lua',
    label: 'Lua',
    version: '5.4',
    host: 'Sol3',
    live: true, // runs live in the editor (Model 2 — in the C++ host)
    block: 'function(${e})\n  $0\nend', // anonymous function body
    method: ':', // handle method call separator  ->  handle:set(...)
    comment: '--',
  },
  {
    id: 'javascript',
    label: 'JavaScript',
    version: 'ES2023',
    host: 'juce_javascript (QuickJS)',
    live: true,
    block: '(${e}) => {\n  $0\n}',
    method: '.', // handle.set(...)
    comment: '//',
  },
  {
    id: 'typescript',
    label: 'TypeScript',
    version: '5.x',
    host: 'transpiled to JS (QuickJS)',
    live: true, // transpiles to JS, which runs everywhere JS does
    block: '(${e}) => {\n  $0\n}',
    method: '.',
    comment: '//',
  },
  {
    id: 'python',
    label: 'Python',
    version: '3.x',
    host: 'Pyodide (WASM)',
    live: false, // Tier 2 — live in the WebView (editor preview + plugin window); in the native C++ runtime only when CPython is embedded at export (embedPython auto/on), not in the always-on Lua+JS core
    block: 'def ${e}:\n  $0',
    method: '.',
    comment: '#',
  },
  {
    id: 'cpp',
    label: 'C++',
    version: '17',
    host: 'CeScript interpreter — preview only (compile-at-export planned)',
    live: true,    // runs live in the editor via the interpreted handler subset (cppPreview.js)
    subset: true,  // …a subset; does NOT yet run in the shipped plugin (see native-handlers-design.md)
    block: '[](CeContext& ctx, const CeEvent& event) {\n  $0\n}',
    method: '.',
    comment: '//',
  },
  {
    id: 'csharp',
    label: 'C#',
    version: '12',
    host: 'CeScript interpreter — preview only (compile-at-export planned)',
    live: true,
    subset: true,
    block: '(${e}) => {\n  $0\n}',
    method: '.',
    comment: '//',
  },
  {
    id: 'java',
    label: 'Java',
    version: '21',
    host: 'CeScript interpreter — preview only (compile-at-export planned)',
    live: true,
    subset: true,
    block: '(${e}) -> {\n  $0\n}',
    method: '.',
    comment: '//',
  },
];

// Tier-1 = always built into every export incl. the C++ window-closed runtime (Lua + JS). Python is
// Tier-2: live in the WebView, and in the native runtime only when CPython is embedded at export (the
// embedPython auto/on setting). RUNNABLE_LANGUAGES is every language the WebView runtime can execute
// (C++ via the interpreted preview subset).
export const TIER1_LANGUAGES = ['lua', 'javascript', 'typescript'];
export const RUNNABLE_LANGUAGES = ['lua', 'javascript', 'typescript', 'python', 'cpp', 'csharp', 'java'];

/* ----------------------------------------------------------- scopes / context */
// Where a member is valid. 'any' = all scopes. Scope-relative resolution (Q7):
// names resolve within the script's own container; a custom-component script sees
// only its own parts. `self` = the element the script is attached to (injected,
// same word in both languages).

export const SCRIPT_SCOPES = ['component', 'panel', 'device', 'project'];

/* ------------------------------------------------------------- the panel itself */
// `panel` is a RESERVED first path segment: it addresses the panel document rather than a control,
// so get("panel.width") and set("panel.bgColour", …) reach the thing the script lives inside.
//
// Before this existed the first segment was always a control name, so the panel — its size, its
// name, its background, its panic key — was invisible to scripts, and asking for it produced
// "control 'panel' not found", which is a misleading answer to a reasonable question.
//
// A control actually NAMED "panel" loses to the document and is reported, because behaviour that
// depends on whether someone happened to name a knob "panel" is worse than a reserved word.

export const PANEL_TARGET = 'panel';

// Identity and structure. Writing these would corrupt the document or silently detach it from its
// file, so they read but do not write. Everything else on the panel is writable, exactly as every
// control property is.
export const PANEL_READONLY_PROPERTIES = ['id', 'panelGuid', 'scriptId', 'filePath', 'controls', 'scripts'];

/* ------------------------------------------------------------------- runtimes */
// Where a member actually runs. Most of the API is 'any' — implemented identically by the
// WebView runtime and by the C++ engines, so a script behaves the same window-open and
// window-closed. A few members are 'webview': they drive panel components (Zone Splitter,
// Phrase Sequencer, Recorder, Harmoniser, Setlist) that exist ONLY in the panel view — there
// is no C++ implementation of those components to talk to. The C++ engines still DEFINE
// those names, so calling one window-closed logs a clear explanation instead of dying with
// "attempt to call a nil value"; scriptValidate warns if a window-closed script uses one.

export const RUNTIME_ANY = 'any';         // WebView + every C++ engine
export const RUNTIME_WEBVIEW = 'webview'; // panel view only; C++ engines stub it with a notice
export const RUNTIME_PLAYER = 'player';   // the exported plugin only; the editor has no DAW to raise it

/* ------------------------------------------------------------------ modules */
export const MODULE_ROOT = 'ce';
export const MODULE_EXT_ROOT = 'ce.ext';   // reserved for installed third-party modules

// The API version a panel is written against. Bumped when a module's members change incompatibly;
// panels record it so a runtime can tell "written for an older API" from "broken". Lives here
// rather than in a runtime so every runtime reports the same number.
export const CE_API_VERSION = '1.0';

/* ------------------------------------------------------------------ the contract's tables */
// From the index: every module, member and event as panelApi.js writes them, without the words.
// Until panelApi.js has loaded (and in the player and the host it never does) no entry has a
// summary, an example, notes or a snippet.

export const MODULES = INDEX_MODULES;
export const ALL_MEMBERS = INDEX_MEMBERS;
export const MEMBER_BY_ID = Object.fromEntries(ALL_MEMBERS.map((m) => [m.id, m]));
export const ALL_EVENTS = INDEX_EVENTS;
export const EVENT_BY_ID = Object.fromEntries(ALL_EVENTS.map((e) => [e.id, e]));
export { VALUE_ACCESSOR_IDS };

// The lifecycle hooks, in the contract's order: ALL_MEMBERS starts with them.
const LIFECYCLE_HOOKS = ALL_MEMBERS.filter((m) => m.kind === 'lifecycle');

export const MODULE_BY_ID = Object.fromEntries(MODULES.map((m) => [m.id, m]));

/** { shortName: memberId } for a module, whichever form its entry was written in. */
export function moduleMemberMap(moduleId) {
  const entry = MODULE_MEMBERS[moduleId] ?? {};
  return Array.isArray(entry) ? Object.fromEntries(entry.map((id) => [id, id])) : { ...entry };
}

/** The module a member belongs to, and the name it answers to inside it. */
export const MEMBER_MODULE = (() => {
  const out = {};
  for (const moduleId of Object.keys(MODULE_MEMBERS)) {
    for (const [shortName, memberId] of Object.entries(moduleMemberMap(moduleId))) {
      out[memberId] = { module: moduleId, name: shortName };
    }
  }
  return out;
})();

/** Where a member lives: "set" for ce.core (global), "ce.midi.sendCC" otherwise. */
export function memberPath(memberId) {
  const at = memberModule()[memberId];
  if (!at) return memberId;
  // A global module's members ARE globals, so their path is the bare name — unless the short name
  // differs from the flat one, which is exactly the defensive case (ce.core.error is the readable
  // spelling; the global is logError, because `error` would shadow Lua's builtin). There the
  // namespaced path is the only place the short name exists, so it has to be spelled out.
  if (moduleById(at.module)?.global) return at.name === memberId ? at.name : `${at.module}.${at.name}`;
  return `${at.module}.${at.name}`;
}

/** Modules whose members a runtime must bind. Built-in only — this drives the parity suite, and
    an installed extension is not something the five runtimes are held to. */
export function modulesForRuntime(runtime) {
  return MODULES.filter((m) => m.runtime === RUNTIME_ANY || m.runtime === runtime);
}

/** Is `id` a well-formed third-party module id? Installed modules live under ce.ext.* so that
    provenance is visible and the first-party namespace stays ours. */
export function isExtensionModule(id) {
  return String(id ?? '').startsWith(`${MODULE_EXT_ROOT}.`);
}

/* ------------------------------------------------------- installed extensions (ce.ext.*) */
// Everything above is the FIRST-PARTY contract and stays a set of constants: the parity suite
// holds five runtimes to exactly that, and an installed module must not be able to weaken it.
// Extensions live in a registry beside it, and the resolution helpers below read
// `allModules()` / `memberModule()` rather than the constants directly, so an installed module
// is a first-class module everywhere it matters without ever editing the built-in list.
//
// Installing is validated in extensionModules.js — the format, the collision rules, disk I/O.
// This file only holds the registration, because the resolution helpers are here.

const EXTENSIONS = new Map();   // id -> { id, version, requires, runtime, summary, members: [...] }

/** Add (or replace) an installed extension. Assumes an already-validated manifest. */
export function registerExtension(ext) {
  if (!ext?.id) return;
  EXTENSIONS.set(ext.id, ext);
  invalidateModuleScan();
}

export function unregisterExtension(id) { EXTENSIONS.delete(id); invalidateModuleScan(); }
export function registeredExtensions() { return [...EXTENSIONS.values()]; }
export function clearExtensions() { EXTENSIONS.clear(); invalidateModuleScan(); }

/** Built-in modules plus every installed extension, in that order. */
export function allModules() {
  return [...MODULES, ...EXTENSIONS.values()];
}

/** allModules() as a lookup. */
export function moduleById(id) {
  return MODULE_BY_ID[id] ?? EXTENSIONS.get(id) ?? null;
}

/** { shortName: memberId } for any module, built-in or installed. */
export function memberMapFor(moduleId) {
  const ext = EXTENSIONS.get(moduleId);
  if (ext) return Object.fromEntries((ext.members ?? []).map((m) => [m.name ?? m.id, m.id]));
  return moduleMemberMap(moduleId);
}

let cachedMemberModule = null;

/** Read-only member lookup shared until the installed extensions change. */
export function memberModule() {
  if (cachedMemberModule) return cachedMemberModule;
  const out = {};
  for (const [id, entry] of Object.entries(MEMBER_MODULE)) {
    out[id] = Object.freeze({ ...entry });
  }
  for (const ext of EXTENSIONS.values()) {
    for (const [shortName, memberId] of Object.entries(memberMapFor(ext.id))) {
      out[memberId] = Object.freeze({ module: ext.id, name: shortName });
    }
  }
  cachedMemberModule = Object.freeze(out);
  return cachedMemberModule;
}

/** Every member descriptor an extension contributes, shaped like a built-in one. */
export function extensionMembers() {
  const out = [];
  for (const ext of EXTENSIONS.values()) {
    for (const m of ext.members ?? []) {
      out.push({ ...m, kind: 'command', runtime: ext.runtime ?? RUNTIME_ANY, extension: ext.id });
    }
  }
  return out;
}

/* --------------------------------------------------------------- module opt-in (slice 3) */
// A panel declares the modules it uses. Everything not declared is gated: the member is still
// bound, but as a stub that names the module and says how to turn it on. Gating by REMOVAL was
// the obvious alternative and is the wrong one — `attempt to call a nil value` is precisely the
// class of unexplained failure the previous two rounds were spent deleting.
//
// Absent declaration means AUTO, not "none": every panel written before this existed keeps
// working, and a beginner never has to know the concept. Narrowing is opt-in on top.

export const MODULE_CORE = 'ce.core';        // never gated — the verbs used on every line
export const MODULE_MODE_AUTO = 'auto';      // derive the set from what the scripts actually touch

/** ce.core plus anything that is not addressable through the namespace, so gating can't strand it. */
const ALWAYS_ENABLED = [MODULE_CORE];

/**
 * Close a declared list over `requires` and pin the always-on modules.
 * Returns { enabled, added, unknown } — `added` is what `requires` pulled in (so the UI can say
 * why a module the user did not tick is on), `unknown` is ids we have never heard of, reported
 * rather than dropped: silently ignoring one is how a typo becomes a mystery.
 */
export function resolveModules(declared) {
  const known = allModules();
  const byId = new Map(known.map((m) => [m.id, m]));
  const enabled = new Set(ALWAYS_ENABLED);
  const added = new Set();
  const unknown = [];
  const missing = [];
  const queue = [];

  const classify = (id, into) => {
    if (byId.has(id)) { queue.push(id); return; }
    // An unresolved ce.ext.* id is MISSING, not unknown: the panel names a real third-party
    // module that this install does not have. That is a different problem with a different fix
    // (install it) and a different message, so it gets its own bucket rather than being lumped
    // in with a typo.
    (isExtensionModule(id) ? missing : unknown).push(id);
    if (into) into.push(id);
  };

  for (const raw of Array.isArray(declared) ? declared : []) {
    const id = String(raw ?? '').trim();
    if (id) classify(id);
  }

  while (queue.length) {
    const id = queue.shift();
    if (enabled.has(id)) continue;
    enabled.add(id);
    for (const need of byId.get(id)?.requires ?? []) {
      if (enabled.has(need)) continue;
      if (byId.has(need)) { added.add(need); queue.push(need); }
      else if (isExtensionModule(need)) { if (!missing.includes(need)) missing.push(need); }
      else if (!unknown.includes(need)) unknown.push(need);
    }
  }

  // Keep manifest order rather than insertion order, so two panels with the same set produce the
  // same list and a diff of the panel document stays readable.
  return {
    enabled: known.map((m) => m.id).filter((id) => enabled.has(id)),
    added: [...added].filter((id) => !ALWAYS_ENABLED.includes(id)),
    unknown,
    missing,
  };
}

// What a reference to a member looks like in the languages a panel can be written in. Both
// spellings count: the flat alias (`sendCC(`) and the namespaced path (`ce.midi.sendCC`).
// Value members have no call parens, so they are matched as bare words.
function memberReferenceRe(memberId, shortName, isModuleName = false) {
  const flat = escapeForRe(memberId);
  const short = escapeForRe(shortName);
  // A member whose short name is also a module's (ce.format.time beside ce.time) would otherwise be
  // found in every script that reaches for that module, so `ce.time` itself does not count for it.
  const before = isModuleName ? '(?<!\\bce\\s*)' : '';
  return new RegExp(`\\b${flat}\\b|${before}\\.\\s*${short}\\b`);
}

export function escapeForRe(s) {
  return String(s).replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
}

// Building each handler's API asks which modules ALL panel scripts use. A panel
// with hundreds of handlers used to rescan every source and rebuild every regex
// hundreds of times on preview entry. Sources and the module registry are the
// complete inputs; visual edits and MIDI values cannot change this result.
let moduleScanMatchers = null;
const sourceModuleCache = new Map();
const MODULE_SCAN_CACHE_LIMIT = 512;
const MODULE_SCAN_CACHE_CHARS = 2_000_000;
let sourceModuleCacheChars = 0;

function invalidateModuleScan() {
  cachedMemberModule = null;
  moduleScanMatchers = null;
  sourceModuleCache.clear();
  sourceModuleCacheChars = 0;
}

function scanMatchers() {
  if (moduleScanMatchers) return moduleScanMatchers;
  const known = allModules();
  const members = Object.entries(memberModule())
    .filter(([, at]) => !moduleById(at.module)?.global)
    .map(([id, at]) => ({
      module: at.module,
      re: memberReferenceRe(id, at.name, known.some((m) => m.id === `ce.${at.name}`)),
    }));
  const paths = known.filter((module) => !module.global)
    .map((module) => ({ module: module.id, re: new RegExp(`\\b${escapeForRe(module.id)}\\b`) }));
  return moduleScanMatchers = { known, members, paths };
}

/**
 * Which modules a piece of script source actually reaches for. A scan, not a parse — same
 * standing caveat as scriptValidate.js: it can over-report from a comment or a string, and
 * over-reporting is the safe direction here (a module gets enabled that did not need to be).
 */
export function modulesUsedBy(source) {
  const src = typeof source === 'string' ? source : '';
  if (!src) return [];
  const cached = sourceModuleCache.get(src);
  if (cached) return [...cached];
  const { known, members, paths } = scanMatchers();
  const hit = new Set();
  for (const { module, re } of members) {
    if (!hit.has(module) && re.test(src)) hit.add(module);
  }
  // A script may also address a module wholesale — `local midi = ce.midi`, `ce.has("ce.time")`.
  for (const { module, re } of paths) {
    if (!hit.has(module) && re.test(src)) hit.add(module);
  }
  const result = known.map((m) => m.id).filter((id) => hit.has(id));
  if (src.length <= MODULE_SCAN_CACHE_CHARS) {
    while (sourceModuleCache.size >= MODULE_SCAN_CACHE_LIMIT
      || sourceModuleCacheChars + src.length > MODULE_SCAN_CACHE_CHARS) {
      const oldest = sourceModuleCache.keys().next().value;
      sourceModuleCacheChars -= oldest.length;
      sourceModuleCache.delete(oldest);
    }
    sourceModuleCache.set(src, result);
    sourceModuleCacheChars += src.length;
  }
  return [...result];
}

/** The scripts a panel ships, flattened — panel-level plus per-control, a container's children
 *  included (controlsInTree). Sources only. */
function panelScriptSources(panel) {
  const out = [];
  for (const s of panel?.scripts ?? []) if (typeof s?.source === 'string') out.push(s.source);
  for (const control of controlsInTree(panel?.controls)) {
    for (const s of control?._children?.Scripts?.scripts ?? []) {
      if (typeof s?.source === 'string') out.push(s.source);
    }
  }
  return out;
}

/**
 * What this panel's scripting surface resolves to.
 *
 *   scripting.modules absent, or "auto"  -> derived from the sources (the default)
 *   scripting.modules: [...]             -> exactly that, closed over `requires`
 *
 * `mode` is reported back so the Export tab can say which of the two it is showing.
 */
export function panelModules(panel) {
  const declared = panel?.scripting?.modules;
  const isExplicit = Array.isArray(declared);
  const source = isExplicit
    ? declared
    : [...new Set(panelScriptSources(panel).flatMap((src) => modulesUsedBy(src)))];
  return { mode: isExplicit ? 'manual' : MODULE_MODE_AUTO, declared: [...source], ...resolveModules(source) };
}

// The notice a gated member reports instead of acting. Kept as a TEMPLATE because the C++ preludes
// need the same sentence and cannot import this file — gen-script-modules.mjs copies the template
// into each one, so all five runtimes explain a gated call in exactly the same words.
export const MODULE_GATE_MESSAGE =
  '{member}() needs the {module} module, which this panel has not enabled. '
  + 'Add "{module}" to the panel\'s Scripting Modules (Export tab) — or clear the list to let it '
  + 'follow the scripts automatically.';

/** The notice a gated member reports instead of acting. Names the module, and what to do. */
export function moduleGateMessage(memberId, moduleId = memberModule()[memberId]?.module ?? '?') {
  return MODULE_GATE_MESSAGE.split('{member}').join(memberId).split('{module}').join(moduleId);
}

/* ------------------------------------------------------------ option keys a call does not take
 * An options table is the one argument where a mistake cannot show: `{ easing = "outBack" }` on
 * ce.anim.to moved in a straight line, and the call succeeded. So a key a member's options do not
 * list REFUSES the call, in every runtime that implements the member: the WebView runtime checks
 * each call against what is listed here (panelRuntime.js, applyOptionChecks), and
 * tools/scripts/gen-script-modules.mjs writes the same lists, and the same check, into each C++
 * engine's prelude. A panel cannot then work in the exported plug-in and refuse in the editor, or
 * the other way round.
 *
 * What is not a mistake, and is not checked: a key that is a number (a Lua list arrives as a table of
 * numbered keys, and a list is not an options table); anything inside an option's value, unless
 * the option lists fields of its own (a NRPN's msb and lsb); a section name where `<section>` is
 * listed; and every key of a member whose options list no fields, since nothing says what such a
 * member does not take. */

/** Members that check their own option keys: ce.text.style and ce.image.set (whose keys image.set
 *  reads in any case), which refuse the whole call for an unknown one in the common words
 *  (panelRuntime's refusedForUnknownOptions), ce.panel.find for its filters, and the storage calls,
 *  where a misspelled `scope` key would share a private setting. ce.panel.define checks its spec,
 *  whose keys depend on the section it defines in, in the common words with the call before them
 *  (panelRuntime's DEFINE_SPECS); its spec lists no fields, so the common check would pass it by in
 *  any case. The common check leaves them to it rather than saying it twice. */
export const MEMBERS_CHECKING_OWN_OPTIONS = new Set([
  'textStyle', 'imageSet', 'panelFind', 'panelDefine',
  'saveSetting', 'loadSetting', 'listSettings', 'forgetSetting', 'allSettings', 'clearSettings',
  'storageInfo',
]);

/** What a refused call answers. A call refused before it does anything, as an unknown option key
 *  refuses it, answers what the member answers when it refuses anything else:
 *    'nothing'     nil, undefined or None, as most members do;
 *    'false'       a member that answers whether it did what was asked;
 *    'zero'        a count of what it changed, as ce.panel's arranging verbs answer;
 *    'empty list'  a member that answers a list, so a loop over the answer still runs;
 *    'result'      a result table, { ok = false, error = <what the console says> }, recallPreset's;
 *    'unanswered'  false, with the callback already called with nothing, which is what false
 *                  always means from ce.ui.dialog, prompt and choose.
 *  A member names its own with `refusal`; without one, a signature that ends `-> boolean` answers
 *  'false', one that ends `-> list` 'empty list', and anything else 'nothing'. */
export const REFUSAL_ANSWERS = ['nothing', 'false', 'zero', 'empty list', 'result', 'unanswered'];

export function refusalOf(member) {
  if (member?.refusal) return member.refusal;
  const returns = /->\s*(\w+)\s*$/.exec(String(member?.signature ?? ''))?.[1];
  if (returns === 'boolean') return 'false';
  if (returns === 'list') return 'empty list';
  return 'nothing';
}

/** A field list as the check reads it: the names in the contract's order (which is the order a
 *  refusal lists them in), the fields of any option that lists its own, and whether a section name
 *  is an option too. */
function optionShape(fields) {
  const names = [];
  const nested = {};
  let sections = false;
  for (const field of fields) {
    if (field.name === '<section>') { sections = true; continue; }
    names.push(field.name);
    if (Array.isArray(field.fields) && field.fields.length) nested[field.name] = optionShape(field.fields);
  }
  return { names, nested, sections };
}

/** Every member whose calls have their option keys checked, with what is checked:
 *  [{ id, path, refusal, params: [{ index, name, shape }] }], one entry per member whose options
 *  list fields, except the members that check their own. Built-in members only. */
export function optionChecks() {
  const out = [];
  for (const member of ALL_MEMBERS) {
    if (member.kind === 'lifecycle' || MEMBERS_CHECKING_OWN_OPTIONS.has(member.id)) continue;
    const params = [];
    (member.params ?? []).forEach((param, index) => {
      if (Array.isArray(param.fields) && param.fields.length) {
        params.push({ index, name: param.name, shape: optionShape(param.fields) });
      }
    });
    if (params.length) out.push({ id: member.id, path: memberPath(member.id), refusal: refusalOf(member), params });
  }
  return out;
}

/** "a", "a and b", "a, b and c": several things named in one sentence. */
export const andList = (items) => (items.length < 2 ? items.join('')
  : `${items.slice(0, -1).join(', ')} and ${items[items.length - 1]}`);

/** `ce.anim.to: "easing" is not one of its options, so nothing was done. Its options are: …`, in
 *  the words the storage calls, the first to refuse an unknown key, already used in every runtime.
 *  `keys` are the unknown keys of one group (sorted), `parent` the option they sit in ('' for the
 *  call's own), and `shape` what optionChecks gives for it. The WebView runtime refuses a call in
 *  these words (panelRuntime.js, applyOptionChecks), and the script editor's Values sidebar shows
 *  them on the key's row. */
export function unknownOptionsMessage(path, { parent, keys, shape }) {
  const quoted = keys.map((key) => `"${parent ? `${parent}.` : ''}${key}"`);
  const what = keys.length === 1
    ? `${quoted[0]} is not one of its options, so nothing was done.`
    : `${andList(quoted)} are not among its options, so nothing was done.`;
  const names = shape.sections
    ? [...shape.names, 'and the name of any section, such as Behavior']
    : shape.names;
  const listed = names.length === 1
    ? `${parent ? `The only option of ${parent}` : 'Its only option'} is ${names[0]}.`
    : `${parent ? `The options of ${parent}` : 'Its options'} are: ${names.join(', ')}.`;
  return `${path}: ${what} ${listed}`;
}

/** Where a member runs — 'any' unless it explicitly declares otherwise. */
export function memberRuntime(member) {
  return member?.runtime ?? RUNTIME_ANY;
}

/** Members a given runtime must implement. 'webview' gets everything; a C++ engine gets the
    'any' members as working calls (the 'webview' ones it stubs — see WEBVIEW_ONLY_MEMBERS). */
export function membersForRuntime(runtime) {
  return runtime === RUNTIME_WEBVIEW
    ? ALL_MEMBERS.filter((m) => m.kind !== 'lifecycle')
    : ALL_MEMBERS.filter((m) => m.kind !== 'lifecycle' && memberRuntime(m) === RUNTIME_ANY);
}

/** Does this member need the device host to produce an answer? Cross-runtime either way — the
    runtimes all bind it — but in a plain browser tab it must report, not return a quiet nothing. */
export function requiresDeviceHost(member) {
  return member?.requiresDeviceHost === true;
}

/** Handler names an event source in `runtime` is expected to raise. Lifecycle hooks marked
    RUNTIME_PLAYER (onDaw*) are excluded from the WebView's list: the editor has no DAW. */
export function handlerNamesForRuntime(runtime) {
  const reaches = (x) => memberRuntime(x) === RUNTIME_ANY || memberRuntime(x) === runtime;
  const hooks = LIFECYCLE_HOOKS.filter(reaches).map((h) => h.id);
  // Events are filtered the same way now that some of them have a runtime. The component events
  // are raised by the preview surface, and the exported player has no component engine at all — so
  // probing a player script for onStep would be probing for a handler nothing there can ever call.
  return [...hooks, ...ALL_EVENTS.filter(reaches).map((e) => e.fn)];
}

/** The names the C++ engines define as "needs the panel window" stubs.
 *
 *  COMMANDS only. A lifecycle hook is a function the script DEFINES, not a global the engine
 *  binds, so stubbing one would define a handler that shadows the user's — and `onPanelBuild` is
 *  already kept out of the player's probe list by handlerNamesForRuntime, which is the right
 *  mechanism for a hook. (This only surfaced with onPanelBuild: the other runtime-limited hooks
 *  are player-only, which never reached this path.) */
export const WEBVIEW_ONLY_MEMBERS = ALL_MEMBERS
  .filter((m) => m.kind !== 'lifecycle' && memberRuntime(m) === RUNTIME_WEBVIEW)
  .map((m) => m.id);

/** Is this member a VALUE rather than a callable? `state` is a table you read and write, not a
    function you call, and the signature already says so — it carries no parentheses. Tests and the
    picker both need to tell the two apart. */
export function isValueMember(member) {
  return typeof member?.signature === 'string' && !member.signature.includes('(');
}

/** Every name a member answers to — its id plus any back-compat aliases. */
export function memberNames(member) {
  return [member.id, ...(member.aliases ?? [])];
}

/** Every function name a script may define and have called: the lifecycle hooks plus the
    handler name of every event. Runtimes collect handlers by probing for these, so a name
    missing here can never fire — drive the probe list from this, never from a local copy. */
export const ALL_HANDLER_NAMES = [
  ...LIFECYCLE_HOOKS.map((h) => h.id),
  ...ALL_EVENTS.map((e) => e.fn),
];
