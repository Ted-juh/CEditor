// The rename survey (Modus Operandi, step 5): it finds the old names, and only them, and sorts each
// hit as plan 8.1 and 8.2 say. It changes nothing; the rename itself is a later commit.
import test from 'node:test';
import assert from 'node:assert/strict';
import path from 'node:path';
import { copyFileSync, mkdirSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { execFileSync, spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

import {
  hitsIn, renamedPath, reservedPart, surveyFile, classify, survey, RENAMES,
} from '../../../tools/scripts/rename-survey.mjs';

const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..', '..');
const forms = (text) => hitsIn(text).map((h) => h.form);
const one = (file, line) => {
  const [hit] = hitsIn(line);
  return classify(file, line, hit);
};

test('the three cases are separate exact forms, and PanicEditor is not one (8.2)', () => {
  assert.deepEqual(forms('CEditor ceditor CEDITOR'), ['CEditor', 'ceditor', 'CEDITOR']);
  assert.deepEqual(forms('PanicEditor KineticEditor MusicEditor'), []);
  assert.deepEqual(forms('voiceditor spliceditor'), [], 'lower case with a letter before it is a word, not the name');
  assert.deepEqual(forms('Ceditor cEditor CEditoR'), [], 'mixed case is not a form the plan renames');
});

test('names inside longer names are found, and the longest form wins', () => {
  assert.deepEqual(forms('minCEditorVersion'), ['minCEditorVersion']);
  assert.deepEqual(forms('"\\nCEditor'), ['CEditor'], 'after an escape');
  assert.deepEqual(forms('x.ceditor-device.json'), ['.ceditor-device.json']);
  assert.deepEqual(forms('a.cepanelpkg b.cepanel'), ['.cepanelpkg', '.cepanel']);
  assert.deepEqual(forms('CEditorPluginWorker.exe'), ['CEditorPluginWorker']);
  assert.deepEqual(forms('"type": "ceditor-animation-preset"'), ['ceditor-animation-preset']);
  assert.deepEqual(forms('%APPDATA%\\CEditorInstrumentHost\\'), ['CEditorInstrumentHost']);
  const [hit] = hitsIn('CEditorInstrumentHostServiceTests');
  assert.equal(hit.form, 'CEditor', 'the data folder\'s name is a whole word; inside a target it is the prefix');
  assert.equal(hit.compound, 'CEditorInstrumentHostServiceTests');
});

test('file types and format tags end at a word\'s end, and each tag has its own entry', () => {
  assert.equal(renamedPath('Piano.cepanelled .ceanimation'), 'Piano.cepanelled .ceanimation');
  assert.deepEqual(forms('"format": "ceditor-panel"'), ['ceditor-panel']);
  assert.deepEqual(forms('"format": "ceditor-component-library"'), ['ceditor-component-library']);
  assert.deepEqual(forms('"type": "ceditor-component"'), ['ceditor-component']);
  assert.equal(hitsIn('"ceditor-panel"')[0].to, 'mo-panel');
  assert.equal(hitsIn('"ceditor-component-library"')[0].to, 'mo-component-library');
  assert.deepEqual(forms('ceditor-panel-x'), ['ceditor'], 'not the tag: only the product name in it');
});

test('only the address itself is protected, not the rest of its line', () => {
  const hits = surveyFile('README.md', 'CEditor https://github.com/Ted-juh/CEditor');
  assert.deepEqual(hits.map((h) => h.verdict), ['must-change', 'must-not-change']);
  const ns = surveyFile('CE/web/src/x.js', "// CEditor layers: 'https://github.com/Ted-juh/CEditor/ns/layers/1.0/'");
  assert.deepEqual(ns.map((h) => h.verdict), ['must-change', 'must-not-change']);
  assert.match(ns[1].reason, /namespace/);
});

test('the converter, the survey and their tests keep the old names', () => {
  for (const file of ['tools/scripts/mo-convert-copies.mjs', 'tools/scripts/rename-survey.mjs',
                      'tools/scripts/mo-old-traces.mjs', 'CE/web/test/moOldTraces.test.js',
                      'CE/web/test/moConvertCopies.test.js', 'CE/web/test/renameSurvey.test.js',
                      'CE/web/test/fixtures/mo-convert/a.cepanel'])
    assert.equal(one(file, "const OLD = '.cepanel';").verdict, 'must-not-change', file);
});

test('a renamed path follows 8.1, and a reserved Windows name is caught (8.2: never con)', () => {
  assert.equal(renamedPath('CE/panels/Roland/GAIA.cepanel'), 'CE/panels/Roland/GAIA.conspire');
  assert.equal(renamedPath('CE/profiles/test/roland-gaia.ceditor-device.json'), 'CE/profiles/test/roland-gaia.mo-device.json');
  assert.equal(renamedPath('tools/installer/CEditor.iss'), 'tools/installer/CONspire.iss');
  assert.equal(renamedPath('build-ceditor.cmd'), 'build-conspire.cmd');
  assert.equal(reservedPart('a/con.json'), 'con.json');
  assert.equal(reservedPart('a/CON'), 'CON');
  assert.equal(reservedPart('a/nul.txt/b'), 'nul.txt');
  assert.equal(reservedPart('a/conspire.json'), null);
  assert.equal(reservedPart('a/console/b'), null);
  // If 8.1 ever shortened CEditor to "con", the survey would say so before any file is renamed.
  const [hit] = surveyFile('CEditor', null);
  assert.equal(hit.reserved, null);
});

test('each kind of place gets the verdict the plan gives it', () => {
  assert.equal(surveyFile('README.md', 'git clone https://github.com/Ted-juh/CEditor.git')[0].verdict, 'must-not-change');
  assert.match(surveyFile('CE/web/src/x.js', "const NS = 'https://github.com/Ted-juh/CEditor/ns/layers/1.0/';")[0].reason, /namespace/);
  const [update] = surveyFile('CE/src/UpdateCheck.h', '"repos/Ted-juh/CEditor/releases/latest"');
  assert.deepEqual([update.verdict, update.group], ['cant-tell', 'update-check']);
  assert.equal(one('docs/design/modus-operandi-modules.md', 'Product `CEditor`').verdict, 'must-not-change');
  assert.equal(one('docs/design/old-plan.md', 'CEditor did this').verdict, 'cant-tell', 'a record or a current document: a person decides');
  assert.equal(one('CE/profiles/test/x.ceditor-device.json', '"minCEditorVersion": "1"').group, 'generated');
  for (const file of ['CE/profiles/test/test-cc-synth.ceditor-device.json', 'CE/profiles/test/roland-gaia.ceditor-device.json',
                      'CE/web/src/CE_Application/generated/dpd/emit-legacy-core.mjs', 'docs/device-profile-library.md'])
    assert.notEqual(one(file, '"minCEditorVersion": "1"').group, 'generated', `${file}: no generator writes it`);
  assert.equal(one('CE/web/src/CE_Application/generated/helpDocs.js', 'Copyright CEditor').group, 'generated',
    'a generated file is changed through its generator, even where it quotes a copyright line');
  assert.equal(one('CMakeLists.txt', 'project(CEditor VERSION 0.3.2)').group, 'version');
  assert.equal(one('CE/web/vite.config.js', String.raw`cmake.match(/project\s*\(\s*CEditor\s+VERSION\s+([0-9.]+)\s*\)/)`).group, 'version');
  assert.equal(one('tools/scripts/package-installer.ps1', String.raw`-Pattern 'project\s*\(\s*CEditor\s+VERSION'`).group, 'version');
  assert.equal(one('CE/src/Export/PanelIdentitySidecar.h', 'juce::String vendor = "Tedjuh";').group, 'plugin-identity');
  assert.equal(one('CE/web/src/CE_Application/utils/exportIdentity.js', "const VENDOR = 'Tedjuh';").group, 'plugin-identity');
  assert.equal(one('tools/installer/CEditor.iss', 'AppId={{CEditor-1234}').group, 'installer-appid');
  assert.equal(one('CE/src/Main.cpp', 'getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("CEditor")').group, 'data-folders');
  assert.equal(one('.github/workflows/ci.yml', '$env:CEDITOR_TEST_JOBS = 3').group, 'workflows');
  const line = '         COMMAND CEditorInstrumentHostServiceTests $<TARGET_FILE:CEditorScannerStub>)';
  assert.ok(surveyFile('CMakeLists.txt', line).every((h) => h.group !== 'data-folders'), 'a target named after the host is not its folder');
  const mixed = surveyFile('CE/src/x.cpp', 'auto dir = root.getChildFile ("CEditor"); // CEditor keeps it here');
  assert.deepEqual(mixed.map((h) => h.group ?? h.verdict), ['data-folders', 'must-change'], 'only the folder is by hand');
  assert.equal(one('CE/panels/A/B.cepanel', '"manufacturerCode": "Tdjh",').group, 'file-format');
  assert.equal(one('CE/web/src/x.js', "type: 'ceditor-controlset'").group, 'file-format');
  const worker = one('CMakeLists.txt', 'add_executable(CEditorPluginWorkerProtocolTests');
  assert.deepEqual([worker.verdict, worker.group], ['cant-tell', 'hostage-only']);
  assert.equal(one('CMakeLists.txt', 'juce_add_gui_app(CEditor').verdict, 'must-change');
  assert.equal(one('LICENSE', 'Copyright (c) Tedjuh').verdict, 'cant-tell');
  assert.equal(one('CE/web/scripts/festivalKit.js', "export const FILM_KIND = Object.freeze({ seed: 'ceditor-film', script: 'film' });").verdict,
    'must-not-change', 'a hash seed keeps every id made from it');
  for (const line of ['let n = 1_700_000_000_000 + (parseInt(hashOf(`ceditor-starter-controls:${id}`).slice(0, 12), 16));',
                      'const h = hashOf(`ceditor-starter:${id}`);', "createHash('sha256').update('ceditor-x').digest('hex')"])
    assert.equal(one('CE/web/scripts/export-control-set-starters.mjs', line).verdict, 'must-not-change', line);
  assert.equal(one('CE/web/src/x.js', "const name = 'ceditor-starter'; hashOf(name);").verdict, 'must-change',
    'only text inside the hash call itself');
  for (const line of ["const block = /<ceditor:linearEdges>([\\s\\S]*?)<\\/ceditor:linearEdges>/.exec(xmp);",
                      'xmp = \'<rdf:Description xmlns:ceditor="https://github.com/Ted-juh/CEditor/ns/layers/1.0/">\''])
    assert.ok(surveyFile('CE/web/src/x.js', line).every((h) => h.verdict === 'must-not-change'), line);
  for (const line of ['  const block = new RegExp(`<ceditor:${tag}>([\\s\\S]*?)</ceditor:${tag}>`).exec(xmp);',
                      "            f'<ceditor:metal><rdf:Bag>{metals}</rdf:Bag></ceditor:metal>' if metals else \"\")"])
    assert.ok(surveyFile('CE/web/src/x.js', line).every((h) => h.verdict === 'must-not-change'), line);
  assert.equal(surveyFile('CMakeLists.txt', 'ceditor:default')[0].verdict, 'must-change', 'only the XMP keys are kept');
  assert.equal(surveyFile('CMakeLists.txt', 'set(CE_LV2_URI "urn:ceditor:default")')[0].verdict, 'must-change');
  assert.equal(surveyFile('CE/src/x.cpp', 'std::unique_ptr<ceditor::device::DeviceProfileEngine> engine;')[0].verdict, 'must-change',
    'a namespace in a template argument is not an XML tag');
  assert.equal(surveyFile('CE/web/test/updateCheck.test.js', String.raw`assert.match(src, /Ted-juh\/CEditor\/releases\/latest/);`)[0].verdict,
    'must-not-change', 'the address inside a regular expression');
});

test('the summary counts a form found escaped under its plain spelling', () => {
  const out = execFileSync(process.execPath, [path.join(repo, 'tools/scripts/rename-survey.mjs')], { cwd: repo }).toString();
  assert.match(out, /^forms:$/m);
  assert.doesNotMatch(out, /\\\./, 'no escaped form in the table');
});

test('the survey of the repository finds no hit in JUCE or third-party code, and no reserved name', () => {
  const hits = survey(repo);
  // After the rename only the protected hits remain (the address, the rename tools), so: some.
  assert.ok(hits.length > 0, 'it does find the old names');
  assert.ok(hits.every((h) => !/^(JUCE|CE\/thirdparty)\//.test(h.file)));
  assert.deepEqual(hits.filter((h) => h.reserved).map((h) => h.renamed), []);
  assert.ok(hits.every((h) => ['must-change', 'must-not-change', 'cant-tell'].includes(h.verdict) && h.reason),
    'every hit has a verdict and a reason');
  for (const [from, to] of RENAMES)
    assert.notEqual(from, to);
});

test('a QA sheet keeps its GUID when the rename changes its file name', async () => {
  const { SHEETS, serializeSheet } = await import('../../../tools/scripts/qa/make-qa-panels.mjs');
  const guid = (sheet) => JSON.parse(serializeSheet(sheet)).panelGuid;
  const sheet = SHEETS[0];
  assert.equal(guid({ ...sheet, file: sheet.file.replace(/\.[^.]+$/, '.conspire') }), guid(sheet));
  const line = '  const seed = `${sheet.file.replace(/\\.[^.]+$/, \'\')}.cepanel`;';
  assert.ok(surveyFile('tools/scripts/qa/make-qa-panels.mjs', line).every((h) => h.verdict === 'must-not-change'));
});

test('a define on a command line is a hit: -DCEDITOR_SCRIPTING and /DCEDITOR_', () => {
  for (const text of ['cmake -DCEDITOR_SCRIPTING=ON', "['-DCEDITOR_DEV_MODE=OFF']", 'cl /DCEDITOR_X=1', '`-DCEDITOR_BUILD_APP:BOOL=ON`'])
    assert.deepEqual(hitsIn(text).map((h) => h.form), ['CEDITOR'], text);
  assert.deepEqual(hitsIn('XDCEDITOR ADCEditor'), [], 'a capital that is part of another word still is');
});

test('a file type in capitals is a hit too', () => {
  assert.deepEqual(hitsIn("filePath: '/home/user/panels/my-rig.CEPANEL'").map((h) => h.to), ['.CONSPIRE']);
});

test('the alias the rename adds for the vendored patches is not renamed again', async () => {
  const { VENDORED_ALIAS } = await import('../../../tools/scripts/rename-apply.mjs');
  for (const line of VENDORED_ALIAS.split('\n').filter(Boolean))
    assert.ok(surveyFile('CE/src/Player/StateLoadReport.h', line).every((h) => h.verdict === 'must-not-change'), line);
  assert.equal(surveyFile('CE/src/x.h', 'namespace ceditor::exporter').at(0).verdict, 'must-change');
});

test('the old tab and its data stay with CEditor while current manual references change', () => {
  const file = 'docs/hostage-manual.md';
  for (const line of ['While HoSTage was a tab in CEditor', '~/.config/CEditor/instrument-host/',
    String.raw`%APPDATA%\CEditor\instrument-host\logs`])
    assert.equal(one(file, line).verdict, 'must-not-change');
  assert.equal(one('CE/web/scripts/editor-manual.template.md', 'It used to be a tab in CEditor.').verdict, 'must-not-change');
  const help = JSON.stringify('It used to be a tab in CEditor. See CEditor for panels.');
  assert.deepEqual(hitsIn(help).map(h => classify('CE/web/src/CE_Application/generated/helpDocs.js', help, h).verdict),
    ['must-not-change', 'must-change']);
  assert.equal(one(file, 'See the CEditor manual.').verdict, 'must-change');
});

test('dated records keep the old data folder while current instructions and code must change', () => {
  const folder = String.raw`%APPDATA%\CEditorInstrumentHost\products\<appId>`;
  assert.equal(one('docs/design/hostage-creator-editor-player.md', folder).verdict, 'cant-tell');
  for (const file of ['CE/src/Main.cpp', 'docs/hostage-manual.md', 'docs/design/windows-installer.md']) {
    const hit = one(file, folder);
    assert.equal(hit.verdict, 'must-change', file);
    assert.equal(hit.group, 'data-folders', file);
  }
});

test('the six HoSTage references to the old product survive the rename', () => {
  for (const [file, sentence] of [
    ['CE/src/InstrumentHost/HostageManifest.h', 'the HoSTage inside CEditor shipped with, so the old one can be found'],
    ['CE/web/test/hostageCreator.test.js', 'The HoSTage that left CEditor (Modus Operandi step 6) installs as a new program'],
    ['CE/web/test/hostageCreator.test.js', 'not the id the HoSTage inside CEditor shipped with'],
    ['tools/installer/HostProductTemplate.iss', 'not where the HoSTage inside CEditor did, so neither'],
    ['tools/installer/HostProductTemplate.iss', 'The HoSTage that came with CEditor installed under the same name'],
    ['tools/installer/HostProductTemplate.iss', 'The HoSTage that came with CEditor is still installed.'],
  ]) assert.equal(one(file, sentence).verdict, 'must-not-change', sentence);

  const text = 'CEditor runs HoSTage. The HoSTage inside CEditor came first. Start CEditor.';
  assert.deepEqual(surveyFile('new.cpp', text).map(h => h.verdict),
    ['must-change', 'must-not-change', 'must-change']);
  assert.equal(one('new.cpp', 'HoSTage inside CEditorTools').verdict, 'must-change');
});

test('survey --check reports each unresolved hit and rejects unknown options', t => {
  const cwd = mkdtempSync(path.join(tmpdir(), 'rename-survey-'));
  t.after(() => rmSync(cwd, { recursive: true, force: true }));
  mkdirSync(path.join(cwd, 'tools/scripts'), { recursive: true });
  for (const name of ['rename-survey.mjs', 'rename-release-note.mjs', 'rename-decisions.json'])
    copyFileSync(path.join(repo, 'tools/scripts', name), path.join(cwd, 'tools/scripts', name));
  const run = (...args) => spawnSync(process.execPath, ['tools/scripts/rename-survey.mjs', ...args],
    { cwd, encoding: 'utf8' });
  execFileSync('git', ['init', '-q'], { cwd });
  const file = path.join(cwd, 'new.cpp');
  writeFileSync(file, '// The HoSTage that came with CEditor\n');
  execFileSync('git', ['add', 'new.cpp'], { cwd });
  const clean = run('--check');
  assert.equal(clean.status, 0, clean.stderr);
  assert.equal(clean.stdout, '');
  const typo = run('--chek');
  assert.notEqual(typo.status, 0);
  assert.match(typo.stderr, /--chek/);
  writeFileSync(file, '// The HoSTage inside CEditor\n"CEditor";\n"CEditor";\n');
  const result = run('--check');
  assert.equal(result.status, 1, result.stderr);
  assert.deepEqual(result.stdout.trim().split('\n').map(line => line.split(' ')[0]), ['new.cpp:2', 'new.cpp:3']);
});
