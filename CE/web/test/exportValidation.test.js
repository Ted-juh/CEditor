import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, mkdirSync, writeFileSync, readFileSync, existsSync, rmSync, readdirSync } from 'node:fs';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { execFileSync } from 'node:child_process';
import { assertNativeHandlersBuilt, validateTemplateScripting, validateRuntimeFormats } from '../../../tools/scripts/exportValidation.mjs';
import { exportFromTemplate, TEMPLATE_FORMATS, profileIdsNamedIn, copyPanelProfiles } from '../../../tools/scripts/export-panel-template.mjs';

const scripted = (language, extra = {}) => ({
  name: 'Validation', panelGuid: 'validation-guid', controls: [],
  scripts: [{ id: 'script', language, source: 'return 1;' }], ...extra,
});

test('an export fails when one required language fails, even when another built', () => {
  assert.throws(() => assertNativeHandlersBuilt({
    built: [{ lang: 'cpp', bytes: 123 }],
    failed: [{ lang: 'csharp', error: 'Compiler error CS1002' }],
  }), /csharp: Compiler error CS1002/);
  assert.doesNotThrow(() => assertNativeHandlersBuilt({ built: [], skipped: [], note: 'no handlers' }));
  assert.doesNotThrow(() => assertNativeHandlersBuilt({ built: [{ lang: 'cpp' }], failed: [] }));
});

test('compiler-free exports refuse unavailable runtimes and honor explicit off settings', () => {
  for (const language of ['cpp', 'csharp', 'java', 'python', 'py']) {
    assert.throws(() => validateTemplateScripting(scripted(language)), /compiler-free exporter cannot bundle/);
    assert.doesNotThrow(() => validateTemplateScripting(scripted(language, {
      exportSettings: { compileNativeHandlers: 'off', embedPython: 'off' },
    })));
  }
  for (const language of ['lua', 'javascript', 'typescript']) {
    assert.doesNotThrow(() => validateTemplateScripting(scripted(language)));
  }
  assert.doesNotThrow(() => validateTemplateScripting(scripted('cpp', {
    scripts: [{ language: 'cpp', source: 'return 1;', enabled: false }],
  })));
  assert.throws(() => validateTemplateScripting(scripted('lua', {
    exportSettings: { embedPython: 'on' },
  })), /python runtime support/);
});

function checkPlayerFiles(dir, profileId) {
  const identity = JSON.parse(readFileSync(path.join(dir, 'identity.json'), 'utf8'));
  assert.equal(identity.productName, 'Validation');
  assert.equal(identity.clapId, 'org.conspire.panel.' + Buffer.from('validation-guid').toString('hex'));
  const profiles = JSON.parse(readFileSync(path.join(dir, 'profiles.json'), 'utf8'));
  assert.deepEqual(Object.keys(profiles), ['mainSynth']);
  assert.equal(profiles.mainSynth.id, profileId);
}

test('template validation protects a previous export, then a supported panel exports normally', async () => {
  const root = mkdtempSync(path.join(tmpdir(), 'conspire-export-test-'));
  try {
    const templatesDir = path.join(root, 'templates');
    const outDir = path.join(root, 'output');
    const panelFile = path.join(root, 'panel.conspire');
    const template = path.join(templatesDir, 'ConspireTemplate.vst3', 'Contents', 'Resources');
    mkdirSync(template, { recursive: true });
    const templateBin = path.join(templatesDir, 'ConspireTemplate.vst3', 'Contents', 'x86_64-win');
    mkdirSync(templateBin, { recursive: true });
    writeFileSync(path.join(templateBin, 'ConspireTemplate.vst3'), 'test DLL placeholder');
    const templateLinuxBin = path.join(templatesDir, 'ConspireTemplate.vst3', 'Contents', 'x86_64-linux');
    mkdirSync(templateLinuxBin, { recursive: true });
    writeFileSync(path.join(templateLinuxBin, 'ConspireTemplate.so'), 'test shared object placeholder');
    writeFileSync(path.join(template, 'moduleinfo.json'), '{"stale":true}');
    mkdirSync(outDir);
    const previous = path.join(outDir, 'keep.txt');
    writeFileSync(previous, 'previous export');
    const options = { panelFile, templatesDir, outDir, formats: [TEMPLATE_FORMATS[0]], log: () => {} };
    writeFileSync(panelFile, JSON.stringify(scripted('cpp')));
    await assert.rejects(exportFromTemplate(options), /cpp runtime support/);
    assert.equal(readFileSync(previous, 'utf8'), 'previous export');
    assert.equal(existsSync(path.join(outDir, 'Validation.vst3')), false);

    // Every format asked for by name, with no CLAP template in this fixture:
    // refused before anything is written, naming the missing piece.
    writeFileSync(panelFile, JSON.stringify(scripted('javascript', {
      requiredProfiles: [{ role: 'mainSynth', profileId: 'generic-cc-dpd' }],
    })));
    await assert.rejects(exportFromTemplate({ ...options, formats: TEMPLATE_FORMATS }), /Missing player templates for clap/);
    assert.equal(existsSync(path.join(outDir, 'Validation.vst3')), false);

    const result = await exportFromTemplate(options);
    assert.equal(result.written.length, 1);
    // Named after the panel, not after the file it was saved in. Checked on every platform: the
    // Windows-only binary check below was the only thing that noticed when this broke.
    assert.equal(path.basename(result.written[0]), 'Validation.vst3');
    const resources = path.join(result.written[0], 'Contents', 'Resources');
    checkPlayerFiles(resources, 'generic-cc-dpd');
    // The module inside is renamed to match the bundle, on every architecture the bundle carries:
    // a VST3 host looks for Contents/<arch>/<bundle name>.vst3 (Windows) or .so (Linux).
    assert.equal(readFileSync(path.join(result.written[0], 'Contents/x86_64-win/Validation.vst3'), 'utf8'), 'test DLL placeholder');
    assert.equal(existsSync(path.join(result.written[0], 'Contents/x86_64-win/ConspireTemplate.vst3')), false);
    assert.equal(readFileSync(path.join(result.written[0], 'Contents/x86_64-linux/Validation.so'), 'utf8'), 'test shared object placeholder');
    assert.equal(existsSync(path.join(result.written[0], 'Contents/x86_64-linux/ConspireTemplate.so')), false);
    assert.equal(JSON.parse(readFileSync(path.join(resources, 'panel.conspire'), 'utf8')).panelGuid, 'validation-guid');
    assert.equal(existsSync(path.join(resources, 'moduleinfo.json')), false);
  } finally {
    rmSync(root, { recursive: true, force: true });
  }
});

test('LV2 export writes metadata without loading the binary', async () => {
  const root = mkdtempSync(path.join(tmpdir(), 'conspire-export-lv2-'));
  try {
    const templatesDir = path.join(root, 'templates');
    const template = path.join(templatesDir, 'ConspireTemplate.lv2');
    mkdirSync(template, { recursive: true });
    writeFileSync(path.join(template, 'player.so'), 'not a loadable library');
    writeFileSync(path.join(template, 'manifest.ttl'), '<urn:stale> a lv2:Plugin .');
    const panelFile = path.join(root, 'panel.conspire');
    writeFileSync(panelFile, JSON.stringify(scripted('lua', {
      exportSettings: { exportClap: false, exportLv2: true },
      requiredProfiles: [{ role: 'synth', profileId: 'roland-gaia-sh01' }],
      exportParameters: [
        { id: 'gain', label: 'Gain', min: 0, max: 10, defaultValue: 3 },
        { id: 'enabled', valueKind: 'bool' },
        { id: 'mode', min: 1, max: 2, valueKind: 'choice', choiceLabels: ['Slow', 'Fast'] },
        { id: 'cutoff', label: 'Cutoff', valueKind: 'float', min: 0, max: 127, defaultValue: 63.5,
          deviceRole: 'synth', deviceParameterId: 'tone1.filter.cutoff' },
        { id: 'mix', label: 'Mix', valueKind: 'float', min: 0, max: 1, defaultValue: 0.375 },
        { id: 'scaled', label: 'Scaled', valueKind: 'float', min: 0, max: 0.5,
          deviceRole: 'synth', deviceParameterId: 'tone1.filter.cutoff' },
      ],
    })));
    const outDir = path.join(root, 'output');
    const result = await exportFromTemplate({ panelFile, templatesDir, outDir, log: () => {} });
    const bundle = path.join(outDir, 'Validation.lv2');
    assert.deepEqual(result.written, [bundle]);
    const read = name => readFileSync(path.join(bundle, name), 'utf8');
    const identity = JSON.parse(read('identity.json'));
    assert.equal(JSON.parse(read('panel.conspire')).panelGuid, 'validation-guid');
    assert.ok(read('manifest.ttl').includes('<urn:conspire:' + identity.clapId + '> a lv2:Plugin'));
    assert.match(read('manifest.ttl'), /lv2:binary <player.so>/);
    assert.match(read('ui.ttl'), /ui:idleInterface/);
    const dsp = read('dsp.ttl');
    assert.ok(dsp.includes('doap:maintainer [ foaf:name "Modus Operandi" ]'));
    assert.ok(dsp.includes('doap:revision "1.0.0"'));
    assert.ok(dsp.includes('lv2:minorVersion 0 ; lv2:microVersion 0'));
    assert.match(dsp, /lv2:enumeration .*rdf:value 0 ; rdfs:label "Off".*rdf:value 1 ; rdfs:label "On"/);
    assert.match(dsp, /lv2:enumeration .*rdf:value 1 ; rdfs:label "Slow".*rdf:value 2 ; rdfs:label "Fast"/);
    assert.match(read('dsp.ttl'), /lv2:index 6 .*lv2:symbol "p_6761696e".*lv2:default 3/);
    const port = label => dsp.split('\n').find(line => line.includes('lv2:name "' + label + '"'));
    assert.match(port('Cutoff'), /lv2:default 64 ; lv2:portProperty lv2:integer/);
    assert.match(port('Mix'), /lv2:default 0\.375/);
    for (const label of ['Mix', 'Scaled', 'Gain']) assert.doesNotMatch(port(label), /lv2:integer/);
    assert.ok(existsSync(path.join(bundle, 'profiles.json')));
  } finally {
    rmSync(root, { recursive: true, force: true });
  }
});

test('formats without runtime bundling cannot silently omit required script support', () => {
  for (const language of ['cpp', 'csharp', 'java', 'python']) {
    assert.throws(() => validateRuntimeFormats(scripted(language)), /Disable CLAP and LV2/);
    assert.doesNotThrow(() => validateRuntimeFormats(scripted(language, {
      exportSettings: { exportClap: false, exportLv2: false },
    })));
  }
  assert.doesNotThrow(() => validateRuntimeFormats(scripted('lua')));
  assert.doesNotThrow(() => validateRuntimeFormats(scripted('cpp', {
    exportSettings: { compileNativeHandlers: 'off' },
  })));
});

test('an export carries the profiles its panel names and the two fallbacks, not the whole library', () => {
  const panel = {
    requiredProfiles: [{ role: 'primary', profileId: 'roland-gaia-sh01', version: '*' }],
    deviceSession: { roleMappings: { mainSynth: { profileId: 'test-cc-synth' } } },
    controls: [{ bindings: [{ profileId: 'roland-gaia-sh01' }, { profileId: 'no-such-synth' }] }],
  };
  assert.deepEqual(profileIdsNamedIn(panel), ['roland-gaia-sh01', 'test-cc-synth', 'no-such-synth'],
    'every profileId the document names, once each, in the order met (as DeviceProfileService::profileIdsNamedIn)');
  const to = mkdtempSync(path.join(tmpdir(), 'conspire-export-profiles-'));
  try {
    const library = fileURLToPath(new URL('../../profiles/test/', import.meta.url));
    assert.deepEqual(copyPanelProfiles(panel, library, to), ['no-such-synth'], 'a named profile with no file is reported');
    assert.deepEqual(readdirSync(to).sort(), [
      'generic-cc-dpd.mo-device.json', 'roland-gaia-sh01.mo-device.json', 'test-cc-synth.mo-device.json',
    ]);
  } finally {
    rmSync(to, { recursive: true, force: true });
  }
});

test('a CLAP is exported into a folder of its own, with its panel and device profiles beside it', async () => {
  const root = mkdtempSync(path.join(tmpdir(), 'conspire-export-clap-'));
  try {
    const templatesDir = path.join(root, 'templates');
    mkdirSync(path.join(templatesDir, 'ConspireTemplate.vst3', 'Contents', 'Resources'), { recursive: true });
    writeFileSync(path.join(templatesDir, 'ConspireTemplate.vst3', 'Contents', 'Resources', 'moduleinfo.json'), '{}');
    writeFileSync(path.join(templatesDir, 'ConspireTemplate.clap'), 'CLAP placeholder');
    writeFileSync(path.join(templatesDir, 'THIRD-PARTY-NOTICES.txt'), 'notices placeholder');
    const outDir = path.join(root, 'output');
    const panelFile = path.join(root, 'panel.conspire');
    writeFileSync(panelFile, JSON.stringify(scripted('lua', {
      deviceSession: { roleMappings: { mainSynth: { profileId: 'test-cc-synth' } } },
      exportSettings: { exportClap: true, exportLv2: false },
    })));
    const lines = [];

    const result = await exportFromTemplate({ panelFile, templatesDir, outDir, log: (line) => lines.push(line) });
    const folder = path.join(outDir, 'Validation');
    assert.ok(result.written.includes(folder), 'the folder is what was written');
    assert.equal(readFileSync(path.join(folder, 'Validation.clap'), 'utf8'), 'CLAP placeholder', 'the template, renamed');
    assert.equal(JSON.parse(readFileSync(path.join(folder, 'panel.conspire'), 'utf8')).panelGuid, 'validation-guid',
      'the one panel the plug-in reads its identity from, beside it');
    checkPlayerFiles(folder, 'test-cc-synth');
    assert.equal(readFileSync(path.join(folder, 'THIRD-PARTY-NOTICES.txt'), 'utf8'), 'notices placeholder',
      'the licences of what is built in go with the one-file plug-in');
    assert.ok(result.written.some((p) => p.endsWith('Validation.vst3')), 'and the VST3 as before');
    assert.ok(lines.some((line) => /install the whole "Validation" folder/.test(line)), 'the log says to keep the folder together');

    // Exporting again replaces the folder rather than leaving a second panel in it.
    writeFileSync(path.join(folder, 'stale.conspire'), '{}');
    await exportFromTemplate({ panelFile, templatesDir, outDir, log: () => {} });
    assert.deepEqual(readdirSync(folder).filter((f) => f.endsWith('.conspire')), ['panel.conspire']);

    // A CLAP asked for by name, with no CLAP template installed, is refused rather than skipped.
    rmSync(path.join(templatesDir, 'ConspireTemplate.clap'));
    await assert.rejects(exportFromTemplate({ panelFile, templatesDir, outDir, formats: [TEMPLATE_FORMATS[1]], log: () => {} }),
      /Missing player templates for clap/);
  } finally {
    rmSync(root, { recursive: true, force: true });
  }
});

test('the staged Windows exporter works away from the checkout with bundled Node', { skip: process.platform !== 'win32' }, () => {
  const root = mkdtempSync(path.join(tmpdir(), 'conspire-installed-export-'));
  try {
    const repo = fileURLToPath(new URL('../../../', import.meta.url));
    const packageScript = path.join(repo, 'tools/scripts/package-installer.ps1');
    // Exercise the actual staging functions, without rebuilding the whole application.
    execFileSync('powershell.exe', ['-NoProfile', '-Command', `
      $ErrorActionPreference = 'Stop'
      $ast = [System.Management.Automation.Language.Parser]::ParseFile($env:CONSPIRE_TEST_PACKAGER, [ref]$null, [ref]$null)
      $ast.FindAll({ param($n) $n -is [System.Management.Automation.Language.FunctionDefinitionAst] -and $n.Name -in @('Stage-ExportPipeline', 'Stage-NodeRuntime') }, $false) | ForEach-Object { Invoke-Expression $_.Extent.Text }
      Stage-ExportPipeline -RepoRoot $env:CONSPIRE_TEST_REPO -StageDir $env:CONSPIRE_TEST_STAGE
      Stage-NodeRuntime -StageDir $env:CONSPIRE_TEST_STAGE
    `], { env: { ...process.env, CONSPIRE_TEST_PACKAGER: packageScript, CONSPIRE_TEST_REPO: repo, CONSPIRE_TEST_STAGE: root }, stdio: 'pipe' });
    assert.equal(existsSync(path.join(root, 'CE')), false);
    // The Blender add-on ships beside the exporter; its test stays in the repository.
    assert.equal(existsSync(path.join(root, 'tools/blender/conspire_layers.py')), true);
    assert.equal(existsSync(path.join(root, 'tools/blender/test_conspire_layers.py')), false);
    const panelFile = path.join(root, 'input.conspire');
    writeFileSync(panelFile, JSON.stringify(scripted('lua', {
      exportSettings: { exportClap: false, exportLv2: false },
    })));
    const template = path.join(root, 'templates/ConspireTemplate.vst3/Contents/Resources');
    mkdirSync(template, { recursive: true });
    writeFileSync(path.join(template, 'moduleinfo.json'), '{}');
    const run = () => execFileSync(path.join(root, 'tools/node/node.exe'), [
      path.join(root, 'tools/scripts/export-panel-template.mjs'), panelFile, 'validation-guid',
      // The app names the installed templates itself (CE/conspire/src/Exports.cpp); without them the
      // exporter builds from source, which an installation cannot.
      '--templates', path.join(root, 'templates'),
      '--out', path.join(root, 'exports'),
    ], { cwd: root, stdio: 'pipe' });
    run();
    const exportedPanel = path.join(root, 'exports/Validation.vst3/Contents/Resources/panel.conspire');
    assert.equal(JSON.parse(readFileSync(exportedPanel)).panelGuid, 'validation-guid');
    const previous = readFileSync(exportedPanel, 'utf8');
    writeFileSync(panelFile, JSON.stringify(scripted('cpp', {
      exportSettings: { exportClap: true, exportLv2: true },
    })));
    assert.throws(run, /cpp runtime support/);
    assert.equal(readFileSync(exportedPanel, 'utf8'), previous);

    // Panels saved by the previous factory have both flags on without a user choosing them.
    const legacyPanel = JSON.stringify(scripted('lua', {
      exportSettings: { exportClap: true, exportLv2: true },
    }));
    writeFileSync(panelFile, legacyPanel);
    // Only VST3 is installed.
    const log = run().toString();
    assert.match(log, /CLAP and STANDALONE and LV2 skipped: no player template/);
    assert.equal(readFileSync(panelFile, 'utf8'), legacyPanel);
    assert.deepEqual(JSON.parse(readFileSync(exportedPanel)).exportSettings, {
      exportClap: true, exportLv2: true,
    });
    assert.equal(existsSync(path.join(root, 'exports/Validation.clap')), false);
    assert.equal(existsSync(path.join(root, 'exports/Validation')), false);
    assert.equal(existsSync(path.join(root, 'exports/Validation.lv2')), false);
  } finally {
    // This folder holds the node.exe the test has just run, and Windows can keep an executable
    // busy for a moment after it exits: on 2026-10-26 the delete failed with EBUSY after every
    // assertion had passed. rmSync retries what Windows reports busy, waiting a little longer
    // each time (100 ms, 200 ms and so on, up to five and a half seconds in all).
    rmSync(root, { recursive: true, force: true, maxRetries: 10, retryDelay: 100 });
  }
});

test('baked LV2 metadata uses the supplied GAIA profile for whole-step cutoff and bipolar controls', () => {
  const bundle = mkdtempSync(path.join(tmpdir(), 'conspire-gaia-lv2-'));
  const local = file => fileURLToPath(new URL(file, import.meta.url));
  try {
    execFileSync(process.execPath, [
      local('../../../tools/scripts/lib/lv2.mjs'), bundle, 'player.so', 'org.test.gaia', 'GAIA',
      local('../../panels/Roland GAIA SH-01.conspire'), 'Test', '1.0.0', local('../../profiles/test/'),
    ]);
    const dsp = readFileSync(path.join(bundle, 'dsp.ttl'), 'utf8');
    assert.match(dsp, /lv2:name "tone1_filter_cutoff" .*lv2:portProperty lv2:integer/);
    assert.match(dsp, /lv2:name "tone1_lfo_pitchDepth" .*lv2:portProperty lv2:integer/);
    assert.match(dsp, /lv2:name "tone1_filter_cutoffKeyfollow" .*lv2:portProperty lv2:integer/);
  } finally {
    rmSync(bundle, { recursive: true, force: true });
  }
});
