# Interrogator web separation

Run from `CE/web` with the web dependencies installed. These checks cover step 9.1.
The editor supplies undo history, the current tab, open panels and capture storage.
The isolated Designer page supplies history and runs without a panel document.

## Node

```sh
node --import ./test/support/register-svelte.mjs --test --test-concurrency=3 \
  test/dpd*.test.js test/capture*.test.js test/manual*.test.js test/dump*.test.js \
  test/moduleImports.test.js test/deviceProfileSettingsUndo.test.js \
  test/reviewCloseOutWiring.test.js test/unsavedWork.test.js test/profileImpact.test.js
```

The import check starts at the Designer and every module in its screen directory, including
unused helpers. It reports the import chain if any path reaches the panel or control store.
The undo tests cover tab and split focus, separate profiles, edits, saves and closing a profile.

## Chromium

Set `CHROMIUM_PATH` if the browser is outside Playwright's usual locations.
Build just the Designer page with the existing browser configuration.

```sh
node --input-type=module -e "
  import { build } from 'vite';
  import config from './browser-checks/vite.config.mjs';
  const options = config.build.rollupOptions;
  options.input = options.input.filter(page => page.endsWith('/profileDesigner.html'));
  await build({ ...config, configFile: false });
"
node browser-checks/profileDesigner.mjs
node browser-checks/tutorial.mjs
```

The first check opens converted and hand-made profiles, edits parameters, imports manuals
and exercises simulated MIDI capture and undo. The tutorial opens the Designer from the
editor, creates a profile from a manual, checks its parameters and message shapes, then
visits Capture and Save. No hardware is needed.

## Panel capture isolation

1. Open a panel with a local draft assigned to its synth and open the Designer beside it.
2. Select Capture, send a controller change from the mapped input, start a session and
   start capturing. Sweep CC 80, name it Drive and keep it. Empty sessions are discarded.
   Check that the panel's saved capture session names that draft.
3. Open the same draft in its own Designer tab. Capture should offer a new session because
   the tab has no active panel.
4. Return to the original panel and select Capture in the split view. Check for the
   “Resumed from this panel” notice and the learned Drive control.
