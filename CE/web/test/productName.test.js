// The names a person sees come from one place on each side (Modus Operandi plan, step 5.3):
// src/CE_Application/product.js for the web code, CE/src/ProductName.h for C++. This holds the two
// to the same names, and fails when visible text in the editor writes the program's name by hand.
// It reads the name from product.js, so it holds whatever the program is called.

import test from 'node:test';
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

import * as product from '../src/CE_Application/product.js';

const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..', '..');
const header = readFileSync(path.join(repo, 'CE/src/ProductName.h'), 'utf8');

test('the C++ and the web side give the same names', () => {
  const cpp = Object.fromEntries([...header.matchAll(/constexpr const char\* (\w+)\s*= "([^"]*)";/g)].map((m) => [m[1], m[2]]));
  assert.deepEqual(
    { name: product.PRODUCT_NAME, player: product.PLAYER_NAME, company: product.COMPANY_NAME, defaultPluginName: product.DEFAULT_PLUGIN_NAME },
    cpp);
});

// Not the editor's own text: HoSTage's screens (HoSTage is a program of its own, with its own
// name), the generated help, and product.js itself.
const NOT_EDITOR_TEXT = /^CE\/web\/src\/CE_Application\/(product\.js$|generated\/|sections\/(Host|InstrumentHost)|stores\/instrumentHost)/;

test('visible text in the editor takes the program name from product.js', () => {
  const name = product.PRODUCT_NAME;
  const files = execFileSync('git', ['ls-files', 'CE/web/src/*.js', 'CE/web/src/*.svelte'], { cwd: repo, encoding: 'utf8' })
    .split('\n').filter((f) => f && !NOT_EDITOR_TEXT.test(f));
  const named = new RegExp(`(?<![A-Za-z0-9_])${name}(?![A-Za-z0-9_])`);
  const found = [];
  for (const file of files) {
    // Comments are not shown, so they may name it: strip them, including ones over several lines.
    const text = readFileSync(path.join(repo, file), 'utf8')
      .replace(/<!--[\s\S]*?-->|\/\*[\s\S]*?\*\//g, (c) => c.replace(/[^\n]/g, ' '))
      .replace(/(^|[^:'"`\\])\/\/.*$/gm, '$1');
    text.split('\n').forEach((line, i) => {
      const shown = line.replace(/github\.com\/Ted-juh\/\w+/g, '');   // the GitHub address is not the name
      if (named.test(shown)) found.push(`${file}:${i + 1}: ${line.trim().slice(0, 100)}`);
    });
  }
  assert.deepEqual(found, [], `write ${name} as PRODUCT_NAME (from product.js) in these places`);
});

test('the pages take their titles from product.js, through the build', async () => {
  const { productTitles } = await import('../vite.config.js');
  const fill = productTitles().transformIndexHtml.handler;
  for (const [page, title] of [['index.html', product.PRODUCT_NAME], ['help.html', `${product.PRODUCT_NAME} Documentation`],
    ['player.html', product.PLAYER_NAME]]) {
    const html = readFileSync(path.join(repo, 'CE/web', page), 'utf8');
    assert.doesNotMatch(html, new RegExp(`(?<![A-Za-z0-9_])${product.PRODUCT_NAME}(?![A-Za-z0-9_])`), `${page} names the program by hand`);
    assert.match(fill(html), new RegExp(`<title>${title}</title>`), page);
  }
});
