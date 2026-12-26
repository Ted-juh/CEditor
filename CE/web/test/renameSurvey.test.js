// The rename survey (Modus Operandi, step 5): it finds the old names, and only them, and sorts each
// hit as plan 8.1 and 8.2 say. It changes nothing; the rename itself is a later commit.
import test from 'node:test';
import assert from 'node:assert/strict';
import path from 'node:path';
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
  assert.equal(one('README.md', 'git clone https://github.com/Ted-juh/CEditor.git').verdict, 'must-not-change');
  assert.match(one('CE/web/src/x.js', "const NS = 'https://github.com/Ted-juh/CEditor/ns/layers/1.0/';").reason, /namespace/);
  const update = one('CE/src/UpdateCheck.h', '"repos/Ted-juh/CEditor/releases/latest"');
  assert.deepEqual([update.verdict, update.group], ['cant-tell', 'update-check']);
  assert.equal(one('docs/design/modus-operandi-modules.md', 'Product `CEditor`').verdict, 'must-not-change');
  assert.equal(one('docs/design/old-plan.md', 'CEditor did this').verdict, 'cant-tell', 'a record or a current document: a person decides');
  assert.equal(one('CE/profiles/test/x.ceditor-device.json', '"minCEditorVersion": "1"').group, 'generated');
  assert.equal(one('CE/web/src/CE_Application/generated/helpDocs.js', 'Copyright CEditor').group, 'generated',
    'a generated file is changed through its generator, even where it quotes a copyright line');
  assert.equal(one('CMakeLists.txt', 'project(CEditor VERSION 0.3.2)').group, 'version');
  assert.equal(one('CE/src/Export/PanelIdentitySidecar.h', 'juce::String vendor = "Tedjuh";').group, 'plugin-identity');
  assert.equal(one('CE/web/src/CE_Application/utils/exportIdentity.js', "const VENDOR = 'Tedjuh';").group, 'plugin-identity');
  assert.equal(one('tools/installer/CEditor.iss', 'AppId={{CEditor-1234}').group, 'installer-appid');
  assert.equal(one('CE/src/Main.cpp', 'getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("CEditor")').group, 'data-folders');
  assert.equal(one('.github/workflows/ci.yml', '$env:CEDITOR_TEST_JOBS = 3').group, 'workflows');
  assert.equal(one('CE/panels/A/B.cepanel', '"manufacturerCode": "Tdjh",').group, 'file-format');
  assert.equal(one('CE/web/src/x.js', "type: 'ceditor-controlset'").group, 'file-format');
  const worker = one('CMakeLists.txt', 'add_executable(CEditorPluginWorkerProtocolTests');
  assert.deepEqual([worker.verdict, worker.group], ['cant-tell', 'hostage-only']);
  assert.equal(one('CMakeLists.txt', 'juce_add_gui_app(CEditor').verdict, 'must-change');
  assert.equal(one('LICENSE', 'Copyright (c) Tedjuh').verdict, 'cant-tell');
});

test('the survey of the repository finds no hit in JUCE or third-party code, and no reserved name', () => {
  const hits = survey(repo);
  assert.ok(hits.length > 1000, 'it does find the old names');
  assert.ok(hits.every((h) => !/^(JUCE|CE\/thirdparty)\//.test(h.file)));
  assert.deepEqual(hits.filter((h) => h.reserved).map((h) => h.renamed), []);
  assert.ok(hits.every((h) => ['must-change', 'must-not-change', 'cant-tell'].includes(h.verdict) && h.reason),
    'every hit has a verdict and a reason');
  for (const [from, to] of RENAMES)
    assert.notEqual(from, to);
});
