/**
 * The Components showcase's Timbre panels (CE/panels/Components/Timbre/, scripts/componentPanels.js), opened
 * as File > Open opens them and played in Preview. Each pad wears one built-in preset
 * (utils/timbrePresets.js), and this holds what its caption promises, read from what the drawing says
 * (`data-ts-demo`, `data-ts-held`, `data-ts-lead`) and what it draws:
 *
 *   - Demo: the puck wandering over the pad by itself, and carried anchor to anchor by a hand of its own;
 *     nothing sent while they move; a hand on the puck takes over, and two seconds after it lets go the
 *     Demo moves it again; none of it on the editor's canvas.
 *   - Puck: its path behind it, ripples as it goes, its glow in the blend's colours, lines to the axes.
 *   - Anchors: a line to each anchor as heavy as it weighs, each swelling with its share, the leading
 *     anchor's name thrown up.
 *   - Output: a bar for each target, moving as the puck does; a ring round the puck shared by the blend.
 *   - Attention: the whole pad moves; Look here when its script plays it.
 *   - Reduced motion: no Demo, no trail; the weights, the tint and the bars are there.
 *
 *   node browser-checks/timbreShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2100, height: 1100 });
const { page } = kit;
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
const PANELS = new URL('../../panels/Components/Timbre/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Timbre ${name}.conspire`, PANELS);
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
      const svg = el?.querySelector('svg.timbre');
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      const num = (n, a) => Number(n.getAttribute(a));
      const puck = svg.querySelector('.ts-puck');
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        demo: svg.dataset.tsDemo, held: svg.dataset.tsHeld === '1', lead: Number(svg.dataset.tsLead),
        puck: puck ? [Math.round(num(puck, 'cx')), Math.round(num(puck, 'cy'))] : null,
        trail: all('.tsm-trail').length, ripples: all('.tsm-ripple').length,
        tint: svg.querySelector('.tsm-tint')?.getAttribute('fill') ?? '',
        cross: all('.tsm-cross').length, crossValues: all('.tsm-cross-value').map((t) => t.textContent.trim()),
        weights: all('.tsm-weight').map((l) => num(l, 'stroke-width')),
        swell: all('.tsm-swell').map((c) => num(c, 'r')),
        thrown: all('.tsm-thrown').map((t) => t.textContent.trim()),
        bars: all('.tsm-bar').map((r) => Math.round(num(r, 'width'))),
        ring: all('.tsm-ring').map((p) => p.getAttribute('d')),
        hand: all('.tsm-hand').length,
        moving: el.getAnimations({ subtree: true }).filter((a) => a.playState === 'running').map((a) => a.animationName),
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

/** Press on a pad in Preview away from its anchors, drag the puck a little, and let go (or not). */
async function drag(id, { release = true } = {}) {
  const b = await page.locator(`${inPreview(id)} svg.timbre`).first().boundingBox();
  const x = b.x + b.width * 0.5;
  const y = b.y + b.height * 0.5;
  await page.mouse.move(x, y);
  await page.mouse.down();
  for (let i = 1; i <= 6; i += 1) { await page.mouse.move(x + i * 4, y + i * 2); await wait(30); }
  if (release) await page.mouse.up();
}
const distinct = (run, key) => new Set(run.map((s) => JSON.stringify(s[key]))).size;
const ONLY = String(process.env.TIMBRE_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Wander, ids.Visit], 800, 60, onCanvas);
    check('No Demo moves a puck on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => s.demo === '' && distinct(run, 'puck') === 1));
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    const run = await sample([ids.Wander, ids.Visit], 7000, 40);
    await shot('timbre-1-demo');
    const sent = await kit.sent();
    check('Demo: the puck wandering over the pad; carried anchor to anchor by a hand of its own', () => {
      assert.ok(run[0].every((s) => s.demo === 'wander') && distinct(run[0], 'puck') > 30, 'wandering');
      assert.ok(run[1].every((s) => s.demo === 'visit') && run[1].some((s) => s.hand) && run[1].some((s) => !s.hand), 'carried, then resting');
      assert.ok(new Set(run[1].map((s) => s.lead)).size >= 3, `anchors visited: ${[...new Set(run[1].map((s) => s.lead))]}`);
    });
    check('Demo: nothing is sent while it moves', () => assert.deepEqual(sent, []));
    await drag(ids.Wander, { release: false });
    const holding = await sample([ids.Wander], 300, 50);
    await kit.armHand();
    await page.mouse.up();
    const back = await sample([ids.Wander], 2800, 80);
    const handAt = await kit.lastHand();
    check('Demo: a hand on the puck takes over, and two seconds after it lets go the Demo moves it again', () => {
      assert.ok(holding[0].every((s) => s.held && s.demo === ''), JSON.stringify(holding[0][0]));
      assert.ok(back[0].filter((s) => s.at - handAt < 1500).every((s) => s.demo === '') && back[0].at(-1).demo === 'wander');
    });
  }

  if (want('puck')) {
    ids = await open('Puck');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Trail, ids.Ripple, ids.Tint, ids.Crosshair], 6000, 30);
    await shot('timbre-2-puck');
    check('Puck: it moves, its path left behind it', () => assert.ok(distinct(run[0], 'puck') > 20 && run[0].some((s) => s.trail >= 4)));
    check('Puck: ripples as it travels, and gone', () => assert.ok(run[1].some((s) => s.ripples) && distinct(run[1], 'ripples') > 1));
    check('Puck: its glow in the colours it blends, changing as it goes', () => assert.ok(run[2].every((s) => s.tint.startsWith('rgb(')) && distinct(run[2], 'tint') > 10));
    check('Puck: lines to the axes, with where it reads', () => assert.ok(run[3].every((s) => s.cross === 2 && s.crossValues.length === 2) && distinct(run[3], 'crossValues') > 10));
  }

  if (want('anchors')) {
    ids = await open('Anchors');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Weights, ids.Swell, ids.NameThrown], 9000, 30);
    await shot('timbre-3-anchors');
    check('Anchors: a line to each, as heavy as it weighs, changing as the puck goes', () => {
      assert.ok(run[0].every((s) => s.weights.length === 4) && distinct(run[0], 'weights') > 10);
      assert.ok(run[0].every((s) => Math.max(...s.weights) > Math.min(...s.weights)));
    });
    check('Anchors: each swelling with its share', () => assert.ok(run[1].every((s) => s.swell.length === 4) && distinct(run[1], 'swell') > 10));
    check('Anchors: the leading anchor\'s name thrown up as it takes the lead, and gone', () => {
      assert.ok(new Set(run[2].map((s) => s.lead)).size >= 2, 'the lead changed');
      assert.ok(run[2].some((s) => s.thrown.length === 1) && run[2].some((s) => !s.thrown.length));
    });
  }

  if (want('output')) {
    ids = await open('Output');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.TargetBars, ids.BlendRing], 5000, 30);
    await shot('timbre-4-output');
    check('Output: a bar for each target, moving as the puck does', () => assert.ok(run[0].every((s) => s.bars.length === 3) && distinct(run[0], 'bars') > 5));
    check('Output: a ring round the puck, shared by the blend', () => assert.ok(run[1].every((s) => s.ring.length >= 1 && s.ring.length <= 4) && run[1].some((s) => s.ring.length >= 2) && distinct(run[1], 'ring') > 20));
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole pad; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1).moving));
      assert.ok(attention.every((run) => run.every((s) => s.demo === '')));
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Puck');
    await kit.preview(true);
    const puck = await sample([ids.Trail, ids.Tint], 1500, 60);
    ids = await open('Anchors');
    await kit.preview(true);
    const anchors = await sample([ids.Weights], 1200, 60);
    ids = await open('Output');
    await kit.preview(true);
    const output = await sample([ids.TargetBars], 1200, 60);
    check('Reduced motion: no Demo, no trail; the tint, the weights and the bars are there', () => {
      assert.ok(puck[0].every((s) => !s.trail && s.demo === '' && distinct(puck[0], 'puck') === 1));
      assert.ok(puck[1].every((s) => s.tint) && anchors[0].every((s) => s.weights.length === 4) && output[0].every((s) => s.bars.length === 3));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('timbreShowcase: all checks passed');
} finally {
  await kit.close();
}
