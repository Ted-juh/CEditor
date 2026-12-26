import test from 'node:test';
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { listGenerators, writers } from '../../../tools/scripts/list-generators.mjs';

const root = fileURLToPath(new URL('../../../', import.meta.url));
const report = listGenerators(root);
const { order, generators, identities } = report;
const tracked = new Set(execFileSync('git', ['ls-files', '-z'], { cwd: root, encoding: 'utf8' }).split('\0'));

test('each tracked writer and npm generator has a reviewed destination or exclusion', () => {
  assert.deepEqual(report.unclassified, []);
  assert.deepEqual(report.unknownTasks, []);
  assert.deepEqual(writers(new Map([
    ['sync', 'fs.writeFileSync(file, text)'], ['async', 'await writeFile (file, text)'],
    ['read', 'readFileSync(file)'],
  ])), ['sync', 'async']);
  for (const g of generators) {
    assert.ok(tracked.has(g.file) && g.outputs.length && g.reads.length, g.file);
    for (const path of [...g.tests, ...g.outputs.filter(o => !o.includes('*'))]) {
      // Vite generates the help module locally once the help-bundle change lands.
      if (path === 'CE/web/src/CE_Application/generated/helpDocs.js' && !tracked.has(path)) {
        assert.equal(execFileSync('git', ['check-ignore', '--', path], { cwd: root, encoding: 'utf8' }).trim(), path);
      } else {
        assert.ok(tracked.has(path), path);
      }
    }
    assert.ok(g.manual ? !g.command : order.includes(g.command), g.file);
  }
  const profiles = generators.filter(g => /make-(cc-)?profiles\.mjs$/.test(g.file)).flatMap(g => g.outputs);
  assert.equal(new Set(profiles).size, profiles.length);
  assert.ok(profiles.length >= 355);
});

test('the order is reproducible, skips manual work and runs prerequisites first', () => {
  const steps = order.map(([cmd, args, cwd]) => {
    assert.ok(['node', 'npm'].includes(cmd));
    assert.ok(['.', 'CE/web'].includes(cwd));
    return args.join(' ');
  });
  assert.equal(new Set(steps).size, steps.length);
  function index(name) {
    const at = steps.findIndex(s => s.includes(name));
    assert.ok(at >= 0, name);
    return at;
  }
  for (const [first, last] of [
    ['make-schema-enums', 'emit-library'], ['make-cc-profiles', 'catalogue'],
    ['make-gaia-profile', 'make-gaia-panel'], ['make-gaia-profile', 'gen:name-vocabulary'],
    ['gen-verify-prelude', 'gen-script-modules'], ['gen:panel-validator', 'make-qa-panels'],
    ['export-control-sets', 'export-control-set-starters'], ['catalogue', 'docs:help'],
    ['docs:editor', 'docs:help'], ['docs:manual', 'docs:help'],
  ]) assert.ok(index(first) < index(last), first);
  for (const name of ['export-film-festival', 'export-song-book']) {
    assert.ok(generators.some(g => g.file.includes(name) && g.check === '--check' && g.tests.length));
    assert.ok(!steps.some(s => s.includes(name)));
  }
  for (const name of ['export-showcases', 'export-control-set-starters', 'gen-script-modules'])
    assert.match(steps[index(name)], /--import .*register-svelte/);
  assert.ok(!steps.some(s => /google-icons|import-manual|gen-manual-media/.test(s)));
});

test('the SH-201 draft builder cannot overwrite the hand-edited panels during regeneration', () => {
  const draft = generators.find(g => g.file.endsWith('/make-sh201-panel.mjs'));
  assert.ok(draft.outputs.some(p => p.includes('Roland SH-201 (hardware look)')));
  assert.equal(draft.check, '--check');
  assert.equal(draft.command, null);
  assert.ok(!order.some(([, args]) => args.includes(draft.file)));
});

test('identity inputs point to the original source text, including file extensions', () => {
  for (const { file, line, input } of identities) {
    const text = readFileSync(join(root, file), 'utf8').split('\n')[line - 1];
    assert.ok(text.includes(input), file + ':' + line);
  }
  const ofKind = kind => identities.filter(i => i.kind === kind);
  assert.ok(ofKind('seed').length >= 7);
  assert.ok(ofKind('hash').some(i => i.input.includes('starter-controls:')));
  assert.ok(ofKind('hash').some(i => i.input.includes('starter:')));
  const sheets = ofKind('filename');
  assert.ok(sheets.length >= 9);
  for (const i of sheets) assert.ok(tracked.has('CE/qa/' + i.input), i.input);
});
