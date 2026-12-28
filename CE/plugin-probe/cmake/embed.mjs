// Keep the exporter payload byte-for-byte and split literals for MSVC's string limit.
import { join } from 'node:path';
import { readFileSync, writeFileSync, existsSync } from 'node:fs';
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
embed('document', json);
const profiles = Object.create(null);
// Match playerDeviceTarget: explicit requirements take priority over saved mappings.
// Earlier documents stored each role directly under deviceSession.
const session = panel.deviceSession ?? {};
const roles = new Map(Object.entries(session).filter(([, value]) => value?.profileId));
for (const [role, mapping] of Object.entries(session.roleMappings ?? {}))
  if (mapping?.profileId) roles.set(role, mapping);
for (const required of [...(panel.requiredProfiles ?? [])].reverse())
  if (required?.role && required.profileId) roles.set(required.role, required);
if (!roles.size) roles.set('mainSynth', { profileId: 'roland-gaia' });
for (const [role, mapping] of roles) {
  const id = mapping?.profileId;
  if (!profileDir || !id || !/^[a-z0-9._-]+$/i.test(id)) continue;
  const path = join(profileDir, id + '.mo-device.json');
  if (!existsSync(path)) { console.warn('Missing profile ' + id); continue; }
  const profile = JSON.parse(readFileSync(path, 'utf8'));
  if (profile.id !== id) throw new Error('Wrong profile in ' + path);
  profiles[role] = profile;
}
embed('profiles', JSON.stringify(profiles));
lines.push('}');
writeFileSync(output, lines.join('\n'));
