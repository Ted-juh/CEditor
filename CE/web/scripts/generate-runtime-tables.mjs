// generate-runtime-tables.mjs — what a running panel needs from two of the editor's sources, without
// the rest of them.
//
// The exported player and the instrument host share a chunk with the editor, and parse all of it at
// every start. Two editor sources reached it only for a few facts each:
//
//   scripting/panelApi.js             the scripting API's contract, and the words the editor shows
//                                     with it: summaries, examples, notes, snippets, a description of
//                                     every parameter and option. A running panel reads none of the
//                                     words, which were most of the file's 435 kB.
//   models/inspectorFieldSets.js      the inspector's field definitions, 74 kB of labels, hints and
//                                     menus, for the 37 ranges a script verb is held to.
//
// So this writes the facts into two files a running panel imports instead:
//
//   scripting/panelApiIndex.generated.js     every module, member and event, without the words, which
//                                            panelApiRuntime.js reads and panelApi.js puts them back on;
//   scripting/scriptFieldRanges.generated.js the range of every field a script may write, which
//                                            componentVerbs.js reads.
//
// Regenerate after changing either source's modules, members, events or ranges:
//   npm run gen:runtime-tables
// test/runtimeTables.test.js fails while a committed file is stale, and fails if the player or the
// host imports either source again.

import { writeFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { API_CONTRACT } from '../src/CE_Application/scripting/panelApi.js';
import { FIELD_SETS } from '../src/CE_Application/models/inspectorFieldSets.js';
import { scriptRange } from '../src/CE_Application/utils/inspectorFields.js';

const HERE = dirname(fileURLToPath(import.meta.url));
export const INDEX_OUT = resolve(HERE, '../src/CE_Application/scripting/panelApiIndex.generated.js');
export const RANGES_OUT = resolve(HERE, '../src/CE_Application/scripting/scriptFieldRanges.generated.js');

/** What is taken out, by where it sits. Words only, what the reference, the picker, the hover card
 *  and the Values tab show; `category` is a descriptive tag the picker no longer groups by. Anything
 *  else stays, whether a runtime reads it today or not, so that one which starts to finds it there. */
export const WORDS = {
  module: ['summary'],
  member: ['summary', 'example', 'notes', 'snippet', 'category'],
  param: ['summary', 'hint'],
  field: ['summary', 'hint', 'sample'],
  event: ['summary'],
};

const omit = (entry, keys) => Object.fromEntries(Object.entries(entry).filter(([key]) => !keys.includes(key)));

function field(entry) {
  const out = omit(entry, WORDS.field);
  if (Array.isArray(entry.fields)) out.fields = entry.fields.map(field);
  return out;
}

function param(entry) {
  const out = omit(entry, WORDS.param);
  if (Array.isArray(entry.fields)) out.fields = entry.fields.map(field);
  return out;
}

function member(entry) {
  const out = omit(entry, WORDS.member);
  if (Array.isArray(entry.params)) out.params = entry.params.map(param);
  return out;
}

/** The contract as the index holds it: the same shape, without the words. */
export function indexOf(contract = API_CONTRACT) {
  return {
    modules: contract.modules.map((entry) => omit(entry, WORDS.module)),
    moduleMembers: contract.moduleMembers,
    members: contract.members.map(member),
    events: contract.events.map((entry) => omit(entry, WORDS.event)),
    valueAccessorIds: contract.valueAccessorIds,
  };
}

/** One entry to a line, so a change to the contract is a change to the lines it touches.
 *
 *  Each distinct parameter is written once, in P, and a member's `params` point into it. The
 *  contract builds most of its parameters from shared pieces (every component verb's `target` is
 *  one object), and written out member by member, the same parameter was hundreds of copies: half
 *  of the 142 kB the parameters took. Members that share a parameter share the object here too,
 *  which nothing writes to: panelApi.js puts a member's words back by replacing its whole `params`. */
export function buildPanelApiIndexSource(contract = API_CONTRACT) {
  const index = indexOf(contract);
  const list = (name, entries) => [`export const ${name} = [`, ...entries.map((x) => `  ${JSON.stringify(x)},`), '];'];
  const shared = new Map();   // a parameter as JSON -> its place in P
  const ref = (entry) => {
    const json = JSON.stringify(entry);
    if (!shared.has(json)) shared.set(json, shared.size);
    return `P[${shared.get(json)}]`;
  };
  const members = index.members.map((entry) => `  {${Object.entries(entry)
    .map(([key, value]) => `${JSON.stringify(key)}:${key === 'params' ? `[${value.map(ref).join(',')}]` : JSON.stringify(value)}`)
    .join(',')}},`);
  return [
    '// GENERATED by scripts/generate-runtime-tables.mjs from scripting/panelApi.js — do not edit.',
    '// Regenerate with `npm run gen:runtime-tables`. The scripting API\'s contract without its words,',
    '// which panelApiRuntime.js reads so that a running panel does not carry the reference\'s text.',
    ...list('MODULES', index.modules),
    'export const MODULE_MEMBERS = {',
    ...Object.entries(index.moduleMembers).map(([id, names]) => `  ${JSON.stringify(id)}: ${JSON.stringify(names)},`),
    '};',
    '// Every distinct parameter, once; MEMBERS point into it.',
    'const P = [',
    ...[...shared.keys()].map((json) => `  ${json},`),
    '];',
    'export const MEMBERS = [',
    ...members,
    '];',
    ...list('EVENTS', index.events),
    `export const VALUE_ACCESSOR_IDS = ${JSON.stringify(index.valueAccessorIds)};`,
    '',
  ].join('\n');
}

/** The range a script may write, for every field of every set that has one: what
 *  utils/inspectorFields.js' scriptRange() reads off the field, the field's own `script` range first. */
export function scriptFieldRanges(sets = FIELD_SETS) {
  const out = {};
  for (const [section, fields] of Object.entries(sets)) {
    for (const field of fields) {
      const range = field?.key ? scriptRange(field) : null;
      if (range) (out[section] ??= {})[field.key] = range;
    }
  }
  return out;
}

export function buildScriptFieldRangesSource(sets = FIELD_SETS) {
  return [
    '// GENERATED by scripts/generate-runtime-tables.mjs from models/inspectorFieldSets.js — do not edit.',
    '// Regenerate with `npm run gen:runtime-tables`. The range a script may write, for each field of the',
    '// inspector\'s field sets that has one, which componentVerbs.js reads so that a running panel does not',
    '// carry the field sets themselves.',
    'export const SCRIPT_FIELD_RANGES = {',
    ...Object.entries(scriptFieldRanges(sets)).map(([section, ranges]) => `  ${JSON.stringify(section)}: ${JSON.stringify(ranges)},`),
    '};',
    '',
  ].join('\n');
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  writeFileSync(INDEX_OUT, buildPanelApiIndexSource());
  writeFileSync(RANGES_OUT, buildScriptFieldRangesSource());
  console.log(`wrote ${INDEX_OUT}\nwrote ${RANGES_OUT}`);
}
