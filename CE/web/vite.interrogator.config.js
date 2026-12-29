// The Interrogator page's own build: `npm run build:interrogator` writes CE/web/dist-interrogator/,
// which the program (CE/interrogator/src/Main.cpp) shows from disk (Modus Operandi plan, step 9).
//
// A config of its own, apart from vite.config.js, so the page is built from its own entry alone:
// the Device Profile Designer, the MIDI monitor and the parts of the editor's stores they use, and
// none of the panel editor.

import { webNotices } from './scripts/web-notices.mjs';
import { defineConfig } from 'vite';
import { svelte } from '@sveltejs/vite-plugin-svelte';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { helpBundle } from './scripts/generate-help-bundle.mjs';
import { keepOcrLanguageName } from './vite.config.js';

const here = path.dirname(fileURLToPath(import.meta.url));

const notices = webNotices();
export default defineConfig({
  root: here,
  base: './',
  plugins: [notices.plugin, helpBundle, svelte()],
  // The stores read a build stamp the main config fills in; this page shows none.
  define: { __APP_BUILD__: JSON.stringify({ sha: 'interrogator', branch: '', time: '', version: '0.1.0' }) },
  worker: { format: 'es', plugins: notices.worker },
  esbuild: { charset: 'ascii' },
  build: {
    outDir: 'dist-interrogator',
    emptyOutDir: true,
    sourcemap: false,
    target: 'es2022',
    chunkSizeWarningLimit: 8000,
    rollupOptions: {
      // As in the main config: Rollup's include pass is most of a build over the editor's stores.
      treeshake: false,
      output: { assetFileNames: keepOcrLanguageName },
      input: { interrogator: path.join(here, 'interrogator.html') },
    },
  },
});
