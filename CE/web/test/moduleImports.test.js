import test from 'node:test';
import assert from 'node:assert/strict';
import { existsSync, readdirSync, readFileSync } from 'node:fs';
import { dirname, extname, join, relative, resolve } from 'node:path';
import { preprocess } from 'svelte/compiler';
import ts from 'typescript';

const root = join(import.meta.dirname, '../src/CE_Application');
const forbidden = new Set(['panels', 'controls'].map(name => join(root, 'stores', name + '.js')));

// Follow re-exports and literal import() calls too. Inspect both Svelte script blocks,
// without treating examples in the markup as imports.
async function dependencies(file) {
  const source = readFileSync(file, 'utf8');
  const imports = [];
  function collect(code) {
    for (const { fileName } of ts.preProcessFile(code, true, true).importedFiles) {
      if (!fileName.startsWith('.') && !fileName.startsWith('/src/')) continue;
      const path = fileName.split('?')[0];
      const target = path.startsWith('/') ? join(root, '../..', path) : resolve(dirname(file), path);
      if (!extname(target)) {
        const resolved = ['.ts', '.js', '/index.ts', '/index.js'].map(ext => target + ext).find(existsSync);
        assert.ok(resolved, `Cannot resolve ${fileName} from ${file}`);
        imports.push(resolved);
      } else if (/\.(?:[cm]?js|ts|svelte)$/.test(target)) {
        imports.push(target);
      }
    }
  }
  if (file.endsWith('.svelte')) {
    await preprocess(source, { script({ content }) { collect(content); } });
  } else {
    collect(source);
  }
  return imports;
}

async function checkImports(entries) {
  const paths = new Map(entries.map(entry => [join(root, entry), [entry]]));
  for (const [file, chain] of paths) {
    for (const target of await dependencies(file)) {
      if (paths.has(target)) continue;
      const next = [...chain, relative(root, target)];
      assert.ok(!forbidden.has(target), next.join(' -> '));
      paths.set(target, next);
    }
  }
}

for (const entry of ['stores/deviceProfiles.js', 'components/MidiMonitorTab.svelte', 'sections/InstrumentHostView.svelte']) {
  test(entry + ' stays independent of the panel and control stores', () => checkImports([entry]));
}

test('the Device Profile Designer and its helpers stay independent of the panel and control stores', () => {
  // Include screens even when no current tab opens them.
  const dir = 'editor/dpd';
  const helpers = readdirSync(join(root, dir), { recursive: true })
    .filter(file => /\.(?:[cm]?js|ts|svelte)$/.test(file))
    .map(file => join(dir, file));
  return checkImports(['editor/DeviceProfileDesignerV2.svelte', ...helpers]);
});
