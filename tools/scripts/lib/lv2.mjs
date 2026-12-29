// Generate Turtle directly from the same export payload as PanelHost.h.
// No dynamic loading, audio server or display is needed at export time.
import { readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { playerDocument, playerProfiles } from './playerData.mjs';
import { pathToFileURL } from 'node:url';

const quote = value => JSON.stringify(String(value)).replaceAll('\\b', '\\u0008').replaceAll('\\f', '\\u000c');
const prefixes = `@prefix lv2: <http://lv2plug.in/ns/lv2core#> .
@prefix atom: <http://lv2plug.in/ns/ext/atom#> .
@prefix midi: <http://lv2plug.in/ns/ext/midi#> .
@prefix ui: <http://lv2plug.in/ns/extensions/ui#> .
@prefix time: <http://lv2plug.in/ns/ext/time#> .
@prefix state: <http://lv2plug.in/ns/ext/state#> .
@prefix urid: <http://lv2plug.in/ns/ext/urid#> .
@prefix foaf: <http://xmlns.com/foaf/0.1/> .
@prefix rdf: <http://www.w3.org/1999/02/22-rdf-syntax-ns#> .
@prefix doap: <http://usefulinc.com/ns/doap#> .
@prefix rdfs: <http://www.w3.org/2000/01/rdf-schema#> .
`;

export function writeLv2(bundle, binary, id, name, panel, vendor, version, profiles = {}) {
  if (!/^[a-zA-Z0-9._-]+$/.test(id) || !/^player\.(so|dll)$/.test(binary))
    throw new Error('Invalid LV2 identity or module name');
  const plugin = '<urn:conspire:' + id + '>';
  const ui = '<urn:conspire:' + id + '#ui>';
  const gtk = binary.endsWith('.so') ? '<urn:conspire:' + id + '#gtk>' : null;
  // LV2 exposes a minor/micro pair. Preserve the complete product release in DOAP.
  const release = /^(?:\d+\.)?(\d{1,9})\.(\d{1,9})(?:[-+].*)?$/.exec(version);
  const ports = [];
  function port(type, symbol, label, properties = '') {
    ports.push(`[ a ${type} ; lv2:index ${ports.length} ; lv2:symbol ${quote(symbol)} ; lv2:name ${quote(label)}${properties} ]`);
  }
  for (const dir of ['Input', 'Output'])
    for (const side of ['Left', 'Right'])
      port('lv2:' + dir + 'Port, lv2:AudioPort', (dir + '_' + side).toLowerCase(), side + ' ' + dir);
  for (const dir of ['Input', 'Output'])
    port('lv2:' + dir + 'Port, atom:AtomPort', 'midi_' + dir.toLowerCase(), 'MIDI ' + dir,
      ' ; atom:bufferType atom:Sequence ; atom:supports midi:MidiEvent' + (dir === 'Input' ? ', time:Position' : ''));
  // Match PanelHost and PanelEngines. Integer endpoints alone do not make a float stepped.
  const wholeStepIds = new Map(Object.entries(profiles).map(([role, profile]) => [
    role, new Set((profile.parameters ?? []).filter(p => p.type === 'integer' || p.type === 'bipolar').map(p => p.id)),
  ]));
  for (const param of playerDocument(panel).exportParameters ?? []) {
    const min = Number(param.min ?? 0), max = Number(param.max ?? 1);
    const value = Math.min(max, Math.max(min, Number(param.defaultValue ?? min)));
    if (!param.id || ![min, max, value].every(Number.isFinite) || max <= min)
      throw new Error('Invalid LV2 control ' + param.id);
    const stepped = Number.isInteger(min) && Number.isInteger(max)
      && (param.valueKind === 'bool' || param.valueKind === 'choice'
        || (param.deviceParameterId && wholeStepIds.get(param.deviceRole || 'mainSynth')?.has(param.deviceParameterId)));
    // std::round in Parameter::constrain rounds ties away from zero.
    const initial = stepped ? Math.sign(value) * Math.round(Math.abs(value)) : value;
    const symbol = 'p_' + Buffer.from(param.id, 'utf8').toString('hex');
    const labels = param.valueKind === 'bool' ? ['Off', 'On']
      : param.valueKind === 'choice' ? param.choiceLabels : null;
    const properties = stepped && Array.isArray(labels) && labels.length > 1 && labels.length === max - min + 1
      ? ' ; lv2:portProperty lv2:integer, lv2:enumeration ; lv2:scalePoint '
        + labels.map((label, i) => `[ rdf:value ${min + i} ; rdfs:label ${quote(label)} ]`).join(', ')
      : stepped ? ' ; lv2:portProperty lv2:integer' : '';
    port('lv2:InputPort, lv2:ControlPort', symbol, param.label || param.id,
      ` ; lv2:minimum ${min} ; lv2:maximum ${max} ; lv2:default ${initial}${properties}`);
  }
  writeFileSync(join(bundle, 'manifest.ttl'), prefixes + `
${plugin} a lv2:Plugin ; lv2:binary <${binary}> ; rdfs:seeAlso <dsp.ttl> .
${ui} a ui:${binary.endsWith('.dll') ? 'WindowsUI' : 'X11UI'} ;
  ui:binary <${binary}> ; rdfs:seeAlso <ui.ttl> .
${gtk ? gtk + ' a ui:Gtk3UI ; ui:binary <player.so> ; rdfs:seeAlso <ui.ttl> .' : ''}
`);
  writeFileSync(join(bundle, 'dsp.ttl'), prefixes + `
${plugin} a lv2:UtilityPlugin ; doap:name ${quote(name)} ;
  doap:maintainer [ foaf:name ${quote(vendor)} ] ;
  doap:release [ doap:revision ${quote(version)} ] ;
  ${release ? `lv2:minorVersion ${Number(release[1])} ; lv2:microVersion ${Number(release[2])} ;` : ''}
  doap:license <https://www.gnu.org/licenses/agpl-3.0.html> ;
  lv2:requiredFeature urid:map ;
  lv2:extensionData state:interface ;
  ui:ui ${gtk ? gtk + ', ' : ''}${ui} ;
  lv2:port ${ports.join(',\n    ')} .
`);
  writeFileSync(join(bundle, 'ui.ttl'), prefixes + `
${gtk ? gtk + ' lv2:requiredFeature ui:idleInterface, <http://lv2plug.in/ns/ext/instance-access> ; lv2:extensionData ui:idleInterface .' : ''}
${ui} lv2:requiredFeature ui:parent, ui:idleInterface, <http://lv2plug.in/ns/ext/instance-access> ;
  lv2:optionalFeature ui:resize, ui:fixedSize ;
  lv2:extensionData ui:idleInterface .
`);
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  const [bundle, binary, id, name, file, vendor, version, profileDir] = process.argv.slice(2);
  const panel = JSON.parse(readFileSync(file, 'utf8'));
  writeLv2(bundle, binary, id, name, panel, vendor, version, playerProfiles(panel, profileDir));
}
