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

test('host.html still reaches them', () => {
  const host = reachable('src/hostRuntime.js');
  for (const file of hostOnly)
    assert.equal(host.has(file), true, `${path.relative(web, file)} is still HoSTage's page`);
});

test('the editor program is built without HoSTage\'s C++', () => {
  const cmake = read(path.join(repoRoot, 'CMakeLists.txt'));
  const start = cmake.indexOf('target_sources(CEditor PRIVATE');
  const sources = cmake.slice(start, cmake.indexOf('\n    )', start));
  assert.ok(start > 0);
  assert.doesNotMatch(sources, /src\/(InstrumentHost|Performance|ControlSurface)\//);

  for (const file of ['Main.cpp', 'WebViewHost.cpp', 'WebViewHost.h', 'ValueTreeBridge.cpp',
                      'ValueTreeBridge.h', 'ValueTreeBridgeHandlers.cpp', 'ValueTreeBridgeState.cpp'])
    assert.doesNotMatch(read(path.join(repoRoot, 'CE', 'src', file)),
      /#include\s+"(InstrumentHost|Performance|ControlSurface)\//, `${file} includes no HoSTage header`);
});
