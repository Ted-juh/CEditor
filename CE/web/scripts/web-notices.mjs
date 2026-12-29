// Work from rendered chunks, including lazy imports. The lockfile alone also lists build tools.
import { readFileSync, readdirSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const web = fileURLToPath(new URL('../', import.meta.url));
const read = file => readFileSync(file, 'utf8').trim();
const extras = {
  typescript: ['ThirdPartyNoticeText.txt'],
  'pdfjs-dist': ['JBIG2', 'OPENJPEG', 'PDFJS_JBIG2', 'PDFJS_OPENJPEG'].map(n => 'wasm/LICENSE_' + n),
  'tesseract.js': ['dist/worker.min.js.LICENSE.txt'],
};

// These releases omit a licence file. Their manifests give MIT and the authors.
// Keep the exceptions version-specific so upgrades require a fresh check.
const mitAuthors = new Map([
  ['brotli@1.3.3', 'Devon Govett'],
  ['dfa@1.2.0', 'Devon Govett'],
  ['@tesseract.js-data/eng@1.0.0', 'Balearica'],
]);

const bundled = {
  harfbuzzjs: ['harfbuzz'],
  'woff2-encoder': ['woff2', 'brotli-native'],
  wasmoon: ['lua'],
  'tesseract.js-core': ['leptonica'],
};

export function packageNotice(dir) {
  const { name, version, license } = JSON.parse(read(path.join(dir, 'package.json')));
  const id = name + '@' + version;
  const files = readdirSync(dir, { withFileTypes: true })
    .filter(f => f.isFile() && /^(?:licen[sc]e|copying|copyrightnotice|notice)(?:[.-].*)?$/i.test(f.name))
    .map(f => f.name).sort();
  const parts = [];
  if (files.some(f => /^(?:licen[sc]e|copying)/i.test(f))) {
    for (const file of files) parts.push(read(path.join(dir, file)));
  } else if (id === 'fontkit@2.0.4' && license === 'MIT') {
    parts.push(read(path.join(web, 'scripts/notices/fontkit.txt')));
  } else if (mitAuthors.has(id) && license === 'MIT') {
    parts.push(mitText(mitAuthors.get(id)));
  }
  if (!parts[0]) throw new Error('Missing licence text for ' + id);
  for (const file of extras[name] ?? []) parts.push(file + '\n' + read(path.join(dir, file)));
  for (const lib of bundled[name] ?? []) parts.push(lib + '\n' + read(path.join(web, 'scripts/notices', lib + '.txt')));
  if (name === '@tesseract.js-data/eng') parts.push('Tesseract English trained data', apache());
  if (name === 'pako' && license.includes('Zlib')) {
    const notice = read(path.join(dir, 'lib/zlib/inflate.js')).match(/\/\/ \(C\) 1995[^]*?source distribution\./);
    if (!notice) throw new Error('Missing zlib notice for ' + id);
    parts.push(notice[0]);
  }
  if (name === 'brotli') parts.push('Decoder copyright 2013 Google Inc. — Apache-2.0', apache());
  if (name === 'three') parts.push('Draco — Apache-2.0', apache(), 'meshoptimizer', mitText('2016-2026 Arseny Kapoulkine'));
  return [id + ' (' + license + ')', ...parts].join('\n\n');
}

function apache() {
  return read(path.join(web, 'node_modules/typescript/LICENSE.txt'));
}

function mitText(author) {
  // Standard MIT permission and disclaimer, with each package's own attribution.
  const text = read(path.join(web, 'scripts/notices/fontkit.txt'));
  return text.replace(/^Copyright .+$/m, 'Copyright (c) ' + author);
}

function collect(chunk, packages) {
  for (const [id, mod] of Object.entries(chunk.modules)) {
    if (!mod.renderedLength) continue;
    const file = id.replaceAll('\\', '/').replace(/^\0/, '').split('?')[0];
    const match = /^(.*\/node_modules\/(?:@[^/]+\/)?[^/]+)/.exec(file);
    if (match) packages.add(match[1]);
  }
}

export function pageText(entry, bundle, workers = new Map()) {
  const seen = new Set(), packages = new Set();
  let fonts = false, symbols = false;
  function visit(file) {
    const chunk = bundle[file];
    if (seen.has(file) || chunk?.type !== 'chunk') return;
    seen.add(file);
    collect(chunk, packages);
    for (const [worker, deps] of workers) {
      if (chunk.code.includes(worker)) for (const dir of deps) packages.add(dir);
    }
    for (const id of Object.keys(chunk.modules)) {
      if (id.includes('/assets/fonts/')) fonts = true;
      if (id.endsWith('/googleIconNames.js')) symbols = true;
    }
    for (const css of chunk.viteMetadata?.importedCss ?? []) {
      if (/\.woff2/.test(bundle[css]?.source ?? '')) fonts = true;
    }
    [...chunk.imports, ...chunk.dynamicImports].forEach(visit);
  }
  visit(entry.fileName);
  const parts = [...packages].map(packageNotice).sort();
  if (symbols) parts.push('Google Material Symbols — Apache-2.0\nhttps://github.com/google/material-design-icons\n' + apache());
  if (fonts) {
    const dir = path.join(web, 'src/assets/fonts');
    for (const f of readdirSync(dir).filter(f => /^OFL-.*\.txt$/.test(f)).sort())
      parts.push(f + '\n' + read(path.join(dir, f)));
  }
  return ['Third-party software for ' + entry.name, ...parts].join('\n\n') + '\n';
}

export function webNotices() {
  const workers = new Map();
  const worker = () => [{
    name: 'web-worker-notices',
    generateBundle(_, bundle) {
      const deps = new Set();
      for (const item of Object.values(bundle)) if (item.type === 'chunk') collect(item, deps);
      for (const item of Object.values(bundle)) {
        if (item.type === 'chunk' && item.isEntry) workers.set(path.basename(item.fileName), deps);
      }
    },
  }];
  const plugin = {
    name: 'web-notices',
    apply: 'build',
    enforce: 'post',
    generateBundle: {
      order: 'post',
      handler(_, bundle) {
        const texts = new Map();
        for (const entry of Object.values(bundle)) {
          if (entry.type !== 'chunk' || !entry.isEntry || !entry.facadeModuleId?.endsWith('.html')) continue;
          const text = pageText(entry, bundle, workers);
          texts.set(path.basename(entry.facadeModuleId), text);
          this.emitFile({ type: 'asset', fileName: entry.name + '-notices.txt', source: text });
        }
        for (const html of Object.values(bundle)) {
          if (!html.fileName.endsWith('.html')) continue;
          const own = texts.get(html.fileName);
          if (!own) this.error('Missing web notices for ' + html.fileName);
          // file:// pages cannot reliably fetch a sibling file. Store inert text in each page too.
          const block = (id, text) => '<script type="application/json" id="' + id + '">' +
            JSON.stringify(text).replaceAll('<', '\\u003c') + '</script>';
          let data = block('web-notices', own);
          if (html.fileName === 'index.html') data += block('export-notices', texts.get('player.html'));
          html.source = html.source.replace('</body>', () => data + '</body>');
        }
      },
    },
  };
  return { plugin, worker };
}
