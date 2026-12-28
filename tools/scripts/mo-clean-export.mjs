// Local rehearsal only. Run from a checkout with an up-to-date origin/conspire.
// node tools/scripts/mo-clean-export.mjs [--design-refs=keep15|drop|inline] [--check]
// JSON goes to stdout. The temporary repository is left for inspection. No remote is added.
import { execFileSync, spawnSync } from 'node:child_process';
import { closeSync, mkdtempSync, openSync, readFileSync, realpathSync, unlinkSync } from 'node:fs';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { surveyFile } from './rename-survey.mjs';

// Refresh origin/conspire yourself first. The script never fetches or pushes.
// All modes omit docs/design and report proposed pointer edits without applying them.
// --check runs npm ci, the full web suite and the standalone build in the new tree.
// The scanner is a text heuristic. Manually review binary assets and licensing before any transfer.
const root = fileURLToPath(new URL('../../', import.meta.url));
const options = ['drop', 'keep15', 'inline'];

export function excluded(file) {
  return /^(?:docs\/design|\.vite\/deps|work\/component-behavior)\//.test(file)
    || /^tools\/installer\/(?:CEditor|CEditorInstrumentHost|HoSTage)\.iss$/i.test(file);
}

// Keep inherited Git variables (for example from a hook) out of both repositories.
const env = Object.fromEntries(Object.entries(process.env).filter(([key]) => !/^GIT_/i.test(key)));
Object.assign(env, { GIT_CONFIG_NOSYSTEM: '1', GIT_CONFIG_GLOBAL: process.platform === 'win32' ? 'NUL' : '/dev/null',
  GIT_NO_LAZY_FETCH: '1', GIT_TERMINAL_PROMPT: '0' });
function git(cwd, args, extra = {}) {
  return execFileSync('git', args, { cwd, env, encoding: 'utf8', maxBuffer: 64 << 20, ...extra });
}

// Transfer just the selected blobs, without Git history, filters, local files or remote settings.
// Construct the index directly to preserve executable bits and line endings on Windows too.
function snapshot(source, dest, entries) {
  git(dest, ['init', '-q', '--template=', '-b', 'rehearsal']);
  const pack = path.join(dest, '.git', 'snapshot.pack');
  const ids = new Set(entries.map(e => e.id));
  const output = openSync(pack, 'wx');
  try {
    git(source, ['pack-objects', '--stdout', '--window=0'], {
      input: [...ids].join('\n') + '\n', stdio: ['pipe', output, 'inherit'],
    });
  } finally { closeSync(output); }
  const input = openSync(pack, 'r');
  try { git(dest, ['index-pack', '--stdin'], { stdio: [input, 'pipe', 'inherit'] }); }
  finally { closeSync(input); unlinkSync(pack); }
  git(dest, ['update-index', '-z', '--index-info'], {
    input: entries.map(e => e.mode + ' ' + e.id + '\t' + e.file + '\0').join(''),
  });
  const tree = git(dest, ['write-tree']).trim();
  const commit = git(dest, ['-c', 'user.name=Local rehearsal', '-c', 'user.email=rehearsal@example.invalid',
    'commit-tree', tree, '-m', 'Local clean import rehearsal']).trim();
  git(dest, ['update-ref', 'HEAD', commit]);
  git(dest, ['checkout-index', '--all']);
  return commit;
}

const notices = {
  project: 'LICENSE',
  probe: 'CE/plugin-probe/THIRD_PARTY_NOTICES.txt',
  lv2: 'COPYING',
  'ableton-link': 'Link-Licenses.txt', choc: 'LICENSE.md', clap: 'LICENSE',
  'clap-juce-extensions': 'LICENSE.md', 'clap-wrapper': 'LICENSE', libremidi: 'LICENSE.md',
  vst3sdk: 'LICENSE.txt', webview2: 'LICENSE.txt', sqlite: 'VENDORED.md',
};
function licences(files) {
  const result = {};
  for (const [name, file] of Object.entries(notices)) {
    const target = ['project', 'probe'].includes(name) ? file : 'CE/thirdparty/' + name + '/' + file;
    result[name] = { file: target, present: files.has(target) };
  }
  result.sqlite.note = 'Public domain declaration in VENDORED.md';
  result.JUCE = { file: 'JUCE/VENDORED.md', recordPresent: files.has('JUCE/VENDORED.md'),
    present: [...files].some(f => /^JUCE\/(?:include\/[^/]+\/)?LICEN[CS]E(?:\.\w+)?$/i.test(f)),
    note: 'Review licensing separately. Vendoring record alone is not a licence.' };
  for (const file of files) {
    const vendor = /^CE\/thirdparty\/([^/]+)\//.exec(file)?.[1];
    if (vendor && !Object.hasOwn(result, vendor)) result[vendor] = { present: false, note: 'Review new dependency' };
  }
  return { libraries: result, webViewNotice: files.has('CE/thirdparty/webview2/NOTICE.txt'),
    vendored: [...files].filter(f => /^(JUCE|CE\/thirdparty\/[^/]+)\/VENDORED\.md$/.test(f)),
    nestedRecords: [...files].filter(f => /^CE\/thirdparty\/[^/]+\/.+\/VENDORED\.md$/.test(f)) };
}

// Report locations only. A match needs human review and never includes the matched value.
const markers = [
  ['private key', /-----BEGIN (?:[A-Z0-9 ]+ )?PRIVATE KEY-----/],
  ['token-like string', /\b(?:gh[pousr]_[\w]{30,}|github_pat_[\w]{30,}|AKIA[A-Z0-9]{16}|sk-[\w-]{24,})\b/],
  ['credential assignment', /\b(?:api[_-]?key|access[_-]?token|password|client[_-]?secret)["']?\s*[:=]\s*["']?[a-zA-Z0-9_+/=-]{16,}/i],
];

function inspect(dest, files, omitted, mode) {
  const oldNames = [], review = [], refs = new Map();
  // Like the converter, these scripts and their fixtures deliberately recognise old paths.
  const migration = /^(?:tools\/scripts\/mo-(?:old-traces|clean-export)\.mjs|CE\/web\/test\/mo(?:OldTraces|CleanExport)\.test\.js)$/;
  for (const file of files) {
    if (/(^|\/)(?:\.env(?:\..*)?|[^/]+\.(?:p12|pfx|key|pem))$/i.test(file))
      review.push({ file, reason: 'review filename' });
    const data = readFileSync(path.join(dest, file));
    const text = data.includes(0) ? null : data.toString('utf8');
    for (const [reason, pattern] of markers)
      if (text && pattern.test(text)) review.push({ file, reason });
    if (text) for (const match of text.matchAll(/(?:docs\/design\/|['"]docs['"],\s*['"]design['"],\s*['"])([\w.-]+\.(?:md|html))\b/g)) {
      const name = match[1];
      const item = refs.get(name) ?? { name, count: 0, sources: new Set() };
      item.count++;
      item.sources.add(file);
      refs.set(name, item);
    }
    if (migration.test(file) || /^(JUCE|CE\/thirdparty)\//.test(file) || !(/ceditor/i.test(file) || (text && /ceditor/i.test(text)))) continue;
    for (const hit of surveyFile(file, text))
      if (hit.verdict !== 'must-not-change' && /ceditor/i.test(hit.form))
        oldNames.push({ file, line: hit.line, verdict: hit.verdict });
  }
  const missing = [...refs.keys()].filter(name => !omitted.includes('docs/design/' + name));
  const records = [...refs.values()].filter(item => !missing.includes(item.name)).sort((a, b) => b.count - a.count || a.name.localeCompare(b.name))
    .map(({ name, count, sources }, i) => ({ name, count, sources: [...sources],
      proposal: mode === 'inline' ? 'replace with a reason' : mode === 'keep15' && i < 15 ? 'rewrite under docs/' : 'drop pointer' }));
  return { oldNames, review, design: { mode, applied: false, records, missing } };
}

function checks(dest) {
  const web = path.join(dest, 'CE/web');
  function run(cwd, program, ...args) {
    const windowsNpm = process.platform === 'win32' && program === 'npm';
    const result = spawnSync(windowsNpm ? 'cmd.exe' : program, windowsNpm ? ['/d', '/c', 'npm', ...args] : args,
      { cwd, env, stdio: ['ignore', 2, 2] });
    return result.status === 0 ? 'passed' : 'failed';
  }
  const dependencies = run(web, 'npm', 'ci');
  if (dependencies !== 'passed') return { dependencies, web: 'blocked', informant: 'blocked' };
  const tests = run(web, 'npm', 'run', 'test:all');
  const steps = [
    () => run(web, 'npm', 'run', 'build:informant'),
    () => run(dest, 'cmake', '-S', 'CE/informant', '-B', 'build/informant', '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release'),
    () => run(dest, 'cmake', '--build', 'build/informant', '--parallel', '2'),
    () => run(dest, 'ctest', '--test-dir', 'build/informant', '--output-on-failure'),
  ];
  return { dependencies, web: tests, informant: steps.every(step => step() === 'passed') ? 'passed' : 'failed' };
}

export function rehearse(source, mode = 'keep15', check = false) {
  if (!options.includes(mode)) throw new Error('Choose --design-refs=drop|keep15|inline');
  const base = realpathSync(source);
  const relative = path.relative(base, realpathSync(tmpdir()));
  if (!path.isAbsolute(relative) && relative !== '..' && !relative.startsWith('..' + path.sep))
    throw new Error('Choose a temporary directory outside the checkout.');
  const commit = git(base, ['rev-parse', '--verify', 'refs/remotes/origin/conspire^{commit}']).trim();
  const rows = git(base, ['ls-tree', '-rz', commit]).split('\0').filter(Boolean);
  const entries = [], omitted = [];
  for (const row of rows) {
    const tab = row.indexOf('\t');
    const [mode, type, id] = row.slice(0, tab).split(' ');
    const file = row.slice(tab + 1);
    if (excluded(file)) { omitted.push(file); continue; }
    if (type !== 'blob' || !['100644', '100755'].includes(mode)) throw new Error('Review unsupported entry: ' + file);
    entries.push({ mode, id, file });
  }
  if (!entries.length) throw new Error('No files selected for export.');
  const destination = mkdtempSync(path.join(tmpdir(), 'mo-rehearsal-'));
  console.error('Local rehearsal:', destination);
  const importCommit = snapshot(base, destination, entries);
  const files = new Set(entries.map(e => e.file));
  const sizes = git(destination, ['ls-tree', '-rlz', 'HEAD']).split('\0').filter(Boolean).map(row => {
    const tab = row.indexOf('\t');
    return { file: row.slice(tab + 1), bytes: Number(row.slice(0, tab).split(/\s+/).at(-1)) };
  });
  return {
    commit, destination, importCommit, omitted, files: sizes.length,
    bytes: sizes.reduce((total, item) => total + item.bytes, 0),
    large: sizes.filter(item => item.bytes > 1_000_000).sort((a, b) => b.bytes - a.bytes),
    licences: licences(files), ...inspect(destination, files, omitted, mode),
    checks: check ? checks(destination) : { web: 'not run', informant: 'not run' },
  };
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  let mode;
  const args = process.argv.slice(2);
  for (const arg of args) {
    if (arg.startsWith('--design-refs=') && mode === undefined) mode = arg.slice('--design-refs='.length);
    else if (arg !== '--check') throw new Error('Expected [--design-refs=drop|keep15|inline] [--check]');
  }
  const report = rehearse(root, mode, args.includes('--check'));
  console.log(JSON.stringify(report, null, 2));
  if (Object.values(report.checks).includes('failed')) process.exitCode = 1;
}
