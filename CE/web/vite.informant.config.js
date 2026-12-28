// The INFOrmant page's own build: `npm run build:informant` writes CE/web/dist-informant/, which
// CE/informant/cmake/EmbedWeb.cmake bakes into the program (Modus Operandi plan, step 3).
//
// A config of its own, apart from vite.config.js, so the page is built from its own entry alone
// and none of the editor's pages, plugins or embedded bundles come with it. It is not in
// scripts/embed-web.mjs's EMBEDDED_PAGES either: that list is CONspire's player and host.

import { defineConfig } from 'vite';
import { svelte } from '@sveltejs/vite-plugin-svelte';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import path from 'node:path';

const here = path.dirname(fileURLToPath(import.meta.url));
const thirdparty = path.resolve(here, '../thirdparty');

/**
 * The licences of what INFOrmant is built with, read from the vendored copies. The window and web
 * view are our own (CE/core/window); on Windows they load Microsoft's WebView2Loader, whose licence
 * comes with the WebView2 SDK in CE/thirdparty/webview2.
 */
export function readInformantLicences() {
  const read = (relative) => readFileSync(path.join(thirdparty, relative), 'utf8').replace(/\r\n/g, '\n');
  return [
    {
      name: 'choc',
      what: 'JSON and values. ISC licence.',
      url: 'https://github.com/Tracktion/choc',
      text: read('choc/LICENSE.md').trim(),
    },
    {
      name: 'libremidi',
      what: 'The MIDI ports. BSD 2-clause and MIT licences.',
      url: 'https://github.com/celtera/libremidi',
      text: read('libremidi/LICENSE.md').trim(),
    },
    {
      name: 'WebView2Loader',
      what: "Microsoft's loader for the Windows web view, built into INFOrmant on Windows.",
      url: 'https://developer.microsoft.com/microsoft-edge/webview2/',
      text: read('webview2/LICENSE.txt').trim(),
    },
  ];
}

function informantLicences() {
  const id = 'virtual:informant-licences';
  return {
    name: 'informant-licences',
    resolveId: (source) => (source === id ? `\0${id}` : null),
    load: (resolved) => (resolved === `\0${id}` ? `export default ${JSON.stringify(readInformantLicences())};` : null),
  };
}

export default defineConfig({
  root: here,
  base: './',
  plugins: [svelte(), informantLicences()],
  // The page is served from inside the program; plain ASCII in the bundle sidesteps any question
  // of how a web view guesses the encoding of a script handed to it without a charset.
  esbuild: { charset: 'ascii' },
  build: {
    outDir: 'dist-informant',
    emptyOutDir: true,
    sourcemap: false,
    target: 'es2022',
    rollupOptions: { input: { informant: path.join(here, 'informant.html') } },
  },
});
