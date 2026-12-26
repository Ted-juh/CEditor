import test from 'node:test';
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { mkdtempSync, mkdirSync, readFileSync, writeFileSync, rmSync } from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { survey, surveyFile } from '../../../tools/scripts/rename-survey.mjs';
import { plan, apply } from '../../../tools/scripts/rename-apply.mjs';
import { byHand } from '../../../tools/scripts/rename-by-hand.mjs';

const old = 'AppId={{A596A8F4-643D-48E0-9E17-E0A9EADAF3CB}';
const base = 'juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)\r\n    ';
const settings = 'options.applicationName = "CEditor";\noptions.folderName = "CEditor";';
const installer = 'tools/installer/CONspire.iss';
const update = 'https://github.com/Ted-juh/CEditor';
const host = 'CE/src/InstrumentHost/HostageManifest.h';

test('the two passes move only surveyed data locations and the editor installer id', t => {
  const repo = mkdtempSync(path.join(os.tmpdir(), 'by-hand-'));
  t.after(() => rmSync(repo, { recursive: true, force: true }));
  const read = f => readFileSync(path.join(repo, f), 'utf8');
  const put = (f, s) => {
    mkdirSync(path.dirname(path.join(repo, f)), { recursive: true });
    writeFileSync(path.join(repo, f), s);
  };
  const git = (...args) => execFileSync('git', args, { cwd: repo });
  put('CMakeLists.txt', 'project(CEditor VERSION 1.0)');
  put('tools/installer/CEditor.iss', old);
  put('tools/installer/HostProductTemplate.iss', old);
  put('CE/src/UpdateCheck.h', update);
  put(host, base + '.getChildFile ("CEditorInstrumentHost");\r\n');
  put('profiles.cpp', base + '.getChildFile ("CEditor")\r\n    .getChildFile ("profiles");');
  put('CE/src/AppSettings.h', settings);
  put('CE/src/Player/PluginProcessor.h', settings);
  put('paths.md', '%APPDATA%\\CEditor and ~/.config/CEditorInstrumentHost/products/id');
  put('docs/wine-compile.md', 'mkdir -p ~/.config/CEditor/instrument-host');
  put('hostageBranding.test.js', String.raw`/getChildFile \("CEditorInstrumentHost"\)/`);
  git('init', '-q');
  git('add', '.');
  assert.throws(() => byHand(repo, { write: true }), /rename-apply/);
  apply(repo, plan(survey(repo)), {}, { write: true });
  const preview = byHand(repo);
  assert.equal(preview.length, 9);
  assert.equal(read(installer), old);
  assert.match(read(host), /CEditorInstrumentHost/);
  put(installer, 'AppId={{other}');
  assert.throws(() => byHand(repo, { write: true }), /AppId/);
  assert.match(read(host), /CEditorInstrumentHost/);
  put(installer, old);
  assert.deepEqual(byHand(repo, { write: true }), preview);
  assert.equal(read(installer), 'AppId={{A2A27CEB-3650-443D-AED0-446E9B4F4792}');
  assert.equal(read('tools/installer/HostProductTemplate.iss'), old);
  assert.equal(read('CE/src/UpdateCheck.h'), update);
  assert.match(read(host), /#if JUCE_MAC\r\n +\.getChildFile \("Application Support"\)\r\n#endif/);
  assert.match(read(host), new RegExp(read('hostageBranding.test.js').slice(1, -1)));
  assert.ok(read('profiles.cpp').endsWith('.getChildFile ("Modus Operandi/Profiles");'));
  for (const f of ['CE/src/AppSettings.h', 'CE/src/Player/PluginProcessor.h']) {
    assert.ok(read(f).includes('options.applicationName = "CONspire"'));
    assert.ok(read(f).includes('"~/.config/Modus Operandi/CONspire"'));
    assert.ok(read(f).includes('"Modus Operandi/CONspire"'));
  }
  assert.equal(read('paths.md'), '%APPDATA%\\Modus Operandi\\CONspire and ~/.config/Modus Operandi/HoSTage/products/id');
  assert.equal(read('docs/wine-compile.md'), 'mkdir -p ~/.config/"Modus Operandi/CONspire"/instrument-host');
  assert.deepEqual(byHand(repo, { write: true }), []);
});

test('the rename leaves its own inputs intact', () => {
  for (const file of ['tools/scripts/rename-by-hand.mjs', 'CE/web/test/renameByHand.test.js']) {
    const hits = surveyFile(file, readFileSync(new URL('../../../' + file, import.meta.url), 'utf8'));
    assert.ok(hits.length && hits.every(h => h.verdict === 'must-not-change'));
  }
});
