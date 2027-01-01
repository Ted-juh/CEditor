// build-host-product.mjs — assemble the generated Hostage product.
//
//   node tools/scripts/build-host-product.mjs --project <host-project.json> [--build-dir <dir>]
//        [--config Release] [--out <dir>] [--iscc <ISCC.exe>] [--stage-only] [--prerequisites-dir <dir>]
//        [--official-hostage]   (HoSTage's own packaging only: its reserved appId and includeCreatorTools)
//
// WHAT THIS DOES AND DOES NOT DO. The C++ targets (HoSTage, the scan and
// live-processing workers) are already built by CMake; this script finds them and stages them
// laid out the way the installer wants, and compiles tools/installer/HostProductTemplate.iss
// with the Host Project's manifest as /D switches. It does not compile C++ — per-product binary
// identity (CE_HOST_PRODUCT_NAME and friends) is CMake's job, and a rebuild with those cache
// vars is a separate, slower path than "wrap what exists in an installer".
//
// Without ISCC (any non-Windows machine, or Inno not installed) it stages everything, writes
// the exact ISCC command it would have run, and still exits 0 — the staging IS verifiable
// anywhere, and pretending the missing compiler is a failure would make every Linux run red
// for a reason nobody can fix there. The missing-installer case is called out in the summary
// so a run that skipped it cannot be read as one that produced it.
//
// The manifest, path and staging planners are pure functions, which is what
// CE/web/test/hostProductBuild.test.js drives. Only the CLI hashes/copies the already-built files.

import {
  existsSync, mkdirSync, cpSync, rmSync, readFileSync, readdirSync, createReadStream,
  writeFileSync,
} from 'node:fs';
import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const REPO = path.resolve(HERE, '../..');

// --- the manifest ------------------------------------------------------------------------------

/** Fills defaults and reports what makes the manifest unbuildable. Never throws: the CLI turns
    errors into a readable refusal, tests assert on them. */
/** HoSTage's own installer identity (HostageManifest.h, hostageOwnAppId). Only HoSTage's own
 *  packaging (tools/installer/hostage-windows.json, with --official-hostage) may build with it: a
 *  product carrying it would be a creator, and would share HoSTage's data folder and installer. */
export const HOSTAGE_OWN_APP_ID = '6CD338E9-0864-4072-894C-B4AC9BEAE5DF';

const GUID = /^[0-9A-F]{8}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{12}$/i;

export function normalizeProject(raw, { officialHostage = false } = {}) {
  const project = {
    productName: String(raw?.productName ?? '').trim(),
    version: String(raw?.version ?? '').trim() || '1.0.0',
    publisher: String(raw?.publisher ?? '').trim(),
    appId: String(raw?.appId ?? '').trim(),
    includeStandalone: raw?.includeStandalone !== false,
    includeVst3: raw?.includeVst3 !== false,
    // Opposite default to the two above, and deliberately: see factoryPerformance below. An
    // absent field means "do not publish my stage notes", which is what every project written
    // before this existed meant whether or not it knew it.
    includeStageNotes: raw?.includeStageNotes === true,
    // HoSTage itself (tools/installer/hostage-windows.json) builds products: Build product moved
    // there from the editor's Hostage tab (Modus Operandi step 6). It ships the installer script a
    // product is compiled from beside the program, where HostRuntimeShared.h looks for it. Only
    // HoSTage's own packaging (--official-hostage) may: a product someone builds is never a creator.
    includeCreatorTools: officialHostage && raw?.includeCreatorTools === true,
    // HoSTage in a DAW (CE/hostage/plugin): a VST3, a CLAP and an LV2 that start the installed program.
    includeDawPlugins: officialHostage && raw?.includeDawPlugins === true,
  };

  const errors = [];
  if (!project.productName) errors.push('productName is empty');
  if (!/^\d+(\.\d+)*$/.test(project.version)) errors.push(`version "${project.version}" is not dotted numbers`);
  if (!GUID.test(project.appId)) errors.push('appId is missing or not a GUID (the editor mints it — build from a saved Host Project)');
  const isHostage = project.appId.toUpperCase() === HOSTAGE_OWN_APP_ID;
  if (isHostage && !officialHostage)
    errors.push("appId is HoSTage's own; a product needs one of its own (only HoSTage's packaging passes --official-hostage)");
  if (officialHostage && !isHostage)
    errors.push("--official-hostage is only for HoSTage's own project (tools/installer/hostage-windows.json)");
  if (raw?.includeCreatorTools === true && !officialHostage)
    errors.push('includeCreatorTools is only for HoSTage itself (--official-hostage)');
  if (!project.includeStandalone && !project.includeVst3) errors.push('no targets enabled');
  return { project, errors };
}

/**
 * The authored rack as it should ship inside a built product.
 *
 * WHY THIS EXISTS. The editor's live session IS the product's factory rack — it is copied into
 * every standalone and every VST3 bundle as factory-performance.json. Almost all of a
 * Performance is descriptive: patterns, clips, scenes, routing, mixer, the names of songs. One
 * field is not. A setlist item's `notes` is documented in PatternModel.h as "what the player
 * needs to read on stage", which is somebody's own words about their own gig — a cue, a key
 * change, a reminder about the second verse. Handing a colleague your VST3 handed them that too.
 *
 * So this is the descriptive/personal split, made once, in the only place anything about a rack
 * leaves the machine: notes are stripped unless the project explicitly asks for them. Nothing
 * else is touched, because nothing else is personal.
 *
 * `includeStageNotes` defaults to false and the asymmetry is the point. A build that quietly
 * published somebody's notes cannot be taken back; a build that left them out can be run again.
 */
export function factoryPerformance(raw, { includeStageNotes = false } = {}) {
  if (!raw || typeof raw !== 'object') return null;
  if (includeStageNotes) return raw;

  const withoutCharts = arrangement => ({
    ...arrangement,
    items: arrangement.items.map(section => section?.chart ? { ...section, chart: '' } : section),
  });
  const shipped = { ...raw };
  if (Array.isArray(raw.arrangement?.items))
    shipped.arrangement = withoutCharts(raw.arrangement);
  if (Array.isArray(raw.setlist?.items)) {
    shipped.setlist = { ...raw.setlist, items: raw.setlist.items.map(song => {
      if (!song || typeof song !== 'object') return song;
      const copy = { ...song };
      if (copy.notes !== undefined) copy.notes = '';
      if (Array.isArray(song.sections?.items)) copy.sections = withoutCharts(song.sections);
      return copy;
    }) };
  }
  return shipped;
}

/** hostage.json: which program this is and which product (CE/src/InstrumentHost/HostageManifest.h).
    A built product is the editor. Its appId names its data folder, so two products on one machine
    keep two rigs; a product shipped without this file falls back to the folder every product used
    to share. Upper-cased here as the runtime does, so the file and the folder agree. */
export function hostageManifestJson(project, showFileName = null) {
  const manifest = {
    role: 'editor',
    product: { name: project.productName, appId: String(project.appId).toUpperCase() },
  };
  // The built-in show the product opens on its very first start (HostShow.h).
  if (showFileName) manifest.show = showFileName;
  return `${JSON.stringify(manifest, null, 2)}\n`;
}

/** The file a product's built-in show ships as: the product's name with what a file system
    refuses taken out. "Super Rack!" -> "Super Rack!.hostageshow",
    "A/B: Live" -> "AB Live.hostageshow". */
export function showFileNameFor(productName) {
  const legal = String(productName).replace(/["#@,;:<>*^|?\\/]/g, '').trim()
    .replace(/^\.+/, '').trim().slice(0, 120);
  return `${legal || 'Show'}.hostageshow`;
}

/** The show as it should ship inside a product: the rack and every captured rack its songs
    load, with the setlist's stage notes taken out unless the project asks for them — the same
    split factoryPerformance makes, applied to every rack the show carries. The editor already
    writes it this way; this holds a show handed over by any other route to the same rule. */
export function factoryShow(raw, { includeStageNotes = false } = {}) {
  if (!raw || typeof raw !== 'object') return null;
  if (includeStageNotes) return raw;
  const records = Array.isArray(raw.library?.records) ? raw.library.records : null;
  return {
    ...raw,
    rack: factoryPerformance(raw.rack, { includeStageNotes }) ?? raw.rack,
    ...(records ? {
      library: {
        ...raw.library,
        records: records.map((record) => {
          if (!record || typeof record.rackManifest !== 'string' || !record.rackManifest) return record;
          try {
            return { ...record, rackManifest: JSON.stringify(factoryPerformance(JSON.parse(record.rackManifest))) };
          } catch {
            return record;
          }
        }),
      },
    } : {}),
  };
}

/** The installer's OutputBaseFilename half: the product name with everything hostile to a
    filename removed. "Super Rack!" -> "SuperRack". */
export function sanitizeBaseName(productName) {
  const cleaned = String(productName).replace(/[^0-9A-Za-z]+/g, '');
  return cleaned || 'HostProduct';
}

// --- finding what CMake built ------------------------------------------------------------------

/** Where each artifact can be, in preference order. Multi-config generators (Visual Studio)
    nest a config directory; single-config (Ninja) does not — both layouts are listed so the
    same script serves CI's tree and a local one. */
export function artifactCandidateDirs({ buildDir, config }) {
  const cfg = config || 'Release';
  return {
    // CE/hostage in the root build (HoSTage, its scanner and its worker side by side).
    standalone: [
      path.join(buildDir, 'CE', 'hostage', cfg),
      path.join(buildDir, 'CE', 'hostage'),
    ],
    vst3: [
      path.join(buildDir, 'CEHostVST3_artefacts', cfg, 'VST3'),
      path.join(buildDir, 'CEHostVST3_artefacts', 'VST3'),
    ],
    scanner: [
      path.join(buildDir, 'CE', 'hostage', cfg),
      path.join(buildDir, 'CE', 'hostage'),
    ],
    symbols: [
      path.join(buildDir, 'symbols', cfg),
      path.join(buildDir, 'symbols'),
    ],
  };
}

/** Resolves the shipping artifacts plus the private worker PDB through injected fs probes.
    `listDir` returns basenames or []
    for a missing directory. Missing artifacts come back null — the caller decides which ones
    the manifest actually needs. */
export function resolveArtifacts({ candidateDirs, listDir }) {
  const firstMatch = (dirs, pick) => {
    for (const dir of dirs) {
      const name = listDir(dir).find(pick);
      if (name) return path.join(dir, name);
    }
    return null;
  };

  return {
    // The tests and probes are built beside it, so the program is found by its name.
    standaloneExe: firstMatch(candidateDirs.standalone, (n) => n.toLowerCase() === 'hostage.exe'),
    hardwareCatalog: firstMatch(candidateDirs.standalone, (n) => n === "Hardware instruments"),
    notices: firstMatch(candidateDirs.standalone, (n) => n === 'THIRD-PARTY-NOTICES.txt'),
    vst3Bundle: firstMatch(candidateDirs.vst3, (n) => n.toLowerCase().endsWith('.vst3')),
    scannerExe: firstMatch(candidateDirs.scanner, (n) => n.toLowerCase() === 'hostagepluginscanner.exe'),
    liveWorkerExe: firstMatch(candidateDirs.scanner, (n) => n.toLowerCase() === 'hostagepluginworker.exe'),
    liveWorkerPdb: firstMatch(candidateDirs.symbols ?? [],
      (n) => n.toLowerCase() === 'hostagepluginworker.pdb'),
  };
}

// --- staging -----------------------------------------------------------------------------------

/** The copy operations that turn built artifacts into the installer's source tree:

      <stageDir>/Standalone/<exe> + both worker executables + hostage.json
      <stageDir>/VST3/<bundle>.vst3/** (+ both workers beside the module, hostage.json in
                                         Contents/Resources)

    Pure: returns operations, executes nothing. Only the targets the manifest enables appear,
    and each op names the artifact it needs so a missing one refuses with its own name. */
export function backingFileIds(show, performance) {
  const ids = new Set();
  function collect(rack) {
    for (const song of rack?.setlist?.items ?? []) {
      for (const stem of song?.backing ?? []) {
        if (!/^[a-f0-9]{32}\.[a-z0-9]{1,8}$/.test(stem.asset))
          throw new Error('Invalid backing file identifier in the show');
        ids.add(stem.asset);
      }
    }
  }
  collect(show?.rack ?? performance);
  for (const record of show?.library?.records ?? [])
    if (record.type === 'rack' && record.rackManifest) collect(JSON.parse(record.rackManifest));
  return [...ids];
}

export function stagePlan({ project, artifacts, stageDir, performanceJson = null,
                            showJson = null, showFileName = null, backingFiles = [] }) {
  const show = showJson && showFileName ? showFileName : null;
  const ops = [];
  const missing = [];

  const addMedia = root => {
    for (const file of backingFiles) {
      const to = path.join(root, 'shows', 'Backing files', file.asset);
      ops.push(file.from ? {kind:'copyFile', from:file.from, to} : {kind:'writeFile', contents:file.contents, to});
    }
  };
  if (project.includeStandalone) {
    if (!artifacts.standaloneExe) missing.push('HoSTage (no .exe in the build folder\'s CE/hostage)');
    else {
      ops.push({ kind: 'copyFile', from: artifacts.standaloneExe, to: path.join(stageDir, 'Standalone', path.basename(artifacts.standaloneExe)) });
      addMedia(path.join(stageDir, 'Standalone'));
      if (artifacts.hardwareCatalog)
        ops.push({kind:"copyDir",from:artifacts.hardwareCatalog,to:path.join(stageDir,"Standalone","Hardware instruments")});
      // The page: the program shows host.html from a web/dist beside it (CE/hostage/src/Main.cpp).
      if (!artifacts.webDist) missing.push('the page (no host.html in CE/web/dist: npm run build in CE/web)');
      else ops.push({ kind: 'copyDir', from: artifacts.webDist, to: path.join(stageDir, 'Standalone', 'web', 'dist') });
      // Every third-party licence in HoSTage and its worker and scanner (CE/cmake/ThirdPartyNotices.cmake).
      if (!artifacts.notices) missing.push('THIRD-PARTY-NOTICES.txt beside the program (rebuild HoSTage)');
      else ops.push({ kind: 'copyFile', from: artifacts.notices, to: path.join(stageDir, 'Standalone', 'THIRD-PARTY-NOTICES.txt') });
      if (artifacts.scannerExe)
        ops.push({ kind: 'copyFile', from: artifacts.scannerExe, to: path.join(stageDir, 'Standalone', 'HoSTagePluginScanner.exe') });
      if (artifacts.liveWorkerExe)
        ops.push({ kind: 'copyFile', from: artifacts.liveWorkerExe, to: path.join(stageDir, 'Standalone', 'HoSTagePluginWorker.exe') });
      // WRITTEN, not copied: what ships is the stripped rack from factoryPerformance, and
      // copying the author's own file would put their stage notes back.
      if (performanceJson)
        ops.push({ kind: 'writeFile', contents: performanceJson, to: path.join(stageDir, 'Standalone', 'factory-performance.json') });
      ops.push({ kind: 'writeFile', contents: hostageManifestJson(project, show), to: path.join(stageDir, 'Standalone', 'hostage.json') });
      if (project.includeCreatorTools) {
        const tools = artifacts.creatorTools ?? path.join(REPO, 'tools', 'installer');
        for (const name of ['HostProductTemplate.iss', 'hostage.ico'])
          ops.push({ kind: 'copyFile', from: path.join(tools, name), to: path.join(stageDir, 'Standalone', 'tools', 'installer', name) });
      }
      if (show)
        ops.push({ kind: 'writeFile', contents: showJson, to: path.join(stageDir, 'Standalone', 'shows', show) });
    }
  }

  if (project.includeVst3) {
    if (!artifacts.vst3Bundle) missing.push('CEHostVST3 (no .vst3 bundle under its artefacts directory)');
    else {
      const bundleName = path.basename(artifacts.vst3Bundle);
      ops.push({ kind: 'copyDir', from: artifacts.vst3Bundle, to: path.join(stageDir, 'VST3', bundleName) });
      addMedia(path.join(stageDir, 'VST3', bundleName, 'Contents', 'Resources'));
      if (artifacts.scannerExe)
        ops.push({
          kind: 'copyFile',
          from: artifacts.scannerExe,
          // Beside the module: <bundle>/Contents/x86_64-win/ is where the plug-in's own binary
          // lives, and the runtime's worker search starts beside the loaded binary.
          to: path.join(stageDir, 'VST3', bundleName, 'Contents', 'x86_64-win', 'HoSTagePluginScanner.exe'),
        });
      if (artifacts.liveWorkerExe)
        ops.push({
          kind: 'copyFile',
          from: artifacts.liveWorkerExe,
          to: path.join(stageDir, 'VST3', bundleName, 'Contents', 'x86_64-win', 'HoSTagePluginWorker.exe'),
        });
      if (performanceJson)
        // Contents/Resources is the bundle's place for non-binary assets, and where the
        // runtime's factory-rack search looks from the module directory.
        ops.push({ kind: 'writeFile', contents: performanceJson, to: path.join(stageDir, 'VST3', bundleName, 'Contents', 'Resources', 'factory-performance.json') });
      // Where the runtime's manifest search looks from the module directory, like the rack.
      ops.push({ kind: 'writeFile', contents: hostageManifestJson(project, show), to: path.join(stageDir, 'VST3', bundleName, 'Contents', 'Resources', 'hostage.json') });
      if (show)
        ops.push({ kind: 'writeFile', contents: showJson, to: path.join(stageDir, 'VST3', bundleName, 'Contents', 'Resources', 'shows', show) });
    }
  }

  if (project.includeDawPlugins) {
    if (!artifacts.dawPlugins) missing.push('HoSTage.vst3, HoSTage.clap and HoSTage.lv2 (no plugins/HoSTage in the build folder)');
    else {
      for (const name of ['HoSTage.vst3', 'HoSTage.clap', 'HoSTage.lv2'])
        ops.push({ kind: 'copyDir', from: path.join(artifacts.dawPlugins, name), to: path.join(stageDir, 'DawPlugins', name) });
      if (artifacts.notices)
        ops.push({ kind: 'copyFile', from: artifacts.notices, to: path.join(stageDir, 'DawPlugins', 'HoSTage.vst3', 'Contents', 'Resources', 'THIRD-PARTY-NOTICES.txt') },
          { kind: 'copyFile', from: artifacts.notices, to: path.join(stageDir, 'DawPlugins', 'HoSTage.lv2', 'THIRD-PARTY-NOTICES.txt') });
    }
  }

  // The scanner is how the product finds instruments; a product without it would install and
  // then scan nothing, which is worse than refusing here.
  if ((project.includeStandalone || project.includeVst3) && !artifacts.scannerExe)
    missing.push('HoSTagePluginScanner.exe (the out-of-process scanner ships with every target)');
  if ((project.includeStandalone || project.includeVst3) && !artifacts.liveWorkerExe)
    missing.push('HoSTagePluginWorker.exe (live plug-in crash isolation ships with every target)');

  return { ops, missing };
}

/** Plans a private, content-addressed symbol archive beside (never inside) the installer stage.
    The executable and PDB hashes bind the archive to one exact build; rebuilding the same product
    version therefore creates another directory instead of silently replacing the symbols needed
    by older customer dumps. */
export function privateSymbolPlan({ project, artifacts, symbolsRoot,
                                    workerExeSha256, workerPdbSha256 }) {
  const missing = [];
  if (!artifacts.liveWorkerPdb)
    missing.push('HoSTagePluginWorker.pdb (private crash symbols were not produced)');
  if (!/^[0-9a-f]{64}$/i.test(workerExeSha256 ?? ''))
    missing.push('HoSTagePluginWorker.exe SHA-256');
  if (!/^[0-9a-f]{64}$/i.test(workerPdbSha256 ?? ''))
    missing.push('HoSTagePluginWorker.pdb SHA-256');
  if (missing.length > 0)
    return { ops: [], missing, manifest: null, manifestPath: null };

  const buildKey = workerExeSha256.toLowerCase().slice(0, 16);
  const archiveDir = path.join(symbolsRoot, project.version, buildKey);
  const pdbName = path.basename(artifacts.liveWorkerPdb);
  return {
    missing,
    ops: [{ kind: 'copyFile', from: artifacts.liveWorkerPdb,
            to: path.join(archiveDir, pdbName) }],
    manifestPath: path.join(archiveDir, 'symbols.json'),
    manifest: {
      schemaVersion: 1,
      visibility: 'private-not-shipped',
      product: { name: project.productName, version: project.version, appId: project.appId },
      binary: {
        name: 'HoSTagePluginWorker.exe',
        sha256: workerExeSha256.toLowerCase(),
      },
      symbols: { name: pdbName, sha256: workerPdbSha256.toLowerCase() },
    },
  };
}

async function sha256File(file) {
  const hash = createHash('sha256');
  for await (const chunk of createReadStream(file)) hash.update(chunk);
  return hash.digest('hex');
}

// --- the installer compile ---------------------------------------------------------------------

/** The ISCC argument list (no shell, execFile-style — spaces in values need no quoting). Every
    /D here has an #ifndef default in HostProductTemplate.iss; the drift test holds the two
    files together. */
export function isccArgs({ project, stageDir, outDir, artifacts, templatePath, prerequisitesDir }) {
  const args = [
    `/DMyAppName=${project.productName}`,
    `/DMyAppVersion=${project.version}`,
    `/DMyAppPublisher=${project.publisher}`,
    `/DMyAppId=${project.appId}`,
    `/DMySetupBase=${sanitizeBaseName(project.productName)}`,
    `/DMySourceDir=${stageDir}`,
    `/DMyOutputDir=${outDir}`,
    `/DIncludeStandalone=${project.includeStandalone ? '1' : '0'}`,
    `/DIncludeVst3=${project.includeVst3 ? '1' : '0'}`,
  ];
  if (project.includeDawPlugins) args.push('/DIncludeDawPlugins=1');
  if (artifacts.standaloneExe) args.push(`/DMyAppExeName=${path.basename(artifacts.standaloneExe)}`);
  if (artifacts.vst3Bundle) args.push(`/DMyVst3BundleName=${path.basename(artifacts.vst3Bundle)}`);
  if (prerequisitesDir) args.push(`/DWindowsPrerequisitesDir=${path.resolve(prerequisitesDir)}`);
  args.push(templatePath);
  return args;
}

/** Every /DName this script can pass. Exported for the drift test: each one must have an
    #ifndef guard in the template, or a hand compile and a pipeline compile diverge. */
export const TEMPLATE_DEFINES = [
  'MyAppName', 'MyAppVersion', 'MyAppPublisher', 'MyAppId', 'MySetupBase',
  'MySourceDir', 'MyOutputDir', 'IncludeStandalone', 'IncludeVst3', 'IncludeDawPlugins',
  'MyAppExeName', 'MyVst3BundleName', 'WindowsPrerequisitesDir',
];

export function findIscc(explicit) {
  const candidates = [
    explicit,
    'C:\\Program Files (x86)\\Inno Setup 6\\ISCC.exe',
    'C:\\Program Files\\Inno Setup 6\\ISCC.exe',
  ].filter(Boolean);
  return candidates.find((c) => existsSync(c)) ?? null;
}

// --- CLI ---------------------------------------------------------------------------------------

function parseArgs(argv) {
  const out = { config: 'Release' };
  for (let i = 0; i < argv.length; i += 1) {
    const flag = argv[i];
    const next = () => argv[++i];
    if (flag === '--project') out.project = next();
    else if (flag === '--build-dir') out.buildDir = next();
    else if (flag === '--config') out.config = next();
    else if (flag === '--out') out.out = next();
    else if (flag === '--iscc') out.iscc = next();
    else if (flag === '--stage-only') out.stageOnly = true;
    else if (flag === '--prerequisites-dir') out.prerequisitesDir = next();
    else if (flag === '--installer-dir') out.installerDir = next();
    else if (flag === '--performance') out.performance = next();
    else if (flag === '--show') out.show = next();
    else if (flag === '--official-hostage') out.officialHostage = true;
    else throw new Error(`unknown argument: ${flag}`);
  }
  if (!out.project) throw new Error('--project <host-project.json> is required');
  out.buildDir ??= path.join(REPO, 'build', 'native');
  out.out = path.resolve(out.out ?? path.join(REPO, 'build', 'host-product'));
  return out;
}

const realListDir = (dir) => {
  try {
    return readdirSync(dir);
  } catch {
    return [];
  }
};

async function main() {
  const args = parseArgs(process.argv.slice(2));

  const rawProject = JSON.parse(readFileSync(args.project, 'utf8'));
  const { project, errors } = normalizeProject(rawProject, { officialHostage: args.officialHostage === true });
  if (rawProject.bundleWindowsRuntimes && !args.stageOnly && !args.prerequisitesDir)
    errors.push('--prerequisites-dir must point to the x64 VC++ and WebView2 offline installers');
  if (errors.length > 0) {
    for (const e of errors) console.error(`REFUSED: ${e}`);
    process.exit(2);
  }
  console.log(`Building "${project.productName}" ${project.version} — targets:`
    + `${project.includeStandalone ? ' standalone' : ''}${project.includeVst3 ? ' vst3' : ''}`);

  const candidateDirs = artifactCandidateDirs({ buildDir: args.buildDir, config: args.config });
  const artifacts = resolveArtifacts({ candidateDirs, listDir: realListDir });
  const webDist = path.join(REPO, 'CE', 'web', 'dist');
  artifacts.webDist = existsSync(path.join(webDist, 'host.html')) ? webDist : null;
  const dawPlugins = path.join(args.buildDir, 'plugins', 'HoSTage');
  artifacts.dawPlugins = ['HoSTage.vst3', 'HoSTage.clap', 'HoSTage.lv2'].every((name) => existsSync(path.join(dawPlugins, name))) ? dawPlugins : null;
  for (const [kind, found] of Object.entries(artifacts))
    console.log(`  ${kind}: ${found ?? '(not found)'}`);

  // The show the editor wrote ships as the product's first show: the rack with every sound its
  // songs point at. Without one, the bare rack ships as the factory state, as before.
  let showJson = null;
  const embedded = new Map();
  const showFileName = showFileNameFor(project.productName);
  if (args.show && existsSync(args.show)) {
    try {
      let parsed = JSON.parse(readFileSync(args.show, 'utf8'));
      if (Array.isArray(parsed) && parsed[0] === 'HoSTage media 1') {
        const [, document, ...media] = parsed;
        const required = new Set(backingFileIds(document));
        for (const [info, ...chunks] of media) {
          if (!required.delete(info.asset)) throw new Error('Unexpected backing file in show');
          const bytes = Buffer.concat(chunks.map(chunk => Buffer.from(chunk, 'base64')));
          if (bytes.length !== info.bytes || createHash('sha256').update(bytes).digest('hex') !== info.sha256)
            throw new Error('Damaged backing file in show');
          embedded.set(info.asset, bytes);
        }
        if (required.size) throw new Error('Incomplete backing files in show');
        parsed = document;
      }
      if (parsed?.format === 'hostage-show') {
        showJson = `${JSON.stringify(factoryShow(parsed, { includeStageNotes: project.includeStageNotes }))}\n`;
        console.log(`  show: ${args.show} -> shows/${showFileName}`);
      }
    } catch (error) {
      if (/backing file/i.test(error.message)) throw error;
      showJson = null;
    }
    if (!showJson) console.log('  show: unreadable — shipping the bare rack instead');
  }

  // The authored rack ships as the product's factory state; a project built without one
  // starts empty, and the summary says which happened rather than leaving it to guesswork.
  const performanceFile = !showJson && args.performance && existsSync(args.performance) ? args.performance : null;
  let performanceJson = null;
  if (performanceFile) {
    let parsed = null;
    try {
      parsed = JSON.parse(readFileSync(performanceFile, 'utf8'));
    } catch {
      parsed = null;
    }
    // A rack that cannot be read ships as no rack. Copying the bytes across unread would be the
    // one path that bypasses the strip below, and "the product starts empty" is already a
    // documented outcome — quietly publishing an unreadable file is not.
    if (parsed === null) {
      console.log('  factory rack: unreadable — the product starts with an empty rack');
    } else {
      const shipped = factoryPerformance(parsed, { includeStageNotes: project.includeStageNotes });
      performanceJson = `${JSON.stringify(shipped, null, 2)}\n`;
      console.log(`  factory rack: ${performanceFile}`);
      console.log(project.includeStageNotes
        ? '  stage notes: INCLUDED — the setlist prose ships to whoever gets this product'
        : '  stage notes: stripped from the shipped rack');
    }
  } else if (!showJson) {
    console.log('  factory rack: none — the product starts with an empty rack');
  }

  const stageDir = path.join(args.out, 'stage');
  const backingFiles = backingFileIds(showJson && JSON.parse(showJson), performanceJson && JSON.parse(performanceJson)).map(asset => {
    if (embedded.has(asset)) return {asset, contents:embedded.get(asset)};
    const dir = path.dirname(showJson ? args.show : performanceFile);
    const from = [dir, path.dirname(dir)].map(base => path.join(base, 'Backing files', asset)).find(file => existsSync(file));
    if (!from) throw new Error('Missing backing file: ' + asset);
    return {asset, from};
  });
  const { ops, missing } = stagePlan({ project, artifacts, stageDir, performanceJson, showJson, showFileName, backingFiles });
  const symbolsRoot = path.join(args.out, 'private-symbols');
  const workerExeSha256 = artifacts.liveWorkerExe
    ? await sha256File(artifacts.liveWorkerExe) : null;
  const workerPdbSha256 = artifacts.liveWorkerPdb
    ? await sha256File(artifacts.liveWorkerPdb) : null;
  const symbolPlan = privateSymbolPlan({ project, artifacts, symbolsRoot,
    workerExeSha256, workerPdbSha256 });
  const allMissing = [...missing, ...symbolPlan.missing];
  if (allMissing.length > 0) {
    for (const m of allMissing) console.error(`MISSING: ${m}`);
    console.error('Build the C++ targets first (cmake --build build/native --target HoSTage HoSTagePluginScanner HoSTagePluginWorker HoSTage_vst3 HoSTage_clap HoSTage_lv2).');
    process.exit(3);
  }

  rmSync(stageDir, { recursive: true, force: true });
  for (const op of ops) {
    mkdirSync(path.dirname(op.to), { recursive: true });
    if (op.kind === 'copyDir') cpSync(op.from, op.to, { recursive: true });
    else if (op.kind === 'writeFile') writeFileSync(op.to, op.contents);
    else cpSync(op.from, op.to);
    console.log(`  staged ${path.relative(args.out, op.to)}`);
  }

  for (const op of symbolPlan.ops) {
    mkdirSync(path.dirname(op.to), { recursive: true });
    cpSync(op.from, op.to);
  }
  mkdirSync(path.dirname(symbolPlan.manifestPath), { recursive: true });
  writeFileSync(symbolPlan.manifestPath, `${JSON.stringify(symbolPlan.manifest, null, 2)}\n`);
  console.log(`  private symbols: ${path.dirname(symbolPlan.manifestPath)} (not staged)`);

  if (args.stageOnly) {
    console.log(`DONE (stage only): ${stageDir}`);
    return;
  }

  const installerDir = args.installerDir ? path.resolve(args.installerDir) : path.join(args.out, 'installer');
  mkdirSync(installerDir, { recursive: true });
  const templatePath = path.join(REPO, 'tools', 'installer', 'HostProductTemplate.iss');
  const compileArgs = isccArgs({ project, stageDir, outDir: installerDir, artifacts, templatePath,
    prerequisitesDir: rawProject.bundleWindowsRuntimes ? args.prerequisitesDir : undefined });

  const iscc = findIscc(args.iscc);
  if (rawProject.bundleWindowsRuntimes) {
    if (!iscc) throw new Error('Inno Setup is required to compile the official installer. Use --stage-only to stage files.');
  }
  if (iscc == null) {
    console.log('ISCC not found — staged the product folder, skipped the installer compile.');
    console.log(`  would run: ISCC ${compileArgs.join(' ')}`);
    console.log(`DONE (no installer): ${stageDir}`);
    return;
  }

  console.log(`  ISCC ${compileArgs.join(' ')}`);
  execFileSync(iscc, compileArgs, { stdio: 'inherit' });
  const setupName = `${sanitizeBaseName(project.productName)}-Setup-${project.version}.exe`;
  console.log(`DONE: ${path.join(installerDir, setupName)}`);
}

if (import.meta.url === pathToFileURL(process.argv[1] ?? '').href) await main();
