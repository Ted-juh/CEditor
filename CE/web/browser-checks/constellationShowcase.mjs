/**
 * The Components showcase's Constellation panels (CE/panels/Components/Constellation/,
 * scripts/componentPanels.js), opened as File > Open opens them and played in Preview. Each map wears one
 * built-in preset (utils/constellationPresets.js), and this holds what its caption promises, read from
 * what the drawing says (`data-cs-demo`, `data-cs-held`, `data-cs-sel`) and what it draws:
 *
 *   - Demo: the probe drifting over the map by itself, and carried star to star by a hand of its own;
 *     nothing sent while they move; a hand on the probe takes over, and two seconds after it lets go the
 *     Demo moves the probe again; none of it on the editor's canvas.
 *   - Probe: its path behind it, ripples as it goes, a line to each star as heavy as it weighs, the star it
 *     recalls flashing as the recall changes.
 *   - Stars: twinkling, each at its own pace; a halo as big as each one's share; the recalled star's name
 *     thrown up.
 *   - Output: a bar for each target, moving as the probe does; light along the links.
 *   - Attention: the whole map moves; Look here when its script plays it.
 *   - Reduced motion: no Demo, no trail, no twinkle; the weights and the bars are there.
 *
 *   node browser-checks/constellationShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';
import { attentionRun } from './playFrames.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2100, height: 1100 });
const { page } = kit;
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
const PANELS = new URL('../../panels/Components/Constellation/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Constellation ${name}.conspire`, PANELS);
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

/** Every `every` ms for `ms`, what each named map draws. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      const svg = el?.querySelector('svg.constellation');
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      const num = (n, a) => Number(n.getAttribute(a));
      const probe = svg.querySelector('.cs-probe');
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        demo: svg.dataset.csDemo, held: svg.dataset.csHeld === '1', sel: Number(svg.dataset.csSel),
        probe: probe ? [Math.round(num(probe, 'cx')), Math.round(num(probe, 'cy'))] : null,
        trail: all('.csm-trail').length, ripples: all('.csm-ripple').length,
        weights: all('.csm-weight').map((l) => num(l, 'stroke-width')),
        recall: all('.csm-recall').length,
        twinkle: all('.csm-twinkle').map((c) => num(c, 'r')),
        halos: all('.csm-halo').map((c) => num(c, 'r')),
        thrown: all('.csm-thrown').map((t) => t.textContent.trim()),
        bars: all('.csm-bar').map((r) => Math.round(num(r, 'width'))),
        pulses: all('.csm-link-pulse').map((c) => Math.round(num(c, 'cx'))),
        hand: all('.csm-hand').length,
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

/** Press on a map in Preview away from its stars, drag the probe a little, and let go (or not). */
async function drag(id, { release = true } = {}) {
  const b = await page.locator(`${inPreview(id)} svg.constellation`).first().boundingBox();
  const x = b.x + b.width * 0.5;
  const y = b.y + b.height * 0.42;
  await page.mouse.move(x, y);
  await page.mouse.down();
  for (let i = 1; i <= 6; i += 1) { await page.mouse.move(x + i * 4, y + i * 2); await wait(30); }
  if (release) await page.mouse.up();
}
const distinct = (run, key) => new Set(run.map((s) => JSON.stringify(s[key]))).size;
const ONLY = String(process.env.CONSTELLATION_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Drift, ids.Tour], 800, 60, onCanvas);
    check('No Demo moves a probe on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => s.demo === '' && distinct(run, 'probe') === 1));
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    const run = await sample([ids.Drift, ids.Tour], 7000, 40);
    await shot('constellation-1-demo');
    const sent = await kit.sent();
    check('Demo: the probe drifting over the map; carried star to star by a hand of its own', () => {
      assert.ok(run[0].every((s) => s.demo === 'drift') && distinct(run[0], 'probe') > 30, 'drifting');
      assert.ok(run[1].every((s) => s.demo === 'tour') && run[1].some((s) => s.hand) && run[1].some((s) => !s.hand), 'carried, then resting');
      assert.ok(new Set(run[1].map((s) => s.sel)).size >= 3, `stars visited: ${[...new Set(run[1].map((s) => s.sel))]}`);
    });
    check('Demo: nothing is sent while it moves', () => assert.deepEqual(sent, []));
    await drag(ids.Drift, { release: false });
    const holding = await sample([ids.Drift], 300, 50);
    await kit.armHand();
    await page.mouse.up();
    const back = await sample([ids.Drift], 2800, 80);
    const handAt = await kit.lastHand();
    check('Demo: a hand on the probe takes over, and two seconds after it lets go the Demo moves it again', () => {
      assert.ok(holding[0].every((s) => s.held && s.demo === ''), JSON.stringify(holding[0][0]));
      assert.ok(back[0].filter((s) => s.at - handAt < 1500).every((s) => s.demo === '') && back[0].at(-1).demo === 'drift');
    });
  }

  if (want('probe')) {
    ids = await open('Probe');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Trail, ids.Ripple, ids.Weights, ids.RecallFlash], 9000, 30);
    await shot('constellation-2-probe');
    check('Probe: it wanders, its path left behind it', () => assert.ok(distinct(run[0], 'probe') > 20 && run[0].some((s) => s.trail >= 4)));
    check('Probe: ripples as it travels, and gone', () => assert.ok(run[1].some((s) => s.ripples) && distinct(run[1], 'ripples') > 1));
    check('Probe: a line to each star, as heavy as it weighs, changing as it goes', () => {
      assert.ok(run[2].every((s) => s.weights.length === 6) && distinct(run[2], 'weights') > 10);
      assert.ok(run[2].every((s) => Math.max(...s.weights) > Math.min(...s.weights)));
    });
    check('Probe: the star it recalls flashes as the recall changes, and not between', () => {
      assert.ok(new Set(run[3].map((s) => s.sel)).size >= 2, 'the recall changed');
      assert.ok(run[3].some((s) => s.recall) && run[3].some((s) => !s.recall));
    });
  }

  if (want('stars')) {
    ids = await open('Stars');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Twinkle, ids.Halo, ids.NameThrown], 9000, 30);
    await shot('constellation-3-stars');
    check('Stars: twinkling, each at its own pace', () => {
      assert.ok(run[0].every((s) => s.twinkle.length === 6) && distinct(run[0], 'twinkle') > 30);
      assert.ok(run[0].some((s) => new Set(s.twinkle).size > 3), 'not in step');
    });
    check('Stars: a halo as big as each one\'s share, changing as the probe goes', () => assert.ok(run[1].every((s) => s.halos.length === 6) && distinct(run[1], 'halos') > 10));
    check('Stars: the recalled star\'s name thrown up, and gone', () => {
      assert.ok(run[2].some((s) => s.thrown.length === 1) && run[2].some((s) => !s.thrown.length));
    });
  }

  if (want('output')) {
    ids = await open('Output');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.TargetBars, ids.LinkPulse], 5000, 30);
    await shot('constellation-4-output');
    check('Output: a bar for each target, moving as the probe does', () => assert.ok(run[0].every((s) => s.bars.length === 3) && distinct(run[0], 'bars') > 5));
    check('Output: light along the links', () => assert.ok(run[1].every((s) => s.pulses.length >= 3) && distinct(run[1], 'pulses') > 20));
  }

  if (want('attention')) {
    ids = await open('Attention');
    const { attention, missing, still } = await attentionRun(page, kit, ids, sample);
    check('Attention: Pulse and Breathe move the whole map; Look here when its script plays it', () => {
      assert.deepEqual(missing, [], 'controls without an Attention animation start');
      assert.deepEqual(still, [], 'controls without a visible Attention effect');
      assert.ok(attention.every(run => run.length > 0));
      assert.ok(attention.every((run) => run.every((s) => s.demo === '')));
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Probe');
    await kit.preview(true);
    const probe = await sample([ids.Trail, ids.Weights], 1500, 60);
    ids = await open('Demo');
    await kit.preview(true);
    const demo = await sample([ids.Drift], 1200, 60);
    ids = await open('Output');
    await kit.preview(true);
    const output = await sample([ids.TargetBars, ids.LinkPulse], 1200, 60);
    check('Reduced motion: no Demo, no trail, no light along the links; the weights and the bars are there', () => {
      assert.ok(probe[0].every((s) => !s.trail) && demo[0].every((s) => s.demo === ''));
      assert.ok(output[1].every((s) => !s.pulses.length));
      assert.ok(probe[1].every((s) => s.weights.length === 6) && output[0].every((s) => s.bars.length === 3));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('constellationShowcase: all checks passed');
} finally {
  await kit.close();
}
