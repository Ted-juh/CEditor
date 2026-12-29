// Preview by default. Close all old programs and run before installing their replacements.
// For each user data folder, run mo-convert-copies.mjs SOURCE NEW_FOLDER first.
// To apply, append --remove --copies NEW_FOLDER (repeat --copies for multiple sources).
// Confirm once at the terminal. Keep the new JSON-lines log with the copies.
// Paths refer to the last CEditor tree at 60d5fdf.
// node tools/scripts/mo-old-traces.mjs [--json] [--root DIR ...]
import { excludedDirectories, digest, receipt, rename } from './mo-convert-copies.mjs';
import { openSync, closeSync, writeFileSync, fsyncSync, unlinkSync, rmdirSync, realpathSync, lstatSync, readdirSync, readFileSync } from 'node:fs';
import { execFileSync } from 'node:child_process';
import { homedir, tmpdir } from 'node:os';
import { basename, join, dirname, resolve, relative, sep, isAbsolute } from 'node:path';
import { pathToFileURL } from 'node:url';
import { createInterface } from 'node:readline/promises';
import { parseArgs } from 'node:util';
import { deriveIdentity } from '../../CE/web/src/CE_Application/utils/exportIdentity.js';

// tools/installer/{CEditor.iss,hostage-windows.json}. A product built by
// HoSTage has its own ID. Never identify it by the name of its executable.
const editor = 'A596A8F4-643D-48E0-9E17-E0A9EADAF3CB';
const host = '65AA2836-54F6-4465-A9E1-C2DB912EED34';
const idOf = manifest => String(manifest?.product?.appId ?? '').trim().toUpperCase();

// Read both registry views. Never evaluate a registry command as shell text.
function windowsEntries() {
  const script = String.raw`
    $ErrorActionPreference = 'Stop'
    [Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
    $rows = foreach ($hive in 'HKLM:', 'HKCU:') {
      foreach ($base in 'Software','Software\WOW6432Node') {
        foreach ($id in '${editor}', '${host}', '6CD338E9-0864-4072-894C-B4AC9BEAE5DF', 'A2A27CEB-3650-443D-AED0-446E9B4F4792') {
          $key = "$hive\$base\Microsoft\Windows\CurrentVersion\Uninstall\{$id}_is1"
          if (Test-Path -LiteralPath $key) {
            $item = Get-ItemProperty -LiteralPath $key
            @{ key=$key; id=$id; location=$item.InstallLocation; version=$item.DisplayVersion; command=$item.UninstallString }
          }
        }
      }
      $classes = "$hive\Software\Classes"
      foreach ($ext in '.cepanel','.cepanelpkg','.ceanim','.ceditor-device.json','.ceditor-component.json','.ceditor-controlset.json') {
        $key = "$classes\$ext"
        if (Test-Path -LiteralPath $key) {
          $prog = (Get-Item -LiteralPath $key).GetValue('')
          if ($prog -and (Test-Path -LiteralPath "$classes\$prog\shell\open\command")) {
            $cmd = (Get-Item -LiteralPath "$classes\$prog\shell\open\command").GetValue('')
            if ($cmd -match '\\CEditor\.exe(" |"| |$)') { @{ key=$key; association=$prog } }
          }
        }
      }
    }
    ConvertTo-Json -InputObject @($rows) -Compress
  `;
  return JSON.parse(execFileSync(join(process.env.SystemRoot, 'System32/WindowsPowerShell/v1.0/powershell.exe'), ['-NoProfile', '-NonInteractive', '-Command', script],
    { encoding: 'utf8', windowsHide: true }));
}

// Query capabilities only. Never open a MIDI device or change a driver.
function windowsMidi() {
  const script = String.raw`
    $ErrorActionPreference = 'Stop'
    [Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
    $rows = @()
    try {
      Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class MidiNames {
    [DllImport("winmm.dll", ExactSpelling=true)] public static extern uint midiInGetNumDevs();
    [DllImport("winmm.dll", ExactSpelling=true)] public static extern uint midiOutGetNumDevs();
    [DllImport("winmm.dll", ExactSpelling=true)] public static extern uint midiInGetDevCapsW(UIntPtr id, [Out] byte[] caps, uint size);
    [DllImport("winmm.dll", ExactSpelling=true)] public static extern uint midiOutGetDevCapsW(UIntPtr id, [Out] byte[] caps, uint size);
}
'@
      foreach ($direction in 'input','output') {
        $inputPort = $direction -eq 'input'
        $count = if ($inputPort) { [MidiNames]::midiInGetNumDevs() } else { [MidiNames]::midiOutGetNumDevs() }
        # MIDIINCAPSW and MIDIOUTCAPSW both put WCHAR szPname[32] at byte 8.
        $size = if ($inputPort) { 76 } else { 84 }
        $caps = [byte[]]::new($size)
        for ($i = 0; $i -lt $count; ++$i) {
          $id = [UIntPtr]::new([uint32]$i)
          $rc = if ($inputPort) { [MidiNames]::midiInGetDevCapsW($id,$caps,$size) }
                else { [MidiNames]::midiOutGetDevCapsW($id,$caps,$size) }
          if ($rc) { $rows += @{ warning="WinMM $direction $i returned $rc" }; continue }
          $name = [Text.Encoding]::Unicode.GetString($caps,8,64).TrimEnd([char]0)
          if ($name -match 'CEditor') { $rows += @{ source="WinMM $direction $i"; name=$name } }
        }
      }
    } catch { $rows += @{ warning="WinMM: $_" } }
    foreach ($base in 'Software','Software\WOW6432Node') {
      foreach ($path in "HKLM:\$base\Microsoft\Windows NT\CurrentVersion\Drivers32",
                         "HKCU:\$base\Tobias Erichsen\loopMIDI",
                         "HKLM:\$base\Tobias Erichsen\virtualMIDI") {
        try {
          if (!(Test-Path -LiteralPath $path)) { continue }
          $keys = @(Get-Item -LiteralPath $path)
          if ($path -notlike '*Drivers32') { $keys += @(Get-ChildItem -LiteralPath $path -Recurse) }
          foreach ($key in $keys) {
            foreach ($value in $key.GetValueNames()) {
              if ($path -like '*Drivers32' -and $value -notmatch '^midi[0-9]*$') { continue }
              foreach ($name in @($key.GetValue($value))) {
                if ($name -is [string] -and "$value $name" -match 'CEditor') {
                  $rows += @{ source="$($key.Name) [$value]"; name="$value $name" }
                }
              }
            }
          }
        } catch { $rows += @{ warning="$path - $_" } }
      }
    }
    ConvertTo-Json -InputObject $rows -Compress
  `;
  return JSON.parse(execFileSync(join(process.env.SystemRoot, 'System32/WindowsPowerShell/v1.0/powershell.exe'),
    ['-NoProfile', '-NonInteractive', '-Command', script], { encoding: 'utf8', windowsHide: true, timeout: 15000 }));
}

// Tests supply the entire environment, including registry results and system root.
export function inventory({ platform, home, temp, env, system = '/', roots = [], registry = windowsEntries, midi = windowsMidi }) {
  const windows = platform === 'win32';
  if (!windows && platform !== 'linux') throw new Error('Use Windows or Linux');
  const actions = new Map();
  const protectedRoots = [];
  const items = new Map();
  const warnings = new Set();
  function inspect(path, read) {
    try { return read(path); } catch (error) {
      if (!['ENOENT', 'ENOTDIR'].includes(error.code)) warnings.add(path + ': ' + (error.code || 'invalid data'));
    }
  }
  // Ignore links at every level, including a linked parent of a known path.
  const checked = new Map();
  function stat(path) {
    if (!checked.has(path)) {
      const parent = dirname(path);
      const info = parent === path || stat(parent)?.isDirectory() ? inspect(path, lstatSync) : undefined;
      checked.set(path, info?.isSymbolicLink() ? undefined : info);
    }
    return checked.get(path);
  }
  const children = path => stat(path)?.isDirectory() ? inspect(path, readdirSync) ?? [] : [];
  function read(path, json = false) {
    const file = stat(path);
    if (!file?.isFile()) return;
    if (file.size > 32 * 1024 * 1024) { warnings.add('Skipped large metadata file ' + path); return; }
    return inspect(path, p => {
      const text = readFileSync(p, 'utf8').replace(/^\uFEFF/, '');
      return json ? JSON.parse(text) : text;
    });
  }
  function size(path) {
    const file = stat(path);
    if (file?.isDirectory()) return children(path).reduce((n, name) => n + size(join(path, name)), 0);
    return file?.isFile() ? file.size : 0;
  }
  function add(path, what, evidence) {
    if (stat(path) && !items.has(path)) items.set(path, { path, what, evidence, bytes: size(path) });
  }

  // ValueTreeBridgeHandlers.cpp:72, HostageManifest.h:96–122 and WebViewHost.cpp:15–25.
  const config = windows ? env.APPDATA || join(home, 'AppData/Roaming') : env.XDG_CONFIG_HOME || join(home, '.config');
  const local = env.LOCALAPPDATA || join(home, 'AppData/Local');
  const data = join(config, 'CEditor');
  add(data, 'CEditor data', 'Old settings and exports folder');
  add(join(config, 'CEditorInstrumentHost'), 'HoSTage data', 'Old host and products folder');
  add(join(data, 'toolchains'), 'CEditor toolchains', 'Removed with CEditor data without copying');
  function schedule(source, action, extra = {}) {
    if (stat(source)?.isDirectory() && items.has(source))
      actions.set(source, { source, action, ...extra });
  }
  schedule(data, 'remove copied files');
  schedule(join(config, 'CEditorInstrumentHost'), 'remove copied files');
  if (windows) {
    add(join(data, 'WebView2'), 'Browser data', 'Removed with CEditor data without copying');
    for (const name of ['CEditor_WebView2', 'CEditorPlayer_WebView2', 'CEHost_WebView2']) {
      add(join(temp, name), 'Browser data', name);
      schedule(join(temp, name), 'remove browser cache', { noCopy: true });
    }
  }

  function install(dir) {
    if (stat(join(dir, 'CEditor.exe'))?.isFile() || stat(join(dir, 'CEditor'))?.isFile()) {
      add(dir, 'Possible CEditor installation', 'Check executable and uninstall record');
      add(join(dir, 'tools/toolchains'), 'Bundled toolchains', 'Included in installation');
    }
    const manifest = read(join(dir, 'hostage.json'), true);
    if (idOf(manifest) === host || oldProduct(manifest, dir)) {
      add(dir, 'Old HoSTage installation or product', idOf(manifest));
      if (manifest.portable) add(join(dir, 'Data'), 'Portable data', 'Included in HoSTage installation');
    }
  }
  // build-host-product.mjs:287–300. The product ID belongs to the user.
  // A player also needs evidence of the old pair of bundled helpers.
  function oldProduct(manifest, dir) {
    return manifest?.role === 'player' && /^[A-F0-9]{8}(-[A-F0-9]{4}){3}-[A-F0-9]{12}$/.test(idOf(manifest)) &&
      ['Scanner', 'Worker'].every(part => stat(join(dir, 'CEditorPlugin' + part + '.exe'))?.isFile());
  }
  const plugins = [];
  if (windows) {
    const programs = env.ProgramFiles || join(home, 'AppData/Local/Programs');
    for (const base of [programs, env['ProgramFiles(x86)'], join(local, 'Programs')].filter(Boolean)) {
      for (const name of ['CEditor', 'HoSTage']) install(join(base, name));
    }
    const rows = inspect('Windows registry', registry) ?? [];
    // A custom replacement install can live inside a legacy folder, or contain it.
    for (const row of rows) {
      if (row.location && row.id && ![editor, host].includes(row.id))
        protectedRoots.push(resolve(row.location));
    }
    const replacement = [env.ProgramFiles, env['ProgramFiles(x86)'], join(local, 'Programs')].filter(Boolean)
      .some(dir => stat(join(dir, 'Modus Operandi', 'HoSTage')) || stat(join(dir, 'CONspire')))
      || rows.some(row => ['6CD338E9-0864-4072-894C-B4AC9BEAE5DF', 'A2A27CEB-3650-443D-AED0-446E9B4F4792'].includes(row.id));
    for (const row of rows) {
      if (row.association) {
        items.set(row.key, { path: row.key, what: 'CEditor file association', evidence: row.association, bytes: null });
      } else if ([editor, host].includes(row.id)) {
        items.set(row.key, { path: row.key, what: 'Uninstall entry', evidence: [row.id, row.version, row.location].filter(Boolean).join(' '), bytes: null });
        if (!row.location) continue;
        const source = resolve(row.location);
        install(source);
        const name = row.id === host ? 'HoSTage' : 'CEditor';
        const expected = [env.ProgramFiles, env['ProgramFiles(x86)']].filter(Boolean)
          .some(root => relative(join(root, name), source) === '');
        const command = /^"([^"]+)"$|^([^"]+)$/.exec(row.command ?? '');
        const exe = command?.[1] ?? command?.[2];
        const key = 'Microsoft\\Windows\\CurrentVersion\\Uninstall\\{' + row.id + '}_is1';
        const trusted = ['HKLM:\\Software\\', 'HKLM:\\Software\\WOW6432Node\\'].some(prefix => row.key === prefix + key);
        if (!replacement && expected && trusted && exe && isAbsolute(exe) && !relative(source, dirname(exe))
            && /^unins\d{3}\.exe$/i.test(basename(exe)) && stat(exe)?.isFile()
            && stat(exe.slice(0, -4) + '.dat')?.isFile()
            && (row.id === host ? idOf(read(join(source, 'hostage.json'), true)) === host : stat(join(source, 'CEditor.exe'))?.isFile()))
          schedule(source, 'run Inno uninstaller', { exe, noCopy: true });
      }
    }
    const menus = [config, env.ProgramData].filter(Boolean).map(base => join(base, 'Microsoft/Windows/Start Menu/Programs'));
    for (const dir of [...menus, join(home, 'Desktop'), env.PUBLIC && join(env.PUBLIC, 'Desktop')].filter(Boolean)) {
      for (const name of ['CEditor', 'HoSTage']) {
        for (const base of [dir, join(dir, name)]) {
          const link = join(base, name + '.lnk');
          // Shell links can contain ANSI and UTF-16 paths. Skip the new
          // creator's shared desktop name when its vendor path is present.
          if (stat(link)?.isFile() && !/Modus Operandi[\\/]HoSTage/i.test(read(link)?.replaceAll('\0', '') || ''))
            add(link, 'Possible shortcut', 'Check target before deciding');
        }
      }
    }
    for (const dir of [env.CommonProgramFiles || join(programs, 'Common Files'), join(local, 'Programs/Common')])
      for (const format of ['VST3', 'CLAP', 'LV2']) plugins.push(join(dir, format));
    add(join(local, 'CEditor/toolchains'), 'Possible toolchains', 'Legacy local app data path');
  } else {
    // tools/scripts/package-hostage-linux.sh:12–51. Package name and version
    // can be identical for both releases, so require the old manifest.
    const app = join(system, 'usr/lib/hostage');
    if (idOf(read(join(app, 'hostage.json'), true)) === host) {
      install(app);
      const version = read(join(system, 'var/lib/dpkg/status'))?.split(/\n\n/).find(block =>
        /^Package: hostage$/m.test(block) && /^Status: install ok installed$/m.test(block))?.match(/^Version: (.+)$/m)?.[1];
      if (version) schedule(app, 'uninstall Debian package', { version, noCopy: true });
      for (const name of ['usr/bin/hostage', 'usr/share/applications/hostage.desktop', 'usr/share/icons/hicolor/scalable/apps/hostage.svg'])
        add(join(system, name), 'HoSTage package file', 'Old package ' + (version || '(version unknown)'));
    }
    for (const base of [env.XDG_DATA_HOME || join(home, '.local/share'), join(system, 'usr/share'), join(system, 'usr/local/share')]) {
      for (const sub of ['applications', 'mime/packages']) {
        const dir = join(base, sub);
        for (const name of children(dir).filter(n => /\.(desktop|xml)$/i.test(n))) {
          const file = join(dir, name);
          if (/^Exec=.*\bCEditor\b|application\/x-ceditor\b/im.test(read(file) || ''))
            add(file, 'CEditor launcher or MIME entry', 'References CEditor');
        }
      }
      for (const theme of children(join(base, 'icons/hicolor')))
        add(join(base, 'icons/hicolor', theme, 'apps/ceditor.svg'), 'Possible icon', 'Check launcher');
    }
    for (const format of ['vst3', 'clap', 'lv2']) {
      plugins.push(join(home, '.' + format));
      for (const base of ['usr/lib', 'usr/local/lib', 'usr/lib64', 'usr/local/lib64', 'usr/lib/x86_64-linux-gnu'])
        plugins.push(join(system, base, format));
    }
  }

  // export-panel-template.mjs:32–68,342 and panelIdentityInputs.js.
  // An export is always for its owner to assess. Never load a plug-in.
  function plugin(file) {
    const vst = /\.vst3$/i.test(file);
    const clap = /\.clap$/i.test(file);
    const dir = vst ? join(file, 'Contents/Resources') : clap ? dirname(file) : file;
    const manifest = read(join(dir, 'hostage.json'), true);
    if (idOf(manifest) === host || (vst && oldProduct(manifest, join(file, 'Contents/x86_64-win')))) {
      add(file, 'HoSTage plug-in (owner review only)', idOf(manifest));
      return;
    }
    const entries = children(dir);
    if (entries.some(n => /\.conspire$/i.test(n))) return;
    const panels = entries.filter(n => /\.cepanel$/i.test(n));
    if (panels.length !== 1) {
      if (panels.length) warnings.add('Ambiguous panels in ' + dir);
      return;
    }
    const panel = read(join(dir, panels[0]), true);
    const name = String(panel?.exportSettings?.pluginName || panel?.name || '').trim();
    if (typeof panel?.panelGuid !== 'string' || !panel.panelGuid.trim() || !name) return;
    const vendor = String(panel.exportSettings?.vendor || '').trim() || 'Tedjuh';
    const identity = deriveIdentity(panel.panelGuid.trim(), name, vendor);
    if (clap && children(dir).filter(n => /\.clap$/i.test(n)).length !== 1) {
      warnings.add('Ambiguous CLAP sidecar in ' + dir);
      return;
    }
    const module = vst && read(join(dir, 'moduleinfo.json'), true);
    if (Array.isArray(module?.Classes) && !module.Classes.some(entry => entry?.Name === name)) {
      warnings.add('Panel and VST3 identity disagree in ' + file);
      return;
    }
    if (!vst && !clap) {
      const ttl = read(join(dir, 'manifest.ttl'));
      if (ttl && !ttl.includes('<urn:ceditor:' + identity.clapId + '>')) {
        warnings.add('Panel and LV2 identity disagree in ' + file);
        return;
      }
    }
    add(file, 'Possible CEditor export (owner review only)', name + ' / ' + panel.panelGuid + ' / ' +
      (vst ? identity.pluginCode : identity.clapId));
  }
  function walk(dir, explicit) {
    if (stat(dir)?.isFile() && /.+\.clap$/i.test(basename(dir))) return plugin(dir);
    if (stat(dir)?.isDirectory() && /.+\.(vst3|lv2)$/i.test(basename(dir))) return plugin(dir);
    if (!stat(dir)?.isDirectory()) return;
    if (explicit) {
      const manifest = read(join(dir, 'hostage.json'), true);
      if (manifest && idOf(manifest) !== host && !oldProduct(manifest, dir)) return;
      install(dir);
      for (const tool of ['llvm-mingw', 'python-embed', 'ninja', 'jdk', 'dotnet'])
        if (stat(join(dir, tool))?.isDirectory()) add(join(dir, tool), 'Possible toolchain', 'Custom root, ownership uncertain');
    }
    for (const name of children(dir)) {
      if (/^(CONspire|Modus Operandi)$/i.test(name)) continue;
      const path = join(dir, name);
      if (stat(path)?.isDirectory() || /\.clap$/i.test(name)) walk(path, explicit);
    }
  }
  for (const dir of new Set(plugins)) walk(dir, false);
  for (const root of roots) {
    const dir = resolve(root);
    if (!stat(dir)) warnings.add('Cannot inspect root ' + dir);
    else walk(dir, true);
  }
  for (const source of actions.keys()) {
    if (actions.get(source).noCopy && stat(join(source, 'Data'))?.isDirectory()
        && (actions.get(source).exe || actions.get(source).version)) {
      actions.delete(source);
      warnings.add('Portable data requires separate review: ' + source);
    } else if (protectedRoots.some(root => inside(root, source) || inside(source, root))) {
      actions.delete(source);
      warnings.add('Protected installation overlaps ' + source);
    }
  }
  for (const item of items.values()) {
    item.action = actions.get(item.path)?.action ?? 'review only';
    for (const source of actions.keys())
      if (item.path.startsWith(source + sep)) item.action = 'included in ' + source;
  }
  // Add MIDI evidence after the filesystem actions are settled. No entry here is a removal target.
  if (windows && midi) {
    function record(source, name) {
      if (typeof name !== 'string' || !/ceditor/i.test(name)) return;
      const path = 'MIDI: ' + source;
      items.set(path + '\0' + name, { path, what: 'Possible CEditor MIDI trace', evidence: name, bytes: null, action: 'review only' });
    }
    for (const row of inspect('Windows MIDI', midi) ?? []) {
      if (row.warning) warnings.add(row.warning);
      else record(row.source, row.name);
    }
    // loopMIDI can retain ports while stopped. Check only its own configuration folders,
    // including versioned .NET user.config files, and show only the matching text.
    function settings(path, depth) {
      const info = stat(path);
      if (info?.isDirectory() && depth) {
        for (const name of children(path)) settings(join(path, name), depth - 1);
      }
      if (!info?.isFile() || !/\.(config|xml|json|ini|tms)$/i.test(path)) return;
      if (info.size > 1024 * 1024) { warnings.add('Skipped large loopMIDI settings ' + path); return; }
      const bytes = inspect(path, readFileSync);
      if (!bytes) return;
      const text = bytes.toString(bytes[0] === 255 && bytes[1] === 254 ? 'utf16le' : 'utf8');
      for (const [value] of text.matchAll(/[^<>"'\r\n]+/g)) {
        if (value.length <= 256) record(path, value.trim());
      }
    }
    for (const base of new Set([config, local])) {
      for (const dir of [base, join(base, 'Tobias Erichsen'), join(base, 'Tobias_Erichsen')]) {
        for (const name of children(dir)) {
          if (!/^loopmidi(?:$|[._-])/i.test(name)) continue;
          settings(join(dir, name), 3);
        }
      }
    }
  }
  return { actions: [...actions.values()], items: [...items.values()].sort((a, b) => a.path.localeCompare(b.path)), warnings: [...warnings] };
}

// No path from a report is a deletion target. Walk the live tree without following
// links and require an exact match for every user file, including the converted bytes.
function checked(path) {
  if (!isAbsolute(path)) throw new Error('Expected an absolute path: ' + path);
  for (let p = path; dirname(p) !== p; p = dirname(p))
    if (lstatSync(p).isSymbolicLink()) throw new Error('Refusing link: ' + p);
  return lstatSync(path);
}

function readCopies(source, destination) {
  const report = join(destination, receipt);
  if (!checked(report).isFile()) throw new Error('Missing converter report: ' + report);
  const data = JSON.parse(readFileSync(report, 'utf8'));
  if (data.version !== 1 || data.source !== realpathSync(source) || data.destination !== realpathSync(destination)
      || !Array.isArray(data.copies))
    throw new Error('Missing or mismatched converter report for ' + source);
  return data.copies;
}

function verify({ source, noCopy }, destination, context) {
  const files = [], dirs = [];
  const copies = noCopy ? [] : readCopies(source, destination);
  const entries = new Map(copies.map(row => [row.from, row]));
  const excluded = excludedDirectories(source, context);
  const targets = new Set();
  function visit(path, disposable) {
    const info = checked(path);
    if (/(^|[\\/])(Modus Operandi|CONspire|INFOrmant|HoSTage)([\\/]|$)/i.test(
      basename(source).toLowerCase() === 'hostage' ? join(dirname(source), relative(source, path)) : path))
      throw new Error('Protected location: ' + path);
    if (info.isDirectory()) {
      // Even an excluded tree must pass the link and protected-product checks.
      if (dirname(path) === source && excluded.some(name => !relative(join(source, name), path))) disposable = true;
      for (const name of readdirSync(path)) visit(join(path, name), disposable);
      dirs.push(path);
      return;
    }
    if (!info.isFile()) throw new Error('Not a regular file: ' + path);
    const key = relative(source, path);
    const row = entries.get(key);
    if (/^(?:CONspire|INFOrmant)\.exe$/i.test(basename(path)) ||
        (basename(path).toLowerCase() === 'hostage.json' && idOf(JSON.parse(readFileSync(path, 'utf8'))) !== host))
      throw new Error('Protected product: ' + path);
    if (disposable) {
      files.push(path);
      return;
    }
    if (!row || row.to !== rename(key) || row.to === receipt || targets.has(row.to))
      throw new Error('Uncovered or invalid file: ' + path);
    const copy = join(destination, row.to);
    if (!checked(copy).isFile() || digest(readFileSync(path)) !== row.original || digest(readFileSync(copy)) !== row.copy)
      throw new Error('Source or copy changed: ' + path);
    targets.add(row.to);
    files.push(path);
  }
  visit(source, noCopy);
  if (targets.size !== copies.length) throw new Error('Source list changed: ' + source);
  return { files, dirs };
}

function inside(root, path) {
  const rel = relative(root, path);
  return !isAbsolute(rel) && rel !== '..' && !rel.startsWith('..' + sep);
}

function planRemoval(context, copies) {
  const { actions, warnings } = inventory({ ...context, midi: null });
  if (warnings.length) throw new Error('Incomplete inventory: ' + warnings.join('; '));
  if (!actions.length) throw new Error('No confirmed removal targets');
  const folders = new Map();
  for (const folder of copies) {
    const destination = resolve(folder);
    const report = join(destination, receipt);
    if (!checked(report).isFile()) throw new Error('Not a converter report: ' + report);
    const { source } = JSON.parse(readFileSync(report, 'utf8'));
    if (!actions.some(a => a.source === source) || folders.has(source))
      throw new Error('Unexpected or duplicate converter report: ' + report);
    folders.set(source, destination);
  }
  for (const item of actions) {
    const { source } = item;
    const dest = folders.get(source);
    if (!dest && !item.noCopy) throw new Error('Missing converter report, supply --copies for ' + source);
    for (const { source: other } of actions) {
      if ((dest && inside(other, dest)) || (source !== other && inside(other, source)))
        throw new Error('Overlapping sources or copies: ' + other);
    }
  }
  return actions.map(item => {
    const destination = folders.get(item.source);
    return { ...item, destination, ...verify(item, destination, context) };
  });
}

export function removeTraces(context, copies = [], run = execFileSync, record = () => {}, approved) {
  const actions = planRemoval(context, copies);
  if (approved && JSON.stringify(actions) !== JSON.stringify(approved))
    throw new Error('Removal plan changed after confirmation. Preview again.');
  // Stop before deleting user data if the program's own uninstall fails.
  for (const item of actions.filter(a => a.exe || a.version)) {
    verify(item, item.destination, context);
    if (run === execFileSync && (context.platform !== process.platform || (context.system && context.system !== '/')))
      throw new Error('A simulated system needs a simulated uninstaller');
    const { source, exe, version } = item;
    record({ event: 'uninstall started', source, exe, version });
    if (item.exe) run(item.exe, ['/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART'], { stdio: 'inherit' });
    else run('/usr/bin/dpkg', ['--remove', 'hostage'], { stdio: 'inherit' });
    record({ event: 'uninstaller returned', source, exe, version });
  }
  for (const item of actions.filter(a => !a.exe && !a.version)) {
    const { files, dirs } = verify(item, item.destination, context);
    if (JSON.stringify([files, dirs]) !== JSON.stringify([item.files, item.dirs]))
      throw new Error('Folder contents changed: ' + item.source);
    for (const path of files) {
      unlinkSync(path);
      record({ event: 'file removed', path });
    }
    for (const path of dirs) {
      rmdirSync(path);
      record({ event: 'directory removed', path });
    }
  }
  return actions.map(a => a.source);
}

export async function confirmRemoval(context, copies = [], log, ask, run = execFileSync) {
  const plan = planRemoval(context, copies);
  const path = resolve(log ?? ('old-traces-' + Date.now() + '.jsonl'));
  checked(dirname(path));
  const lines = [];
  for (const item of plan) {
    if (inside(item.source, path) || (item.destination && inside(item.destination, path)))
      throw new Error('Keep the log outside removal targets and copies.');
    lines.push(item.action + ' — ' + JSON.stringify(item.source));
    if (item.destination) lines.push('  Verified copy ' + JSON.stringify(item.destination));
    if (item.exe || item.version) lines.push('  ' + JSON.stringify(item.exe ?? 'dpkg --remove hostage'));
    else for (const entry of [...item.files, ...item.dirs]) lines.push('  ' + JSON.stringify(entry));
  }
  lines.push('Log ' + JSON.stringify(path), 'Type REMOVE to continue: ');
  if (await ask(lines.join('\n')) !== 'REMOVE') throw new Error('Cancelled. Nothing removed.');
  const fd = openSync(path, 'wx', 0o600);
  function record(row) {
    writeFileSync(fd, JSON.stringify({ time: new Date().toISOString(), ...row }) + '\n');
    fsyncSync(fd);
  }
  try {
    record({ event: 'approved', plan });
    const removed = removeTraces(context, copies, run, record, plan);
    record({ event: 'complete' });
    return { removed, log: path };
  } catch (error) {
    record({ event: 'stopped', reason: error.message });
    throw error;
  } finally {
    closeSync(fd);
  }
}

async function askAtTerminal(question) {
  if (!process.stdin.isTTY || !process.stderr.isTTY) throw new Error('Removal requires an interactive terminal.');
  const terminal = createInterface({ input: process.stdin, output: process.stderr });
  try { return await terminal.question(question); }
  finally { terminal.close(); }
}

export function options(args) {
  return parseArgs({ args, options: { log: { type: 'string' }, remove: { type: 'boolean' }, copies: { type: 'string', multiple: true }, json: { type: 'boolean' }, root: { type: 'string', multiple: true } } }).values;
}

export function formatReport(report, json = false) {
  if (json) return JSON.stringify(report, null, 2);
  const lines = ['Preview. Nothing was changed. Folder sizes include their contents.'];
  const groups = new Map();
  for (const item of report.items) {
    if (!groups.has(item.action)) groups.set(item.action, []);
    groups.get(item.action).push(item);
  }
  for (const [action, items] of groups) {
    lines.push('\n' + action);
    for (const { path, what, bytes, evidence } of items) {
      const size = bytes === null ? '' : ' (' + bytes.toLocaleString('en-US') + ' bytes)';
      lines.push('  ' + what + ' — ' + path + size, '    ' + evidence);
    }
  }
  for (const item of report.verified ?? []) {
    if (item.exe || item.version) lines.push('Uninstaller ' + JSON.stringify(item.exe ?? 'dpkg --remove hostage'));
    else for (const path of [...item.files, ...item.dirs]) lines.push('Would remove ' + JSON.stringify(path));
  }
  if (!report.items.length) lines.push('No matches in the locations checked.');
  for (const warning of report.warnings) lines.push('Warning: ' + warning);
  return lines.join('\n');
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  try {
    const args = options(process.argv.slice(2));
    const context = { platform: process.platform, home: homedir(), temp: tmpdir(), env: process.env, roots: args.root };
    if (args.remove) {
      const result = await confirmRemoval(context, args.copies, args.log, askAtTerminal);
      console.log(args.json ? JSON.stringify(result) : [...result.removed, 'Log ' + result.log].join('\n'));
    } else {
      const report = inventory(context);
      if (args.copies) report.verified = planRemoval(context, args.copies);
      console.log(formatReport(report, args.json));
    }
  } catch (error) {
    console.error(error.message);
    process.exitCode = 1;
  }
}
