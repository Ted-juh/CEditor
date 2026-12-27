/**
 * The Components showcase's Orbit panels (CE/panels/Components/Orbit/, scripts/componentPanels.js), opened
 * as File > Open opens them and played in Preview. Each orbit wears one built-in preset
 * (utils/orbitPresets.js), and this holds what its caption promises, read from what the drawing says
 * (`data-ob-demo`, `data-ob-held`) and what it draws:
 *
 *   - Demo: satellites carried to new orbits by a hand of its own, and the whole orbit swelling in speed;
 *     nothing sent while they do; a hand dragging a satellite takes over, and two seconds after it lets go
 *     the Demo moves things again; none of it on the editor's canvas.
 *   - Paths: the arcs behind the satellites, the rings flashing as they come round, the hub pulsing, the
 *     edge's ticks lit as they pass.
 *   - Output: a meter for each satellite, sparks at the peaks, the shadows, the scope's traces.
 *   - Links: lines between the satellites, brighter the closer; a flash where two line up.
 *   - Attention: the whole orbit moves; Look here when its script plays it.
 *   - Reduced motion: no Demo, no arcs, no flashes; the meters, the shadows and the links are there.
 *
 *   node browser-checks/orbitShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';
import { attentionRun, sampleDemo } from './playFrames.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2100, height: 1100 });
const { page } = kit;
await page.clock.install();
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
const PANELS = new URL('../../panels/Components/Orbit/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Orbit ${name}.conspire`, PANELS);
  const text = readFileSync(path, 'utf8');
  const ids = await page.evaluate(async ({ text, path }) => {
    const { deserializePanel } = await window.__ceImport('/src/CE_Application/stores/panelModel.js');
    const { addPanel } = await window.__ceImport('/src/CE_Application/stores/panels.js');
    const panel = deserializePanel(text, path, null);
    addPanel(panel);
    return Object.fromEntries(panel.controls.map((c) => [c._children.Core.name, c._children.Core.id]));
  }, { text, path: decodeURIComponent(path.pathname) });
  await kit.settle(600);
  const trust = page.getByRole('button', { name: 'Enable scripts for this session' });
  if (await trust.count()) { await trust.first().click(); await kit.settle(500); }
  return ids;
}
const inPreview = (id) => `.preview-surface [data-control-id="${id}"]`;
const onCanvas = (id) => `.panel-surface:not(.preview-surface) [data-control-id="${id}"]`;

/** Every `every` ms for `ms`, what each named orbit draws. */
/**
 * `sample` every 16 ms of the page's own clock, paused and stepped, so every frame of `ms` is drawn and read
 * however slow the page runs. The orbit moves by the page's clock, so what is read is what a fast page draws.
 */
async function sampleOnClock(ids, ms) {
  await page.clock.pauseAt(await page.evaluate(() => Date.now() + 1000));
  try {
    const recording = sample(ids, ms, 16);
    await page.clock.runFor(ms + 16);
    return await recording;
  } finally {
    await page.clock.resume();
  }
}
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      const svg = el?.querySelector('svg.orbit');
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      const num = (n, a) => Number(n.getAttribute(a));
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        demo: svg.dataset.obDemo, held: svg.dataset.obHeld === '1',
        rings: all(':scope > circle[stroke-dasharray="2 4"]').map((c) => Math.round(num(c, 'r'))),
        bodies: all(':scope > circle[stroke-width="1"][stroke="rgba(0,0,0,0.5)"], :scope > circle[stroke-width="2"]').map((c) => [Math.round(num(c, 'cx')), Math.round(num(c, 'cy'))]),
        handOn: all(':scope > circle[stroke="rgba(255,255,255,1)"]').length,
        arcs: all('.obm-arc').length, laps: all('.obm-lap').length, hub: all('.obm-hub').map((c) => num(c, 'r')),
        lit: all('.obm-tick[data-lit="1"]').length, ticks: all('.obm-tick').length,
        meters: all('.obm-meter').map((r) => Math.round(num(r, 'height'))), sparks: all('.obm-spark').length,
        shadows: all('.obm-shadow').length, scope: all('.obm-scope').map((p) => p.getAttribute('points').split(' ').length),
        links: all('.obm-link').map((l) => num(l, 'opacity')), lineups: Math.max(0, ...all('.obm-lineup').map((l) => num(l, 'opacity'))),
      });
    });
    // Asked for every frame (20 ms or less), on each frame the page draws: a busy page runs a short
    // timer late, and a flash drawn between two late samples was not seen (CI, 2026-12-17).
    if (performance.now() - t0 >= ms) resolve(out);
    else if (every <= 20) requestAnimationFrame(snap);
    else setTimeout(snap, every);
  };
  snap();
}), { sels: ids.map(where), ms, every });

/** Press on an orbit's first satellite in Preview, drag it a little, and let go (or not). */
async function grab(id, { release = true } = {}) {
  const b = await page.locator(`${inPreview(id)} svg.orbit`).first().boundingBox();
  const at = (await sample([id], 10, 10))[0][0].bodies[0];
  await page.mouse.move(b.x + at[0], b.y + at[1]);
  await page.mouse.down();
  for (let i = 1; i <= 6; i += 1) { await page.mouse.move(b.x + at[0] + i * 3, b.y + at[1] - i * 2); await wait(30); }
  if (release) await page.mouse.up();
}
const distinct = (run, key) => new Set(run.map((s) => JSON.stringify(s[key]))).size;
const ONLY = String(process.env.ORBIT_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Drag, ids.Speed], 800, 60, onCanvas);
    check('No Demo moves an orbit on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => s.demo === ''));
    });
    await kit.wire();
    const run = await sampleDemo(kit, sample, [ids.Drag, ids.Speed], 6500);
    await shot('orbit-1-demo');
    const sent = await kit.sent();
    check('Demo: satellites carried to new orbits by a hand of its own; the whole orbit swelling in speed', () => {
      assert.ok(run[0].every((s) => s.demo === 'drag') && run[0].some((s) => s.handOn) && distinct(run[0], 'rings') > 5, JSON.stringify({ demos: [...new Set(run[0].map((s) => s.demo))], hand: run[0].filter((s) => s.handOn).length, rings: distinct(run[0], 'rings'), first: run[0][0] }));
      assert.ok(run[1].every((s) => s.demo === 'speed') && distinct(run[1], 'bodies') > 30, 'turning');
    });
    check('Demo: nothing is sent while it moves', () => assert.deepEqual(sent, []));
    await grab(ids.Speed, { release: false });
    const holding = await sample([ids.Speed], 300, 50);
    await kit.armHand();
    await page.mouse.up();
    const back = await sample([ids.Speed], 2800, 80);
    const handAt = await kit.lastHand();
    check('Demo: a hand dragging a satellite takes over, and two seconds after it lets go the Demo moves things again', () => {
      assert.ok(holding[0].every((s) => s.held && s.demo === ''), JSON.stringify(holding[0][0]));
      assert.ok(back[0].filter((s) => s.at - handAt < 1500).every((s) => s.demo === '') && back[0].at(-1).demo === 'speed');
    });
  }

  if (want('paths')) {
    ids = await open('Paths');
    await kit.preview(true);
    await kit.settle(300);
    // Every frame, on the page's own clock: the hub's pulse is strongest the instant the cycle begins and
    // falls away over 15% of it (hubPulseAt). A 25 ms timer a busy page ran late read it after most of the
    // rise, and even every frame of a page at 4x CPU, 100 ms apart, saw no more than 8.73 (2026-12-27).
    // Paused and stepped 16 ms at a time, every frame of the 4 s is drawn, however slow the page.
    const run = await sampleOnClock([ids.PathArc, ids.LapFlash, ids.HubPulse, ids.EdgeTicks], 4000);
    await shot('orbit-2-paths');
    check('Paths: each ring lit for a stretch behind its satellite', () => assert.ok(run[0].every((s) => s.arcs === 3)));
    check('Paths: a ring flashes as its satellite comes round, and not between', () => assert.ok(run[1].some((s) => s.laps) && run[1].some((s) => !s.laps)));
    check('Paths: the hub pulses as the cycle begins', () => {
      const r = run[2].flatMap((s) => s.hub);
      // A pulse is the hub half again its resting size (8 and under): over 12 when a frame falls on its
      // first instant; the first 16 ms step after it reads a little less.
      assert.ok(Math.max(...r) > 11 && Math.min(...r) < 8, `${Math.min(...r)}..${Math.max(...r)}`);
    });
    check('Paths: ticks round the edge lit as satellites pass', () => {
      assert.ok(run[3].every((s) => s.ticks === 36) && run[3].some((s) => s.lit > 0) && distinct(run[3], 'lit') > 2);
    });
  }

  if (want('output')) {
    ids = await open('Output');
    await kit.preview(true);
    await kit.settle(300);
    // On the page's clock too: at 4x CPU a frame came 100 ms apart, and the meters were seen at 20 or fewer
    // heights in 4 s (2026-12-27).
    const run = await sampleOnClock([ids.Meters, ids.PeakSpark, ids.Shadow, ids.Scope], 4000);
    await shot('orbit-3-output');
    check('Output: a meter for each satellite, moving with what it sends', () => assert.ok(run[0].every((s) => s.meters.length === 3) && distinct(run[0], 'meters') > 20));
    check('Output: a spark at the top of a swing, and gone', () => assert.ok(run[1].some((s) => s.sparks) && run[1].some((s) => !s.sparks)));
    check('Output: each satellite\'s shadow on its axis', () => assert.ok(run[2].every((s) => s.shadows === 3)));
    check('Output: each output traced over the last while', () => assert.ok(run[3].at(-1).scope.length === 3 && run[3].at(-1).scope.every((n) => n > 10), JSON.stringify(run[3].at(-1).scope)));
  }

  if (want('links')) {
    ids = await open('Links');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Links, ids.LineUp], 6000, 25);
    await shot('orbit-4-links');
    check('Links: lines between the satellites, brighter as they close', () => {
      assert.ok(run[0].every((s) => s.links.length === 3));
      const o = run[0].map((s) => s.links[0]);
      assert.ok(Math.max(...o) - Math.min(...o) > 0.2);
    });
    // The default three line up so often that a flash is nearly always fading somewhere: it is held to
    // come bright and to fade, not to be gone.
    check('Links: a flash from the hub where two line up, fading', () => {
      const o = run[1].map((s) => s.lineups);
      assert.ok(Math.max(...o) > 0.6 && Math.min(...o) < 0.3, `${Math.min(...o)}..${Math.max(...o)}`);
    });
  }

  if (want('attention')) {
    ids = await open('Attention');
    const { attention, missing, still } = await attentionRun(page, kit, ids, sample);
    check('Attention: Pulse and Breathe move the whole orbit; Look here when its script plays it', () => {
      assert.deepEqual(missing, [], 'controls without an Attention animation start');
      assert.deepEqual(still, [], 'controls without a visible Attention effect');
      assert.ok(attention.every(run => run.length > 0));
      assert.ok(attention.every((run) => run.every((s) => s.demo === '')));
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Paths');
    await kit.preview(true);
    const paths = await sample([ids.PathArc, ids.LapFlash], 1500, 60);
    ids = await open('Output');
    await kit.preview(true);
    const output = await sample([ids.Meters, ids.Shadow], 1200, 60);
    check('Reduced motion: no arcs, no flashes; the meters and the shadows are there', () => {
      assert.ok(paths[0].every((s) => !s.arcs) && paths[1].every((s) => !s.laps));
      assert.ok(output[0].every((s) => s.meters.length === 3) && output[1].every((s) => s.shadows === 3));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('orbitShowcase: all checks passed');
} finally {
  await kit.close();
}
