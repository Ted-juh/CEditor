// Step 5, plan 8.1. After rename-apply --write, before regenerating help:
//   node tools/scripts/rename-by-hand.mjs          preview
//   node tools/scripts/rename-by-hand.mjs --write
// Only repository text changes. Never read, move or remove a user's existing data.
import { existsSync, readFileSync, writeFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { survey, keepRecord, CONSPIRE_APP_ID as appId } from './rename-survey.mjs';
import { keptLines } from './rename-apply.mjs';

const defaultDecisions = new URL('./rename-decisions.json', import.meta.url);
const folders = {
  company: 'Modus Operandi',
  editor: 'CONspire',
  host: 'HoSTage',
  profiles: 'Profiles',
  mac: 'Application Support',
};
// INFOrmant already uses this layout in Settings.cpp. Host products append products/<appId>.
const folder = (key, sep = '/') => folders.company + sep + folders[key];
const installer = 'tools/installer/CONspire.iss';

function edit(text, hit, eol) {
  const { file, form, group } = hit;
  const start = text.lastIndexOf('\n', hit.offset - 1) + 1;
  const before = text.slice(start, hit.offset);
  const tail = text.slice(hit.offset + form.length);
  const indent = before.match(/^\s*/)[0];
  const replace = (value, left = 0, right = 0) =>
    text.slice(0, hit.offset - left) + value + tail.slice(right);
  if (group === 'installer-appid') return replace(appId);

  const host = form === 'CEditorInstrumentHost';
  const key = host ? 'host' : 'editor';
  if (/options\.folderName\s*=\s*"$/.test(before)) {
    // PropertiesFile takes its macOS base from osxLibrarySubFolder. On Linux a relative
    // folderName starts at HOME. Use the same explicit config base as PlayerStandaloneApp.
    const prefix = before.trimStart();
    return replace(['#if defined(__linux__)', indent + prefix + '~/.config/' + folder(key) + '";',
      '#else', indent + prefix + folder(key) + '";', '#endif'].join(eol), before.length, 2);
  }
  const child = '.getChildFile ("';
  if (before.endsWith(child)) {
    const profiles = tail.match(/^"\)\s*\.getChildFile \("profiles"\)/);
    const name = folder(profiles ? 'profiles' : key);
    // Exports live in Documents. The other calls start at userApplicationDataDirectory,
    // which on macOS is Library, one level above Application Support.
    const base = text.slice(0, hit.offset - child.length).trimEnd();
    const location = base.match(/\b(\w+)::File::(userDocumentsDirectory|userApplicationDataDirectory)\)$/);
    if (location?.[2] === 'userDocumentsDirectory') return replace(name);
    if (!location)
      throw new Error('Unexpected folder base at ' + file + ':' + hit.line);
    const support = ['#if ' + location[1].toUpperCase() + '_MAC', indent + child + folders.mac + '")', '#endif', indent].join(eol);
    const separate = before.trimStart() === child;
    return replace((separate ? '' : eol) + support + child + name + '")',
      separate ? before.length : child.length, profiles?.[0].length ?? 2);
  }

  // The source assertion is a regex literal. Shell commands need the space quoted,
  // while keeping the leading ~ outside quotes. Markdown and example paths are literal.
  if (file.endsWith('hostageBranding.test.js')) return replace(folder(key, '\\/'));
  if (file === 'docs/wine-compile.md' && /^(mkdir |echo )/.test(before))
    return replace('"' + folder(key) + '"');
  return replace(folder(key, before.endsWith('\\') ? '\\' : '/'));
}

export function byHand(repo, { write = false, decisions = JSON.parse(readFileSync(defaultDecisions, 'utf8')) } = {}) {
  const read = (file) => readFileSync(path.join(repo, file), 'utf8');
  if (!existsSync(path.join(repo, installer)) || existsSync(path.join(repo, 'tools/installer/CEditor.iss'))
      || !/^project\(CONspire\s+VERSION\b/m.test(read('CMakeLists.txt')))
    throw new Error('Run rename-apply --write first');
  // A current document can quote an old data folder in a dated section.
  const kept = new Map();
  const hits = survey(repo, decisions).filter(h => {
    if (h.group !== 'data-folders' && h.group !== 'installer-appid') return false;
    if (keepRecord(h.file, decisions)) return false;
    if (!kept.has(h.file)) kept.set(h.file, keptLines(h.file, read(h.file).split('\n'), decisions));
    return !kept.get(h.file).has(h.line);
  });
  const ids = hits.filter(h => h.group === 'installer-appid');
  const directives = read(installer).split(/\r?\n/).map(s => s.trim()).filter(s => /^AppId\s*=/i.test(s));
  if (directives.length !== 1 || ids.length > 1 ||
      (ids.length ? ids[0].what !== 'installer AppId' : directives[0] !== 'AppId={{' + appId + '}'))
    throw new Error('Unknown CONspire installer AppId');

  // Work backwards so offsets survive edits, including a second path on the same line.
  // Prepare every file before writing any of them.
  const edits = new Map();
  for (const file of new Set(hits.map(h => h.file))) {
    let text = read(file);
    const eol = text.includes('\r\n') ? '\r\n' : '\n';
    const starts = [0];
    for (const m of text.matchAll(/\n/g)) starts.push(m.index + 1);
    const places = hits.filter(h => h.file === file).map(h => ({ ...h, offset: starts[h.line - 1] + h.at }));
    for (const place of places.sort((a, b) => b.offset - a.offset)) text = edit(text, place, eol);
    edits.set(file, text);
  }
  if (write) for (const [file, text] of edits) writeFileSync(path.join(repo, file), text);
  return hits;
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  const args = process.argv.slice(2);
  const at = args.indexOf('--decisions');
  const file = at < 0 ? defaultDecisions : args.splice(at, 2)[1];
  if (!file || args.some(a => a !== '--write')) throw new Error('Usage: rename-by-hand.mjs [--write] [--decisions file.json]');
  const decisions = JSON.parse(readFileSync(file, 'utf8'));
  const write = args.includes('--write');
  const hits = byHand(fileURLToPath(new URL('../../', import.meta.url)), { write, decisions });
  for (const h of hits) console.log(h.group, h.file + ':' + h.line);
  console.log(write ? 'Changed' : 'Would change', hits.length, 'places');
}
