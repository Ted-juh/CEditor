// runAll.mjs — the browser checks `npm run test:browser` runs (after building dist-scenery), each in a
// process of its own, every one of them whatever the others did, then a summary.
//
// It used to be one `&&` chain in package.json, which stopped at the first failure: a red run named
// one check and said nothing about the rest, and the chain's first broken link (playerIcons, for a
// day) hid every check after it. CI runs this, so a failure there names all of them.
//
// They run side by side, on as many workers as parallelSlots.mjs says (CEDITOR_TEST_JOBS=1 for one at
// a time): each check is still a process of its own, on its worker's dev-server port and Vite cache.
// A check's lines are printed when it ends, so two checks' output never interleaves. The checks that
// drive the editor share their worker's one warm dev server (sharedDevServer, below).
//
// Run:  node browser-checks/runAll.mjs [name ...]   (names, without .mjs, run just those)
import { spawn } from 'node:child_process';
import { existsSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { runPool, slotEnv, workerCount } from './parallelSlots.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url));

export const CHECKS = [
  'run', 'textPlacement', 'playerInbound', 'playerHostKeys', 'playerKeys', 'playerMenu', 'playerMenuBar', 'playerUi', 'playerIcons', 'learnChips', 'effectsTab', 'assetsTab',
  'screenTab', 'apiTab', 'libraryTab', 'sourceLink', 'fromSelection', 'animationTab', 'animationDesigner', 'scenePlayback', 'shapeClip', 'panelMotion',
  'designerTab', 'profileDesigner', 'dockOpeners', 'propertyFilter', 'panelStrip', 'insertFlyout', 'panelShot',
  'releaseWorkflow', 'numberCellSelection', 'displayGapReview', 'ctrl49Screen', 'noteModules',
  'hostWorkspace', 'performanceTools', 'soundsPage', 'stageScreen', 'pluginPresets', 'songsPage',
  'templateLabels', 'macroSetKnob', 'setSwatches', 'anatomyForms', 'panelFile', 'valuesSidebar',
  'valueCompletion', 'pictureColour', 'vectorArtwork', 'scene3d', 'pictureExport', 'accessCheck', 'showcases', 'choiceGroup', 'knobShowcase', 'sliderShowcase', 'buttonShowcase', 'choiceShowcase', 'meterShowcase', 'lcdShowcase', 'keyboardShowcase', 'pixelShowcase', 'envelopeShowcase', 'joystickShowcase', 'stepSequencerShowcase', 'wheelShowcase', 'drumPadShowcase', 'crossfaderShowcase', 'chordArpShowcase', 'noteRibbonShowcase', 'transportShowcase', 'matrixShowcase', 'looperShowcase', 'macroShowcase', 'turingShowcase', 'recorderShowcase', 'orbitShowcase', 'kineticShowcase', 'constellationShowcase', 'timbreShowcase', 'routerShowcase', 'phraseShowcase', 'setlistShowcase', 'harmoniserShowcase', 'splitZoneShowcase', 'constraintShowcase', 'numpadShowcase', 'panicShowcase', 'stripShowcase', 'labelShowcase', 'comboboxShowcase', 'listboxShowcase', 'textInputShowcase', 'spinnerShowcase', 'progressShowcase', 'shapeShowcase', 'tabContainerShowcase', 'scrollAreaShowcase', 'imageShowcase', 'frameShowcase', 'motionBlock', 'presetLibrary', 'designerLibrary', 'animationFollowUps', 'noSendWhileAnimating', 'panelMaterial',
];

// The checks launch the browser CHROMIUM_PATH names, or else the one this repo's Linux containers
// have, which a Windows machine does not: every check there failed at launch with "executable doesn't
// exist at /opt/pw-browsers/...". CI's Windows job sets CHROMIUM_PATH to Chrome or Edge itself; on a
// Windows machine with neither set, the same two are looked for here, in the same order, so that
// `npm run test:browser` runs as it is.
if (!process.env.CHROMIUM_PATH && process.platform === 'win32') {
  const found = [
    path.join(process.env.ProgramFiles ?? 'C:\\Program Files', 'Google', 'Chrome', 'Application', 'chrome.exe'),
    path.join(process.env['ProgramFiles(x86)'] ?? 'C:\\Program Files (x86)', 'Microsoft', 'Edge', 'Application', 'msedge.exe'),
  ].find((candidate) => existsSync(candidate));
  if (found) {
    process.env.CHROMIUM_PATH = found;
    console.log(`Browser: ${found} (set CHROMIUM_PATH to use another)`);
  } else {
    console.log('No Chrome or Edge found where they install; set CHROMIUM_PATH to a Chromium browser.');
  }
}

// A check that hangs (a browser that never answers) fails rather than holding the run forever.
const PER_CHECK_MS = 15 * 60 * 1000;

const only = process.argv.slice(2);
const chosen = only.length ? CHECKS.filter((name) => only.includes(name)) : CHECKS;
const failed = [];
const started = Date.now();
const workers = workerCount();
if (workers > 1) console.log(`${workers} workers (CEDITOR_TEST_JOBS=1 for one at a time)`);

// One dev server a worker, shared by every check on it that drives the editor through
// behaviourKit.mjs. Each of those used to start a dev server of its own, and so compile the editor's
// modules afresh: about 20 s of every such check here, before it had done anything, on 59 checks.
// A check is still a process and a browser of its own; only the server, which holds nothing of a
// check's but compiled modules, is shared. Measured on 2026-12-10, a check alone against a warm
// server: envelopeShowcase 65 -> 44 s, buttonShowcase 66 -> 47 s.
//
// The kit already takes a server from CE_BEHAVIOUR_URL. This one is a process of its own (its
// compiling does not hold up this runner's reading of the checks' output), on a port and a dependency
// cache of its own: the worker's port and cache stay the checks' that start a server themselves, and
// two servers alive at once must not rebuild one cache under each other. CEDITOR_SHARED_DEV_SERVER=0
// gives every check its own server again, as before; so does a server that will not start.
const SHARED_BASE_PORT = 5500;
const SHARED_READY_MS = 120 * 1000;
const sharedServers = new Map();

function sharedDevServer(slot) {
  if (process.env.CEDITOR_SHARED_DEV_SERVER === '0') return Promise.resolve(null);
  if (!sharedServers.has(slot)) sharedServers.set(slot, startDevServer(slot));
  return sharedServers.get(slot);
}

async function startDevServer(slot) {
  const port = SHARED_BASE_PORT + slot;
  const env = { ...process.env, CEDITOR_VITE_CACHE_DIR: path.join(HERE, '..', 'node_modules', `.vite-checks-shared-${slot}`) };
  delete env.CEDITOR_DEV_PORT;
  const child = spawn(process.execPath, [path.join(HERE, '..', 'node_modules', 'vite', 'bin', 'vite.js'),
    '--host', '127.0.0.1', '--port', String(port), '--strictPort'], { cwd: path.resolve(HERE, '..'), env });
  let log = '';
  const keep = (chunk) => { log = (log + chunk).slice(-4000); };
  child.stdout.setEncoding('utf8').on('data', keep);
  child.stderr.setEncoding('utf8').on('data', keep);
  let exited = false;
  child.on('exit', () => { exited = true; });
  const url = `http://127.0.0.1:${port}/`;
  const deadline = Date.now() + SHARED_READY_MS;
  while (!exited && Date.now() < deadline) {
    try {
      if ((await fetch(url)).ok) return { url, child };
    } catch { /* not listening yet */ }
    await new Promise((resolve) => setTimeout(resolve, 250));
  }
  child.kill();
  console.log(`(worker ${slot}: the shared dev server on ${port} did not start, so its checks start their own)\n`
    + log.trim().split('\n').slice(-10).map((line) => `      ${line}`).join('\n'));
  return null;
}

/** One check in a process of its own; resolves with what spawnSync used to return. */
function runCheck(name, env) {
  return new Promise((resolve) => {
    const child = spawn(process.execPath, [path.join(HERE, `${name}.mjs`)], {
      cwd: path.resolve(HERE, '..'), env: { ...process.env, ...env },
    });
    let stdout = '', stderr = '', error = null;
    child.stdout.setEncoding('utf8').on('data', (chunk) => { stdout += chunk; });
    child.stderr.setEncoding('utf8').on('data', (chunk) => { stderr += chunk; });
    const timer = setTimeout(() => {
      error = new Error(`timed out after ${PER_CHECK_MS / 60000} min`);
      child.kill();
    }, PER_CHECK_MS);
    child.on('error', (e) => { error = e; });
    child.on('close', (status, signal) => {
      clearTimeout(timer);
      resolve({ status: error ? null : status, signal, error, stdout, stderr });
    });
  });
}

await runPool(chosen, workers, async (name, slot) => {
  const shared = await sharedDevServer(slot);
  const t0 = Date.now();
  const run = await runCheck(name, {
    ...(workers > 1 ? slotEnv(slot, { base: 5300, cacheName: 'checks' }) : {}),
    ...(shared ? { CE_BEHAVIOUR_URL: shared.url } : {}),
  });
  const seconds = ((Date.now() - t0) / 1000).toFixed(0);
  const output = `${run.stdout ?? ''}${run.stderr ?? ''}`.trimEnd();
  const lastLine = output.split('\n').filter(Boolean).pop() ?? '';
  if (run.status === 0) {
    console.log(`ok    ${name} (${seconds} s) ${lastLine.slice(0, 160)}`);
  } else {
    const why = run.error ? run.error.message : `exit ${run.status ?? run.signal}`;
    // The end of its output, where a check says what it found; the whole of it would bury the rest.
    console.log(`FAIL  ${name} (${seconds} s, ${why})\n`
      + output.split('\n').slice(-40).map((line) => `      ${line}`).join('\n'));
    failed.push(name);
  }
});

for (const pending of sharedServers.values()) (await pending)?.child.kill();

const minutes = ((Date.now() - started) / 60000).toFixed(1);
const inOrder = chosen.filter((name) => failed.includes(name));
console.log(failed.length
  ? `\n${failed.length} of ${chosen.length} browser checks failed (${minutes} min): ${inOrder.join(', ')}`
  : `\nAll ${chosen.length} browser checks passed (${minutes} min).`);
process.exit(failed.length ? 1 : 0);
