// Source exports build the baked player. An installed copy with an explicit
// --templates directory retains the compiler-free sidecar workflow.
//
//   node tools/scripts/export-panel-template.mjs <panel.conspire> <guid> [--templates <dir>] [--out <dir>]
//
// Both export paths use the persistent panel GUID for host identity.
import { panelId, playerProfiles } from './lib/playerData.mjs';
import { existsSync, mkdirSync, mkdtempSync, cpSync, rmSync, readFileSync, writeFileSync, readdirSync, statSync, renameSync } from 'node:fs';
import { execFileSync } from 'node:child_process';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { validateTemplateScripting } from './exportValidation.mjs';
import { exportFileName, assertExportChild } from './lib/exportSecurity.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const REPO = path.resolve(HERE, '../..');

function identityHelper(name) {
  const installed = path.join(HERE, 'shared/utils', name);   // staged by package-installer.ps1
  return existsSync(installed) ? installed : path.join(REPO, 'CE/web/src/CE_Application/utils', name);
}

/** The formats a template can produce, and where the panel goes inside each. */
export const TEMPLATE_FORMATS = [
  {
    id: 'vst3',
    // A Windows/Linux VST3 is a bundle directory. Contents/Resources is the SDK's own place for
    // sidecars read by CE/plugin-probe/src/Sidecar.cpp.
    ext: '.vst3',
    bundle: true,
    panelDir: (root) => path.join(root, 'Contents', 'Resources'),
  },
  {
    id: 'clap',
    // A Windows/Linux CLAP is one file, and the CLAP folder is shared by every CLAP installed, so a
    // panel loose beside it would be ambiguous. Each export gets a folder of its own —
    // <Name>/<Name>.clap beside panel.conspire and the device profiles — which hosts find because
    // the CLAP spec has them search CLAP folders recursively.
    ext: '.clap',
    bundle: false,
    folder: true,
    panelDir: (root) => path.dirname(root),
  },
  {
    id: 'standalone',
    ext: process.platform === 'win32' ? '.exe' : '',
    folder: true,
    bundle: false,
    panelDir: (root) => path.dirname(root),
  },
  {
    id: 'lv2',
    // An .lv2 is a folder of its own with the binary at its top, so the panel sits beside the
    // binary. The bundle's Turtle files are not copied from the template: they are written again
    // per export by juce_lv2_helper, which loads the copied binary with the panel beside it and
    // calls the plug-in's own writers, so they carry the panel's URI and parameters
    // (CE/src/Export/Lv2SidecarIdentity.h, JUCE/VENDORED.md patch 4).
    ext: '.lv2',
    bundle: true,
    panelDir: (root) => root,
  },
];

/**
 * Read the identity the template will derive at load, using the SAME derivation the C++ does.
 *
 * Imported from the shared JS module rather than reimplemented, because the entire correctness
 * argument is that all three sides -- this script, the C++ in the plugin, and the compiling
 * exporter -- agree on the derivation. A fourth copy would be a fourth thing to drift.
 */
async function identityFor(panelDoc, guid, panelFile) {
  const [{ deriveIdentity }, { identityInputsFromPanel }] = await Promise.all([
    import(pathToFileURL(identityHelper('exportIdentity.js')).href),
    import(pathToFileURL(identityHelper('panelIdentityInputs.js')).href),
  ]);

  const inputs = identityInputsFromPanel(panelDoc, path.basename(panelFile));
  // The GUID argument wins: the caller knows which panel it asked to export, and a document that
  // has lost its panelGuid should still export as the thing the caller named.
  const identity = deriveIdentity(guid || inputs.guid, inputs.productName, inputs.vendor,
                                  inputs.manufacturerCode, inputs.version);
  return { identity, productName: inputs.productName };
}

// A copied template's cached class IDs describe the empty template. Let the
// host query the panel-specific factory directly instead.
function fixVst3Manifest(bundleRoot, log) {
  const manifest = path.join(bundleRoot, 'Contents', 'Resources', 'moduleinfo.json');
  if (existsSync(manifest)) {
    rmSync(manifest);
    log('  moduleinfo.json removed (it recorded the template\'s identity, not this panel\'s)');
  }
}

/** Locate a prebuilt template for one format inside a templates directory. */
/**
 * Every `profileId` value anywhere in a panel document (its requiredProfiles, its device session's
 * role mappings, a binding's), once each, in the order met. DeviceProfileService::profileIdsNamedIn
 * collects the same, and the plug-in reads only those profiles and the two below.
 */
export function profileIdsNamedIn(panelDoc) {
  const ids = [];
  const walk = (value) => {
    if (Array.isArray(value)) { value.forEach(walk); return; }
    if (!value || typeof value !== 'object') return;
    for (const [key, item] of Object.entries(value)) {
      if (key === 'profileId' && typeof item === 'string') { if (item && !ids.includes(item)) ids.push(item); }
      else walk(item);
    }
  };
  walk(panelDoc);
  return ids;
}

/** What every player's service may fall back to: its default mapping, and an undescribed device's. */
export const FALLBACK_PROFILE_IDS = ['test-cc-synth', 'generic-cc-dpd'];

/**
 * The device profiles an export carries: the panel's and the fallbacks, copied into `to` from the
 * library (a file is named by its profile's id). The whole library was copied until 2026-11-23: some
 * 400 MB beside every plug-in, all of it read by every instance. Returns the ids it found no file for.
 */
export function copyPanelProfiles(panelDoc, from, to) {
  mkdirSync(to, { recursive: true });   // there even when empty: the plug-in looks here before anywhere else
  const missing = [];
  const named = profileIdsNamedIn(panelDoc);
  for (const id of [...named, ...FALLBACK_PROFILE_IDS.filter((fallback) => !named.includes(fallback))]) {
    const file = path.join(from, `${id}.mo-device.json`);
    if (existsSync(file)) cpSync(file, path.join(to, path.basename(file)));
    else missing.push(id);
  }
  return missing;
}

export function findTemplate(templatesDir, format) {
  if (!existsSync(templatesDir)) return null;
  const current = path.join(templatesDir, 'ConspireTemplate' + format.ext);
  if (existsSync(current)) return current;
  if (format.id === 'standalone') return null;
  const match = readdirSync(templatesDir).find((entry) => entry.toLowerCase().endsWith(format.ext));
  return match ? path.join(templatesDir, match) : null;
}

/**
 * The LV2 helper: JUCE's own, which loads a plug-in binary and has it write its Turtle files. An
 * installation ships the vendored Windows build in tools/bin; a source checkout has it in JUCE/bin
 * on Windows and builds a native one on Linux (any build tree). CONSPIRE_LV2_HELPER names one by hand.
 */
export function findLv2Helper() {
  if (process.env.CONSPIRE_LV2_HELPER && existsSync(process.env.CONSPIRE_LV2_HELPER)) return process.env.CONSPIRE_LV2_HELPER;
  // The vendored helper is a Windows build; off Windows only a native one can load a native binary.
  const name = process.platform === 'win32' ? 'juce_lv2_helper.exe' : 'juce_lv2_helper';
  const candidates = [path.join(REPO, 'tools/bin', name), path.join(REPO, 'JUCE/bin/JUCE-8.0.7', name)];
  const buildRoot = path.join(REPO, 'build');
  if (process.platform !== 'win32' && existsSync(buildRoot)) {
    for (const dir of readdirSync(buildRoot)) candidates.push(path.join(buildRoot, dir, 'juce_lv2_helper'));
  }
  return candidates.find((p) => existsSync(p)) ?? null;
}

/**
 * Write an LV2 bundle's manifest.ttl, dsp.ttl and ui.ttl by running the helper over its binary.
 * The panel is already beside the binary, so the plug-in reports the panel's URI and parameters.
 * The helper initialises JUCE's GUI, so off Windows it needs a display (DISPLAY, or Xvfb).
 */
function writeLv2Manifests(bundle, lv2Helper, log) {
  const binary = readdirSync(bundle).find((name) => /\.(so|dll)$/i.test(name));
  // The shipped helper is an executable. A .cmd or .bat stand-in (the test suite's, on Windows) can
  // only be run through the shell: Node refuses to spawn a batch file directly (EINVAL), and with a
  // shell nothing is quoted for us.
  const batch = /\.(cmd|bat)$/i.test(lv2Helper);
  const quote = (p) => (batch ? `"${p}"` : p);
  try {
    execFileSync(quote(lv2Helper), [quote(path.join(bundle, binary))], { stdio: 'pipe', env: process.env, shell: batch });
  } catch (error) {
    const detail = String(error.stderr ?? error.message).trim().split('\n').filter(Boolean).pop() ?? '';
    for (const stale of readdirSync(bundle).filter((f) => f.toLowerCase().endsWith('.ttl'))) rmSync(path.join(bundle, stale));
    throw new Error(`LV2 manifests could not be written for ${path.basename(bundle)}: ${detail || 'juce_lv2_helper failed'}`);
  }
  const written = readdirSync(bundle).filter((f) => f.toLowerCase().endsWith('.ttl')).sort();
  if (!written.includes('manifest.ttl') || !written.includes('dsp.ttl')) {
    throw new Error(`juce_lv2_helper wrote ${written.join(', ') || 'nothing'} for ${path.basename(bundle)}; manifest.ttl and dsp.ttl are needed.`);
  }
  log(`  lv2: ${written.join(', ')} written from the placed panel`);
}

export async function exportFromTemplate({ panelFile, guid, templatesDir, outDir, formats, log = console.log }) {
  if (!templatesDir) {
    const { compilePanel } = await import('./export-panel-vst3.mjs');
    return compilePanel({ panelFile, guid, outDir, formats, log });
  }
  let panelDoc = JSON.parse(readFileSync(panelFile, 'utf8'));
  // A saved .conspire passed by hand from a source checkout is made into the payload as the app makes
  // it (lib/exportDocument.mjs). An installation has no editor source to do that with, and needs
  // none: the app always hands this script the payload it prepared.
  if (existsSync(path.join(REPO, 'CE/web/src/CE_Application/stores/documentShape.js'))) {
    const { exportFormFor } = await import(pathToFileURL(path.join(HERE, 'lib/exportDocument.mjs')).href);
    panelDoc = await exportFormFor(panelDoc, path.resolve(panelFile));
  }
  // What the bytes are, before anything is written: the one number an export used to give was the
  // bundle's, and on GAIA it was taken to be artwork when there was none (lib/exportSizeReport.mjs).
  {
    const { exportSizeReport, formatExportSizeReport } = await import(pathToFileURL(path.join(HERE, 'lib/exportSizeReport.mjs')).href);
    for (const line of formatExportSizeReport(exportSizeReport(panelDoc))) log(line);
  }
  const explicitFormats = formats !== undefined;
  // Automatic exports use only the new templates. Keep the legacy LV2
  // utility available to explicit API callers pending the format decision.
  if (!explicitFormats && panelDoc.exportSettings?.exportLv2)
    log('LV2 is pending a format decision and is excluded from this build.');
  formats ??= TEMPLATE_FORMATS.filter(f => f.id !== 'lv2'
    && (f.id !== 'clap' || panelDoc.exportSettings?.exportClap !== false));
  validateTemplateScripting(panelDoc);
  if (panelDoc.controls?.length && !Array.isArray(panelDoc.exportParameters)) {
    throw new Error('This panel has not been prepared for plugin export. Open it in CONspire and use Build → Export Plugin to prepare its automation parameters and embedded assets.');
  }
  const scripts = [...(panelDoc.scripts ?? []), ...(panelDoc.controls ?? []).flatMap((control) => control?._children?.Scripts?.scripts ?? [])];
  if (scripts.some((script) => script.enabled !== false && script.language === 'typescript' && script.source?.trim() && !script.compiledJs?.trim())) {
    throw new Error('TypeScript needs compiled JavaScript before template export. Open this panel in CONspire and use Build → Export Plugin.');
  }
  const { identity, productName } = await identityFor(panelDoc, guid, panelFile);

  // The plugin file name is the product name, sanitized the way a file name has to be. The IDENTITY
  // does not come from it -- that is derived from the GUID inside the document -- so renaming an
  // exported plugin cannot change what a host thinks it is.
  const safeName = exportFileName(productName);
  if (formats.some(f => f.id !== 'lv2')) identity.clapId = panelId(identity.guid);
  panelDoc.panelGuid = identity.guid;

  log(`Template export: ${safeName}`);
  log(`  identity: pluginCode=${identity.pluginCode} auSubtype=${identity.auSubtype}`);
  log(`  clapId:   ${identity.clapId}`);

  // Refuse an incomplete format set before replacing any previous export. A format the panel's
  // settings ask for, with no template installed for it (an install from before CLAP templates
  // shipped), is skipped and said; one the caller asked for by name is not.
  let missingFormats = formats.filter(format => explicitFormats
    ? !findTemplate(templatesDir, format)
    : !existsSync(path.join(templatesDir, 'ConspireTemplate' + format.ext)));
  if (missingFormats.length && !explicitFormats && missingFormats.length < formats.length) {
    log(`Warning: ${missingFormats.map((format) => format.id.toUpperCase()).join(' and ')} skipped: no player template for it is installed in ${templatesDir}.`);
    formats = formats.filter((format) => !missingFormats.includes(format));
    missingFormats = [];
  }
  if (missingFormats.length) {
    throw new Error(`Missing player templates for ${missingFormats.map((format) => format.id).join(', ')} in ${templatesDir}. Install those templates or disable those export formats.`);
  }
  // An LV2 bundle's Turtle files are written by juce_lv2_helper over the copied binary. Without the
  // helper the bundle would be a binary with no manifest, which a host does not see, so the format
  // is refused by name and skipped when it was only implied.
  const lv2Helper = formats.some(f => f.id === 'lv2') && findLv2Helper();
  if (!lv2Helper && formats.some((format) => format.id === 'lv2')) {
    const message = 'juce_lv2_helper was not found (it writes the bundle\'s manifest, dsp and ui Turtle files)';
    if (explicitFormats) throw new Error(`LV2 cannot be exported: ${message}.`);
    log(`Warning: LV2 skipped: ${message}.`);
    formats = formats.filter((format) => format.id !== 'lv2');
  }
  mkdirSync(outDir, { recursive: true });
  const written = [];
  const paths = {};
  const profiles = path.join(REPO, 'CE/profiles/test');
  const roleProfiles = JSON.stringify(playerProfiles(panelDoc, profiles));
  for (const format of formats) {
    const template = findTemplate(templatesDir, format);
    if (!template) {
      log(`  ${format.id}: no template in ${templatesDir} — skipped`);
      continue;
    }

    // What the export is: the bundle itself, or for CLAP the folder that holds the plugin.
    const output = path.join(outDir, safeName + (format.id === 'standalone' ? ' Standalone' : format.folder ? '' : format.ext));
    assertExportChild(outDir, output);
    if (existsSync(output) && !statSync(output).isDirectory())
      throw new Error('A file already occupies the export folder: ' + output);
    const staging = mkdtempSync(path.join(outDir, '.conspire-export-'));
    try {
      const root = path.join(staging, path.basename(output));
      const dest = format.folder ? path.join(root, safeName + format.ext) : root;
      mkdirSync(path.dirname(dest), { recursive: true });
      cpSync(template, dest, { recursive: format.bundle });

      // A VST3 loader derives the module's name from its enclosing bundle's: Contents/<arch>-win/<Name>.vst3
      // on Windows, Contents/<arch>-linux/<Name>.so on Linux. Renaming only the outer directory makes an
      // otherwise valid template unloadable. Keyed on the architecture folders, not on the platform this
      // runs on, so a Linux template exported anywhere loads too.
      if (format.id === 'vst3') {
        const contents = path.join(dest, 'Contents');
        const moduleExt = { '-win': '.vst3', '-linux': '.so' };
        for (const architecture of readdirSync(contents)) {
          const suffix = Object.keys(moduleExt).find((s) => architecture.endsWith(s));
          if (!suffix) continue;
          const binDir = path.join(contents, architecture);
          const binaries = readdirSync(binDir).filter((name) => name.toLowerCase().endsWith(moduleExt[suffix]));
          if (binaries.length !== 1) throw new Error(`Expected one VST3 binary in ${binDir}. Reinstall the player template.`);
          const target = path.join(binDir, safeName + moduleExt[suffix]);
          if (path.join(binDir, binaries[0]) !== target) renameSync(path.join(binDir, binaries[0]), target);
        }
      }

      // An LV2's binary is named for the bundle too (libName.so, Name.dll); the manifests the helper
      // writes name it, so it is renamed before they are. The template's own manifests go: they
      // describe the template, and a stale one beside a fresh one is two plug-ins in one bundle.
      if (format.id === 'lv2') {
        for (const stale of readdirSync(dest).filter((f) => f.toLowerCase().endsWith('.ttl'))) rmSync(path.join(dest, stale));
        const binaries = readdirSync(dest).filter((name) => /\.(so|dll)$/i.test(name));
        if (binaries.length !== 1) throw new Error(`Expected one LV2 binary in ${dest}. Reinstall the player template.`);
        const extension = path.extname(binaries[0]).toLowerCase();
        const target = path.join(dest, extension === '.so' ? `lib${safeName}.so` : `${safeName}${extension}`);
        if (path.join(dest, binaries[0]) !== target) renameSync(path.join(dest, binaries[0]), target);
      }

      const panelDir = format.panelDir(dest);
      mkdirSync(panelDir, { recursive: true });

      // Exactly one .conspire where the plugin looks, always. A template shipped with a sample panel
      // inside it, or an earlier export copied over, would leave two — and the loader refuses two
      // rather than guessing, so the plugin would silently fall back to its built-in identity.
      for (const stale of readdirSync(panelDir).filter((f) => f.toLowerCase().endsWith('.conspire'))) {
        rmSync(path.join(panelDir, stale));
      }
      // Compact: the plug-in parses it in full at load and nobody reads it. GAIA's indented panel was
      // 94 MB where the compact one is 28 MB, and the load parses it three times.
      writeFileSync(path.join(panelDir, 'panel.conspire'), JSON.stringify(panelDoc));

      if (format.id !== 'lv2') {
        writeFileSync(path.join(panelDir, 'identity.json'), JSON.stringify(identity));
        writeFileSync(path.join(panelDir, 'profiles.json'), roleProfiles);
      } else if (existsSync(profiles)) {
        copyPanelProfiles(panelDoc, profiles, path.join(root, 'CE/profiles/test'));
      }

      if (format.id === 'vst3') fixVst3Manifest(dest, log);
      if (format.id === 'lv2') writeLv2Manifests(dest, lv2Helper, log);

      const size = format.bundle || format.folder ? dirSize(root) : statSync(root).size;
      // Finish copying and validating before touching an existing export. Keep a
      // backup until the completed bundle has taken its place.
      assertExportChild(outDir, output);
    if (existsSync(output) && !statSync(output).isDirectory())
      throw new Error('A file already occupies the export folder: ' + output);
      const backup = path.join(staging, 'previous');
      if (existsSync(output)) renameSync(output, backup);
      try { renameSync(root, output); } catch (error) {
        if (existsSync(backup)) {
          try { renameSync(backup, output); } catch (restoreError) {
            // Never remove the only remaining copy if restoration itself failed.
            throw new Error(`Export failed; previous export retained at ${backup}: ${restoreError.message}`, { cause: error });
          }
        }
        throw error;
      }
      assertExportChild(staging, backup);
      rmSync(backup, { recursive: true, force: true });
      log(`  ${format.id}: ${path.relative(REPO, output)} (${(size / 1048576).toFixed(1)} MB)`);
      if (format.id === 'clap') log(`  ${format.id}: install the whole "${safeName}" folder into your CLAP folder; the plugin needs the panel beside it.`);
      if (format.id === 'lv2') log(`  ${format.id}: install the whole "${safeName}.lv2" folder into your LV2 path; the plugin needs the panel beside it.`);
      paths[format.id] = path.resolve(format.folder ? path.join(output, safeName + format.ext) : output);
      written.push(output);
    } finally {
      // A failed rollback leaves its backup for recovery.
      if (!existsSync(path.join(staging, 'previous'))) {
        assertExportChild(outDir, staging);
        rmSync(staging, { recursive: true, force: true });
      }
    }
  }

  if (written.length === 0) {
    throw new Error(`No templates found in ${templatesDir}. Build one with:\n`
      + '  cmake -S CE/plugin-probe -B build/template -G Ninja -DCONSPIRE_TEMPLATE_PLAYER=ON');
  }
  return { written, paths, outDir: path.resolve(outDir), identity, productName: safeName };
}

function dirSize(dir) {
  let total = 0;
  for (const entry of readdirSync(dir, { withFileTypes: true })) {
    const full = path.join(dir, entry.name);
    total += entry.isDirectory() ? dirSize(full) : statSync(full).size;
  }
  return total;
}

async function main() {
  const args = process.argv.slice(2);
  const flag = (name, fallback) => {
    const i = args.indexOf(`--${name}`);
    return i >= 0 && args[i + 1] ? args[i + 1] : fallback;
  };
  const positional = args.filter((a, i) => !a.startsWith('--') && !args[i - 1]?.startsWith('--'));
  const [panelFile, guid] = positional;

  if (!panelFile || !guid) {
    console.log('Usage: node tools/scripts/export-panel-template.mjs <panel.conspire> <guid> [--templates <dir>] [--out <dir>]');
    process.exitCode = 1;
    return;
  }

  const result = await exportFromTemplate({
    panelFile: path.resolve(panelFile),
    guid,
    templatesDir: flag('templates') ? path.resolve(flag('templates')) : undefined,
    outDir: path.resolve(flag('out', path.join(REPO, 'export-out'))),
  });
  if (result.paths) console.log('EXPORT-RESULT ' + JSON.stringify({ ok: true, outDir: result.outDir, ...result.paths }));
}

if (import.meta.url === pathToFileURL(process.argv[1] ?? '').href) await main();
