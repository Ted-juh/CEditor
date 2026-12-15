// import-shorepine.mjs — AMY's headers.py -> tools/profiles/shorepine/tables/<name>.json
//
//   node tools/profiles/shorepine/import-shorepine.mjs <name> <headers.py>
//
// The layout (synths/<name>.mjs) names the file, the commit of shorepine/amy it is read at and the
// list in it. What is committed is the list's rows as printed, with the file's address at that
// commit and its SHA-256. The file itself is not committed.

import { createHash } from 'node:crypto';
import { readFileSync, writeFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

import { readCcDefs } from './read-amy-headers.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url));

export async function loadLayout(name) {
  return (await import(pathToFileURL(path.join(HERE, 'synths', `${name}.mjs`)).href)).default;
}

export function importDocument(layout, file) {
  const doc = layout.document;
  const bytes = readFileSync(file);
  return {
    sources: [{ title: doc.title, file: doc.file, commit: doc.commit, sha256: createHash('sha256').update(bytes).digest('hex'), url: doc.url }],
    rows: readCcDefs(bytes.toString('utf8'), layout.list).map((r) => ({ table: layout.list, ...r })),
  };
}

/** One row per line, so a re-import that changes one row changes one line. */
export function stringifyTranscription(data) {
  const rows = (items, indent) => (items.length ? `[\n${items.map((x) => `${indent}  ${JSON.stringify(x)}`).join(',\n')}\n${indent}]` : '[]');
  return `{\n  "sources": ${rows(data.sources, '  ')},\n  "rows": ${rows(data.rows, '  ')}\n}\n`;
}

async function main() {
  const [name, file] = process.argv.slice(2);
  if (!name || !file) {
    console.error('usage: node tools/profiles/shorepine/import-shorepine.mjs <name> <headers.py>');
    process.exitCode = 2;
    return;
  }
  const layout = await loadLayout(name);
  const data = importDocument(layout, file);
  if (!data.rows.length) {
    console.error(`${file} has no ${layout.list} list`);
    process.exitCode = 1;
    return;
  }
  const out = path.join(HERE, 'tables', `${name}.json`);
  writeFileSync(out, stringifyTranscription(data));
  console.log(`Wrote ${path.relative(process.cwd(), out)}: ${data.rows.length} rows`);
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) main();
