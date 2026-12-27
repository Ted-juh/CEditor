// HoSTage left the editor (Modus Operandi step 6): CONspire builds without InstrumentHost,
// Performance and ControlSurface, and its page reaches none of HoSTage's own modules. HoSTage's
// standalone page (host.html) keeps all of them.
import test from 'node:test';
import assert from 'node:assert/strict';
import { existsSync, readFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const web = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const repoRoot = path.resolve(web, '..', '..');
const read = (file) => readFileSync(file, 'utf8');

/** Every module a page's entry reaches through relative imports, static or dynamic. */
function reachable(entry) {
  const seen = new Set();
  const pending = [path.join(web, entry)];
  const importRe = /(?:import|export)\s[^'"]*?from\s*['"](\.{1,2}\/[^'"]+)['"]|import\s*\(\s*['"](\.{1,2}\/[^'"]+)['"]\s*\)|import\s*['"](\.{1,2}\/[^'"]+)['"]/g;
  while (pending.length > 0) {
    const file = pending.pop();
    if (seen.has(file) || !existsSync(file) || !/\.(js|mjs|svelte)$/.test(file)) continue;
    seen.add(file);
    for (const m of read(file).matchAll(importRe)) {
      const spec = m[1] ?? m[2] ?? m[3];
      let target = path.resolve(path.dirname(file), spec);
      if (!existsSync(target) && existsSync(`${target}.js`)) target = `${target}.js`;
      pending.push(target);
    }
  }
  return seen;
}

const hostOnly = [
  'src/CE_Application/sections/InstrumentHostView.svelte',
  'src/CE_Application/stores/instrumentHost.js',
].map((file) => path.join(web, file));

test('the editor page reaches none of HoSTage\'s own modules', () => {
  const editor = reachable('src/main.js');
  assert.ok(editor.size > 500, `the walk follows the editor's imports (${editor.size} modules)`);
  for (const file of hostOnly)
    assert.equal(editor.has(file), false, `${path.relative(web, file)} is HoSTage's, not the editor's`);
});

test('the CMake guard reads every block that gives CONspire sources, and the variables in them', () => {
  const forbidden = '"${CE_ROOT}/src/InstrumentHost/RackModel.cpp"';
  const base = 'juce_add_gui_app(CONspire\n    PRODUCT_NAME "CONspire")\ntarget_sources(CONspire PRIVATE\n    "a.cpp"\n    )\n';
  const leaks = (cmake) => cmakeSourcesOf(cmake, 'CONspire').some((b) => b.includes('InstrumentHost/'));
  assert.equal(leaks(base), false);
  assert.equal(leaks(`${base}target_sources(CONspire PRIVATE ${forbidden})\n`), true, 'a second block');
  assert.equal(leaks(`${base}target_sources( CONspire\n  PRIVATE\n    ${forbidden}\n)\n`), true, 'spaced out');
  assert.equal(leaks(`set(MORE ${forbidden})\n${base}target_sources(CONspire PRIVATE \${MORE})\n`), true, 'through a variable');
  assert.equal(leaks(`set(INNER ${forbidden})\nset(OUTER \${INNER})\nlist(APPEND MORE \${OUTER})\n${base}target_sources(CONspire PRIVATE \${MORE})\n`), true,
    'through variables of variables, and list(APPEND)');
  assert.equal(leaks(`${base}target_sources(CONspirePlayer PRIVATE ${forbidden})\n`), false, 'but not another target');
});

test('host.html still reaches them', () => {
  const host = reachable('src/hostRuntime.js');
  for (const file of hostOnly)
    assert.equal(host.has(file), true, `${path.relative(web, file)} is still HoSTage's page`);
});

// Every call that gives CONspire sources (juce_add_gui_app, add_executable, each target_sources),
// with the variables they name expanded from their set() and list(APPEND) calls.
export function cmakeSourcesOf(cmake, target) {
  const callsTo = (pattern) => {
    const out = [];
    for (const m of cmake.matchAll(pattern)) {
      let depth = 0;
      for (let i = m.index; i < cmake.length; i += 1) {
        if (cmake[i] === '(') depth += 1;
        else if (cmake[i] === ')' && (depth -= 1) === 0) { out.push(cmake.slice(m.index, i + 1)); break; }
      }
    }
    return out;
  };
  const name = target.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
  const blocks = callsTo(new RegExp(`\\b(?:juce_add_gui_app|add_executable|target_sources)\\s*\\(\\s*${name}(?=[\\s)])`, 'g'));
  const seen = new Set();
  const expand = (text) => {
    for (const [, variable] of text.matchAll(/\$\{(\w+)\}/g)) {
      if (seen.has(variable)) continue;
      seen.add(variable);
      for (const def of callsTo(new RegExp(`\\b(?:set|list)\\s*\\(\\s*(?:APPEND\\s+)?${variable}(?=[\\s)])`, 'g'))) {
        blocks.push(def);
        expand(def);
      }
    }
  };
  for (const block of [...blocks]) expand(block);
  return blocks;
}

test('the editor program is built without HoSTage\'s C++', () => {
  const cmake = read(path.join(repoRoot, 'CMakeLists.txt'));
  const blocks = cmakeSourcesOf(cmake, 'CONspire');
  assert.ok(blocks.some((b) => b.startsWith('juce_add_gui_app')) && blocks.some((b) => b.startsWith('target_sources')));
  for (const block of blocks)
    assert.doesNotMatch(block, /src\/(InstrumentHost|Performance|ControlSurface)\//, block.slice(0, 80));

  for (const file of ['Main.cpp', 'WebViewHost.cpp', 'WebViewHost.h', 'ValueTreeBridge.cpp',
                      'ValueTreeBridge.h', 'ValueTreeBridgeHandlers.cpp', 'ValueTreeBridgeState.cpp'])
    assert.doesNotMatch(read(path.join(repoRoot, 'CE', 'src', file)),
      /#include\s+"(InstrumentHost|Performance|ControlSurface)\//, `${file} includes no HoSTage header`);
});
