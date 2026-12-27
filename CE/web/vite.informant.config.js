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
 * The licences of what INFOrmant is built with, read from the vendored copies. Microsoft's
 * WebView2Loader licence is cut out of choc's web view header, which embeds that DLL for Windows
 * and quotes the licence beside it; the rest of that header (a megabyte of DLL bytes) stays out.
 */
export function readInformantLicences() {
  const read = (relative) => readFileSync(path.join(thirdparty, relative), 'utf8').replace(/\r\n/g, '\n');
  const webViewHeader = read('choc/choc/gui/choc_WebView.h');
  const loader = /CHOC_REGISTER_OPEN_SOURCE_LICENCE \(WebView2Loader, R"\(([\s\S]*?)\)"\)/.exec(webViewHeader);
  if (!loader) throw new Error('The WebView2Loader licence was not found in choc_WebView.h; was choc updated?');
  return [
    {
      name: 'choc',
      what: 'The window and the web view. ISC licence.',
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
      text: loader[1].trim().replace(/^=+\n/, ''),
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
