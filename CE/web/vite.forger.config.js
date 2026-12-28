// Forger's page: `npm run build:forger` writes CE/web/dist-forger/, which the Forger program
// (CE/forger) shows from disk (Modus Operandi plan, step 11).
//
// Forger's page is made of the editor's own surface, properties panel and Animation tab, so it is
// built with the editor's config (vite.config.js: its aliases, workers and plugins) from its own
// entry alone, into a folder of its own. None of the editor's other pages come with it.

import { defineConfig } from 'vite';
import { fileURLToPath } from 'node:url';
import editorConfig from './vite.config.js';

export default defineConfig((env) => {
  const editor = editorConfig(env);
  return {
    ...editor,
    build: {
      ...editor.build,
      outDir: 'dist-forger',
      manifest: false,
      rollupOptions: {
        ...editor.build.rollupOptions,
        input: { forger: fileURLToPath(new URL('./forger.html', import.meta.url)) },
      },
    },
  };
});
