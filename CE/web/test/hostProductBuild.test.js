// hostProductBuild.test.js — the generated Hostage product's assembly pipeline.
//
// Drives the pure half of tools/scripts/build-host-product.mjs: manifest validation, artifact
// resolution over a faked directory listing, the staging plan, and the ISCC switch list. The
// path arithmetic and the /D switches are where this pipeline can silently rot — a wrong
// artefacts directory stages nothing and a missing #ifndef guard makes a hand compile disagree
// with a pipeline compile — so both live under test, and the template itself is held to the
// switch list by the drift check at the bottom.

import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import path from 'node:path';

import {
  normalizeProject, HOSTAGE_OWN_APP_ID, sanitizeBaseName, artifactCandidateDirs, resolveArtifacts,
  stagePlan, privateSymbolPlan, isccArgs, TEMPLATE_DEFINES, factoryPerformance,
  hostageManifestJson, showFileNameFor, factoryShow, backingFileIds,
} from '../../../tools/scripts/build-host-product.mjs';

const repoRoot = path.join(path.dirname(fileURLToPath(import.meta.url)), '..', '..', '..');

const goodProject = {
  productName: 'Super Rack',
  version: '2.1.0',
  publisher: 'Modus Operandi',
  appId: '9B2C4E86-1D2E-4F30-8A4B-000000000001',
  includeStandalone: true,
  includeVst3: true,
};

// --- the manifest --------------------------------------------------------------------------------

test('a complete manifest normalizes without errors', () => {
  const { project, errors } = normalizeProject(goodProject);
  assert.deepEqual(errors, []);
  assert.equal(project.productName, 'Super Rack');
});

test('the manifest refusals name their field', () => {
  assert.match(normalizeProject({ ...goodProject, productName: '  ' }).errors.join(), /productName/);
  assert.match(normalizeProject({ ...goodProject, version: 'two' }).errors.join(), /version/);
  assert.match(normalizeProject({ ...goodProject, appId: 'not-a-guid' }).errors.join(), /appId/);
  assert.match(
    normalizeProject({ ...goodProject, includeStandalone: false, includeVst3: false }).errors.join(),
    /no targets/);
});

test('absent target flags default to on — a fresh manifest builds everything', () => {
  const { project } = normalizeProject({ productName: 'X', appId: goodProject.appId });
  assert.equal(project.includeStandalone, true);
  assert.equal(project.includeVst3, true);
});

test('the setup base name survives hostile product names', () => {
  assert.equal(sanitizeBaseName('Super Rack!'), 'SuperRack');
  assert.equal(sanitizeBaseName('...'), 'HostProduct');
});

// --- finding artifacts ---------------------------------------------------------------------------

const fakeTree = (entries) => (dir) => entries[dir] ?? [];

test('artifact resolution prefers the config directory and falls back beside it', () => {
  const dirs = artifactCandidateDirs({ buildDir: '/b', config: 'Release' });
  const artifacts = resolveArtifacts({
    candidateDirs: dirs,
    listDir: fakeTree({
      [path.join('/b', 'CE', 'hostage', 'Release')]: ['HoSTageHeaderTests.exe', 'Hostage.exe'],
      [path.join('/b', 'CEHostVST3_artefacts', 'VST3')]: ['Hostage.vst3'],
      [path.join('/b', 'CE', 'hostage')]: ['HoSTagePluginScanner.exe', 'HoSTagePluginWorker.exe'],
      [path.join('/b', 'symbols', 'Release')]: ['HoSTagePluginWorker.pdb'],
    }),
  });
  assert.equal(artifacts.standaloneExe,
    path.join('/b', 'CE', 'hostage', 'Release', 'Hostage.exe'));
  // The VST3 came from the single-config layout — the fallback, not the preferred dir.
  assert.equal(artifacts.vst3Bundle,
    path.join('/b', 'CEHostVST3_artefacts', 'VST3', 'Hostage.vst3'));
  assert.equal(artifacts.scannerExe, path.join('/b', 'CE', 'hostage', 'HoSTagePluginScanner.exe'));
  assert.equal(artifacts.liveWorkerExe, path.join('/b', 'CE', 'hostage', 'HoSTagePluginWorker.exe'));
  assert.equal(artifacts.liveWorkerPdb,
    path.join('/b', 'symbols', 'Release', 'HoSTagePluginWorker.pdb'));
});

test('a staged scanner is never mistaken for the standalone', () => {
  const dirs = artifactCandidateDirs({ buildDir: '/b', config: 'Release' });
  const artifacts = resolveArtifacts({
    candidateDirs: dirs,
    listDir: fakeTree({
      [path.join('/b', 'CE', 'hostage', 'Release')]:
        ['HoSTagePluginScanner.exe', 'HoSTagePluginWorker.exe', 'Hostage.exe'],
    }),
  });
  assert.equal(path.basename(artifacts.standaloneExe), 'Hostage.exe');
});

// --- the staging plan ----------------------------------------------------------------------------

const foundArtifacts = {
  standaloneExe: path.join('/b', 'exe', 'Hostage.exe'),
  vst3Bundle: path.join('/b', 'vst3', 'Hostage.vst3'),
  scannerExe: path.join('/b', 'scan', 'HoSTagePluginScanner.exe'),
  liveWorkerExe: path.join('/b', 'scan', 'HoSTagePluginWorker.exe'),
  liveWorkerPdb: path.join('/b', 'symbols', 'HoSTagePluginWorker.pdb'),
  webDist: path.join('/repo', 'CE', 'web', 'dist'),
  notices: path.join('/b', 'exe', 'THIRD-PARTY-NOTICES.txt'),
};

test('the plan stages both targets with both workers beside each binary', () => {
  const { project } = normalizeProject(goodProject);
  const { ops, missing } = stagePlan({ project, artifacts: foundArtifacts, stageDir: '/s' });
  assert.deepEqual(missing, []);

  const targets = ops.map((op) => op.to);
  assert.ok(targets.includes(path.join('/s', 'Standalone', 'Hostage.exe')));
  assert.ok(targets.includes(path.join('/s', 'Standalone', 'HoSTagePluginScanner.exe')));
  assert.ok(targets.includes(path.join('/s', 'Standalone', 'HoSTagePluginWorker.exe')));
  assert.ok(targets.includes(path.join('/s', 'VST3', 'Hostage.vst3')));
  // The page the program shows, beside it.
  assert.ok(targets.includes(path.join('/s', 'Standalone', 'web', 'dist')));
  // The licences of the third-party code built in, beside the program.
  assert.ok(targets.includes(path.join('/s', 'Standalone', 'THIRD-PARTY-NOTICES.txt')));
  // Inside the bundle, beside the module — where the plug-in's worker search starts.
  assert.ok(targets.includes(path.join('/s', 'VST3', 'Hostage.vst3',
    'Contents', 'x86_64-win', 'HoSTagePluginScanner.exe')));
  assert.ok(targets.includes(path.join('/s', 'VST3', 'Hostage.vst3',
    'Contents', 'x86_64-win', 'HoSTagePluginWorker.exe')));
});

test('HoSTage itself ships the product installer script beside it; a product built with it does not', () => {
  // Build product moved from the editor's Hostage tab to HoSTage (Modus Operandi step 6), which
  // looks for tools/installer/HostProductTemplate.iss beside itself (HostRuntimeShared.h).
  const script = path.join('/s', 'Standalone', 'tools', 'installer', 'HostProductTemplate.iss');
  const official = { ...goodProject, appId: HOSTAGE_OWN_APP_ID, includeCreatorTools: true };
  const creator = normalizeProject(official, { officialHostage: true }).project;
  const creatorOps = stagePlan({ project: creator, artifacts: foundArtifacts, stageDir: '/s' }).ops;
  assert.ok(creatorOps.some((op) => op.to === script));
  assert.ok(creatorOps.some((op) => op.to === path.join('/s', 'Standalone', 'tools', 'installer', 'hostage.ico')));

  const product = normalizeProject(goodProject).project;
  assert.equal(product.includeCreatorTools, false, 'off unless asked for');
  const asked = normalizeProject({ ...goodProject, includeCreatorTools: true });
  assert.equal(asked.project.includeCreatorTools, false, 'and never for a product someone builds');
  assert.match(asked.errors.join(), /includeCreatorTools is only for HoSTage itself/);
  assert.ok(stagePlan({ project: product, artifacts: foundArtifacts, stageDir: '/s' }).ops
    .every((op) => !op.to.includes(path.join('tools', 'installer'))));
});

test("HoSTage's own id is reserved for HoSTage's own packaging", () => {
  // A product with it would be a creator (isCreator, HostageManifest.h) and share HoSTage's data
  // folder and installer identity.
  for (const appId of [HOSTAGE_OWN_APP_ID, HOSTAGE_OWN_APP_ID.toLowerCase()])
    assert.match(normalizeProject({ ...goodProject, appId }).errors.join(), /HoSTage's own/);
  assert.deepEqual(normalizeProject({ ...goodProject, appId: HOSTAGE_OWN_APP_ID }, { officialHostage: true }).errors, []);
  assert.match(normalizeProject(goodProject, { officialHostage: true }).errors.join(),
    /--official-hostage is only for HoSTage's own project/);
});

test('an appId must be a GUID with its dashes, which the runtime reads the same way', () => {
  // HostageManifest.h's normaliseProductId clears anything else, and a product with no id would
  // lose its own data folder.
  for (const appId of ['A'.repeat(36), '-'.repeat(36), '9B2C4E86-1D2E-4F30-8A4B-00000000000', '9B2C4E861D2E-4F30-8A4B-0000-00000001'])
    assert.match(normalizeProject({ ...goodProject, appId }).errors.join(), /appId/, appId);
});

test('a disabled target stages nothing of itself', () => {
  const { project } = normalizeProject({ ...goodProject, includeVst3: false });
  const { ops, missing } = stagePlan({ project, artifacts: foundArtifacts, stageDir: '/s' });
  assert.deepEqual(missing, []);
  assert.ok(ops.every((op) => !op.to.includes('VST3')));
});

test('missing artifacts refuse by name instead of staging half a product', () => {
  const { project } = normalizeProject(goodProject);
  const { missing } = stagePlan({
    project,
    artifacts: {
      standaloneExe: null, vst3Bundle: foundArtifacts.vst3Bundle,
      scannerExe: null, liveWorkerExe: null,
    },
    stageDir: '/s',
  });
  assert.match(missing.join('\n'), /HoSTage \(no \.exe/);
  assert.match(missing.join('\n'), /HoSTagePluginScanner/);
  assert.match(missing.join('\n'), /HoSTagePluginWorker/);
});

// --- the installer compile -----------------------------------------------------------------------

test('the ISCC switches carry the whole manifest and the discovered names', () => {
  const { project } = normalizeProject(goodProject);
  const args = isccArgs({
    project, stageDir: '/s', outDir: '/o', artifacts: foundArtifacts, templatePath: '/t.iss',
  });
  assert.ok(args.includes('/DMyAppName=Super Rack'));
  assert.ok(args.includes('/DMyAppId=9B2C4E86-1D2E-4F30-8A4B-000000000001'));
  assert.ok(args.includes('/DMySetupBase=SuperRack'));
  assert.ok(args.includes('/DIncludeStandalone=1'));
  assert.ok(args.includes('/DMyAppExeName=Hostage.exe'));
  assert.ok(args.includes('/DMyVst3BundleName=Hostage.vst3'));
  assert.equal(args.at(-1), '/t.iss', 'the template is the trailing positional');
});

test('every /D the script can pass has an #ifndef guard in the template', () => {
  // The drift check: a define without a guard makes a hand compile of the template disagree
  // with a pipeline compile — the CONspire.iss convention, enforced instead of remembered.
  const template = readFileSync(
    path.join(repoRoot, 'tools', 'installer', 'HostProductTemplate.iss'), 'utf8');
  for (const name of TEMPLATE_DEFINES)
    assert.match(template, new RegExp(`#ifndef ${name}\\b`), `${name} needs an #ifndef default`);
});

test('the template pins identity to the manifest appId, braces escaped for Inno', () => {
  const template = readFileSync(
    path.join(repoRoot, 'tools', 'installer', 'HostProductTemplate.iss'), 'utf8');
  assert.match(template, /AppId=\{\{\{#MyAppId\}\}/,
    'AppId must render {GUID} — {{ is the literal brace, {#MyAppId} the preprocessor value');
});

test('every target ships hostage.json, naming the product whose data folder it keeps', () => {
  // Without it a product falls back to the folder every product used to share, and two
  // products on one machine overwrite each other's rig (HostageManifest.h).
  const { project } = normalizeProject({ ...goodProject, appId: goodProject.appId.toLowerCase() });
  const { ops } = stagePlan({ project, artifacts: foundArtifacts, stageDir: '/s' });
  const staged = ops.filter((op) => op.to.endsWith('hostage.json'));
  assert.deepEqual(staged.map((op) => op.to).sort(), [
    path.join('/s', 'Standalone', 'hostage.json'),
    path.join('/s', 'VST3', 'Hostage.vst3', 'Contents', 'Resources', 'hostage.json'),
  ].sort(), 'beside the exe, and where the VST3 looks from its module — even with no factory rack');
  const manifest = JSON.parse(staged[0].contents);
  assert.deepEqual(manifest, {
    role: 'editor',
    product: { name: 'Super Rack', appId: goodProject.appId.toUpperCase() },
  }, 'a built product is the editor; the appId is upper-cased as the runtime folds it');

  const { project: standaloneOnly } = normalizeProject({ ...goodProject, includeVst3: false });
  assert.equal(stagePlan({ project: standaloneOnly, artifacts: foundArtifacts, stageDir: '/s' }).ops
    .filter((op) => op.to.endsWith('hostage.json')).length, 1, 'a disabled target ships none of it');
});

test('show media from songs and nested racks is staged beside both player forms', () => {
  const { project } = normalizeProject(goodProject);
  const asset = '0123456789abcdef0123456789abcdef.wav';
  const rack = {setlist:{items:[{backing:[{asset}]}]}};
  const show = {rack, library:{records:[{type:'rack', rackManifest:JSON.stringify(rack)}]}};
  assert.deepEqual(backingFileIds(show), [asset]);
  assert.throws(() => backingFileIds(null,{setlist:{items:[{backing:[{asset:'../a.wav'}]}]}}));
  const {ops} = stagePlan({project, artifacts:foundArtifacts, stageDir:'/s', backingFiles:[{asset, from:'/stems/one.wav'}]});
  assert.deepEqual(ops.filter(op => op.from === '/stems/one.wav').map(op=>op.to), [
    path.join('/s','Standalone','shows','Backing files',asset),
    path.join('/s','VST3','Hostage.vst3','Contents','Resources','shows','Backing files',asset),
  ]);
});

test('a show ships in a shows folder beside each target, and is the product\'s first show', () => {
  // The rack alone is not enough: a song that loads its own rack points at a sound-library
  // record, and only the show carries those (HostShow.h).
  const { project } = normalizeProject(goodProject);
  const showJson = '{"format":"hostage-show","name":"Super Rack"}\n';
  const showFileName = showFileNameFor(project.productName);
  assert.equal(showFileName, 'Super Rack.hostageshow');
  const { ops } = stagePlan({ project, artifacts: foundArtifacts, stageDir: '/s', showJson, showFileName });
  const shows = ops.filter((op) => op.to.endsWith('.hostageshow'));
  assert.deepEqual(shows.map((op) => op.to).sort(), [
    path.join('/s', 'Standalone', 'shows', 'Super Rack.hostageshow'),
    path.join('/s', 'VST3', 'Hostage.vst3', 'Contents', 'Resources', 'shows', 'Super Rack.hostageshow'),
  ].sort());
  assert.ok(shows.every((op) => op.kind === 'writeFile' && op.contents === showJson));
  const manifests = ops.filter((op) => op.to.endsWith('hostage.json')).map((op) => JSON.parse(op.contents));
  assert.ok(manifests.length === 2 && manifests.every((m) => m.show === 'Super Rack.hostageshow'),
    'hostage.json names it, so the first start opens it');

  const bare = stagePlan({ project, artifacts: foundArtifacts, stageDir: '/s' }).ops;
  assert.ok(bare.every((op) => !op.to.endsWith('.hostageshow')));
  assert.ok(bare.filter((op) => op.to.endsWith('hostage.json'))
    .every((op) => !('show' in JSON.parse(op.contents))), 'no show, no show named');
  assert.equal(showFileNameFor('A/B: Live'), 'AB Live.hostageshow', 'nothing a file system refuses');
  assert.equal(showFileNameFor('..'), 'Show.hostageshow');
});

test('a shipped show carries no stage notes, in its rack or in any rack its songs load', () => {
  const show = {
    format: 'hostage-show',
    rack: { setlist: { items: [{ name: 'One', notes: 'capo 3' }] } },
    library: { records: [
      { recordId: 'r1', type: 'rack', rackManifest: JSON.stringify({ setlist: { items: [{ name: 'Two', notes: 'in G' }] } }) },
      { recordId: 'p1', type: 'preset', stateBlob: 'AAAA' },
    ] },
  };
  const shipped = factoryShow(show);
  assert.equal(shipped.rack.setlist.items[0].notes, '');
  assert.equal(JSON.parse(shipped.library.records[0].rackManifest).setlist.items[0].notes, '');
  assert.deepEqual(shipped.library.records[1], show.library.records[1], 'a sound is not a rack and is left alone');
  assert.equal(factoryShow(show, { includeStageNotes: true }), show, 'kept when the project asks');
});

test('a factory performance stages beside the exe and into the bundle resources', () => {
  const { project } = normalizeProject(goodProject);
  const { ops } = stagePlan({
    project, artifacts: foundArtifacts, stageDir: '/s', performanceJson: '{"name":"Rack"}\n',
  });
  const staged = ops.filter((op) => op.to.includes('factory-performance.json'));
  const targets = staged.map((op) => op.to);
  assert.ok(targets.includes(path.join('/s', 'Standalone', 'factory-performance.json')));
  assert.ok(targets.includes(path.join('/s', 'VST3', 'Hostage.vst3',
    'Contents', 'Resources', 'factory-performance.json')));

  // WRITTEN, not copied. Copying the author's own session file across is exactly how their
  // stage notes would reach the product with the strip in place but bypassed.
  assert.ok(staged.every((op) => op.kind === 'writeFile' && op.from === undefined),
    'the shipped rack is content this build produced, never the author\'s file');
  assert.ok(staged.every((op) => op.contents === '{"name":"Rack"}\n'));
});

// CURATION AND WHAT TRAVELS. Nothing about a library record can leave this machine at all —
// there is no export command, the support bundle is an allowlist that does not name the library
// (library.db, or the library.json an older install is imported from),
// and a built product ships the rack manifest rather than the library. The one thing that does
// travel is the authored rack, and it carries the single piece of personal prose in a
// Performance: a setlist item's notes, "what the player needs to read on stage".

test('stage notes are stripped from the rack a product ships', () => {
  const authored = {
    name: 'Friday',
    setlist: {
      currentIndex: 0,
      items: [
        { itemId: 'a', name: 'Opener', sceneId: 's1', tempo: 124,
          notes: 'Wait for Dave. Second verse is a semitone up.' },
        { itemId: 'b', name: 'Closer', sceneId: 's2', notes: '' },
      ],
    },
    patterns: [{ patternId: 'p1', name: 'Beat' }],
  };

  const chart = { items: [{ name:'Verse', chart:'Am    F\nHold on' }] };
  const withCharts = { ...authored, arrangement:chart, setlist:{ items:[{ notes:'Intro', sections:chart }] } };
  const stripped = factoryPerformance(withCharts);
  assert.equal(stripped.arrangement.items[0].chart, '');
  assert.equal(stripped.setlist.items[0].sections.items[0].chart, '');
  assert.equal(factoryPerformance(withCharts, {includeStageNotes:true}).arrangement.items[0].chart, chart.items[0].chart);
  const shipped = factoryPerformance(authored);
  assert.equal(shipped.setlist.items[0].notes, '', 'the prose goes');
  assert.equal(shipped.setlist.items[0].name, 'Opener', 'the song name stays — the set is what it plays');
  assert.equal(shipped.setlist.items[0].sceneId, 's1');
  assert.equal(shipped.setlist.items[0].tempo, 124);
  assert.deepEqual(shipped.patterns, authored.patterns, 'nothing else is touched');
  assert.equal(shipped.setlist.currentIndex, 0);

  // The author's own object is not modified — the build must not edit the session it read.
  assert.match(authored.setlist.items[0].notes, /Wait for Dave/,
    'stripping produces a copy; the editor\'s live session is not rewritten by a build');
});

test('stage notes travel only when the project asks for them', () => {
  const authored = { setlist: { items: [{ itemId: 'a', notes: 'Capo 3' }] } };

  assert.equal(factoryPerformance(authored, { includeStageNotes: true })
                 .setlist.items[0].notes, 'Capo 3');
  assert.equal(factoryPerformance(authored, { includeStageNotes: false })
                 .setlist.items[0].notes, '');

  // The default is the asymmetry, and it is the whole decision: a build that published somebody's
  // notes cannot be taken back, and one that left them out can be run again.
  assert.equal(factoryPerformance(authored).setlist.items[0].notes, '');
  assert.equal(normalizeProject(goodProject).project.includeStageNotes, false,
    'a project that never mentions the field means no');
  assert.equal(normalizeProject({ ...goodProject, includeStageNotes: true }).project.includeStageNotes,
    true, 'and one that asks for them gets them');
});

test('a rack with no setlist, or none at all, survives the strip', () => {
  assert.equal(factoryPerformance(null), null, 'no rack is no rack, not a crash');
  assert.equal(factoryPerformance('nonsense'), null);
  assert.deepEqual(factoryPerformance({ patterns: [] }), { patterns: [] },
    'a rack with no setlist passes through whole');
  assert.deepEqual(factoryPerformance({ setlist: { items: [] } }), { setlist: { items: [] } });

  // An item with no notes field is left exactly as it was rather than gaining an empty one.
  const bare = { setlist: { items: [{ itemId: 'a', name: 'Song' }] } };
  assert.deepEqual(factoryPerformance(bare), bare);
});

test('no factory performance stages none — the product starts empty, not broken', () => {
  const { project } = normalizeProject(goodProject);
  const { ops, missing } = stagePlan({ project, artifacts: foundArtifacts, stageDir: '/s' });
  assert.deepEqual(missing, []);
  assert.ok(ops.every((op) => !op.to.includes('factory-performance')));
});

test('matching worker symbols are archived privately and never enter the customer stage', () => {
  const { project } = normalizeProject(goodProject);
  const exeHash = 'a'.repeat(64);
  const pdbHash = 'b'.repeat(64);
  const plan = privateSymbolPlan({
    project, artifacts: foundArtifacts, symbolsRoot: '/private',
    workerExeSha256: exeHash, workerPdbSha256: pdbHash,
  });
  assert.deepEqual(plan.missing, []);
  assert.deepEqual(plan.ops, [{
    kind: 'copyFile',
    from: foundArtifacts.liveWorkerPdb,
    to: path.join('/private', '2.1.0', 'aaaaaaaaaaaaaaaa', 'HoSTagePluginWorker.pdb'),
  }]);
  assert.equal(plan.manifest.binary.sha256, exeHash);
  assert.equal(plan.manifest.symbols.sha256, pdbHash);
  assert.equal(plan.manifest.visibility, 'private-not-shipped');

  const stage = stagePlan({ project, artifacts: foundArtifacts, stageDir: '/s' });
  assert.ok(stage.ops.every((op) => !op.to.toLowerCase().endsWith('.pdb')),
    'PDB files must never be copied under the installer source tree');
});

test('product assembly refuses a worker binary whose matching PDB was not preserved', () => {
  const { project } = normalizeProject(goodProject);
  const plan = privateSymbolPlan({
    project, artifacts: { ...foundArtifacts, liveWorkerPdb: null }, symbolsRoot: '/private',
    workerExeSha256: 'a'.repeat(64), workerPdbSha256: null,
  });
  assert.match(plan.missing.join('\n'), /HoSTagePluginWorker\.pdb/);
  assert.deepEqual(plan.ops, []);
});

test('the editor installer ships no plug-in worker or scanner: they are HoSTage\'s', () => {
  // The editor hosts no plug-ins since HoSTage left it (Modus Operandi step 6). The worker's
  // private symbols are archived by HoSTage's own packaging (privateSymbolPlan, above).
  const script = readFileSync(path.join(
    repoRoot, 'tools', 'scripts', 'package-installer.ps1'), 'utf8');
  const installer = readFileSync(path.join(
    repoRoot, 'tools', 'installer', 'CONspire.iss'), 'utf8');
  const cmake = readFileSync(path.join(repoRoot, 'CMakeLists.txt'), 'utf8');

  assert.doesNotMatch(installer, /CONspirePlugin(Scanner|Worker)/);
  assert.doesNotMatch(script, /Archive-PrivateWorkerSymbols|Stage-HostTemplate|templates\\hostage/);
  assert.doesNotMatch(cmake, /install\(TARGETS CONspirePlugin(Scanner|Worker)[^)]*COMPONENT CONspire/);
  assert.doesNotMatch(installer, /\.pdb\b/i,
    'the customer installer must never collect private debug symbols');
});

// Follow component imports from the standalone entry point, including Svelte state
// modules used by child components. Exclude store definitions from evidence of UI use.
function hostageComponentSources() {
  const pending = [path.join(repoRoot, 'CE/web/src/HostRuntime.svelte')];
  const sources = new Map();
  while (pending.length) {
    const file = pending.pop();
    if (sources.has(file)) continue;
    const source = readFileSync(file, 'utf8');
    sources.set(file, source);
    for (const [, specifier] of source.matchAll(/(?:\bfrom\s+|\bimport\s*\(\s*)['"](\.[^'"]+\.svelte(?:\.js)?)['"]/g))
      pending.push(path.resolve(path.dirname(file), specifier));
  }
  return [...sources.values()].join('\n');
}

test('persisted rack and performance lists expose their native edit operations', () => {
  const readRepo = (...parts) => readFileSync(path.join(repoRoot, ...parts), 'utf8');
  const host = readRepo('CE', 'web', 'src', 'CE_Application', 'sections', 'InstrumentHostView.svelte');
  const mixer = readRepo('CE', 'web', 'src', 'CE_Application', 'sections', 'HostMixerPanel.svelte');
  // The songs are their own component inside Performance; their controls count as its.
  const performance = readRepo('CE', 'web', 'src', 'CE_Application', 'sections', 'PerformancePanel.svelte')
    + readRepo('CE', 'web', 'src', 'CE_Application', 'sections', 'performance', 'SongsPage.svelte');

  for (const operation of ['moveRackPart', 'renameControlPage'])
    assert.match(host, new RegExp(`\\b${operation}\\b`), `${operation} needs a reachable host control`);
  // A return and a bus are renamed where their chain is shown, a macro in its own tab.
  const chain = readRepo('CE', 'web', 'src', 'CE_Application', 'sections', 'chain', 'ChainView.svelte');
  const macros = readRepo('CE', 'web', 'src', 'CE_Application', 'sections', 'MacrosTab.svelte');
  assert.match(chain, /onchange=\{\(e\) => \(shared\.kind === 'bus' \? renameBus : renameReturn\)\(shared\.id,/,
    'a return and a bus need a reachable rename control');
  assert.match(macros, /onchange=\{\(e\) => renameMacro\(macro\.macroId,/, 'a macro needs a reachable rename control');
  assert.match(mixer, /\brenameBus\b/, 'group buses need a reachable rename control');
  for (const operation of ['renameScene', 'moveSetlistItem'])
    assert.match(performance, new RegExp(`\\b${operation}\\b`), `${operation} needs a reachable performance control`);

  assert.equal([...mixer.matchAll(/data-testid="bus-strip"/g)].length, 1,
    'the bus strip belongs to the bus bank once, never inside every part send section');
});

test('every command-sending store export is reachable from Svelte or deliberately internal', () => {
  const store = readFileSync(path.join(
    repoRoot, 'CE', 'web', 'src', 'CE_Application', 'stores', 'instrumentHost.js'), 'utf8');
  const ui = hostageComponentSources();

  const commandExports = store.split(/(?=export const\s+)/).flatMap((source) => {
    const name = source.match(/^export const\s+(\w+)/)?.[1];
    // Command wrappers are deliberately tiny. Limiting the declaration slice avoids assigning
    // a later exported function's send() to a long derived-store declaration.
    return name && /\bsend\s*\(/.test(source.slice(0, 500)) ? [name] : [];
  });
  const internal = new Set(['requestHostState']); // bridge initialization, not a visible action
  const unreachable = commandExports.filter((name) => !internal.has(name)
    && !(new RegExp(`\\b${name}\\b`)).test(ui)).sort();

  assert.ok(commandExports.length > 240, 'the audit must cover the complete exported command API');
  assert.deepEqual(unreachable, [],
    `command exports without a Svelte route: ${unreachable.join(', ')}`);
});
