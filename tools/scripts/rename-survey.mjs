// rename-survey.mjs — where the old names are, and what to do with each (Modus Operandi, step 5).
//
//   node tools/scripts/rename-survey.mjs                summary: counts by verdict, group and kind
//   node tools/scripts/rename-survey.mjs --check        list must-change hits (line 0 for names), exit 1 if any remain
//   node tools/scripts/rename-survey.mjs --files        every file, by verdict, with its hits
//   node tools/scripts/rename-survey.mjs --json <out>   everything, as JSON, for the rename script
//
// It changes nothing. It reads every file git tracks except other people's code (JUCE/,
// CE/thirdparty/), finds the old names in file names and in text, and sorts each hit into:
//
//   must-change      plan 8.1 renames it. Some come with a group: change those together (8.2), or
//                    change the generator that writes them and run it, never the file.
//   must-not-change  with the reason: the GitHub address, the plan itself, an id that is not a name.
//   cant-tell        a person decides: a dated record or a current document, a licence line, the
//                    update check (it waits for the owner's new address).
//
// The names, and what they become, are plan 8.1's (docs/design/modus-operandi-modules.md). Case
// matters (8.2): `CEditor`, `ceditor` and `CEDITOR` are separate exact forms, and `ceditor` counts
// only where no letter comes before it, so PanicEditor, KineticEditor and "voiceditor" are not hits.

import { execFileSync } from 'node:child_process';
import { readFileSync, writeFileSync } from 'node:fs';
import { parseArgs } from 'node:util';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { RELEASE_NOTE } from './rename-release-note.mjs';

const NOTE_LINES = new Set(RELEASE_NOTE.split('\n').map((l) => l.trim()).filter(Boolean));
const NOTE_LINES_JSON = [...NOTE_LINES].filter((l) => /CEditor/.test(l)).map((l) => JSON.stringify(l).slice(1, -1));

const DECISIONS = JSON.parse(readFileSync(new URL('./rename-decisions.json', import.meta.url), 'utf8'));
const REPO = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..');

// -- what the old names become (8.1), longest first so a longer form wins ----------------------

// Inno uses this fixed identity for every subsequent CONspire upgrade.
const OLD_APP_ID = 'A596A8F4-643D-48E0-9E17-E0A9EADAF3CB';
export const CONSPIRE_APP_ID = 'A2A27CEB-3650-443D-AED0-446E9B4F4792';

export const PANEL_EXTENSIONS = ['.cepanel', '.conspire'];

export const RENAMES = [
  ['CEditorInstrumentHost', 'HoSTage', 'data folder: %APPDATA%/Modus Operandi/HoSTage'],
  // The vendor's slug, as exportIdentity.js and PanelIdentitySidecar.h make it for a CLAP id and an
  // LV2 URI. Only in that form: @tedjuh is a person and /Users/tedjuh/ a folder.
  ['com.tedjuh.', 'com.modus-operandi.', 'reverse-DNS vendor slug'],
  ['CEditorPluginScanner', 'HoSTagePluginScanner', 'HoSTage only'],
  ['CEditorPluginWorker', 'HoSTagePluginWorker', 'HoSTage only'],
  ['ceditor-component-library', 'mo-component-library', 'text inside files'],
  ['ceditor-animation-preset', 'mo-animation-preset', 'text inside files'],
  ['ceditor-preset-bank', 'mo-preset-bank', 'text inside files'],
  ['ceditor-controlset', 'mo-controlset', 'text inside files'],
  ['ceditor-component', 'mo-component', 'text inside files'],
  ['ceditor-panel', 'mo-panel', 'text inside files'],
  ['.ceditor-device.json', '.mo-device.json', 'file type'],
  ['.ceditor-component.json', '.mo-component.json', 'file type'],
  ['.ceditor-controlset.json', '.mo-controlset.json', 'file type'],
  ['minCEditorVersion', 'minVersion', 'text inside files'],
  ['.cepanelpkg', '.conspirepkg', 'file type'],
  [...PANEL_EXTENSIONS, 'file type'],
  ['.CEPANEL', '.CONSPIRE', 'file type, as a case-blind test writes it'],
  ['.ceanim', '.mo-anim', 'file type'],
  // The same without the dot: withFileExtension ("cepanel"), /\.(cepanel|json)$/.
  ['cepanelpkg', 'conspirepkg', 'file type'],
  ['cepanel', 'conspire', 'file type'],
  ['ceanim', 'mo-anim', 'file type'],
  ['Tedjuh-inc', 'Modus Operandi', 'company'],
  ['Tedjuh', 'Modus Operandi', 'company'],
  ['Tdjh', 'MdOp', 'manufacturer code'],
  ['CehR', 'HstG', 'HoSTage plug-in code'],
  ['CEditor', 'CONspire', 'product'],
  ['ceditor', 'conspire', 'product'],
  ['CEDITOR', 'CONSPIRE', 'product'],
];

// One pattern for all of them. A lower-case form needs no letter before it; a dotted form (a file
// type) needs nothing before it; the others may follow a lower-case letter (minCEditorVersion,
// isCEditor), since their own case already keeps PanicEditor out.
const escape = (s) => s.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
const NEEDS_EDGE = (form) => /^[a-z]/.test(form);
// Some forms end at a word's end: a file type (`.cepanelled` is not `.cepanel`), a format tag
// (`ceditor-panel-x` is not the `ceditor-panel` tag), and the data folder's name, which inside a
// longer name (CEditorInstrumentHostServiceTests) is the product's prefix and a HoSTage-only name.
const ENDS = (from) => from.startsWith('.') || /^(ceditor-|cepanel|ceanim)/.test(from) || from === 'CEditorInstrumentHost';
// Inside a regular expression a file type's inner dots are escaped (`\.ceditor-device\.json`).
const dotted = (from) => from[0] + escape(from.slice(1)).replaceAll('\\.', '\\\\?\\.');
export const PATTERN = new RegExp(RENAMES.map(([from]) =>
  (from.startsWith('.') ? `\\${dotted(from)}`
    : from.includes('.') ? `(?<![A-Za-z0-9])${dotted(from)}`
    // A capital before a capitalised form is another word, except the D of a define on a command
    // line: -DCEDITOR_SCRIPTING=ON, and MSVC's /DCEDITOR_... (Codex: the exporter and the
    // installer passed the old flags to a CMake that only knew the new ones).
    : NEEDS_EDGE(from) ? `(?<![A-Za-z0-9])${escape(from)}` : `(?:(?<=[-/]D)|(?<![A-Z]))${escape(from)}`)
  + (ENDS(from) ? '(?![A-Za-z0-9_-])' : '')).join('|'), 'g');

export function hitsIn(text) {
  const hits = [];
  for (const m of text.matchAll(PATTERN)) {
    const plain = m[0].replaceAll('\\.', '.');
    const [from, rename, what] = RENAMES.find(([f]) => f === plain);
    // Escaped as it was found: `\.ceditor-device\.json` becomes `\.mo-device\.json`.
    const to = m[0] === plain ? rename : rename[0] + rename.slice(1).replaceAll('.', '\\.');
    // The whole name it starts, for targets and options: CEditorPluginWorkerProtocolTests.
    const compound = /^(CEditor|CEDITOR|ceditor)/.test(from)
      ? text.slice(m.index).match(/^[A-Za-z0-9_]+/)[0] : from;
    hits.push({ form: m[0], to, what, compound, at: m.index });
  }
  return hits;
}

/** The name a file would get: every old form in its path replaced as 8.1 says. */
export function renamedPath(file) {
  return file.replace(PATTERN, (form) => RENAMES.find(([f]) => f === form.replaceAll('\\.', '.'))[1]);
}

// Windows refuses these as a file or folder name, with any extension (8.2: never `con`).
const RESERVED = /^(con|prn|aux|nul|com[1-9]|lpt[1-9])(\..*)?$/i;
export const reservedPart = (file) => file.split('/').find((part) => RESERVED.test(part)) ?? null;

// -- the rules, first match wins --------------------------------------------------------------

const GENERATED = [
  [/^CE\/profiles\/test\//, 'tools/profiles/<maker>/make-profiles.mjs'],
  [/^CE\/web\/src\/CE_Application\/generated\/helpDocs\.js$/, 'the documents it bakes in, then npm run docs:help'],
  [/^CE\/web\/src\/CE_Application\/generated\/panelDocumentValidator\.js$/, 'utils/panelDocumentSchema.js, then npm run gen:panel-validator'],
  [/^CE\/web\/src\/CE_Application\/generated\//, 'the generator its header names'],
  [/^docs\/editor-manual\.md$/, 'CE/web/scripts/editor-manual.template.md, then npm run docs:editor'],
];

// Files in those places that no generator writes, found by running every generator on a renamed tree
// (2026-12-26) and seeing what still held an old name: hand-made test profiles, profiles a one-off
// script wrote once, the DPD emit and read code that lives beside the generated tables, and the
// catalogue page, of which only the block between its markers is generated. These change in place.
const NOT_GENERATED = new RegExp([
  String.raw`^CE/profiles/test/(test-(cc|nrpn|sysex|transform)-synth|generic-cc-dpd|roland-gaia(-dpd|-sh01)?|roland-sh-201|yamaha-an1x-dpd)\.(ceditor|mo)-device\.json$`,
  String.raw`^CE/web/src/CE_Application/generated/dpd/(emit-legacy-core|from-legacy-core)\.mjs$`,
  String.raw`^docs/device-profile-library\.md$`,
].join('|'));

// 8.2: places that must change in one go, or the program breaks quietly.
const TOGETHER = [
  { group: 'version', why: 'vite.config.js and package-installer.ps1 find project(CEditor VERSION ...) by text; a miss shows 0.0.0',
    file: /^(CMakeLists\.txt|CE\/web\/vite\.config\.js|tools\/scripts\/package-installer\.ps1)$/,
    line: /project[^\n]*CEditor[^\n]*VERSION/ },
  { group: 'plugin-identity', why: 'vendor, codes and default name are worked out in both; they must agree',
    file: /(^CE\/src\/Export\/PanelIdentitySidecar\.h|\/utils\/exportIdentity\.js)$/ },
  { group: 'installer-appid', why: 'CONspire gets a new installer AppId (8.1)',
    file: /^tools\/installer\/(CEditor|CONspire)\.iss$/, line: /AppId.*/ },
  { group: 'data-folders', why: 'settings and machine id use the same application folder (8.1)',
    file: /^CE\/src\/(AppSettings|Player\/PluginProcessor)\.h$/, line: /options\.folderName\s*=\s*"CEditor"/ },
  { group: 'data-folders', why: 'new folders under Modus Operandi (8.1); no old data is read (beta)',
    line: /CEditorInstrumentHost(?![A-Za-z0-9_])|APPDATA%?[\\/]+CEditor|\.config\/CEditor|userApplicationDataDirectory[^\n]*CEditor|getChildFile \("CEditor"\)/ },
];

// 8.1: a name only HoSTage uses becomes HoSTage*, not CONspire*. Which ones are is a judgement
// (who links or runs it), so these are asked, not decided: they name HoSTage's parts.
const HOSTAGE_HINT = /PluginWorker|PluginScanner|ScannerStub|InstrumentHost|RealPlugin|RealVst|Ctrl49|CTRL49|RackHost|RackModel|PluginCatalog|PerformanceEngine|PartMidiFilter|HostKeyForwarding|HostMidiInput|VendorPreset|ProgramBank|SonicAnalysis|Library(Bench|Persistence|Create)|HardwareSurface|Licen[cs]|SCANNER_WORKER|PLUGIN_WORKER|CREATOR_PUBLIC_KEY|REAL_(VST|PLUGIN)/;

// Files a person saved: the conversion script (step 5, item 7) has to map what is inside them.
const SAVED = /\.(cepanel|cepanelpkg|ceanim)$|^CE\/(panels|sets|profiles)\/.*\.json$/;

// Only the hit inside one of these is protected, not every hit on its line.
const ADDRESS = /(?:https?:\\?\/\\?\/)?github\.com\\?\/Ted-juh\\?\/CEditor(\\?\/ns\\?\/[^\s'"`)>]*)?|Ted-juh\\?\/CEditor/gi;
const within = (line, at) => {
  for (const m of (line ?? '').matchAll(ADDRESS))
    if (at >= m.index && at < m.index + m[0].length) return m;
  return null;
};

// The converter, old installation inventory, clean-repository rehearsal, this survey, the rename script and its decisions name the old names
// on purpose: renamed, the converter could not read Michael's originals, nor the rename find them.
const READS_OLD_NAMES = /^tools\/scripts\/(mo-convert-copies\.mjs|mo-old-traces\.mjs|mo-clean-export\.mjs|rename-survey\.mjs|rename-apply\.mjs|rename-by-hand\.mjs|rename-run\.mjs|rename-release-note\.mjs|rename-decisions\.json)$|^CE\/web\/test\/(moConvertCopies|moOldTraces|moCleanExport|renameSurvey|renameApply|renameByHand)\.test\.js$|^CE\/web\/test\/fixtures\/mo-convert\//;

const documentNeedsReview = file => /^docs\/design\//.test(file) || /^RELEASE-NOTES\.md$/.test(file) || /CHANGELOG/i.test(file);

// A folder or worker name in a report is evidence of what ran then. The document
// decision takes precedence over both the mechanical and the follow-up pass.
export function keepRecord(file, decisions) {
  return documentNeedsReview(file) && !decisions.change?.includes(file);
}

export function classify(file, line, hit, decisions = DECISIONS) {
  const base = { form: hit.form, to: hit.to, what: hit.what, compound: hit.compound };

  // The release notes' word on the old name, which rename-run writes after the rename: it names
  // the old program on purpose.
  if (file === 'RELEASE-NOTES.md' && line != null && line.trim() && NOTE_LINES.has(line.trim()))
    return { ...base, verdict: 'must-not-change', reason: 'the release notes tell testers about the old name (step 5.6)' };
  // The help bundle holds the release notes as one JSON string: the note's lines, escaped.
  if (file === 'CE/web/src/CE_Application/generated/helpDocs.js' && line != null && hit.at != null
      && NOTE_LINES_JSON.some((l) => { for (let i = line.indexOf(l); i >= 0; i = line.indexOf(l, i + 1)) if (hit.at >= i && hit.at < i + l.length) return true; return false; }))
    return { ...base, verdict: 'must-not-change', reason: 'the release notes tell testers about the old name (step 5.6), in the help bundle' };

  if (READS_OLD_NAMES.test(file))
    return { ...base, verdict: 'must-not-change', reason: 'the converter and the survey read the old names on purpose' };
  // Our patches inside vendored JUCE and the CLAP wrapper test this macro by name (JUCE/VENDORED.md),
  // and those trees are not ours to rename; renamed here only, the patches would switch off quietly.
  if (hit.compound === 'CEDITOR_SIDECAR_IDENTITY')
    return { ...base, verdict: 'must-not-change', reason: 'named by our patches in vendored JUCE and the CLAP wrapper' };
  // The alias rename-apply adds for them (VENDORED_ALIAS), and the comment that says why.
  if (/^namespace ceditor = conspire;$|^\/\/ JUCE\/VENDORED\.md: our patches in vendored JUCE/.test((line ?? '').trim()))
    return { ...base, verdict: 'must-not-change', reason: 'the alias our vendored patches use: ceditor:: is conspire::' };
  if (file === 'CE/web/test/vendoredJucePatches.test.js')
    return { ...base, verdict: 'must-not-change', reason: 'describes the vendored patches, which keep their names' };
  // The layered images' XMP prefix, written into files (by the Blender add-on) and read back by name
  // (`<ceditor:linearEdges>`), like the namespace address it stands for.
  if (line != null && hit.form === 'ceditor'
      && ((line[hit.at + 7] === ':' && line[hit.at + 8] !== ':' && /<\\?\/?$/.test(line.slice(0, hit.at)))
        || line.slice(hit.at - 6, hit.at) === 'xmlns:'))
    return { ...base, verdict: 'must-not-change', reason: 'the XMP prefix of the layered images, written into files' };
  // A hash seed is an identity, not a name: the generators number every control and make every
  // panelGuid from one (festivalKit's `seed: 'ceditor-film'`, the starters' hashOf(`ceditor-starter:${id}`)),
  // so a renamed seed renumbers them all.
  if (/\bseed\s*[:=]/i.test(line ?? '') || /\b(hash[A-Za-z]*|createHash\([^)]*\)\.update)\s*\(\s*[`'"][^`'"]*$/i.test((line ?? '').slice(0, hit.at)))
    return { ...base, verdict: 'must-not-change', reason: 'a hash seed: every id made from it would change' };
  const address = line == null ? null : within(line, hit.at);
  if (address?.[1])
    return { ...base, verdict: 'must-not-change', reason: 'an XML namespace id written into files (layered images), not a link' };
  if (address) {
    if (/UpdateCheck\.h$/.test(file))
      return { ...base, verdict: 'cant-tell', group: 'update-check', reason: 'the update check asks GitHub for this repository; it changes when the owner has a new address (8.2)' };
    return { ...base, verdict: 'must-not-change', reason: 'the GitHub address; it changes only if the repository is renamed' };
  }
  // The uninstaller warning must identify the old program, even after the rename.
  if (line != null && hit.form === 'CEditor' && /^CEditor\b/.test(line.slice(hit.at))
      && /\bHoSTage (?:inside|that came with|that left) $/.test(line.slice(0, hit.at)))
    return { ...base, verdict: 'must-not-change', reason: 'the old product that shipped with HoSTage' };
  // Before separation the tab and its data belonged to CEditor. Preserve only those
  // references, including in the generated manuals and the JSON-escaped help bundle.
  if (line != null && hit.form === 'CEditor'
      && ['docs/hostage-manual.md', 'CE/web/scripts/editor-manual.template.md',
        'docs/editor-manual.md', 'CE/web/src/CE_Application/generated/helpDocs.js'].includes(file)
      && (/(?:used to be|While HoSTage was) a tab in $/.test(line.slice(Math.max(0, hit.at - 40), hit.at))
        || /^CEditor[\\/]+instrument-host[\\/]/.test(line.slice(hit.at))))
    return { ...base, verdict: 'must-not-change', reason: 'the former HoSTage tab and its historical data folder' };
  if (file === 'docs/design/modus-operandi-modules.md')
    return { ...base, verdict: 'must-not-change', reason: 'the plan names the old names on purpose' };
  for (const [pattern, generator] of GENERATED)
    if (pattern.test(file) && !NOT_GENERATED.test(file))
      return { ...base, verdict: 'must-change', group: 'generated', reason: `generated: change ${generator}, then run it` };

  if (/^(LICENSE|COPYING)|\/(LICENSE|COPYING)[^/]*$/i.test(file) || /copyright|©/i.test(line ?? ''))
    return { ...base, verdict: 'cant-tell', reason: 'a copyright or licence line: the owner decides' };
  if (/^\.vite\//.test(file))
    return { ...base, verdict: 'cant-tell', reason: 'a Vite cache tracked by git: probably delete it rather than rename' };
  if (/^\.github\/workflows\//.test(file))
    return { ...base, verdict: 'must-change', group: 'workflows', reason: 'names only; never add or change a trigger (CLAUDE.md)' };

  // A rule with a line pattern claims the hits inside what it matched, not the rest of the line:
  // `COMMAND CEditorInstrumentHostServiceTests $<TARGET_FILE:CEditorScannerStub>` names no folder.
  const claims = (rule) => !rule.line || (line != null
    && [...line.matchAll(new RegExp(rule.line.source, 'g'))].some((m) => hit.at >= m.index && hit.at < m.index + m[0].length));
  // A dated record describes the folders used then. Current manuals still follow the folder rule.
  if (!keepRecord(file, decisions)) {
    for (const rule of TOGETHER)
      if ((!rule.file || rule.file.test(file)) && claims(rule))
        return { ...base, verdict: 'must-change', group: rule.group, reason: rule.why };
  }

  if (documentNeedsReview(file))
    return { ...base, verdict: 'cant-tell', reason: 'a dated record stays as written; a document of the program as it is now changes (8.2)' };

  if (line != null && SAVED.test(file))
    return { ...base, verdict: 'must-change', group: 'file-format', reason: 'inside a saved file: the owner\'s conversion script (step 5, item 7) maps it too' };
  if (hit.what === 'text inside files')
    return { ...base, verdict: 'must-change', group: 'file-format', reason: 'inside saved files: the owner\'s conversion script (step 5, item 7) maps it too' };
  if (HOSTAGE_HINT.test(hit.compound))
    return { ...base, verdict: 'cant-tell', group: 'hostage-only', reason: `8.1: if only HoSTage uses ${hit.compound}, it becomes HoSTage*, not CONspire*` };
  return { ...base, verdict: 'must-change', reason: `8.1: ${hit.what}` };
}

/** Every hit in one file: its path, then its lines. */
export function surveyFile(file, text, decisions = DECISIONS) {
  const out = [];
  for (const hit of hitsIn(file))
    out.push({ file, line: 0, at: hit.at, kind: 'file-name', renamed: renamedPath(file), reserved: reservedPart(renamedPath(file)),
               ...classify(file, null, hit, decisions) });
  if (text == null) return out;
  const lines = text.split('\n');
  // The old installer id contains no product name. Only this exact directive belongs to 8.1.
  if (/^tools\/installer\/(CEditor|CONspire)\.iss$/.test(file)) {
    const form = OLD_APP_ID;
    lines.forEach((line, i) => {
      if (line.trim() !== 'AppId={{' + form + '}') return;
      const hit = { form, to: CONSPIRE_APP_ID, at: line.indexOf(form), what: 'installer AppId' };
      out.push({ file, line: i + 1, kind: 'text', text: line.trim(), ...hit, ...classify(file, line, hit, decisions) });
    });
  }
  for (let i = 0; i < lines.length; i += 1)
    for (const hit of hitsIn(lines[i]))
      out.push({ file, line: i + 1, at: hit.at, kind: 'text', text: lines[i].trim().slice(0, 160), ...classify(file, lines[i], hit, decisions) });
  return out;
}

// -- running it ---------------------------------------------------------------------------------

const SKIP = /^(JUCE|CE\/thirdparty)\//;

export function trackedFiles(repo = REPO) {
  return execFileSync('git', ['ls-files', '-z'], { cwd: repo, maxBuffer: 1 << 28 })
    .toString('utf8').split('\0').filter((f) => f && !SKIP.test(f));
}

function readText(repo, file) {
  try {
    const bytes = readFileSync(path.join(repo, file));
    if (bytes.includes(0)) return null;   // binary: only its name counts
    return bytes.toString('utf8');
  } catch {
    return null;
  }
}

export function survey(repo = REPO, decisions = DECISIONS) {
  const hits = [];
  for (const file of trackedFiles(repo))
    hits.push(...surveyFile(file, readText(repo, file), decisions));
  return hits;
}

function count(hits, key) {
  const counts = new Map();
  for (const h of hits) counts.set(h[key] ?? '-', (counts.get(h[key] ?? '-') ?? 0) + 1);
  return [...counts].sort((a, b) => b[1] - a[1]);
}

function summary(hits) {
  const files = (list) => new Set(list.map((h) => h.file)).size;
  const lines = [`${hits.length} hits in ${files(hits)} files (JUCE/ and CE/thirdparty/ not read)`, ''];
  for (const [verdict, n] of count(hits, 'verdict'))
    lines.push(`${verdict.padEnd(16)} ${String(n).padStart(6)} hits  ${String(files(hits.filter((h) => h.verdict === verdict))).padStart(5)} files`);
  lines.push('', 'groups (change together, or change the generator):');
  for (const [group, n] of count(hits.filter((h) => h.group), 'group'))
    lines.push(`  ${group.padEnd(16)} ${String(n).padStart(6)} hits  ${[...new Set(hits.filter((h) => h.group === group).map((h) => h.file))].slice(0, 4).join(', ')}`);
  lines.push('', 'forms:');
  // A form found escaped (`.ceditor-device\.json`) counts with its plain spelling.
  for (const [form, n] of count(hits.map((h) => ({ ...h, form: h.form.replaceAll('\\.', '.') })), 'form'))
    lines.push(`  ${form.padEnd(26)} ${String(n).padStart(6)}  -> ${form === OLD_APP_ID ? CONSPIRE_APP_ID : RENAMES.find(([f]) => f === form)[1]}`);
  const renamedFiles = hits.filter((h) => h.kind === 'file-name');
  lines.push('', `${files(renamedFiles)} files to rename`);
  const reserved = renamedFiles.filter((h) => h.reserved);
  lines.push(reserved.length ? `RESERVED NAMES after renaming (8.2): ${reserved.map((h) => h.renamed).join(', ')}` : 'no file would get a reserved Windows name (con, nul, ...)');
  lines.push('', 'cant-tell, by file:');
  for (const [file, n] of count(hits.filter((h) => h.verdict === 'cant-tell'), 'file'))
    lines.push(`  ${String(n).padStart(5)}  ${file}`);
  return lines.join('\n');
}

function byFile(hits) {
  const lines = [];
  for (const verdict of ['must-not-change', 'cant-tell', 'must-change']) {
    lines.push(`== ${verdict}`);
    const forVerdict = hits.filter((h) => h.verdict === verdict);
    for (const file of [...new Set(forVerdict.map((h) => h.file))]) {
      const mine = forVerdict.filter((h) => h.file === file);
      lines.push(`${file}  (${mine.length})`);
      for (const h of mine.slice(0, 5))
        lines.push(`    ${h.line ? `${h.line}:` : 'name:'} ${h.form} -> ${h.to}${h.group ? ` [${h.group}]` : ''}  ${h.reason}`);
    }
  }
  return lines.join('\n');
}

async function main() {
  const { values } = parseArgs({ options: {
    check: { type: 'boolean' },
    files: { type: 'boolean' },
    json: { type: 'string' },
  } });
  const hits = survey();
  if (values.json !== undefined) {
    writeFileSync(values.json, `${JSON.stringify(hits, null, 1)}\n`);
    console.log(`wrote ${hits.length} hits to ${values.json}`);
  }
  if (values.check) {
    const remaining = hits.filter(h => h.verdict === 'must-change');
    for (const h of remaining) console.log(`${h.file}:${h.line} ${h.form} -> ${h.to}`);
    if (remaining.length) process.exitCode = 1;
  }
  if (values.files) console.log(byFile(hits));
  else if (!values.check) console.log(summary(hits));
}

if (import.meta.url === pathToFileURL(process.argv[1] ?? '').href) {
  main().catch(error => {
    console.error(error.message);
    process.exitCode = 2;
  });
}
