// runtimeTables.test.js — what a running panel reads instead of two editor sources.
//
// The exported player and the instrument host share a chunk with the editor and parse all of it at
// every start. They reached two editor sources for a few facts each: the scripting API's contract
// (panelApi.js, most of it the reference's words) and the ranges a script verb is held to
// (inspectorFieldSets.js, most of it labels and hints). scripts/generate-runtime-tables.mjs writes
// those facts into two generated files, and the runtime reads them instead. This holds the three
// things that arrangement depends on: the files are current, nothing the player or the host imports
// reaches either source, and the runtime answers the same with the words as without them.

import test from 'node:test';
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { existsSync, readFileSync, statSync } from 'node:fs';
import { dirname, relative, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import {
  INDEX_OUT, RANGES_OUT, WORDS, buildPanelApiIndexSource, buildScriptFieldRangesSource, indexOf,
} from '../scripts/generate-runtime-tables.mjs';
import * as api from '../src/CE_Application/scripting/panelApi.js';
import * as runtime from '../src/CE_Application/scripting/panelApiRuntime.js';

const HERE = dirname(fileURLToPath(import.meta.url));
const SRC = resolve(HERE, '../src');

test('the committed runtime tables are generated from the current sources', () => {
  assert.equal(readFileSync(INDEX_OUT, 'utf8'), buildPanelApiIndexSource(),
    'scripting/panelApiIndex.generated.js is stale — run `npm run gen:runtime-tables`');
  assert.equal(readFileSync(RANGES_OUT, 'utf8'), buildScriptFieldRangesSource(),
    'scripting/scriptFieldRanges.generated.js is stale — run `npm run gen:runtime-tables`');
});

test('the index carries none of the words', () => {
  const index = indexOf();
  const none = (entry, words, what) => {
    for (const key of words) assert.equal(key in entry, false, `${what} has a ${key}`);
  };
  const field = (entry, what) => {
    none(entry, WORDS.field, what);
    for (const inner of entry.fields ?? []) field(inner, `${what}.${inner.name}`);
  };
  for (const entry of index.modules) none(entry, WORDS.module, entry.id);
  for (const entry of index.events) none(entry, WORDS.event, entry.id);
  for (const entry of index.members) {
    none(entry, WORDS.member, entry.id);
    for (const param of entry.params ?? []) {
      none(param, WORDS.param, `${entry.id}(${param.name})`);
      for (const inner of param.fields ?? []) field(inner, `${entry.id}(${param.name}).${inner.name}`);
    }
  }
  // …and they are all still in the contract, for the editor to put back.
  assert.ok(api.API_CONTRACT.members.every((entry) => typeof entry.summary === 'string'));
});

// Every import, static or dynamic, from an entry's own source: what the bundler would follow. A
// dynamic import is the second capture, so a walk can leave those out.
const IMPORT = /(?:^|[^\w.$])(?:import|export)\s*(?:[^'"`;]*?\sfrom\s*)?['"]([^'"]+)['"]|\bimport\(\s*['"]([^'"]+)['"]\s*\)/gm;
const asFile = (path) => [path, `${path}.js`, `${path}.ts`, `${path}.svelte`, `${path}/index.js`]
  .find((candidate) => existsSync(candidate) && statSync(candidate).isFile()) ?? null;

/** Each file the entry reaches, and the file it was reached from. `packages` collects the bare ones. */
function importsFrom(entry, { dynamic = true, packages = null } = {}) {
  const from = new Map([[entry, null]]);
  const queue = [entry];
  while (queue.length) {
    const file = queue.shift();
    for (const match of readFileSync(file, 'utf8').matchAll(IMPORT)) {
      if (!dynamic && match[1] === undefined) continue;
      const spec = (match[1] ?? match[2]).split('?')[0];
      if (!spec.startsWith('.') && packages) packages.add(spec);
      if (!spec.startsWith('.')) continue;
      const target = asFile(resolve(dirname(file), spec));
      assert.ok(target, `${relative(SRC, file)} imports ${spec}, which is not there`);
      if (from.has(target)) continue;
      from.set(target, file);
      queue.push(target);
    }
  }
  return from;
}

test('neither the player nor the host imports the contract\'s words or the inspector\'s field sets', () => {
  const editorOnly = ['CE_Application/scripting/panelApi.js', 'CE_Application/models/inspectorFieldSets.js'];
  for (const entry of ['player.js', 'hostRuntime.js']) {
    const from = importsFrom(resolve(SRC, entry));
    assert.ok(from.has(resolve(SRC, 'CE_Application/scripting/panelApiRuntime.js')) || entry === 'hostRuntime.js',
      `${entry}: the walk did not find the runtime, so it is not walking what the bundler does`);
    for (const target of editorOnly.map((path) => resolve(SRC, path))) {
      const chain = [];
      for (let at = target; at && from.has(target); at = from.get(at)) chain.unshift(relative(SRC, at));
      assert.equal(from.has(target), false, `${entry} reaches ${relative(SRC, target)}: ${chain.join(' -> ')}`);
    }
  }
});

// The script sandbox (SES and QuickJS) and the C++, C# and Java interpreters are imported when a
// script needs them (scripting/scriptSandbox.js, panelRuntime.js getHandlers), so neither the player
// nor the host parses them at start. 2026-12-10. They are still reached, dynamically: the embedded
// pages carry every file a page can import (scripts/embed-web.mjs), or a panel's first script would
// find nothing to run in.
test('the player and the host import the script engines only when a script runs', () => {
  const later = ['scriptSandboxEngine.js', 'boundedJavascript.js', 'cppPreview.js', 'csharpPreview.js', 'javaPreview.js']
    .map((name) => resolve(SRC, 'CE_Application/scripting', name));
  for (const entry of ['player.js', 'hostRuntime.js']) {
    const packages = new Set();
    const atStart = importsFrom(resolve(SRC, entry), { dynamic: false, packages });
    assert.ok(atStart.has(resolve(SRC, 'CE_Application/scripting/scriptSandbox.js')) || entry === 'hostRuntime.js',
      `${entry}: the walk did not find the sandbox's front, so it is not walking what the bundler does`);
    for (const target of later) {
      const chain = [];
      for (let at = target; at && atStart.has(target); at = atStart.get(at)) chain.unshift(relative(SRC, at));
      assert.equal(atStart.has(target), false, `${entry} imports ${relative(SRC, target)} at start: ${chain.join(' -> ')}`);
    }
    for (const name of ['ses', 'quickjs-emscripten-core', '@jitl/quickjs-wasmfile-release-sync']) {
      assert.equal(packages.has(name), false, `${entry} imports ${name} at start`);
    }
    if (entry === 'player.js') {
      const atAll = importsFrom(resolve(SRC, entry));
      for (const target of later) assert.ok(atAll.has(target), `the player can still reach ${relative(SRC, target)}`);
    }
  }
});

test('the editor sees one set of entries, with the words back on them', () => {
  assert.equal(api.ALL_MEMBERS, runtime.ALL_MEMBERS);
  assert.equal(api.MEMBER_BY_ID, runtime.MEMBER_BY_ID);
  assert.equal(api.MODULES, runtime.MODULES);
  assert.equal(api.ALL_EVENTS, runtime.ALL_EVENTS);
  const written = api.API_CONTRACT;
  const same = (entries, contract, what) => {
    assert.deepEqual(entries.map((entry) => entry.id), contract.map((entry) => entry.id), `${what}: the same entries, in order`);
    contract.forEach((entry, i) => {
      for (const [key, value] of Object.entries(entry)) assert.equal(entries[i][key], value, `${what} ${entry.id}.${key}`);
    });
  };
  same(runtime.ALL_MEMBERS, written.members, 'member');
  same(runtime.MODULES, written.modules, 'module');
  same(runtime.ALL_EVENTS, written.events, 'event');
  assert.ok(api.MEMBER_BY_ID.set.summary && api.MEMBER_BY_ID.set.params[0].summary, 'set has its words');
  assert.deepEqual(runtime.VALUE_ACCESSOR_IDS, api.VALUE_ACCESSORS.map((accessor) => accessor.id));
});

// What the runtime answers from the contract, in one value. Run here (words back on) and in a process
// that never imports panelApi.js (as the player runs), the two must match: a runtime that read a word
// would answer differently in the plug-in than in the editor's Preview.
const ANSWERS = `
  const ids = r.ALL_MEMBERS.map((m) => m.id);
  const panel = { scripts: [{ source: 'ce.midi.sendCC(1, 74, 64)\\nce.anim.to("Cutoff", 1, { time = 2 })\\nsetlistNext("Songs")' }], controls: [] };
  return JSON.stringify({
    optionChecks: r.optionChecks(),
    handlers: ['any', 'webview', 'player'].map((x) => r.handlerNamesForRuntime(x)),
    webviewOnly: r.WEBVIEW_ONLY_MEMBERS, handlerNames: r.ALL_HANDLER_NAMES, memberModule: r.memberModule(),
    paths: ids.map((id) => r.memberPath(id)), values: ids.filter((id) => r.isValueMember(r.MEMBER_BY_ID[id])),
    refusals: ids.map((id) => r.refusalOf(r.MEMBER_BY_ID[id])), devices: ids.filter((id) => r.requiresDeviceHost(r.MEMBER_BY_ID[id])),
    runtimes: ['any', 'webview', 'player'].map((x) => [r.membersForRuntime(x).map((m) => m.id), r.modulesForRuntime(x).map((m) => m.id)]),
    panel: r.panelModules(panel), gate: r.moduleGateMessage('sendCC'),
    events: r.ALL_EVENTS.map((e) => [e.id, e.fn, e.group, e.payload ?? null, e.runtime ?? null]),
  });`;

test('the runtime answers the same without the words as with them', () => {
  const here = new Function('r', ANSWERS)(runtime);
  const url = new URL('../src/CE_Application/scripting/panelApiRuntime.js', import.meta.url).href;
  const there = execFileSync(process.execPath, ['--input-type=module', '-e',
    `const r = await import(${JSON.stringify(url)}); process.stdout.write((function () { ${ANSWERS} })());`], { encoding: 'utf8' });
  assert.equal(there, here);
});
