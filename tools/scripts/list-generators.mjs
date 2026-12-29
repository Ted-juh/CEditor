// Read-only. Never import a generator: several write files at module scope.
// Run from anywhere: node tools/scripts/list-generators.mjs [--json]
// order contains [command, argv, repo-relative cwd] in prerequisite order.
// Manual sources (PDFs, browsers, network, arbitrary CLI destinations) stay out.
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { dirname, basename, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = fileURLToPath(import.meta.url);
const root = resolve(dirname(here), '../..');
const web = 'CE/web';
const app = web + '/src/CE_Application';
const generated = app + '/generated';
const scripts = 'tools/scripts';
const profiles = 'CE/profiles/test';
const panels = 'CE/panels';
const cpp = 'CE/core/scripting/src';
const boot = ['--import', './test/support/register-svelte.mjs'];

function sources(repo) {
  const names = execFileSync('git', ['ls-files', '-z'], {
    cwd: repo, encoding: 'utf8', maxBuffer: 32 * 1024 * 1024,
  }).split('\0').filter(Boolean);
  const code = new Map();
  for (const path of names) {
    if (/(^|\/)(thirdparty|node_modules|\.vite|dist|generated)\//.test(path)) continue;
    if (!/\.(?:[cm]?js|ts|py)$/.test(path) || /\.(?:test|spec)\./.test(path)) continue;
    code.set(path, readFileSync(join(repo, path), 'utf8'));
  }
  return { names, code };
}

// Direct writers are discoverable. A reviewed recipe supplies dynamic destinations,
// wrappers, input requirements and flags that cannot be inferred from a call name.
export function writers(code) {
  return [...code].filter(([, source]) =>
    /\b(?:writeFile(?:Sync)?|copyFile(?:Sync)?|write_text|write_bytes)\s*\(/.test(source)
  ).map(([file]) => file);
}

function identityInputs(code) {
  const result = [];
  for (const [file, source] of code) {
    if (file === scripts + '/list-generators.mjs') continue;
    if (!/^(CE\/web\/scripts|tools\/scripts|tools\/profiles)\//.test(file)) continue;
    source.split('\n').forEach((line, index) => {
      const add = (kind, input) => result.push({ file, line: index + 1, kind, input });
      for (const m of line.matchAll(/\b(seed|salt|guid)\s*[:=]\s*['"`]([^'"`]+)['"`]/gi))
        add(m[1], m[2]);
      for (const m of line.matchAll(/\bhashOf\(([^)]+)\)/g))
        if (m[1] !== 'text') add('hash', m[1].replace(/^['"`]|['"`]$/g, ''));
      if (line.includes('kind.seed') && line.includes('charCodeAt')) add('collection', '${kind.seed}:${id}');
      if (line.includes('guidFromName(sheet.file)')) add('GUID', 'sheet.file');
      if (file.endsWith('/make-qa-panels.mjs')) {
        const name = line.match(/\bfile: '([^']+)'/);
        if (name) add('filename', name[1]);
      }
      if (/\b(?:panelGuid|SELFTEST_GUID)\s*[:=]\s*['"]/.test(line)) add('fixed GUID', line.split(/['"]/)[1]);
      if (/\bcreateHash\(.+\.update\(/.test(line) && !line.includes('const hashOf'))
        add('content digest', line.trim());
    });
  }
  for (const path of ['models/controlSetPackage.js', 'utils/customComponentPackage.js']) {
    const file = app + '/' + path;
    code.get(file)?.split('\n').forEach((line, index) => {
      if (line.includes('hashString(stableStringify('))
        result.push({ file, line: index + 1, kind: 'package content', input: line.trim() });
    });
  }
  return result;
}

export function listGenerators(repo = root) {
  const { names, code } = sources(repo);
  const npm = JSON.parse(readFileSync(join(repo, web, 'package.json'), 'utf8')).scripts;
  const generators = [], order = [];
  const known = new Set([scripts + '/list-generators.mjs']);
  function add(file, outputs, reads, tests = [], options = {}) {
    const source = code.get(file);
    if (source === undefined) throw new Error('Missing generator ' + file);
    known.add(file);
    const { cwd = '.', before = [], args = [], manual, task } = options;
    const cmd = task ? ['npm', ['run', '-s', task], web]
      : ['node', [...before, cwd === web ? file.slice(web.length + 1) : file, ...args], cwd];
    const check = /['"]--check['"]/.test(source) ? '--check' : options.check ?? null;
    const comparisons = tests.map(t => t.includes('/') ? t : web + '/test/' + t + '.test.js');
    generators.push({ file, outputs, reads, tests: comparisons, check, task, manual,
      command: manual ? null : cmd });
    if (!manual) order.push(cmd);
  }

  const dpd = 'CE/dpd/tools/';
  add(dpd + 'make-schema-enums.mjs', [dpd + 'schema-enums.mjs'], ['CE/dpd/dpd.schema.json'], [dpd + 'library.test.mjs']);
  add(dpd + 'emit-library.mjs', [generated + '/dpd/*'], ['CE/dpd/library/*.json', 'CE/dpd/*.mjs',
    dpd + 'schema-enums.mjs'], ['dpdLibraryGuards']);
  for (const file of ['emit-legacy', 'emit-runtime']) {
    const legacy = file === 'emit-legacy';
    const paths = names.filter(p => legacy ? p.startsWith(profiles + '/') && p.includes('-dpd.')
      : p.startsWith(generated + '/') && p.endsWith('.runtime.json'));
    for (const path of paths) {
      const stem = basename(path).split(legacy ? '-dpd.' : '.runtime.')[0];
      const model = names.find(p => p.startsWith('CE/dpd/library/') &&
        (legacy ? basename(p, '.json').replaceAll('.', '-') : basename(p, '.json')) === stem);
      if (!model) throw new Error('No source model for ' + path);
      const id = basename(model, '.json');
      add(dpd + file + '.mjs', legacy ? [path, generated + '/dpdProfileMap.json'] : [path],
        [model], [], { args: [id] });
    }
  }

  const profileById = new Map(names.filter(p => p.startsWith(profiles + '/'))
    .map(p => [basename(p).split('.')[0], p]));
  for (const file of code.keys()) {
    if (!/^tools\/profiles\/[^/]+\/import-.*\.mjs$/.test(file)) continue;
    const folder = file.endsWith('/roland/import-manual.mjs') ? 'maps'
      : file.endsWith('/import-cc-chart.mjs') ? 'charts' : 'tables';
    add(file, [dirname(file) + '/' + folder + '/*.json'], ['manufacturer source', dirname(file) + '/synths'],
      [], { manual: 'requires original source and model arguments' });
  }
  for (const file of code.keys()) {
    if (!/^tools\/profiles\/[^/]+\/make-(cc-)?profiles\.mjs$/.test(file)) continue;
    const dir = dirname(file), brand = basename(dir);
    const cc = file.includes('/make-cc-');
    const tables = cc ? 'charts' : brand === 'roland' ? 'maps' : 'tables';
    const layouts = dir + (cc ? '/cc-synths/' : '/synths/');
    const outputs = new Set();
    for (const [path, source] of code) {
      if (!path.startsWith(layouts)) continue;
      for (const [, id] of source.matchAll(/\bid:\s*['"]([^'"]+)['"]/g)) {
        const profile = profileById.get(id);
        if (profile) outputs.add(profile);
      }
    }
    const test = brand === 'roland' ? cc ? 'rolandCc' : 'rolandManual' : brand;
    add(file, [...outputs].sort(),
      [dir + '/' + tables + '/*.json', layouts + '*.mjs'], [test + 'Profiles']);
  }
  add('tools/profiles/roland/cite-pages.mjs', [profiles + '/roland-*.json'],
    ['existing profile', 'tools/profiles/roland/maps/*.json'], [], { manual: 'select profile and map' });
  add(scripts + '/qa/roland-gaia/make-gaia-profile.mjs', [profileById.get('roland-gaia-sh01')],
    ['tools/scripts/qa/roland-gaia/'], ['gaiaProfile']);
  add('tools/profiles/catalogue.mjs', ['docs/device-profile-library.md'], [profiles], ['profileCatalogue']);

  const runtime = app + '/scripting/';
  function task(name, outputs, reads, tests, manual) {
    const file = npm[name]?.match(/scripts\/[\w-]+\.mjs/)?.[0];
    if (!file) throw new Error('Review npm task ' + name);
    add(web + '/' + file, outputs, reads, tests, { task: name, manual });
  }
  task('gen:google-icons', [generated + '/googleIconNames.js'], ['Google Material Symbols'],
    [], 'network and current date');
  task('gen:panel-validator', [generated + '/panelDocumentValidator.js'], [app + '/utils/panelDocumentSchema.js'], ['panelFormat']);
  task('gen:name-vocabulary', [generated + '/parameterVocabulary.json'], [profiles], ['nameRepair']);
  task('gen:runtime-tables', [runtime + 'panelApiIndex.generated.js', runtime + 'scriptFieldRanges.generated.js'],
    [runtime + 'panelApi.js', app + '/models/inspectorFieldSets.js'], ['runtimeTables']);

  const engine = cpp + '/JsScriptEngine.cpp';
  for (const name of ['format', 'patch', 'ci', 'daw', 'file', 'mpe', 'osc', 'verify']) {
    add(scripts + '/gen-' + name + '-prelude.mjs', [engine], [runtime + name + 'Core.js', engine],
      [name + 'Parity'], { args: ['--write'], check: 'default' });
  }
  add(scripts + '/gen-colour-fields.mjs', [cpp + '/ScriptColours.generated.h'],
    [app + '/models/controlSets.js', runtime + 'scriptColours.js'], ['colourPropertyCases'], { args: ['--write'] });
  add(scripts + '/gen-script-modules.mjs', [engine, cpp + '/LuaScriptEngine.cpp', cpp + '/PythonScriptEngine.cpp',
    cpp + '/ScriptRuntime.cpp', runtime + 'moduleCost.generated.js'],
    [engine, runtime + 'panelApi.js', runtime + 'panelRuntime.js'], ['panelApiParity'],
    { before: ['--import', './CE/web/test/support/register-svelte.mjs'], args: ['--write'] });

  for (const [name, profile, prefix] of [
    ['an1x', 'yamaha-an1x-dpd', 'Yamaha AN1x'], ['gaia', 'roland-gaia-sh01', 'Roland GAIA SH-01'],
  ]) {
    const dir = scripts + '/' + name + '-panel';
    add(dir + '/make-' + name + '-panel.mjs', names.filter(p => p.startsWith(panels + '/' + prefix)),
      [profileById.get(profile), dir + '/'], [name + 'Panel']);
  }
  // make-sh201-panel.mjs:28 and sh201Panel.test.js:3 make the edited files authoritative.
  // Its --check compares against the initial draft. The panel tests check behavior instead.
  add(scripts + '/sh201-panel/make-sh201-panel.mjs', names.filter(p => p.startsWith(panels + '/Roland SH-201')),
    [profileById.get('roland-sh-201'), scripts + '/sh201-panel/'], [],
    { manual: 'initial draft only, preserve hand-edited panels (sh201Panel.test.js)' });
  add(scripts + '/nativeHandlers/make-selftest-panel.mjs', [scripts + '/nativeHandlers/selftest.conspire'],
    ['panelModel.js', 'native handler examples'], ['selftestPanel']);
  add(scripts + '/qa/make-qa-panels.mjs', ['CE/qa/QA-*'], [scripts + '/qa/', 'panelModel.js'], ['qaPanels']);

  const exports = web + '/scripts/export-';
  add(exports + 'control-sets.mjs', ['CE/sets/*'], [app + '/models/controlSets.js'], ['controlSetPilot'], { cwd: web });
  const loader = { cwd: web, before: boot };
  add(exports + 'control-set-starters.mjs', [panels + '/Control set starters/*'],
    [app + '/models/controlSets.js'], ['controlSetStarter'], loader);
  const collections = [web + '/scripts/showcaseCollections.js', web + '/scripts/festivalKit.js'];
  add(exports + 'showcases.mjs', ['Film Festival', 'Song Book', 'Components', 'Showpieces', 'Animated Synths',
    'Mechanisms', 'Gallery'].map(dir => panels + '/' + dir + '/*'), collections,
    ['showcaseCollections'], loader);
  for (const [script, folder, test] of [['film-festival', 'Film Festival', 'filmFestival'],
    ['song-book', 'Song Book', 'songBook']]) {
    add(exports + script + '.mjs', [panels + '/' + folder + '/*'], collections, [test],
      { ...loader, manual: 'covered by export-showcases' });
  }

  const media = 'docs/media/';
  add(scripts + '/gen-display-demos.mjs', [media + 'display-*'], ['display scenes'], [], { manual: 'browser capture' });
  add(scripts + '/gen-manual-media.mjs', [media + '*.png', media + 'manifest.json'],
    ['web editor', 'manual scenes'], [], { manual: 'browser capture' });
  add(scripts + '/gen-api-explorer.mjs', ['docs/api-explorer.html'],
    [runtime + 'panelApi.js', scripts + '/apiExplorer.template.html', media + 'manifest.json'], []);
  task('docs:manual', ['docs/scripting-manual.md'], [runtime + 'panelApi.js'], ['scriptingManual']);
  task('docs:editor', ['docs/editor-manual.md'], [web + '/scripts/editor-manual.template.md',
    app + '/models/insertCatalog.js'], ['editorManual']);
  const docs = [...code.get(web + '/scripts/generate-help-bundle.mjs').matchAll(/file:\s*'([^']+\.md)'/g)];
  task('docs:help', [generated + '/helpDocs.js'], docs.map(m => m[1]), ['helpDocs']);

  const ctrl = 'tools/ctrl49/';
  const lab = ctrl + 'screen-lab/';
  for (const [file, outputs] of [
    ['make_live_skins.py', ['live_*.png', 'live_skin_names.json', 'Hostage_MultiKnob.lua']],
    ['make_filmstrip.py', ['knob_strip.png']], ['make_symbols.py', ['hostage_logo.png']],
    ['screen-lab/make_lab_assets.py', ['*.png']],
    ['screen-lab/design-sets/walnut_black.py', ['mockups/walnut-black/*.png']],
    ['screen-lab/design-presets/make_designs.py', ['*/*']],
    ['screen-lab/era-presets/make_era_designs.py', ['*/*']],
    ['screen-lab/machined-metal/make_assets.py', ['*.png']],
    ...['feature', 'live', 'rig'].map(name => ['screen-lab/feature-mockups/make_' + name + '_mockups.py', ['hostage-' + (name === 'feature' ? 'features' : name) + '*/*']]),
  ]) {
    add(ctrl + file, outputs.map(o => dirname(ctrl + file) + '/' + o), [dirname(ctrl + file) + '/'],
      [], { manual: 'Python artwork and local assets' });
  }
  add(web + '/browser-checks/ctrl49EraPresets.mjs', [lab + 'era-presets/*/preview-*.png'],
    [lab + 'era-presets/'], [], { manual: 'CTRL49_ERA_PREVIEWS=1 and browser' });

  // Flag new writers for review instead of guessing a command and executing it.
  // Exports, temporary fixtures, server stores and caller-selected reports
  // have no committed destination. Keep new writer names visible for review.
  const other = new Set();
  function exclude(dir, files) {
    for (const name of files.split(/\s+/)) other.add(dir + '/' + name + '.mjs');
  }
  exclude('CE/dpd', 'server tools/from-legacy tools/import-ins');
  exclude(web + '/browser-checks', 'checkDeps componentBehavior editorAcceptance editorWorkflows ' +
    'fromSelection googleIcons knobLayers knobsFromSelection measureText panelMaterial partBake ' +
    'pictureExport previewPerformance previewPreparation');
  exclude(web + '/scripts', 'create-custom-component-showcase-panel embed-web validate-script-exports');
  exclude('tools/profiles', 'crosscheck-midi-guide roland/extract-text roland/parse-address-map');
  // Build steps that write into a build folder, not the repository.
  exclude('CE/plugin-probe/cmake', 'au-plist embed feedback player-web');
  exclude(scripts + '/lib', 'buildPanel lv2');
  // Survey reports and one-off migration tools are outside the regeneration plan.
  exclude(scripts, 'rename-apply rename-by-hand rename-run rename-survey mo-convert-copies');
  exclude(scripts, 'build-host-product ctrlr-import displayDemos/inlineStandalone export-panel-template ' +
    'export-panel-vst3 measure-loop-budget prepare-export-panel rebake-export-params validate-plugins');
  exclude(scripts + '/nativeHandlers', 'cpp/genCpp csharp/genCsharp engineE2E java/genJava probe-panel');
  const unclassified = writers(code).filter(file => !known.has(file) && !other.has(file));
  const unknownTasks = Object.keys(npm).filter(k => /^(gen|docs):/.test(k) && !generators.some(g => g.task === k));
  const inputs = identityInputs(code);
  const dynamic = new Set(['content digest', 'package content', 'collection', 'GUID']);
  const identities = inputs.filter(i => !dynamic.has(i.kind));
  const hashes = inputs.filter(i => dynamic.has(i.kind));
  return { generators, order, identities, hashes, unclassified, unknownTasks };
}

function table(report) {
  const lines = ['Script\tWrites\tReads\tCheck\tTests\tOrder or reason'];
  let step = 0;
  for (const g of report.generators) {
    lines.push([g.file, g.outputs.join(', '), g.reads.join(', '), g.check ?? '-', g.tests.join(', ') || '-',
      g.manual ?? ++step].join('\t'));
  }
  lines.push('', 'Identity or digest\tSource\tInput');
  for (const id of [...report.identities, ...report.hashes]) lines.push([id.kind, id.file + ':' + id.line, id.input].join('\t'));
  lines.push('', 'Review other writers or npm tasks', ...report.unclassified, ...report.unknownTasks);
  return lines.join('\n');
}

if (process.argv[1] && resolve(process.argv[1]) === here) {
  const report = listGenerators();
  console.log(process.argv.includes('--json') ? JSON.stringify(report, null, 2) : table(report));
}
