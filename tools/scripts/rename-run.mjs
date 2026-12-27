// rename-run.mjs — the whole rename of plan step 5, in the order it has to run, as one command.
//
//   node tools/scripts/rename-run.mjs          in a clean work tree, with CE/web's npm ci done
//
// 1. rename-apply.mjs --write --regenerate   names in files and paths, then every generator
// 2. rename-by-hand.mjs --write              the data folders and the installer's AppId
// 3. the release notes                       "Coming from CEditor" (plan step 5.6), in the new names
// 4. npm run docs:help (CE/web)               the help bundle, which includes the documents steps 2 and 3 changed
// 5. the survey again                         done when nothing is left to change
//
// It stops at the first step that fails, and exits 1 when the survey still finds places that must
// change, listing them. What is left over is reported, not hidden: the update check (by hand, once
// the repository has its new address) and the records, which stay as written.

import { execFileSync } from 'node:child_process';
import { readFileSync, writeFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const REPO = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..');
const npm = process.platform === 'win32' ? 'npm.cmd' : 'npm';

import { RELEASE_NOTE } from './rename-release-note.mjs';
export { RELEASE_NOTE };

const NOTE_BEFORE = '## Three things to know before you install';

/** Puts RELEASE_NOTE into RELEASE-NOTES.md, before the install notes; once. */
export function addReleaseNote(repo) {
  const file = path.join(repo, 'RELEASE-NOTES.md');
  const text = readFileSync(file, 'utf8');
  const heading = RELEASE_NOTE.split('\n')[0];
  if (text.includes(heading)) return false;
  if (!text.includes(NOTE_BEFORE)) throw new Error(`RELEASE-NOTES.md has no "${NOTE_BEFORE}" to put the note before`);
  writeFileSync(file, text.replace(NOTE_BEFORE, RELEASE_NOTE + NOTE_BEFORE));
  return true;
}

export const STEPS = [
  ['names and generators', process.execPath, ['tools/scripts/rename-apply.mjs', '--write', '--regenerate'], '.'],
  ['data folders and AppId', process.execPath, ['tools/scripts/rename-by-hand.mjs', '--write'], '.'],
  ['release notes', null, addReleaseNote, '.'],
  ['help bundle', npm, ['run', '-s', 'docs:help'], 'CE/web'],
];

/** What the survey still finds, by verdict; `mustChange` lists each place. A place the decisions
    keep as written (a record, or a kept section of a current document) is left by decision, as
    both passes left it, not a place still to change. */
export async function leftOver(repo, decisions = JSON.parse(readFileSync(path.join(repo, 'tools/scripts/rename-decisions.json'), 'utf8'))) {
  const fresh = (file) => import(pathToFileURL(path.join(repo, 'tools/scripts', file)).href + `?t=${Date.now()}`);
  const { survey, keepRecord } = await fresh('rename-survey.mjs');
  const { keptLines } = await fresh('rename-apply.mjs');
  const kept = new Map();
  const isKept = (h) => {
    if (keepRecord(h.file, decisions)) return true;
    if (!kept.has(h.file)) kept.set(h.file, keptLines(h.file, readFileSync(path.join(repo, h.file), 'utf8').split('\n'), decisions));
    return kept.get(h.file).has(h.line);
  };
  const hits = survey(repo, decisions).map((h) => (h.verdict === 'must-change' && isKept(h) ? { ...h, verdict: 'cant-tell', reason: 'kept as written by decision (a record or a kept section)' } : h));
  const by = (v) => hits.filter((h) => h.verdict === v);
  return { mustChange: by('must-change'), cantTell: by('cant-tell'), mustNotChange: by('must-not-change') };
}

async function main() {
  for (const [what, cmd, args, cwd] of STEPS) {
    if (typeof args === 'function') {
      console.log(`\n=== ${what}: ${args(REPO) ? 'written' : 'already there'}`);
      continue;
    }
    console.log(`\n=== ${what}: ${path.basename(cmd)} ${args.join(' ')}`);
    try {
      execFileSync(cmd, args, { cwd: path.join(REPO, cwd), stdio: 'inherit', shell: process.platform === 'win32' && cmd === npm });
    } catch (error) {
      console.error(`\nSTOPPED at "${what}" (exit ${error.status ?? error.message}). Nothing after it ran.`);
      process.exit(error.status || 2);
    }
  }
  const left = await leftOver(REPO);
  const groups = {};
  for (const h of left.cantTell) groups[h.group || h.reason] = (groups[h.group || h.reason] ?? 0) + 1;
  console.log(`\n=== survey: ${left.mustChange.length} to change, ${left.cantTell.length} left by decision, ${left.mustNotChange.length} kept on purpose`);
  for (const [why, n] of Object.entries(groups)) console.log(`  left: ${String(n).padStart(5)}  ${why}`);
  if (left.mustChange.length) {
    for (const h of left.mustChange) console.log(`  CHANGE ${h.file}:${h.line}  ${h.form}${h.group ? ` (${h.group})` : ''}`);
    console.error(`\n${left.mustChange.length} places still have to change: the rename is not finished.`);
    process.exit(1);
  }
  console.log('\nRenamed. Review the diff, then commit it as one change.');
}

if (import.meta.url === pathToFileURL(process.argv[1] ?? '').href) await main();
