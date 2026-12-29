import test from 'node:test';
import assert from 'node:assert/strict';
import { existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, symlinkSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { tmpdir } from 'node:os';
import { convertCopies, receipt } from '../../../tools/scripts/mo-convert-copies.mjs';
import { confirmRemoval, removeTraces, formatReport, inventory, options } from '../../../tools/scripts/mo-old-traces.mjs';
import { deriveIdentity } from '../src/CE_Application/utils/exportIdentity.js';

const old = '65AA2836-54F6-4465-A9E1-C2DB912EED34';
const current = '6CD338E9-0864-4072-894C-B4AC9BEAE5DF';
const manifest = appId => ({ role: 'editor', product: { appId } });
const panel = { panelGuid: 'test-panel-id', name: 'Keys' };

function fixture(t, platform = 'linux') {
  const root = mkdtempSync(join(tmpdir(), 'mo-inventory-'));
  t.after(() => rmSync(root, { recursive: true, force: true }));
  const path = name => join(root, name);
  function put(name, data = 'abc') {
    mkdirSync(dirname(path(name)), { recursive: true });
    writeFileSync(path(name), typeof data === 'string' ? data : JSON.stringify(data));
  }
  const env = { ProgramFiles: path('programs'), APPDATA: path('roaming'), LOCALAPPDATA: path('local'),
    PUBLIC: path('public'), ProgramData: path('common') };
  const context = { platform, system: root, home: path('home'), temp: path('temp'),
    env, registry: () => [], midi: () => [] };
  const scan = extra => inventory({ ...context, ...extra });
  const copy = (from, to = 'copies') => {
    convertCopies(path(from), path(to), () => {}, context);
    return path(to);
  };
  return { path, put, scan, context, copy };
}

test('Windows lists old paths and registry records, preserving everything', t => {
  const { put, path, scan } = fixture(t, 'win32');
  const files = ['roaming/CEditor/toolchains/jdk/java', 'roaming/CEditor/WebView2/cache',
    'roaming/CEditorInstrumentHost/products/old/show', 'temp/CEditor_WebView2/cache',
    'temp/CEHost_WebView2/cache', 'temp/CEditorPlayer_WebView2/cache',
    'public/Desktop/CEditor.lnk', 'common/Microsoft/Windows/Start Menu/Programs/HoSTage/HoSTage.lnk',
    'custom/CEditor.exe', 'temp/HoSTage_WebView2/cache', 'roaming/Modus Operandi/HoSTage/song'];
  files.forEach(name => put(name));
  put('programs/HoSTage/hostage.json', manifest(current));
  put('home/Desktop/HoSTage.lnk', 'C:\\Program Files\\Modus Operandi\\HoSTage\\HoSTage.exe');
  const result = scan({ registry: () => [
    { key: 'old key', id: old, version: '0.1.4', location: path('custom') },
    { key: 'new key', id: current }, { key: 'extension', association: 'CEditor.Panel' },
  ] });
  assert.deepEqual(result.warnings, []);
  const found = new Map(result.items.map(item => [item.path, item.bytes]));
  assert.equal(found.get(path('roaming/CEditor')), 6);
  assert.equal(found.get('old key'), null);
  assert.equal(found.get('extension'), null);
  for (const name of ['roaming/CEditor/toolchains', 'roaming/CEditor/WebView2', 'roaming/CEditorInstrumentHost',
    'temp/CEditor_WebView2', 'temp/CEHost_WebView2', 'temp/CEditorPlayer_WebView2', files[6], files[7], 'custom'])
    assert.equal(found.get(path(name)), 3);
  assert.equal(found.size, 12);
  for (const name of files) assert.equal(readFileSync(path(name), 'utf8'), 'abc');
});

test('Linux uses the installed identity even when both packages have the same version', t => {
  const { put, scan } = fixture(t);
  put('usr/lib/hostage/hostage.json', manifest(old));
  put('var/lib/dpkg/status', 'Package: hostage\nStatus: install ok installed\nVersion: 0.1.4~linuxpreview2\n');
  put('usr/bin/hostage');
  put('usr/share/applications/hostage.desktop', 'Exec=/usr/bin/hostage');
  put('usr/share/icons/hicolor/scalable/apps/hostage.svg');
  put('home/.config/CEditor/config');
  put('home/.config/Modus Operandi/HoSTage/config');
  put('home/.local/share/mime/packages/old.xml', '<mime-type type="application/x-ceditor"/>');
  put('home/.local/share/applications/old.desktop', 'Exec=/opt/CEditor %f');
  assert.equal(scan().items.length, 7);
  assert.equal(scan().items.filter(i => i.evidence.includes('linuxpreview2')).length, 3);
  put('usr/lib/hostage/hostage.json', manifest(current));
  assert.equal(scan().items.length, 3);
});

test('plug-ins need static identity, not a familiar name or a binary load', t => {
  const { put, scan } = fixture(t);
  put('home/.vst3/Other.vst3/Contents/Resources/panel.cepanel', panel);
  put('home/.vst3/Other.vst3/Contents/Resources/moduleinfo.json', { Classes: [{ Name: 'Keys' }] });
  put('home/.vst3/CEditor.vst3/Contents/Resources/panel.conspire', panel);
  put('home/.vst3/Show.vst3/Contents/Resources/hostage.json', { role: 'player', product: { appId: '12345678-1111-2222-3333-000000000000' } });
  for (const part of ['Scanner', 'Worker']) put('home/.vst3/Show.vst3/Contents/x86_64-win/CEditorPlugin' + part + '.exe');
  put('home/.clap/Synth/panel.cepanel', panel);
  put('home/.clap/Synth/Unknown.clap', 'not executable');
  put('home/.clap/CEditor.clap');
  put('usr/lib/lv2/Keys.lv2/panel.cepanel', panel);
  const id = deriveIdentity(panel.panelGuid, panel.name, 'Tedjuh').clapId;
  put('usr/lib/lv2/Keys.lv2/manifest.ttl', '<urn:ceditor:' + id + '>');
  assert.equal(scan().items.filter(i => i.what.includes('owner review')).length, 4);
  put('usr/lib/lv2/Keys.lv2/manifest.ttl', '<urn:conspire:other>');
  put('home/.clap/Synth/Other.clap');
  put('home/.vst3/Other.vst3/Contents/Resources/moduleinfo.json', { Classes: [{ Name: 'Different' }] });
  assert.equal(scan().items.length, 1);
  assert.equal(scan().warnings.length, 3);
});

test('explicit roots only, portable data and custom toolchains, no link traversal', t => {
  const { put, path, scan } = fixture(t);
  put('portable/hostage.json', { ...manifest(old), portable: true });
  put('portable/Data/old');
  put('tools/llvm-mingw/bin/compiler');
  put('tools/new/hostage.json', manifest(current));
  put('tools/new/jdk/bin/java');
  if (process.platform !== 'win32') symlinkSync(path('tools'), path('tools/loop'));
  assert.deepEqual(scan().items, []);
  const args = options(['--json', '--root', path('portable'), '--root', path('tools')]);
  assert.ok(args.json);
  const result = scan({ roots: args.root });
  assert.equal(result.items.length, 3);
  assert.deepEqual(result.warnings, []);
  assert.equal(options(['--remove']).remove, true);
  assert.throws(() => options(['--root']), /argument/);
});

test('unreadable registry and malformed manifests warn without stopping other checks', t => {
  const { put, scan } = fixture(t, 'win32');
  put('programs/HoSTage/hostage.json', '{');
  put('roaming/CEditor/old');
  const result = scan({ registry: () => { throw new Error('unavailable'); } });
  assert.equal(result.warnings.length, 2);
  assert.equal(result.items.length, 1);
});

test('both output formats show paths, sizes and incomplete checks', t => {
  const { path, put, scan } = fixture(t);
  put('home/.config/CEditor/example', 'test');
  const result = scan({ roots: [path('missing')] });
  assert.deepEqual(JSON.parse(formatReport(result, true)), result);
  const text = formatReport(result);
  assert.ok(text.includes(path('home/.config/CEditor')));
  assert.match(text, /^Preview/);
  assert.match(text, /4 bytes/);
  assert.match(text, /Warning: Cannot inspect root/);
});

test('preview and failed preflight preserve every source, then remove only copied legacy data', t => {
  const { context, put, scan, copy, path } = fixture(t);
  context.env.XDG_CONFIG_HOME = path('xdg');
  context.env.XDG_DATA_HOME = path('share');
  const keep = ['xdg/CONspire/song', 'xdg/Modus Operandi/HoSTage/preset', 'xdg/INFOrmant/Stash/x.syx',
    'share/applications/CONspire.desktop', 'xdg/CEditor2/file', 'xdg/HoSTage/settings'];
  keep.forEach(file => put(file));
  put('xdg/CEditor/bank');
  put('xdg/CEditorInstrumentHost/settings');
  const first = copy('xdg/CEditor');
  assert.equal(scan().actions.length, 2);
  assert.throws(() => removeTraces(context), /--copies/);
  assert.throws(() => removeTraces(context, [first]), /Missing converter/);
  const second = copy('xdg/CEditorInstrumentHost', 'other');
  put('other/settings', 'changed');
  assert.throws(() => removeTraces(context, [first, second]), /changed/);
  assert.ok(existsSync(path('xdg/CEditor/bank')));
  put('other/settings');
  put('xdg/CEditor/new');
  assert.throws(() => removeTraces(context, [first, second]), /Uncovered/);
  rmSync(path('xdg/CEditor/new'));
  put('xdg/CEditor/bank', 'new');
  assert.throws(() => removeTraces(context, [first, second]), /changed/);
  put('xdg/CEditor/bank');
  assert.equal(removeTraces(context, [first, second]).length, 2);
  assert.ok(!existsSync(path('xdg/CEditor')));
  for (const name of [...keep, 'copies/bank', 'other/settings']) assert.ok(existsSync(path(name)), name);
});

test('reject links, a forged destination and a replacement nested in old data', t => {
  const { context, put, path, copy } = fixture(t);
  const dir = 'home/.config/CEditor';
  put(dir + '/one');
  const dest = copy(dir);
  const file = join(dest, receipt);
  const report = JSON.parse(readFileSync(file));
  writeFileSync(file, JSON.stringify({ ...report, destination: path('elsewhere') }));
  assert.throws(() => removeTraces(context, [dest]), /mismatched/);
  writeFileSync(file, JSON.stringify(report));
  if (process.platform !== 'win32') {
    symlinkSync(dest, path(dir + '/link'));
    assert.throws(() => removeTraces(context, [dest]), /link/);
    rmSync(path(dir + '/link'));
  }
  put(dir + '/Modus Operandi/INFOrmant/file');
  assert.throws(() => removeTraces(context, [dest]), /Protected/);
  assert.ok(existsSync(path(dir + '/one')));
});

test('only the old Debian package uses dpkg, never a new manifest with the same package name', t => {
  const { context, put, scan, path } = fixture(t);
  put('var/lib/dpkg/status', 'Package: hostage\nStatus: install ok installed\nVersion: 1\n');
  put('usr/lib/hostage/hostage.json', manifest(old));
  const calls = [];
  removeTraces(context, [], (exe, args) => calls.push([exe, args]));
  assert.deepEqual(calls, [['/usr/bin/dpkg', ['--remove', 'hostage']]]);
  assert.ok(existsSync(path('usr/lib/hostage/hostage.json')));
  put('usr/lib/hostage/hostage.json', manifest(current));
  assert.deepEqual(scan().actions, []);
});

test('Windows accepts only a matching old machine Inno entry and preserves the replacement', t => {
  const { context, put, scan, path, copy } = fixture(t, 'win32');
  const location = path('programs/HoSTage');
  const exe = join(location, 'unins000.exe');
  const key = 'HKLM:\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{' + old + '}_is1';
  const entry = { location, key, id: old, command: '"' + exe + '"' };
  context.registry = () => [entry];
  put('programs/HoSTage/hostage.json', manifest(old));
  put('programs/HoSTage/unins000.exe');
  put('programs/HoSTage/unins000.dat');
  put('roaming/CEditor/example');
  for (const name of ['CONspire', 'HoSTage', 'INFOrmant']) put('roaming/Modus Operandi/' + name + '/example');
  const data = copy('roaming/CEditor', 'saved');
  for (const rows of [[entry, { id: current }], [{ ...entry, command: entry.command + ' /other' }],
    [{ ...entry, id: current }], [{ ...entry, key: 'HKCU:\\other' }]]) {
    assert.equal(scan({ registry: () => rows }).actions.some(a => a.exe), false);
  }
  assert.throws(() => removeTraces(context, [data], () => { throw Error('cancelled'); }), /cancelled/);
  assert.ok(existsSync(path('roaming/CEditor/example')));
  const calls = [];
  removeTraces(context, [data], (file, args) => calls.push([file, args]));
  assert.deepEqual(calls, [[exe, ['/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART']]]);
  for (const name of ['CONspire', 'HoSTage', 'INFOrmant'])
    assert.ok(existsSync(path('roaming/Modus Operandi/' + name + '/example')));
});

test('the new product ID blocks removal even in the legacy data tree', t => {
  const { context, put, copy, path } = fixture(t);
  const dir = 'home/.config/CEditorInstrumentHost';
  put(dir + '/hostage.json', manifest(current));
  const folder = copy(dir);
  assert.throws(() => removeTraces(context, [folder]), /Protected product/);
  assert.ok(existsSync(path(dir + '/hostage.json')));
});

test('only the three old temporary browser caches need no copy on Windows', t => {
  const { context, put, path } = fixture(t, 'win32');
  for (const name of ['CEditor', 'CEditorPlayer', 'CEHost', 'HoSTage']) put('temp/' + name + '_WebView2/cache');
  assert.equal(removeTraces(context).length, 3);
  for (const name of ['CEditor', 'CEditorPlayer', 'CEHost']) assert.ok(!existsSync(path('temp/' + name + '_WebView2')));
  assert.ok(existsSync(path('temp/HoSTage_WebView2/cache')));
});

test('skip only downloaded tools and Windows browser data at the old data root', t => {
  for (const platform of ['win32', 'linux']) {
    const { context, put, path } = fixture(t, platform);
    const root = platform === 'win32' ? 'roaming/CEditor' : 'home/.config/CEditor';
    const skipped = [];
    for (const file of ['toolchains/jdk/aux', 'WebView2/cache', 'project/toolchains/data', 'project/WebView2/file'])
      put(root + '/' + file);
    convertCopies(path(root), path('saved'), line => {
      const row = JSON.parse(line);
      if (row.skipped) skipped.push(row.skipped);
    }, context);
    assert.deepEqual(skipped.sort(), platform === 'win32' ? ['WebView2', 'toolchains'] : ['toolchains']);
    assert.ok(!existsSync(path('saved/toolchains')));
    assert.equal(existsSync(path('saved/WebView2/cache')), platform === 'linux');
    assert.ok(existsSync(path('saved/project/toolchains/data')));
    assert.ok(existsSync(path('saved/project/WebView2/file')));
    removeTraces(context, [path('saved')]);
    assert.ok(!existsSync(path(root)));
  }
});

test('even unbacked trees reject links and protected products before removing anything', t => {
  for (const dir of ['temp/CEHost_WebView2', 'roaming/CEditor/toolchains', 'roaming/CEditor/WebView2']) {
    for (const link of [false, true]) {
      const { context, put, path, copy } = fixture(t, 'win32');
      put('roaming/CEditor/settings');
      put(dir + '/cache');
      const saved = copy('roaming/CEditor');
      if (link) symlinkSync(path('roaming'), path(dir + '/link'), 'junction');
      else put(dir + '/CONspire.exe');
      assert.throws(() => removeTraces(context, [saved]), /link|Protected|Incomplete inventory/i);
      assert.ok(existsSync(path('roaming/CEditor/settings')));
      assert.ok(existsSync(path(dir + '/cache')));
    }
  }
});

test('Windows MIDI names and loopMIDI settings are evidence only, even with --remove', t => {
  const { context, path, put, scan } = fixture(t, 'win32');
  const settings = 'local/Tobias Erichsen/loopMIDI.exe_Url_x/1.0/user.config';
  const xml = '<settings><string>CEditor Test Out 1</string><string>Music</string></settings>';
  put(settings, xml);
  put('roaming/loopMIDI/ports.json', { ports: ['ceditor Test In 2', 'Unrelated'] });
  put('roaming/Other/user.config', xml);
  writeFileSync(path('roaming/loopMIDI.tms'), Buffer.from('\uFEFF<port>CEditor ♯ 日</port>', 'utf16le'));
  context.midi = () => [
    { source: 'WinMM input 0', name: 'CEditor Test Out 1' },
    { source: 'WinMM output 1', name: 'CEditor Test Out 1' },
    { source: 'Drivers32 MIDI', name: 'virtual CEDITOR' },
    { source: 'WinMM input 2', name: 'Other' },
    { warning: 'WinMM output 2 returned 2' },
  ];
  const result = scan();
  assert.equal(result.items.length, 6);
  assert.deepEqual(result.warnings, ['WinMM output 2 returned 2']);
  assert.match(formatReport(result), /CEditor ♯ 日/);
  assert.ok(result.items.every(item => item.action === 'review only' && /ceditor/i.test(item.evidence)));
  assert.deepEqual(result.actions, []);
  assert.match(formatReport(result), /WinMM input 0/);
  assert.doesNotMatch(formatReport(result, true), /Unrelated/);
  assert.throws(() => removeTraces(context), /No confirmed removal targets/);
  assert.equal(readFileSync(path(settings), 'utf8'), xml);
});

test('MIDI scan failures warn in preview and cannot block or add removal actions', t => {
  const { context, scan, put } = fixture(t, 'win32');
  put('temp/CEditor_WebView2/cache');
  let calls = 0;
  context.midi = () => { ++calls; throw Error('WinMM unavailable'); };
  assert.match(scan().warnings.join(' '), /Windows MIDI: invalid data/);
  assert.equal(removeTraces(context).length, 1);
  assert.equal(calls, 1);
  assert.equal(scan({ platform: 'linux' }).items.length, 0);
  assert.equal(calls, 1);
});

test('one explicit confirmation covers only verified groups and journals every file', async t => {
  const { context, path, put, copy } = fixture(t);
  put('home/.config/CEditor/song');
  put('home/.config/CEditorInstrumentHost/part');
  const copies = [copy('home/.config/CEditor'), copy('home/.config/CEditorInstrumentHost', 'host-copy')];
  const log = path('audit.jsonl');
  await assert.rejects(confirmRemoval(context, copies, log, () => 'yes'), /Cancelled/);
  assert.equal(existsSync(log), false);
  let count = 0;
  const result = await confirmRemoval(context, copies, log, message => {
    count++;
    assert.match(message, /CEditor[\\/]+song/);
    assert.match(message, /CEditorInstrumentHost[\\/]+part/);
    return 'REMOVE';
  });
  assert.equal(count, 1);
  assert.equal(result.removed.length, 2);
  const rows = readFileSync(log, 'utf8').trim().split('\n').map(line => JSON.parse(line));
  assert.equal(rows[0].plan[0].destination, copies[0]);
  assert.equal(rows.filter(row => row.event === 'file removed').length, 2);
  assert.equal(rows.at(-1).event, 'complete');
});

test('do not remove a changed cache or overwrite a prior log', async t => {
  const { context, path, put } = fixture(t, 'win32');
  put('temp/CEditor_WebView2/cache');
  const log = path('audit.jsonl');
  await assert.rejects(confirmRemoval(context, [], log, () => {
    put('temp/CEditor_WebView2/new');
    return 'REMOVE';
  }), /changed/);
  assert.match(readFileSync(log, 'utf8'), /stopped/);
  await assert.rejects(confirmRemoval(context, [], log, () => 'REMOVE'), /EEXIST/);
  await assert.rejects(confirmRemoval(context, [], path('temp/CEditor_WebView2/log'), () => 'REMOVE'), /outside/);
  assert.ok(existsSync(path('temp/CEditor_WebView2/cache')));
});

test('a custom replacement root protects both its ancestors and its children', async t => {
  const { context, path, put, scan } = fixture(t, 'win32');
  put('temp/CEditor_WebView2/custom/file');
  for (const folder of ['temp', 'temp/CEditor_WebView2/custom']) {
    context.registry = () => [{ id: current, location: path(folder) }];
    assert.equal(scan().actions.length, 0);
    await assert.rejects(confirmRemoval(context, [], path('log'), () => assert.fail()), /Protected/);
  }
  assert.ok(existsSync(path('temp/CEditor_WebView2/custom/file')));
});
