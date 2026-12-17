// generate-name-vocabulary.mjs — the words the device profiles use in their parameter names, for
// mending names read off a picture of a manual (utils/nameRepair.js says how, and why so narrowly).
//
// Generated rather than read at run time for the reason the help bundle is: the profiles live
// outside CE/web, and the editor runs from a bundle with no filesystem of its own. A word goes in
// when two profiles or more use it. `test/nameRepair.test.js` regenerates it in memory and fails
// when the committed file differs, so a new profile is a reminder to run this.
//
//   Regenerate: npm run gen:name-vocabulary
//   Output:     src/CE_Application/generated/parameterVocabulary.json

import { readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { buildVocabulary } from '../src/CE_Application/utils/nameRepair.js';

const HERE = dirname(fileURLToPath(import.meta.url));
export const PROFILES = resolve(HERE, '../../profiles/test');
export const OUT = resolve(HERE, '../src/CE_Application/generated/parameterVocabulary.json');

/** Each profile's parameter names and groups, by file. */
export function profileNames(dir = PROFILES) {
  return readdirSync(dir).filter((f) => f.endsWith('.ceditor-device.json')).sort().map((file) => {
    const profile = JSON.parse(readFileSync(join(dir, file), 'utf8'));
    const names = (profile.parameters ?? []).flatMap((p) => [p.name, p.label, p.group]).filter(Boolean);
    return { file, names };
  });
}

/** The file's text: one word to a line, so a change reads as the words it adds and drops. */
export function vocabularyText(dir = PROFILES) {
  const words = buildVocabulary(profileNames(dir).map((entry) => entry.names));
  return `[\n${words.map((word) => `  ${JSON.stringify(word)}`).join(',\n')}\n]\n`;
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const text = vocabularyText();
  writeFileSync(OUT, text);
  console.log(`${OUT}: ${JSON.parse(text).length} words`);
}
