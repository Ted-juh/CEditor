import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, mkdirSync, writeFileSync, readFileSync, rmSync } from 'node:fs';
import { gunzipSync } from 'node:zlib';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { webNotices, pageText } from '../scripts/web-notices.mjs';
import { writeEmbeddedBundle } from '../scripts/embed-web.mjs';

const root = fileURLToPath(new URL('../', import.meta.url));
const moduleId = name => path.join(root, 'node_modules', name, 'index.js');
function chunk(name, ...ids) {
  return { name, fileName: name + '.js', type: 'chunk', code: '', imports: [], dynamicImports: [],
    modules: Object.fromEntries(ids.map(id => [id, { renderedLength: 1 }])) };
}

test('a lazy dependency missing its licence stops the build', t => {
  const dir = mkdtempSync(path.join(tmpdir(), 'notice-'));
  t.after(() => rmSync(dir, { recursive: true, force: true }));
  const dep = path.join(dir, 'node_modules', '@example', 'missing');
  mkdirSync(dep, { recursive: true });
  writeFileSync(path.join(dep, 'package.json'), JSON.stringify({ name: '@example/missing', version: '1', license: 'MIT' }));
  const entry = chunk('player');
  entry.dynamicImports.push('lazy.js');
  const bundle = { 'player.js': entry, 'lazy.js': chunk('lazy', path.join(dep, 'index.js')) };
  assert.throws(() => pageText(entry, bundle), /Missing licence text for @example\/missing/);
});

test('the notices include package sidecars, decoder terms, icon and font licences', () => {
  const entry = chunk('main', ...['typescript', 'lucide-svelte', 'pdfjs-dist', 'tesseract.js',
    'ag-psd/node_modules/pako', 'harfbuzzjs', 'woff2-encoder', 'wasmoon', 'tesseract.js-core'].map(moduleId),
    '/src/assets/fonts/panelFonts.css', '/src/generated/googleIconNames.js');
  const text = pageText(entry, { 'main.js': entry });
  for (const term of ['ThirdPartyNoticeText.txt', 'Cole Bemis', 'ISC License', 'LICENSE_JBIG2',
    'LICENSE_OPENJPEG', 'LICENSE_PDFJS_JBIG2', 'LICENSE_PDFJS_OPENJPEG', 'worker.min.js.LICENSE.txt',
    'ieee754', 'Mark Adler', 'HarfBuzz', 'WOFF2 Authors', 'Lua.org', 'Leptonica', 'Material Symbols', 'Apache License']) assert.ok(text.includes(term), term);
  assert.equal(text.match(/^OFL-.*\.txt$/gm).length, 11);
});

test('the player and host keep their own notices in the compressed distribution', t => {
  const dir = mkdtempSync(path.join(tmpdir(), 'notice-'));
  t.after(() => rmSync(dir, { recursive: true, force: true }));
  const bundle = {};
  for (const name of ['player', 'host', 'main']) {
    const html = (name === 'main' ? 'index' : name) + '.html';
    bundle[html] = { type: 'asset', fileName: html, source: '<body></body>' };
    bundle[name + '.js'] = { ...chunk(name, moduleId(name === 'player' ? 'typescript' : 'svelte')),
      isEntry: true, facadeModuleId: '/' + html };
  }
  const { plugin } = webNotices();
  plugin.generateBundle.handler.call({ emitFile(f) { bundle[f.fileName] = f; } }, {}, bundle);
  assert.match(bundle['index.html'].source, /id="export-notices">.*ThirdPartyNoticeText/);
  for (const f of Object.values(bundle)) if (f.type === 'asset') writeFileSync(path.join(dir, f.fileName), f.source);
  const out = path.join(dir, 'embed');
  const { files } = writeEmbeddedBundle(dir, out);
  assert.ok(!files.includes('main-notices.txt'));
  for (const name of ['player', 'host']) {
    const file = name + '-notices.txt';
    const text = gunzipSync(readFileSync(path.join(out, file + '.gz'))).toString();
    assert.equal(text, bundle[file].source);
    assert.equal(text.includes('typescript@'), name === 'player');
  }
});

test('a worker dependency follows the worker reference, including nested npm packages', () => {
  const { plugin, worker } = webNotices();
  const task = chunk('worker', moduleId('ag-psd/node_modules/pako'));
  worker()[0].generateBundle({}, { worker: { ...task, isEntry: true } });
  const entry = { ...chunk('host'), code: 'new Worker("assets/worker.js")',
    isEntry: true, facadeModuleId: '/host.html' };
  const bundle = { 'host.js': entry, 'host.html': { type: 'asset', fileName: 'host.html', source: '<body></body>' } };
  let output;
  const render = () => plugin.generateBundle.handler.call({ emitFile(f) { output = f.source; } }, {}, bundle);
  render();
  assert.match(output, /pako@/);
  entry.code = '';
  render();
  assert.doesNotMatch(output, /pako@/);
});
