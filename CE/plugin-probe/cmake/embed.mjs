// Keep the exporter payload byte-for-byte and split literals for MSVC's string limit.
import { readFileSync, writeFileSync } from 'node:fs';
const [, , input, output, id, name] = process.argv;
const json = readFileSync(input, 'utf8');
const panel = JSON.parse(json);
if (panel.documentForm !== 'export' || !Array.isArray(panel.exportParameters))
  throw new Error('Use prepare-export-panel.mjs to bake the document first');
const literal = s => JSON.stringify(s);
const lines = ['#include <string>', 'namespace baked {',
  'extern const char id[] = ' + literal(id) + ';',
  'extern const char name[] = ' + literal(name) + ';',
  'std::string document() { std::string s;', 's.reserve(' + Buffer.byteLength(json) + ');'];
for (let i = 0; i < json.length;) {
  let end = Math.min(i + 4096, json.length);
  if (end < json.length && /[\uD800-\uDBFF]/.test(json[end - 1])) --end;
  lines.push('s += ' + literal(json.slice(i, end)) + ';');
  i = end;
}
lines.push('return s;', '}', '}');
writeFileSync(output, lines.join('\n'));
