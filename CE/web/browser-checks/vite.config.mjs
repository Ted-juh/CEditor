import { helpBundle } from '../scripts/generate-help-bundle.mjs';
import { svelte } from '@sveltejs/vite-plugin-svelte';
import { defineConfig } from 'vite';
import { fileURLToPath } from 'node:url';
import { keepOcrLanguageName } from '../vite.config.js';

const page = (name) => fileURLToPath(new URL(`./${name}.html`, import.meta.url));

export default defineConfig({
  root: fileURLToPath(new URL('.', import.meta.url)),
  base: './',
  plugins: [helpBundle, svelte()],
  // The app's entry reads a build stamp the main config injects. These harnesses do not care what
  // it says, only that the identifier resolves.
  define: { __APP_BUILD__: JSON.stringify({ sha: 'check', branch: 'check', time: '', version: '0.0.0' }) },
  // As in the main config: the font worker splits its bundle, which only an ES module worker can do.
  worker: { format: 'es' },
  // A worker of the checks run side by side gets a dependency cache of its own (parallelSlots.mjs).
  ...(process.env.CONSPIRE_VITE_CACHE_DIR ? { cacheDir: process.env.CONSPIRE_VITE_CACHE_DIR } : {}),
  build: {
    outDir: '../dist-scenery',
    emptyOutDir: true,
    chunkSizeWarningLimit: 4000,
    rollupOptions: {
      // Same reason as the main config, and for the same measured cost: Rollup's include pass was
      // 93% of a 4m22s build there. It bit here the moment a harness imported Player.svelte and so
      // pulled in the whole app graph — the build went from 8s to not finishing inside 400s.
      treeshake: false,
      // As in the main config: the OCR worker fetches its language by a name of its own making.
      output: { assetFileNames: keepOcrLanguageName },
      input: ['sceneryGround', 'textPlacement', 'midi', 'monitor', 'monitorNames', 'strip', 'playerInbound', 'learnChips', 'panelShot', 'effectsTab', 'assetsTab', 'screenTab', 'apiTab', 'libraryTab', 'sourceLink', 'fromSelection', 'fromSelectionQa', 'animationTab', 'animationDesigner', 'scenePlayback', 'designerTab', 'profileDesigner', 'dockOpeners', 'propertyFilter', 'panelStrip', 'insertFlyout', 'releaseWorkflow', 'controlSetShot', 'previewPreparation', 'gaiaPages', 'numberCellSelection', 'panelMotion', 'googleIcons', 'playerIcons', 'playerMadeWith', 'setSwatches', 'pictureExport', 'accessCheck', 'panelMaterial', 'partBake'].map(page),
    },
  },
});
