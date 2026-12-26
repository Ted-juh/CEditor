import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { zipSync, unzipSync, strToU8, strFromU8 } from 'fflate';
import { convertCopies } from '../../../tools/scripts/mo-convert-copies.mjs';

function folders(t) {
  const base = fs.mkdtempSync(path.join(os.tmpdir(), 'mo-copies-'));
  t.after(() => fs.rmSync(base, { recursive: true, force: true }));
  const src = path.join(base, 'originals');
  const out = path.join(base, 'copies');
  fs.mkdirSync(src);
  const reports = [];
  const run = (dest = out) => convertCopies(src, dest, line => reports.push(JSON.parse(line)));
  const write = (name, data) => fs.writeFileSync(path.join(src, name), data);
  const read = name => fs.readFileSync(path.join(out, name));
  return { src, out, run, write, read, reports };
}

test('convert each saved format, preserving the original tree and unrelated text', t => {
  const { src, run, write, read, reports } = folders(t);
  fs.mkdirSync(path.join(src, 'sub'));
  const originals = {
    'sub/x.cepanel': '{"vendor":"Tedjuh","manufacturerCode":"Tdjh","profile":"x.ceditor-device.json","notes":"x.cepanel","id":9007199254740993}',
    'x.cepanelpkg': '{"format":"ceditor-panel","panelFile":"sub/x.cepanel","script":"ce.x()"}',
    'x.ceditor-device.json': '{"minCEditorVersion":"1.0","manufacturer":"CEditor"}',
    'x.ceditor-component.json': '{"format":"ceditor-component","vendor":"Tedjuh-inc"}',
    'x.ceditor-controlset.json': '{"format":"ceditor-controlset","author":"CEditor"}',
    'x.ceanim': '{"format":"ceditor-animation-preset","vendor":"tedjuh"}',
    'bank.json': '{"kind":"ceditor-preset-bank","paths":["x.cepanelpkg","x.ceanim"]}',
    'library.json': '{"format":"ceditor-component-library","nested":[{"format":"ceditor-component"}]}',
    'raw.bin': Buffer.from([0, 255, 128, 1]),
    'other.json': '{"vendor":"Tedjuh"}',
  };
  for (const [file, data] of Object.entries(originals)) write(file, data);
  const tree = fs.readdirSync(src, { recursive: true }).sort();
  assert.equal(run().files, 10);
  assert.deepEqual(fs.readdirSync(src, { recursive: true }).sort(), tree);
  for (const [file, data] of Object.entries(originals))
    assert.deepEqual(fs.readFileSync(path.join(src, file)), Buffer.from(data));
  assert.equal(String(read('sub/x.conspire')), '{"vendor":"Modus Operandi","manufacturerCode":"MdOp","profile":"x.mo-device.json","notes":"x.cepanel","id":9007199254740993}');
  assert.deepEqual(JSON.parse(read('x.conspirepkg')), { format: 'mo-panel', panelFile: 'sub/x.conspire', script: 'ce.x()' });
  assert.deepEqual(JSON.parse(read('x.mo-device.json')), { minVersion: '1.0', manufacturer: 'CONspire' });
  assert.deepEqual(JSON.parse(read('x.mo-component.json')), { format: 'mo-component', vendor: 'Modus Operandi' });
  assert.deepEqual(JSON.parse(read('x.mo-controlset.json')), { format: 'mo-controlset', author: 'CONspire' });
  assert.deepEqual(JSON.parse(read('x.mo-anim')), { format: 'mo-animation-preset', vendor: 'tedjuh' });
  assert.deepEqual(JSON.parse(read('bank.json')), { kind: 'mo-preset-bank', paths: ['x.conspirepkg', 'x.mo-anim'] });
  assert.deepEqual(JSON.parse(read('library.json')), { format: 'mo-component-library', nested: [{ format: 'mo-component' }] });
  assert.deepEqual(read('raw.bin'), originals['raw.bin']);
  assert.equal(String(read('other.json')), originals['other.json']);
  assert.ok(reports.find(r => r.from === 'raw.bin').unrecognised['unknown file copied unchanged']);
  assert.ok(reports.find(r => r.to === 'sub' + path.sep + 'x.conspire').changes['manufacturerCode: Tdjh -> MdOp']);
  assert.throws(() => run(), /new folder/);
});

test('ZIP entries, nested references and binary assets survive conversion', t => {
  const { run, read, write, reports } = folders(t);
  const zip = zipSync({
    'manifest.json': strToU8('{"file":"nested/p.cepanel"}'),
    'nested/p.cepanel': strToU8('{"vendor":"Tedjuh","profile":"p.ceditor-device.json"}'),
    'asset.png': new Uint8Array([0, 20, 255]),
  });
  write('data.cepanelpkg', zip);
  run();
  const data = unzipSync(read('data.conspirepkg'));
  assert.equal(strFromU8(data['manifest.json']), '{"file":"nested/p.conspire"}');
  assert.equal(strFromU8(data['nested/p.conspire']), '{"vendor":"Modus Operandi","profile":"p.mo-device.json"}');
  assert.deepEqual([...data['asset.png']], [0, 20, 255]);
  assert.equal(reports[0].entries.length, 3);
});

test('reject same, nested, linked and reserved destinations before creating output', t => {
  const { src, out, run } = folders(t);
  for (const dest of [src, path.join(src, 'inside')]) assert.throws(() => run(dest), /outside/);
  for (const part of ['cOn.txt', 'NUL', 'aux.cepanel', 'LPT1.json', 'COM².test'])
    assert.throws(() => run(path.join(out, '..', part)), /Reserved/);
  const alias = out + '-alias';
  fs.symlinkSync(src, alias, 'junction');
  assert.throws(() => run(path.join(alias, 'nested')), /outside/);
  assert.deepEqual(fs.readdirSync(src), []);
});

test('reject collisions, conflicting keys and unsafe archive names', t => {
  const { run, write, out } = folders(t);
  write('p.cepanel', '{}');
  write('P.conspire', '{}');
  assert.throws(() => run(), /collision/);
  assert.equal(fs.existsSync(out), false);
  const conflict = folders(t);
  conflict.write('p.cepanel', '{"minCEditorVersion":"1","minVersion":"2"}');
  assert.throws(() => conflict.run(), /conflicting/);
  for (const name of ['assets/aux.png', '../escape', 'NUL/file']) {
    const bad = folders(t);
    bad.write('p.cepanelpkg', zipSync({ [name]: strToU8('x') }));
    assert.throws(() => bad.run(), /Reserved/);
  }
});

test('preserve scripts, unknown JSON, BOM and spelling outside exact references', t => {
  const { run, write, read } = folders(t);
  const script = 'ce.open("x.cepanel"); // Tedjuh';
  const data = { script, vendor: 'Tedjuh Labs', manufacturerCode: 'tdjh',
    profilePath: 'C:\\Rigs\\x.ceditor-device.json', url: 'https://example.org/x.cepanel',
    panelFile: 'a.cepanel.bak', nested: [{ minCEditorVersion: 4 }] };
  write('p.cepanel', '\uFEFF' + JSON.stringify(data));
  write('a.json', 'not JSON');
  write('other.CEPANEL', script);
  run();
  const text = String(read('p.conspire'));
  assert.equal(text[0], '\uFEFF');
  assert.deepEqual(JSON.parse(text.slice(1)), { ...data, profilePath: 'C:\\Rigs\\x.mo-device.json', nested: [{ minVersion: 4 }] });
  assert.equal(String(read('a.json')), 'not JSON');
  assert.equal(String(read('other.CEPANEL')), script);
});

test('refuse source links and malformed known files without modifying originals', t => {
  const { src, run, out } = folders(t);
  fs.symlinkSync(src, path.join(src, 'recursive'), 'junction');
  assert.throws(() => run(), /link/);
  assert.equal(fs.existsSync(out), false);
  const bad = folders(t);
  bad.write('x.cepanel', '{');
  assert.throws(() => bad.run(), /x.cepanel/);
  assert.equal(fs.readFileSync(path.join(bad.src, 'x.cepanel'), 'utf8'), '{');
});

test('recognise exact type tags without changing longer or differently cased text', t => {
  const { run, write, read } = folders(t);
  write('typed.json', '{"type":"ceditor-controlset","items":[{"type":"ceditor-component-extra"},{"type":"CEditor-component"}]}');
  run();
  assert.deepEqual(JSON.parse(read('typed.json')), {
    type: 'mo-controlset', items: [{ type: 'ceditor-component-extra' }, { type: 'CEditor-component' }],
  });
});
