import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdirSync, mkdtempSync, readFileSync, rmSync, symlinkSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { tmpdir } from 'node:os';
import { formatReport, inventory, options } from '../../../tools/scripts/mo-old-traces.mjs';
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
  const scan = extra => inventory({ platform, system: root, home: path('home'), temp: path('temp'),
    env, registry: () => [], ...extra });
  return { path, put, scan };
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
  assert.throws(() => options(['--remove']), /Unknown option/);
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
  assert.match(text, /4 bytes/);
  assert.match(text, /Warning: Cannot inspect root/);
});
