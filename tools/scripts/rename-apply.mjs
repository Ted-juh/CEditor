// rename-apply.mjs — do the rename the survey describes (Modus Operandi, step 5, item 1).
//
//   node tools/scripts/rename-apply.mjs                         what it would do; changes nothing
//   node tools/scripts/rename-apply.mjs --write                 do it, in a clean work tree
//   node tools/scripts/rename-apply.mjs --write --regenerate    and then run every generator (CE/web needs npm ci)
//   node tools/scripts/rename-apply.mjs --decisions <file.json> settle cant-tell hits another way
//                                                              (default: rename-decisions.json, beside this)
//
// It takes every hit rename-survey.mjs marks must-change and changes it as plan 8.1 says: text in
// place, files renamed with `git mv` so history follows them. It leaves alone:
//
//   - must-not-change hits (the GitHub address, the namespace id, the converter's own input names);
//   - cant-tell hits, unless the decisions file settles them;
//   - the generated files (their generator is renamed; run it afterwards: the survey names it);
//   - the traps of 8.2 that need a person: the version found by text, the plug-in identity worked
//     out twice, the installer AppId, the data folders, the update check. It lists each, by line;
//   - a company name that would put a space inside an identifier (`TedjuhFoo`).
//
// The decisions file: { "change": ["docs/README.md", "docs/design/x.md"],
//                       "hostage": ["CEditorPluginWorkerProtocolTests", ...], "remove": [".vite/"] }
// "change" settles cant-tell hits in those files as must-change; "hostage" renames those compound
// names to HoSTage* rather than CONspire* (8.1: a name only HoSTage uses).
//
// Afterwards: run the generators (--regenerate does, in GENERATORS' order), run rename-by-hand.mjs
// --write, check the remaining list, regenerate once more (help includes the docs), then run the
// survey again. Done when it finds only must-not-change and settled cant-tell hits (step 5).

import { execFileSync } from 'node:child_process';
import { existsSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

import { survey, reservedPart, keepRecord } from './rename-survey.mjs';

const REPO = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..');

// What a person does. The version (found by text in three places) and the plug-in identity (worked
// out in C++ and in JavaScript) are not here: 8.2's trap is that their places must change together,
// and this script changes them all in one run. Leaving one side by hand is what breaks them: the
// first C++ build of a trial rename failed on PanelIdentitySidecar.h left as it was.
export const BY_HAND = new Set(['installer-appid', 'data-folders', 'update-check']);

/** What a hit becomes, or null to leave it. */
export function replacementFor(hit, line, decisions = {}) {
  // A protected hit stays whatever the decisions say: no decision reaches into the GitHub address,
  // the namespace id or the files that name the old forms on purpose.
  if (hit.verdict === 'must-not-change') return { leave: 'protected' };
  if (keepRecord(hit.file, decisions)) return { leave: 'undecided' };
  const settled = hit.verdict === 'cant-tell' && (decisions.change ?? []).includes(hit.file);
  // A HoSTage-only name in any case: 'ceditorpluginscanner.exe' is CEditorPluginScanner's file.
  const hostage = !!hit.compound && (decisions.hostage ?? []).some((n) => n.toLowerCase() === hit.compound.toLowerCase());
  if (hit.verdict !== 'must-change' && !settled && !hostage)
    return { leave: 'undecided' };
  if (hit.group === 'generated') return { leave: 'generated' };
  if (BY_HAND.has(hit.group)) return { leave: 'by-hand' };
  // 8.1: HoSTage*, HOSTAGE_* for a name only HoSTage uses: only the product prefix changes.
  if (hostage)
    return { to: hit.form.replace(/^CEditor/, 'HoSTage').replace(/^CEDITOR/, 'HOSTAGE').replace(/^ceditor/, 'hostage'), hostage: true };
  if (hit.to.includes(' ') && line != null) {
    const before = line[hit.at - 1] ?? '';
    const after = line[hit.at + hit.form.length] ?? '';
    if (/[A-Za-z0-9_]/.test(before) || /[A-Za-z0-9_]/.test(after)) return { leave: 'by-hand', why: 'a space inside an identifier' };
  }
  return { to: hit.to };
}

/** One line with every replacement made, right to left so the positions stay true. */
// Values worked out from a name, which a test pins beside it: they follow the name on a line where
// it changes, and stay where it does not ('T','d','j','h' with 0x54646A68 tests the packing, right
// with any code).
export const DERIVED = [
  { form: 'Tdjh', from: '0x54646A68', to: '0x4D644F70' },   // the four letters, big-endian
];

export function rewriteLine(line, hits, decisions) {
  let out = line;
  const left = [];
  const changed = new Set();
  for (const hit of [...hits].sort((a, b) => b.at - a.at)) {
    const r = replacementFor(hit, line, decisions);
    if (r.leave) { left.push({ ...hit, leave: r.leave, why: r.why }); continue; }
    out = out.slice(0, hit.at) + r.to + out.slice(hit.at + hit.form.length);
    changed.add(hit.form);
  }
  for (const d of DERIVED) if (changed.has(d.form)) out = out.replaceAll(d.from, d.to);
  return { line: out, left };
}

/** A file's new path, renaming only the parts the survey allows. */
export function newPathFor(file, nameHits, decisions) {
  let out = file;
  const left = [];
  for (const hit of [...nameHits].sort((a, b) => b.at - a.at)) {
    const r = replacementFor(hit, file, decisions);
    if (r.leave && r.leave !== 'generated') { left.push({ ...hit, leave: r.leave }); continue; }
    out = out.slice(0, hit.at) + (r.to ?? hit.to) + out.slice(hit.at + hit.form.length);
  }
  return { path: out, left };
}

export function plan(hits, decisions = {}) {
  const byFile = new Map();
  for (const h of hits) {
    if (!byFile.has(h.file)) byFile.set(h.file, []);
    byFile.get(h.file).push(h);
  }
  const edits = [];
  const moves = [];
  const left = [];
  for (const [file, fileHits] of byFile) {
    const nameHits = fileHits.filter((h) => h.kind === 'file-name');
    const textHits = fileHits.filter((h) => h.kind === 'text');
    if (nameHits.length) {
      const moved = newPathFor(file, nameHits, decisions);
      left.push(...moved.left);
      if (moved.path !== file) {
        const reserved = reservedPart(moved.path);
        if (reserved) left.push({ file, leave: 'by-hand', why: `would be named ${reserved}, which Windows reserves` });
        else moves.push({ from: file, to: moved.path });
      }
    }
    if (textHits.length) edits.push({ file, hits: textHits });
  }
  return { edits, moves, left };
}

/** A file's text with every allowed replacement made, and what was left. */
/** The lines a decision keeps as written: dated sections of a document that otherwise changes.
    decisions.keep is a list of { file, from, to }: the section starts at the first line that starts
    with `from` (spaces ignored) and ends at the first after it that starts with `to`, "end" for the
    file's last line, or at `from`'s own line when there is no `to`. Text, not line numbers, so a
    merge that moves the section does not move what is kept; a `from` that is not found is an error. */
export function keptLines(file, lines, decisions = {}) {
  const kept = new Set();
  for (const k of (decisions.keep ?? []).filter((k) => k.file === file)) {
    const starts = (i, text) => lines[i].trim().startsWith(text.trim());
    const first = lines.findIndex((_, i) => starts(i, k.from));
    if (first < 0) throw new Error(`keep: "${k.from}" is not a line of ${file}`);
    let last = first;
    if (k.to === 'end') last = lines.length - 1;
    else if (k.to) {
      last = lines.findIndex((_, i) => i > first && starts(i, k.to));
      if (last < 0) throw new Error(`keep: "${k.to}" does not follow "${k.from}" in ${file}`);
    }
    for (let i = first; i <= last; i += 1) kept.add(i + 1);
  }
  return kept;
}

export function rewriteText(text, hits, decisions = {}) {
  const lines = text.split('\n');
  const kept = hits.length ? keptLines(hits[0].file, lines, decisions) : new Set();
  const byLine = new Map();
  for (const h of hits) {
    if (!byLine.has(h.line)) byLine.set(h.line, []);
    byLine.get(h.line).push(h);
  }
  const left = [];
  for (const [n, lineHits] of byLine) {
    if (kept.has(n)) {
      left.push(...lineHits.map((h) => ({ ...h, leave: 'record', why: 'a dated section kept as written (decisions.keep)' })));
      continue;
    }
    const r = rewriteLine(lines[n - 1], lineHits, decisions);
    lines[n - 1] = r.line;
    left.push(...r.left);
  }
  return { text: lines.join('\n'), left };
}

/** Every move checked before anything is written: no two files onto one name (as Windows compares
 *  names, ignoring case), none onto a file that is there and is not moving away. */
export function preflight(repo, moves) {
  const problems = [];
  const leaving = new Set(moves.map((m) => m.from.toLowerCase()));
  const landing = new Map();
  for (const { from, to } of moves) {
    const key = to.toLowerCase();
    if (landing.has(key)) problems.push(`${from} and ${landing.get(key)} would both become ${to}`);
    landing.set(key, from);
    if (existsSync(path.join(repo, to)) && !leaving.has(key)) problems.push(`${from} would land on ${to}, which is there already`);
  }
  return problems;
}

// What `remove` may delete: caches only, never a source.
export const REMOVABLE = /^\.vite\/$/;

/** Every edit worked out in memory; written only when `write` is set. Moves only with `write`. */
export function apply(repo, { edits, moves }, decisions = {}, { write = false } = {}) {
  const problems = preflight(repo, moves);
  for (const gone of decisions.remove ?? [])
    if (!REMOVABLE.test(gone)) problems.push(`remove names ${gone}; only ".vite/", the committed cache, may be deleted`);
  if (problems.length) throw new Error(`REFUSED before any change:\n  ${problems.join('\n  ')}`);
  const left = [];
  for (const { file, hits } of edits) {
    const full = path.join(repo, file);
    const r = rewriteText(readFileSync(full, 'utf8'), hits, decisions);
    left.push(...r.left);
    if (write) writeFileSync(full, r.text);
  }
  if (write)
    // git tracks files, not folders: a renamed folder is a new parent for each file moved into it.
    for (const { from, to } of moves) {
      mkdirSync(path.dirname(path.join(repo, to)), { recursive: true });
      execFileSync('git', ['mv', from, to], { cwd: repo });
    }
  return left;
}

// The headers our patches in vendored JUCE and the CLAP wrapper include. Those patches call
// `ceditor::` functions and are not renamed (the trees are left alone), so each header keeps the old
// namespace as an alias of the new one.
export const VENDORED_HEADERS = ['CE/src/Export/Lv2SidecarIdentity.h', 'CE/src/Export/Vst3SidecarIdentity.h',
                                 'CE/src/Export/ClapSidecarIdentity.h', 'CE/src/Player/StateLoadReport.h'];
export const VENDORED_ALIAS = '\n// JUCE/VENDORED.md: our patches in vendored JUCE and the CLAP wrapper name `ceditor::`.\nnamespace ceditor = conspire;\n';

export function addVendoredAliases(repo) {
  for (const file of VENDORED_HEADERS) {
    const full = path.join(repo, file);
    const text = readFileSync(full, 'utf8');
    if (!text.includes('namespace ceditor = conspire;')) writeFileSync(full, text.replace(/\n*$/, '\n') + VENDORED_ALIAS);
  }
}

// Every generator whose output the survey marks generated, in an order where each reads what the
// one before wrote: profiles, then the catalogue of them, the panel validator, then the manual and
// the help bundle that bakes the manual in.
export function generators(repo) {
  const makers = readdirSync(path.join(repo, 'tools/profiles'), { withFileTypes: true })
    .filter((d) => d.isDirectory() && existsSync(path.join(repo, 'tools/profiles', d.name, 'make-profiles.mjs')))
    .map((d) => ['node', [`tools/profiles/${d.name}/make-profiles.mjs`], repo]);
  const web = path.join(repo, 'CE/web');
  return [
    ...makers,
    ['node', ['tools/profiles/roland/make-cc-profiles.mjs'], repo],
    ['node', ['tools/profiles/catalogue.mjs'], repo],
    ['npm', ['run', '-s', 'gen:panel-validator'], web],
    // The script modules' generated blocks and their cost table, which weighs the preludes in bytes.
    ['node', ['--import', './CE/web/test/support/register-svelte.mjs', 'tools/scripts/gen-script-modules.mjs', '--write'], repo],
    // The committed panels the collections and the QA sheets write, compared byte for byte by tests.
    ['node', ['tools/scripts/qa/make-qa-panels.mjs'], repo],
    ...['export-control-set-starters', 'export-film-festival', 'export-showcases', 'export-song-book']
      .map((g) => ['node', ['--import', './test/support/register-svelte.mjs', `scripts/${g}.mjs`], web]),
    ['npm', ['run', '-s', 'docs:editor'], web],
    ['npm', ['run', '-s', 'docs:help'], web],
  ];
}

/** The generators in order: list-generators.mjs's when the repository has it, else the list above. */
export async function generatorOrder(repo) {
  const lister = path.join(repo, 'tools/scripts/list-generators.mjs');
  if (!existsSync(lister)) return generators(repo);
  const { listGenerators } = await import(pathToFileURL(lister).href);
  return listGenerators(repo).order.map(([cmd, cmdArgs, cwd]) => [cmd, cmdArgs, path.resolve(repo, cwd)]);
}

// 8.2 items no survey can see, because the line holds no old name.
export const ALWAYS_BY_HAND = [
  'CE/src/UpdateCheck.h: the release address, once the owner has chosen one (8.2)',
];

function report({ edits, moves, left }) {
  const lines = [`${edits.length} files to edit, ${moves.length} files to rename`, '',
                 'always by hand:', ...ALWAYS_BY_HAND.map((item) => `  ${item}`)];
  const groups = new Map();
  for (const h of left) {
    const key = h.leave === 'undecided' ? 'left as written (records, and what no decision covers)' : h.leave === 'by-hand' ? `by hand${h.group ? ` (${h.group})` : ''}${h.why ? `: ${h.why}` : ''}` : h.leave;
    if (!groups.has(key)) groups.set(key, []);
    groups.get(key).push(h);
  }
  for (const [key, hits] of groups) {
    lines.push('', `${key}: ${hits.length}`);
    if (key === 'generated') {
      // One line per generator: the files follow when it runs.
      const generators = new Map();
      for (const h of hits) generators.set(h.reason, (generators.get(h.reason) ?? 0) + 1);
      for (const [reason, n] of generators) lines.push(`  ${n} hits: ${reason}`);
    } else if (key.startsWith('by hand')) {
      for (const h of hits) lines.push(`  ${h.file}${h.line ? `:${h.line}` : ''}  ${h.form}  ${h.reason ?? ''}`);
    }
  }
  return lines.join('\n');
}

async function main() {
  const args = process.argv.slice(2);
  // The decisions file beside this script settles the survey's cant-tell hits unless another is named.
  const at = args.indexOf('--decisions');
  const decisions = JSON.parse(readFileSync(at >= 0 ? args[at + 1] : path.join(REPO, 'tools/scripts/rename-decisions.json'), 'utf8'));
  const hits = survey(REPO, decisions);
  const work = plan(hits, decisions);
  const write = args.includes('--write');
  // The generators, listed before anything is renamed: list-generators.mjs (Codex, #99) reads the
  // code to find them and their order, and the code is what the rename changes.
  const order = await generatorOrder(REPO);
  if (write) {
    const status = execFileSync('git', ['status', '--porcelain'], { cwd: REPO }).toString().trim();
    if (status) {
      console.error('REFUSED: the work tree has changes; commit or stash them first, so the rename is one reviewable diff');
      process.exit(2);
    }
  }
  const left = apply(REPO, work, decisions, { write });
  if (write) addVendoredAliases(REPO);
  console.log(`${write ? 'aliased' : 'would alias'} ceditor = conspire in ${VENDORED_HEADERS.length} headers vendored patches include`);
  // What the decisions file says to delete rather than rename.
  for (const gone of decisions.remove ?? []) {
    const tracked = execFileSync('git', ['ls-files', '--', gone], { cwd: REPO }).toString().trim();
    if (!tracked) continue;
    console.log(`${write ? 'removed' : 'would remove'}: ${gone} (${tracked.split('\n').length} files)`);
    if (write) execFileSync('git', ['rm', '-r', '-q', '--', gone], { cwd: REPO });
  }
  console.log(report({ ...work, left: [...work.left, ...left] }));
  if (write && args.includes('--regenerate'))
    for (const [cmd, cmdArgs, cwd] of order) {
      console.log(`regenerating: ${cmd} ${cmdArgs.join(' ')}`);
      execFileSync(cmd, cmdArgs, { cwd, stdio: ['ignore', 'ignore', 'inherit'] });
    }
  if (!write) console.log('\n(nothing changed; --write to do it)');
}

if (import.meta.url === pathToFileURL(process.argv[1] ?? '').href) await main();
