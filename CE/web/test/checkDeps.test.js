// checkDeps.test.js — what `runAll.mjs --changed` skips on (browser-checks/checkDeps.mjs).
//
// A check is skipped only when nothing it read has changed since it passed, so the two ways to get
// this wrong are not symmetrical: reading too much costs a run, reading too little passes a change
// nothing checked. Most of what is held here is the second kind — a file the check ran code in
// counted whole, a worker's file counted whole, a written file not counted as read, a change to what
// a module does as it loads never taken for a change to a function nobody called.

import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import path from 'node:path';

const stateDir = mkdtempSync(path.join(tmpdir(), 'ce-check-state-'));
process.env.CONSPIRE_CHECK_STATE_DIR = stateDir;
const {
  GLOBAL_DEPS, REPO_ROOT, depName, depsOf, fingerprint, forget, loadState, recordPass, saveState, shapeOf, whyRun,
} = await import('../browser-checks/checkDeps.mjs');
test.after(() => rmSync(stateDir, { recursive: true, force: true }));

const abs = (name) => path.join(REPO_ROOT, name);
const fsUrl = (name) => `/@fs/${abs(name).split(path.sep).join('/').replace(/^\//, '')}`;

test('a path is named from the repository, and what is not an input is not named', () => {
  assert.equal(depName(abs('CE/web/src/main.js')), 'CE/web/src/main.js');
  assert.equal(depName(abs('CE/web/node_modules/vite/index.js')), null);
  assert.equal(depName(abs('CE/web/browser-checks/.state/state.json')), null);
  assert.equal(depName(abs('work/component-behavior/results.json')), null);
  assert.equal(depName(path.resolve(REPO_ROOT, '..', 'elsewhere.txt')), null);
});

test('what a check read: its own reads, its folders and what it was served, less what it wrote', () => {
  const record = [
    `r ${abs('CE/panels/Components/Envelope/Envelope Play.conspire')}`,
    `d ${abs('CE/panels/Components/Envelope')}`,
    `r ${abs('CE/web/browser-checks/out.json')}`,
    `w ${abs('CE/web/browser-checks/out.json')}`,
    `r ${abs('CE/web/node_modules/vite/dist/node/index.js')}`,
    'not a line',
  ].join('\n');
  const deps = depsOf(record, [abs('CE/web/index.html')]);
  assert.ok(deps.includes('CE/panels/Components/Envelope/Envelope Play.conspire'));
  assert.ok(deps.includes('dir:CE/panels/Components/Envelope'));
  assert.ok(deps.includes('CE/web/index.html'));
  assert.ok(!deps.includes('CE/web/browser-checks/out.json'), 'its own output is not an input');
  assert.ok(!deps.some((dep) => dep.includes('node_modules')), 'package-lock.json stands for the packages');
  for (const dep of GLOBAL_DEPS) assert.ok(deps.includes(dep), `${dep} is always a dependency`);
  assert.deepEqual(deps, [...deps].sort());
});

test('a file the check ran code in counts whole; one it only loaded counts by its shape', () => {
  const served = ['src/ran.js', 'src/idle.js', 'src/data.js', 'src/style.css', 'src/worker.js', 'src/both.js', 'src/silent.js']
    .map((name) => abs(`CE/web/${name}`));
  served.push(abs('tools/ctrl49/live.js'));
  const record = [
    'c ran 4 /src/ran.js',
    'c idle 3 /src/idle.js',
    'c idle 0 /src/data.js',
    'c idle 2 /src/worker.js',
    'c idle 2 /src/both.js',
    'c ran 1 /src/both.js',
    `c idle 2 ${fsUrl('tools/ctrl49/live.js')}`,
  ].join('\n');
  const deps = depsOf(record, served, [abs('CE/web/src/worker.js')]);
  assert.ok(deps.includes('CE/web/src/ran.js'));
  assert.ok(deps.includes('shape:CE/web/src/idle.js'));
  assert.ok(!deps.includes('CE/web/src/idle.js'));
  assert.ok(deps.includes('CE/web/src/data.js'), 'nothing but data: every change counts');
  assert.ok(deps.includes('CE/web/src/style.css'), 'no coverage: whole');
  assert.ok(deps.includes('CE/web/src/silent.js'), 'served with no coverage at all: whole');
  assert.ok(deps.includes('CE/web/src/worker.js'), "the page's coverage cannot see a worker run it");
  assert.ok(deps.includes('CE/web/src/both.js'), 'ran in any of its loads: whole');
  assert.ok(deps.includes('shape:tools/ctrl49/live.js'), 'outside CE/web, by its /@fs/ address');
});

test('a module with its function bodies left out', () => {
  const base = [
    "import { b } from './b.js';",
    "import a from './a.js';",
    'export const LIMIT = 3;',
    'export function f(x = LIMIT) { return x + 1; }',
    'const g = (y) => y * 2;',
    'export class C { method() { return 1; } static field = 2; }',
    'export const table = { read() { return 0; }, size: 4 };',
    'register(f);',
  ].join('\n');
  const same = (a, b) => shapeOf('m.js', a) === shapeOf('m.js', b);
  const edit = (from, to) => base.replace(from, to);
  assert.ok(same(base, edit('return x + 1;', 'return x + 2; /* changed */')), 'a function body');
  assert.ok(same(base, edit('y * 2', 'y * 3')), 'a concise arrow body');
  assert.ok(same(base, edit('method() { return 1; }', 'method() { return this.other(); }')), 'a method body');
  assert.ok(same(base, edit('read() { return 0; }', 'read() { return 9; }')), "an object method's body");
  assert.ok(same(base, `${base}\n// a comment at the end`), 'a comment between statements');
  assert.ok(same(base, edit("import { b } from './b.js';\nimport a from './a.js';", "import a from './a.js';\nimport { b } from './b.js';")),
    'the order of imports');
  assert.ok(!same(base, edit('LIMIT = 3', 'LIMIT = 4')), 'a constant');
  assert.ok(!same(base, edit('x = LIMIT', 'x = 5')), 'a default parameter');
  assert.ok(!same(base, edit('static field = 2', 'static field = 3')), 'a class field');
  assert.ok(!same(base, edit('size: 4', 'size: 5')), 'an object property');
  assert.ok(!same(base, edit('register(f);', 'register(g);')), 'what runs as it loads');
  assert.ok(!same(base, `import './side.js';\n${base}`), 'an import');
  assert.equal(shapeOf('m.js', 'this is not ( javascript'), null, 'what cannot be parsed is taken whole');
  assert.equal(shapeOf('m.ts', base), null, 'TypeScript is taken whole');
  assert.equal(shapeOf('m.json', '{}'), null);
});

test('a component never drawn: its module script, its imports and its global styles', () => {
  const base = [
    '<script module>export const KIND = "dial";</script>',
    '<script>',
    "  import Part from './Part.svelte'; import { tick } from 'svelte';",
    '  let { value } = $props();',
    '</script>',
    '<div class="dial">{value}</div>',
    '<style>.dial { color: red; }</style>',
  ].join('\n');
  const same = (a, b) => shapeOf('Dial.svelte', a) === shapeOf('Dial.svelte', b);
  assert.ok(same(base, base.replace('$props();', '$props();\n  const twice = value * 2;')), 'instance code');
  assert.ok(same(base, base.replace('{value}</div>', '{value}!</div>')), 'markup');
  assert.ok(same(base, base.replace('color: red', 'color: blue')), 'scoped styles');
  assert.ok(!same(base, base.replace('"dial"', '"fader"')), 'the module script');
  assert.ok(!same(base, base.replace("from 'svelte';", "from 'svelte'; import x from './x.js';")),
    'a second import on the same line');
  assert.ok(!same(base, base.replace('.dial { color: red; }', ':global(body) { color: red; }')),
    'a global rule, which loading the module injects');
});

test('fingerprints: of content, of a folder by its names, of a shape, and of what is gone', () => {
  assert.match(fingerprint('CE/web/package.json'), /^[\w-]{16}$/);
  assert.match(fingerprint('dir:CE/web/browser-checks'), /^[\w-]{16}$/);
  assert.match(fingerprint('shape:CE/web/browser-checks/checkDeps.mjs'), /^s[\w-]{16}$/);
  assert.equal(fingerprint('CE/web/no-such-file.js'), 'missing');
  assert.equal(fingerprint('shape:CE/web/no-such-file.js'), 'missing');
  assert.equal(fingerprint('CE/web'), 'not a file');
  assert.equal(fingerprint('env:node'), `${process.version} ${process.platform} ${process.arch}`);
});

test('why a check runs, and when it does not', () => {
  const today = Date.parse('2026-12-10T12:00:00Z');
  const at = new Date(today - 3600_000).toISOString();
  const real = (dep) => [dep, fingerprint(dep)];
  const state = {
    checks: {
      fresh: { at, deps: Object.fromEntries([real('CE/web/package.json'), real('shape:CE/web/browser-checks/checkDeps.mjs')]) },
      old: { at: new Date(today - 9 * 86400_000).toISOString(), deps: Object.fromEntries([real('CE/web/package.json')]) },
      one: { at, deps: { 'CE/web/package.json': 'stale' } },
      many: { at, deps: { 'CE/web/a.js': 'x', 'shape:CE/web/src/b.js': 'x', 'CE/web/c.js': 'x', 'CE/web/package.json': fingerprint('CE/web/package.json') } },
    },
  };
  assert.equal(whyRun(state, 'fresh', new Map(), { today }), null);
  assert.deepEqual(whyRun(state, 'never', new Map(), { today }), { reason: 'has not passed here', refresh: false });
  assert.deepEqual(whyRun(state, 'old', new Map(), { today }), { reason: 'last passed 9 days ago', refresh: true });
  assert.equal(whyRun(state, 'old', new Map(), { today, maxAgeDays: 10 }), null);
  assert.deepEqual(whyRun(state, 'one', new Map(), { today }), { reason: 'package.json changed', refresh: false });
  assert.deepEqual(whyRun(state, 'many', new Map(), { today }), { reason: 'a.js, shape:src/b.js and 1 more changed', refresh: false });
});

test('a new browser or Node only refreshes; a changed input on top of it must run', () => {
  const at = new Date().toISOString();
  const pkg = ['CE/web/package.json', fingerprint('CE/web/package.json')];
  const state = {
    checks: {
      browser: { at, deps: Object.fromEntries([pkg, ['env:browser', 'an older Chrome']]) },
      both: { at, deps: Object.fromEntries([['CE/web/package.json', 'stale'], ['env:node', 'v20']]) },
    },
  };
  assert.deepEqual(whyRun(state, 'browser'), { reason: 'the browser or Node is not the one it passed on', refresh: true });
  assert.deepEqual(whyRun(state, 'both'), { reason: 'package.json changed', refresh: false });
});

test('the state survives a save, keeps passes, and forgets a failure', () => {
  const state = loadState();
  assert.deepEqual(state, { checks: {}, seconds: {} });
  recordPass(state, 'first', ['CE/web/package.json', 'dir:CE/web/browser-checks']);
  recordPass(state, 'second', ['CE/web/package.json']);
  state.seconds = { first: 40, second: 12, failed: 90 };
  saveState(state);
  const again = loadState();
  assert.deepEqual(again.seconds, { first: 40, second: 12, failed: 90 }, 'kept for a check that failed too');
  assert.deepEqual(Object.keys(again.checks).sort(), ['first', 'second']);
  assert.equal(again.checks.first.deps['CE/web/package.json'], fingerprint('CE/web/package.json'));
  assert.equal(whyRun(again, 'first'), null);
  forget(again, 'second');
  saveState(again);
  assert.deepEqual(Object.keys(loadState().checks), ['first']);
});
