// The rename script (Modus Operandi, step 5, item 1), run on a small repository of its own: what it
// changes, what it renames with git, and what it leaves for a person (plan 8.2).
import test from 'node:test';
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { mkdtempSync, mkdirSync, readFileSync, writeFileSync, existsSync, rmSync } from 'node:fs';
import os from 'node:os';
import path from 'node:path';

import { survey, surveyFile } from '../../../tools/scripts/rename-survey.mjs';
import { plan, apply, replacementFor, rewriteText, preflight, VENDORED_HEADERS } from '../../../tools/scripts/rename-apply.mjs';

function repoWith(files) {
  const dir = mkdtempSync(path.join(os.tmpdir(), 'rename-apply-'));
  for (const [file, text] of Object.entries(files)) {
    mkdirSync(path.dirname(path.join(dir, file)), { recursive: true });
    writeFileSync(path.join(dir, file), text);
  }
  const git = (...args) => execFileSync('git', args, { cwd: dir, stdio: 'pipe' });
  git('init', '-q');
  git('add', '-A');
  git('-c', 'user.email=t@t', '-c', 'user.name=t', 'commit', '-q', '-m', 'start');
  return dir;
}

const files = {
  'CE/panels/Synths/GAIA.cepanel': '{\n  "minCEditorVersion": "0.3",\n  "manufacturerCode": "Tdjh",\n  "type": "ceditor-controlset"\n}\n',
  'CE/src/Thing.cpp': 'namespace ceditor { auto name = "CEditor"; auto company = "Tedjuh-inc"; int TedjuhCount = 0; }\n// PanicEditor stays\n',
  'README.md': 'CEditor lives at https://github.com/Ted-juh/CEditor\n',
  'CMakeLists.txt': 'project(CEditor VERSION 0.3.2)\nadd_executable(CEditorPluginWorkerProtocolTests x.cpp)\nadd_executable(CEditorCtrl49ReducerTests y.cpp)\noption(CEDITOR_REAL_VST_SMOKE "x" OFF)\n',
  'CE/profiles/test/gaia.ceditor-device.json': '{ "minCEditorVersion": "1" }\n',
  'docs/design/old.md': 'CEditor did this, in October.\n',
  'tools/scripts/mo-convert-copies.mjs': "const FROM = '.cepanel';\n",
};

test('it changes the text 8.1 renames and leaves what 8.2 says a person decides', () => {
  const dir = repoWith(files);
  try {
    const work = plan(survey(dir));
    const left = apply(dir, work, {}, { write: true });
    const read = (f) => readFileSync(path.join(dir, f), 'utf8');

    assert.ok(existsSync(path.join(dir, 'CE/panels/Synths/GAIA.conspire')), 'renamed');
    assert.ok(!existsSync(path.join(dir, 'CE/panels/Synths/GAIA.cepanel')));
    const status = execFileSync('git', ['status', '--porcelain'], { cwd: dir }).toString();
    assert.match(status, /^R. +CE\/panels\/Synths\/GAIA\.cepanel -> CE\/panels\/Synths\/GAIA\.conspire/m, 'with git, so history follows');

    const panel = read('CE/panels/Synths/GAIA.conspire');
    assert.match(panel, /"minVersion": "0\.3"/);
    assert.match(panel, /"manufacturerCode": "MdOp"/);
    assert.match(panel, /"type": "mo-controlset"/);

    const cpp = read('CE/src/Thing.cpp');
    assert.match(cpp, /namespace conspire \{ auto name = "CONspire"; auto company = "Modus Operandi";/);
    assert.match(cpp, /int TedjuhCount = 0/, 'a space is never put inside an identifier');
    assert.match(cpp, /PanicEditor stays/);
    assert.ok(left.some((h) => h.why === 'a space inside an identifier'));

    assert.equal(read('README.md'), 'CONspire lives at https://github.com/Ted-juh/CEditor\n', 'the address stays; the name before it changes');
    assert.match(read('CMakeLists.txt'), /^project\(CONspire VERSION 0\.3\.2\)$/m, 'the version line changes with the two that read it');
    assert.match(read('CMakeLists.txt'), /add_executable\(CEditorPluginWorkerProtocolTests/, 'the HoSTage-only target is undecided');
    assert.equal(read('docs/design/old.md'), files['docs/design/old.md'], 'a record is not changed unless decided');
    assert.equal(read('tools/scripts/mo-convert-copies.mjs'), files['tools/scripts/mo-convert-copies.mjs'], 'the converter keeps its input names');

    assert.ok(existsSync(path.join(dir, 'CE/profiles/test/gaia.mo-device.json')), 'a generated file is renamed, so its history follows');
    assert.equal(read('CE/profiles/test/gaia.mo-device.json'), files['CE/profiles/test/gaia.ceditor-device.json'], 'but its text waits for its generator');
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});

test('the decisions file settles cant-tell hits: a record to change, and HoSTage-only names', () => {
  const dir = repoWith(files);
  try {
    const decisions = { change: ['docs/design/old.md'],
                        hostage: ['CEditorPluginWorkerProtocolTests', 'CEditorCtrl49ReducerTests', 'CEDITOR_REAL_VST_SMOKE'] };
    apply(dir, plan(survey(dir), decisions), decisions, { write: true });
    const read = (f) => readFileSync(path.join(dir, f), 'utf8');
    assert.equal(read('docs/design/old.md'), 'CONspire did this, in October.\n');
    assert.match(read('CMakeLists.txt'), /add_executable\(HoSTagePluginWorkerProtocolTests x\.cpp\)/);
    assert.match(read('CMakeLists.txt'), /add_executable\(HoSTageCtrl49ReducerTests y\.cpp\)/);
    assert.match(read('CMakeLists.txt'), /option\(HOSTAGE_REAL_VST_SMOKE /);
    assert.match(read('CMakeLists.txt'), /^project\(CONspire VERSION/m);
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});

test('without --write nothing changes', () => {
  const dir = repoWith(files);
  try {
    apply(dir, plan(survey(dir)), {}, { write: false });
    assert.equal(execFileSync('git', ['status', '--porcelain'], { cwd: dir }).toString(), '');
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a HoSTage-only name is found in any case', () => {
  const decisions = { hostage: ['CEditorPluginScanner'] };
  const line = "(n) => n.toLowerCase() === 'ceditorpluginscanner.exe'";
  const hits = surveyFile('tools/scripts/build-host-product.mjs', line);
  assert.equal(rewriteText(line, hits.map((h) => ({ ...h, line: 1 })), decisions).text,
    "(n) => n.toLowerCase() === 'hostagepluginscanner.exe'");
});

test('protected and undecided hits are never replaced', () => {
  assert.deepEqual(replacementFor({ verdict: 'must-not-change', form: 'CEditor', to: 'CONspire' }, ''), { leave: 'protected' });
  assert.deepEqual(replacementFor({ verdict: 'cant-tell', form: 'CEditor', to: 'CONspire', file: 'x' }, ''), { leave: 'undecided' });
});

test('the decisions file names only files that exist and names the survey asks about', async () => {
  const repo = path.resolve(import.meta.dirname, '..', '..', '..');
  const decisions = JSON.parse(readFileSync(path.resolve(import.meta.dirname, '../../../tools/scripts/rename-decisions.json'), 'utf8'));
  for (const file of decisions.change) assert.ok(existsSync(path.join(repo, file)), file);
  for (const name of decisions.hostage) assert.match(name, /^(CEditor|CEDITOR)/, name);
  assert.ok(!decisions.hostage.includes('CEditor'), 'the product itself is never HoSTage-only');
  const { classify } = await import('../../../tools/scripts/rename-survey.mjs');
  assert.equal(classify('tools/scripts/rename-decisions.json', '"CEditorPluginWorker"', { form: 'CEditor', at: 1 }).verdict,
    'must-not-change', 'the decisions file keeps the old names it decides about');
});

test('no decision reaches a protected hit, the real decisions file included', () => {
  const repo = path.resolve(import.meta.dirname, '..', '..', '..');
  const decisions = JSON.parse(readFileSync(path.resolve(import.meta.dirname, '../../../tools/scripts/rename-decisions.json'), 'utf8'));
  const all = survey(repo);
  for (const file of ['tools/scripts/rename-decisions.json', 'CE/web/test/renameApply.test.js', 'tools/scripts/rename-apply.mjs']) {
    const text = readFileSync(path.join(repo, file), 'utf8');
    const hits = all.filter((h) => h.file === file && h.kind === 'text');
    assert.ok(hits.length > 0, file);
    assert.equal(rewriteText(text, hits, decisions).text, text, `${file} is left as it is`);
  }
  assert.deepEqual(replacementFor({ verdict: 'must-not-change', form: 'CEditor', to: 'CONspire', compound: 'CEditor' }, '',
                                  { hostage: ['CEditor'] }), { leave: 'protected' });
});

test('moves are checked before anything is written', () => {
  // Only the destinations differ by case. Both sources must coexist on Windows.
  const dir = repoWith({ 'CEditor/data.cepanel': '{}\n', 'a/first.cepanel': '{}\n', 'a/second.cepanel': '{}\n', 'b/Y.cepanel': '{}\n', 'b/Y.conspire': '{}\n' });
  try {
    const problems = preflight(dir, [{ from: 'a/first.cepanel', to: 'a/X.conspire' }, { from: 'a/second.cepanel', to: 'a/x.conspire' },
                                     { from: 'b/Y.cepanel', to: 'b/Y.conspire' }]);
    assert.equal(problems.length, 2, problems.join('\n'));
    assert.ok(problems.some(problem => problem.includes('would both become a/x.conspire')));
    assert.throws(() => apply(dir, { edits: [{ file: 'CEditor/data.cepanel', hits: [] }],
                                     moves: [{ from: 'b/Y.cepanel', to: 'b/Y.conspire' }] }, {}, { write: true }), /REFUSED before any change/);
    assert.equal(execFileSync('git', ['status', '--porcelain'], { cwd: dir }).toString(), '', 'nothing changed');
    for (const remove of [['CE/src/'], ['.vite/deps/x.js'], ['.vite']])
      assert.throws(() => apply(dir, { edits: [], moves: [] }, { remove }, { write: true }), /only "\.vite\/"/, remove[0]);
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a file in a renamed folder gets its new parent', () => {
  const dir = repoWith({ 'CEditor/data.cepanel': '{}\n' });
  try {
    apply(dir, plan(survey(dir)), {}, { write: true });
    assert.ok(existsSync(path.join(dir, 'CONspire/data.conspire')));
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});

test('every ceditor:: name in the vendored patches is declared in a header that gets the alias', () => {
  const repo = path.resolve(import.meta.dirname, '..', '..', '..');
  const vendored = execFileSync('git', ['grep', '-h', '-o', '-E', 'ceditor::[A-Za-z0-9_]+', '--', 'JUCE/include', 'CE/thirdparty'], { cwd: repo })
    .toString().trim().split('\n').map((s) => s.slice('ceditor::'.length));
  assert.ok(vendored.length > 0);
  const headers = VENDORED_HEADERS.map((f) => readFileSync(path.join(repo, f), 'utf8')).join('\n');
  for (const name of new Set(vendored)) assert.match(headers, new RegExp(`\\b${name}\\b`), name);
  const [hit] = survey(repo).filter((h) => h.compound === 'CEDITOR_SIDECAR_IDENTITY');
  assert.equal(hit.verdict, 'must-not-change');
});

test('a value worked out from a name follows it on its line, and only there', async () => {
  const { surveyFile } = await import('../../../tools/scripts/rename-survey.mjs');
  const { rewriteText } = await import('../../../tools/scripts/rename-apply.mjs');
  const file = 'CE/tests/PanelIdentitySidecarTests.cpp';
  const text = [
    '        check (ceditor::exporter::fourccFromCode ("Tdjh") == 0x54646A68u, "  \'Tdjh\' -> 0x54646A68");',
    '        const auto id = juce::VST3ClientExtensions::convertJucePluginId (0x54646A68u, 0x43657031u,',
    '        check (lv2.uri == "urn:ceditor:com.tedjuh.gaia-filter.983f0fe7", "  pinned");',
    "  assert.match(id.clapId, /^com\\.tedjuh\\.gaia-filter\\.[0-9a-f]{8}$/,",
    '    "contributors": ["@tedjuh"],',
  ].join('\n');
  const hits = text.split('\n').flatMap((l, i) => surveyFile(file, l).map((h) => ({ ...h, line: i + 1 })));
  const out = rewriteText(text, hits).text.split('\n');
  assert.equal(out[0], '        check (conspire::exporter::fourccFromCode ("MdOp") == 0x4D644F70u, "  \'MdOp\' -> 0x4D644F70");');
  assert.match(out[1], /0x54646A68u/, 'no code on the line: the packing test stays as it is');
  assert.match(out[2], /"urn:conspire:com\.modus-operandi\.gaia-filter\.983f0fe7"/);
  assert.match(out[3], /\^com\\\.modus-operandi\\\.gaia-filter/, 'the slug inside a regular expression');
  assert.match(out[4], /@tedjuh/, 'a person keeps their name');
});

test('a dated section a decision keeps stays as written, found by its text', async () => {
  const { keptLines, rewriteText } = await import('../../../tools/scripts/rename-apply.mjs');
  const { surveyFile } = await import('../../../tools/scripts/rename-survey.mjs');
  const file = 'docs/design/x.md';
  const text = ['# CEditor now', 'CEditor was', 'still CEditor', 'CEditor again', '## Open', 'CEditor later'].join('\n');
  const decisions = { change: [file], keep: [{ file, from: 'CEditor was', to: 'still' }, { file, from: '## Open', to: 'end' }] };
  assert.deepEqual([...keptLines(file, text.split('\n'), decisions)], [2, 3, 5, 6]);
  const hits = text.split('\n').flatMap((l, i) => surveyFile(file, l).map((h) => ({ ...h, line: i + 1 })));
  const out = rewriteText(text, hits, decisions).text.split('\n');
  assert.deepEqual(out, ['# CONspire now', 'CEditor was', 'still CEditor', 'CONspire again', '## Open', 'CEditor later']);
  assert.throws(() => keptLines(file, ['a'], { keep: [{ file, from: 'missing' }] }), /is not a line/);

  // Every section the real decisions keep is found in its document.
  const decided = JSON.parse(readFileSync(path.resolve(import.meta.dirname, '../../../tools/scripts/rename-decisions.json'), 'utf8'));
  for (const k of decided.keep ?? [])
    assert.ok(keptLines(k.file, readFileSync(path.resolve(import.meta.dirname, '../../..', k.file), 'utf8').split('\n'), { keep: [k] }).size > 0, k.from);
});

test('rename-run runs the steps in the order the rename needs, each of them a script that exists', async () => {
  const { STEPS } = await import('../../../tools/scripts/rename-run.mjs');
  const root = path.resolve(import.meta.dirname, '../../..');
  assert.deepEqual(STEPS.map((s) => s[0]), ['names and generators', 'data folders and AppId', 'release notes', 'help bundle']);
  for (const [, , args, cwd] of STEPS.slice(0, 2)) assert.ok(existsSync(path.join(root, cwd, args[0])), args[0]);
  assert.deepEqual(STEPS[0][2].slice(1), ['--write', '--regenerate']);
  const pkg = JSON.parse(readFileSync(path.join(root, 'CE/web/package.json'), 'utf8'));
  assert.ok(pkg.scripts['docs:help'], 'CE/web has docs:help');
});

test('the release note goes in once, before the install notes, in the new names', async () => {
  const { addReleaseNote, RELEASE_NOTE } = await import('../../../tools/scripts/rename-run.mjs');
  const dir = mkdtempSync(path.join(os.tmpdir(), 'release-note-'));
  writeFileSync(path.join(dir, 'RELEASE-NOTES.md'), '# CONspire 0.2.0 — beta\n\nIntro.\n\n## Three things to know before you install\n\nOne.\n');
  assert.equal(addReleaseNote(dir), true);
  assert.equal(addReleaseNote(dir), false, 'a second run adds nothing');
  const text = readFileSync(path.join(dir, 'RELEASE-NOTES.md'), 'utf8');
  assert.ok(text.indexOf('## Coming from CEditor') < text.indexOf('## Three things'));
  assert.match(RELEASE_NOTE, /does not open files saved by CEditor/);
  assert.match(RELEASE_NOTE, /Remove CEditor first/);
  assert.match(RELEASE_NOTE, /mo-convert-copies\.mjs/);
  writeFileSync(path.join(dir, 'RELEASE-NOTES.md'), '# x\n');
  assert.throws(() => addReleaseNote(dir), /Three things/);
  const { surveyFile } = await import('../../../tools/scripts/rename-survey.mjs');
  for (const line of RELEASE_NOTE.split('\n').filter((l) => /CEditor/.test(l)))
    assert.ok(surveyFile('RELEASE-NOTES.md', line).every((h) => h.verdict === 'must-not-change'), line);
  rmSync(dir, { recursive: true, force: true });
});
