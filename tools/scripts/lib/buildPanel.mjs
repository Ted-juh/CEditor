// Build the embedded player targets in their own tree. A failed build or copy
// must leave the previously published set of formats together.
import { cpSync, existsSync, mkdirSync, mkdtempSync, readdirSync, renameSync, rmdirSync, unlinkSync, rmSync, statSync, writeFileSync } from 'node:fs';
import path from 'node:path';
import { assertExportChild, runCmake, validateBuildIdentity } from './exportSecurity.mjs';

import { panelId, playerDocument } from './playerData.mjs';
export { panelId };

// Publish a populated directory atomically. A stale contender can only
// unlink the exact owner it saw, never a subsequent exporter's marker.
function acquireBuildLock(build) {
  const lock = path.join(build, '.exporting');
  const candidate = mkdtempSync(path.join(build, '.owner-'));
  const marker = process.pid + '-' + path.basename(candidate);
  try {
    writeFileSync(path.join(candidate, marker), '');
    for (;;) {
      try {
        renameSync(candidate, lock);
        return () => {
          unlinkSync(path.join(lock, marker));
          try { rmdirSync(lock); } catch (e) {
            if (!['ENOENT', 'ENOTEMPTY', 'EEXIST'].includes(e.code)) throw e;
          }
        };
      } catch (err) {
        if (!['EEXIST', 'ENOTEMPTY', 'EPERM', 'EACCES'].includes(err.code) || !existsSync(lock)) throw err;
        try {
          const owners = readdirSync(lock);
          if (owners.length) {
            const match = /^(\d+)-\.owner-/.exec(owners[0]);
            if (owners.length !== 1 || !match) throw err;
            try { process.kill(Number(match[1]), 0); } catch (e) {
              if (e.code !== 'ESRCH') throw e;
              unlinkSync(path.join(lock, owners[0]));
              continue;
            }
            throw new Error('Panel export already running (PID ' + match[1] + ')');
          }
          rmdirSync(lock); // Empty lock from an older exporter on Windows.
        } catch (e) {
          if (e.code !== 'ENOENT') throw e;
        }
      }
    }
  } finally {
    rmSync(candidate, { recursive: true, force: true });
  }
}

export async function buildPanel({ repo, outDir, panelDoc, identity, formats, env, generator,
  embedPython, compileNative, prepareVst3, log = console.log }) {
  const { productName: name, mfrCode: manufacturerCode, version, vendor } = identity;
  validateBuildIdentity({ productName: name, manufacturerCode, version, vendor });
  const id = panelId(identity.guid);
  const build = path.resolve(process.env.CONSPIRE_PLAYER_BUILD_DIR || path.join(repo, 'build', 'panel-player'));
  const targets = new Map([
    ['vst3', ['PanelProbe_vst3', name + '.vst3']],
    ['lv2', ['PanelLV2', name + '.lv2']],
    ['clap', ['PanelProbe_clap', name + '.clap']],
    ['standalone', ['PanelPlayer', name + (process.platform === 'win32' ? '.exe' : '')]],
  ]);
  if (process.platform === 'darwin') targets.set('au', ['PanelAU', name + '.component']);
  const selected = [...new Set(formats.map(f => typeof f === 'string' ? f : f.id))];
  if (!selected.length) throw new Error('Select at least one player format.');
  for (const format of selected)
    if (!targets.has(format)) throw new Error('Unsupported player format: ' + format);
  mkdirSync(outDir, { recursive: true });
  mkdirSync(build, { recursive: true });
  const release = acquireBuildLock(build);
  let stage;
  const backups = [];
  const placed = [];
  let keepStage = false;
  try {
    stage = mkdtempSync(path.join(outDir, '.conspire-export-'));
    const payload = assertExportChild(build, path.join(build, 'CompiledPanel.conspire'));
    writeFileSync(payload, JSON.stringify(playerDocument(panelDoc)));
    const args = ['-S', path.join(repo, 'CE/plugin-probe'), '-B', build, ...generator,
      '-DCMAKE_BUILD_TYPE=Release', '-DPANEL_REQUIRE_ENGINES=ON',
      '-DCE_VST_PANEL_PATH=' + payload, '-DPANEL_NAME=' + name, '-DPANEL_ID=' + id,
      '-DPANEL_VENDOR=' + vendor, '-DPANEL_VERSION=' + version,
      ...(selected.includes('au') ? ['-DPANEL_AU_SUBTYPE=' + identity.auSubtype, '-DPANEL_AU_MANUFACTURER=' + manufacturerCode] : []),
      '-DCONSPIRE_PYTHON=' + (embedPython ? 'ON' : 'OFF'),
      '-DCONSPIRE_NATIVE_HANDLERS=' + (compileNative ? 'ON' : 'OFF')];
    runCmake(args, { env });
    runCmake(['--build', build, '--config', 'Release', '--target', ...selected.map(f => targets.get(f)[0])], { env });

    const products = path.join(stage, 'products');
    mkdirSync(products);
    const files = [];
    for (const format of selected) {
      const [, filename] = targets.get(format);
      // On Windows the CLAP and the VST3 land in plugins/CLAP and plugins/VST3; elsewhere in plugins/.
      const src = [path.join(build, 'plugins', filename),
                   path.join(build, 'plugins', format.toUpperCase(), filename)].find(p => existsSync(p))
        ?? path.join(build, 'plugins', filename);
      const temp = path.join(products, filename);
      const dest = assertExportChild(outDir, path.join(outDir, filename));
      const bundle = format === 'vst3' || format === 'lv2' || format === 'au';
      if (existsSync(dest) && statSync(dest).isDirectory() !== bundle)
        throw new Error('A different file or folder already occupies ' + dest);
      cpSync(src, temp, { recursive: bundle });
      if (format === 'vst3') await prepareVst3(temp, stage);
      // A bundle carries its third-party notices inside; a one-file plug-in has them beside it
      // (CE/cmake/ThirdPartyNotices.cmake), and so they go beside it in the export too.
      const notices = bundle ? null : path.join(path.dirname(src), 'THIRD-PARTY-NOTICES.txt');
      if (notices && !existsSync(notices)) throw new Error('The build left no THIRD-PARTY-NOTICES.txt beside ' + src);
      files.push({ format, temp, dest, notices });
    }
    try {
      for (const { temp, dest } of files) {
        assertExportChild(outDir, dest);
        if (existsSync(dest)) {
          const backup = path.join(stage, 'previous-' + backups.length);
          renameSync(dest, backup);
          backups.push({ backup, dest });
        }
        renameSync(temp, dest);
        placed.push(dest);
      }
    } catch (error) {
      try {
        for (const file of placed.reverse()) renameSync(file, path.join(products, path.basename(file)));
        for (const { backup, dest } of backups.reverse()) renameSync(backup, dest);
      } catch (restore) {
        keepStage = true;
        throw new Error('Cannot restore previous exports. Recovery files at ' + stage + ': ' + restore.message, { cause: error });
      }
      throw error;
    }
    for (const { notices } of files)
      if (notices) cpSync(notices, path.join(outDir, 'THIRD-PARTY-NOTICES.txt'));
    for (const file of placed) log('EXPORTED: ' + file);
    const paths = Object.fromEntries(files.map(({ format, dest }) => [format, dest]));
    return { written: placed, paths, outDir: path.resolve(outDir), identity: { ...identity, clapId: id }, productName: name };
  } finally {
    release();
    if (stage && !keepStage) rmSync(assertExportChild(outDir, stage), { recursive: true, force: true });
  }
}
