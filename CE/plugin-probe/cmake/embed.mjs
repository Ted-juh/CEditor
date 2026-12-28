// Keep clean payloads byte-for-byte and split literals for MSVC's string limit.
import { playerDocument, playerProfiles } from '../../../tools/scripts/lib/playerData.mjs';
import { readFileSync, writeFileSync } from 'node:fs';
const [, , input, output, id, name, profileDir, vendor, version] = process.argv;
const json = readFileSync(input, 'utf8');
const panel = JSON.parse(json);
if (panel.documentForm !== 'export' || !Array.isArray(panel.exportParameters))
  throw new Error('Use prepare-export-panel.mjs to bake the document first');
const literal = s => JSON.stringify(s);
const lines = ['#include <string>', 'namespace baked {',
  'extern const char id[] = ' + literal(id) + ';',
  'extern const char vendor[] = ' + literal(vendor) + ';',
  'extern const char version[] = ' + literal(version) + ';',
  'extern const char name[] = ' + literal(name) + ';',
];
lines.push('const char* playerId() { return id; }');
lines.push('const char* title() { return name; }');
function embed(fn, json) {
  lines.push('std::string ' + fn + '() { std::string s;', 's.reserve(' + Buffer.byteLength(json) + ');');
  for (let i = 0; i < json.length;) {
    let end = Math.min(i + 4096, json.length);
    if (end < json.length && /[\uD800-\uDBFF]/.test(json[end - 1])) --end;
    lines.push('s += ' + literal(json.slice(i, end)) + ';');
    i = end;
  }
  lines.push('return s;', '}');
}
const clean = playerDocument(panel);
embed('document', clean === panel ? json : JSON.stringify(clean));
embed('profiles', JSON.stringify(playerProfiles(panel, profileDir)));
lines.push('}');
writeFileSync(output, lines.join('\n'));
