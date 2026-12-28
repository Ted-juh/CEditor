import test from 'node:test';
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import path from 'node:path';
import { tmpdir } from 'node:os';
import { excluded, rehearse } from '../../../tools/scripts/mo-clean-export.mjs';

test('exclude old installers, design history and generated output only at their roots', () => {
  for (const file of ['tools/installer/CEditor.iss', 'docs/design/history.md',
    'work/component-behavior/results.json', '.vite/deps/index.js'])
    assert.equal(excluded(file), true, file);
  for (const file of ['tools/installer/CONspire.iss', 'tools/installer/HostProductTemplate.iss',
    'tools/installer/INFOrmant.iss', 'docs/design-notes.md', 'CE/web/package-lock.json',
    'work/component-behavior.md', 'CE/web/test/fixtures/docs/design/history.md'])
    assert.equal(excluded(file), false, file);
});

test('all three proposals report only and produce the same independent one-commit tree', t => {
  const temp = () => {
    const dir = mkdtempSync(path.join(tmpdir(), 'mo-source-'));
    t.after(() => rmSync(dir, { recursive: true, force: true }));
    return dir;
  };
  const source = temp();
  const git = (cwd, ...args) => execFileSync('git', args, { cwd, encoding: 'utf8' }).trim();
  git(source, 'init', '-q', '-b', 'conspire');
  const put = (name, data) => {
    const file = path.join(source, name);
    mkdirSync(path.dirname(file), { recursive: true });
    writeFileSync(file, data);
  };
  put('docs/design/example.md', 'Historical reason');
  put('app.js', "read('docs', 'design', 'example.md')\n");
  put('CE/web/package-lock.json', '{}');
  put('CE/thirdparty/webview2/LICENSE.txt', 'notice');
  put('data.bin', Buffer.alloc(1000001));
  put('.env.example', 'sample');
  const sample = 'ghp_' + 'x'.repeat(36);
  put('config.txt', sample);
  put('CE/src/Test.cpp', 'CEditor');
  put('tools/scripts/mo-convert-copies.mjs', 'CEditor');
  git(source, 'add', '-f', '.');
  git(source, 'update-index', '--chmod=+x', 'app.js');
  git(source, '-c', 'user.name=Test', '-c', 'user.email=test@example.invalid', 'commit', '-qm', 'base');
  git(source, 'update-ref', 'refs/remotes/origin/conspire', 'HEAD');
  put('app.js', 'uncommitted');
  put('local.txt', 'private');
  const before = git(source, 'status', '--porcelain');
  assert.throws(() => rehearse(source, 'unknown'), /design-refs/);
  const trees = new Set();
  for (const mode of [undefined, 'drop', 'inline']) {
    const report = rehearse(source, mode);
    const out = report.destination;
    t.after(() => rmSync(out, { recursive: true, force: true }));
    assert.equal(report.design.mode, mode ?? 'keep15');
    assert.equal(report.design.applied, false);
    assert.equal(report.design.records[0].name, 'example.md');
    assert.match(report.design.records[0].proposal, mode === 'drop' ? /drop/ : mode === 'inline' ? /reason/ : /rewrite/);
    assert.deepEqual(report.omitted, ['docs/design/example.md']);
    assert.equal(report.files, 8);
    assert.deepEqual(report.large, [{ file: 'data.bin', bytes: 1000001 }]);
    assert.deepEqual(report.oldNames.map(h => h.file), ['CE/src/Test.cpp']);
    assert.equal(report.licences.libraries.webview2.present, true);
    assert.deepEqual(report.review.map(h => h.file), ['.env.example', 'config.txt']);
    assert.equal(JSON.stringify(report).includes(sample), false);
    assert.equal(git(out, 'remote'), '');
    assert.equal(git(out, 'rev-list', '--count', '--all'), '1');
    assert.equal(git(out, 'ls-tree', 'HEAD', 'app.js'), git(source, 'ls-tree', 'HEAD', 'app.js'));
    assert.equal(git(out, 'ls-files', 'local.txt'), '');
    assert.equal(readFileSync(path.join(out, 'app.js'), 'utf8'), git(source, 'show', 'HEAD:app.js') + '\n');
    trees.add(git(out, 'rev-parse', 'HEAD^{tree}'));
  }
  assert.equal(trees.size, 1);
  assert.equal(git(source, 'status', '--porcelain'), before);
});
