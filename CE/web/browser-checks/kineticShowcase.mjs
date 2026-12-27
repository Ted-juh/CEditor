/**
 * The Components showcase's Kinetic panels (CE/panels/Components/Kinetic/, scripts/componentPanels.js),
 * opened as File > Open opens them and played in Preview. Each box wears one built-in preset
 * (utils/kineticPresets.js), and this holds what its caption promises, read from what the drawing says
 * (`data-kn-demo`, `data-kn-held`, `data-kn-bounces`) and what it draws:
 *
 *   - Demo: a ball of its own flung by a hand of its own, and one falling as the box tips; nothing sent
 *     while they move; a hand on the real ball takes over, and two seconds after it lets go the Demo moves
 *     its ball again; none of it on the editor's canvas.
 *   - Ball: squashed and stretched, hotter the faster, ghosts behind it, an arrow its way.
 *   - Walls: the wall it hits flashing, a ring from the impact, the bounces counted.
 *   - Output: lines to the edges where x and y are read, a speed meter, the bounce gate's lamp.
 *   - Attention: the whole box moves; Look here when its script plays it.
 *   - Reduced motion: no Demo, no squash, no ghosts; the crosshair and the meter are there.
 *
 *   node browser-checks/kineticShowcase.mjs [screenshot-dir]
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
const PANELS = new URL('../../panels/Components/Kinetic/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Kinetic ${name}.conspire`, PANELS);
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

/** Every `every` ms for `ms`, what each named box draws. */
const sample = (ids, ms, every = 30, where = inPreview, minimum = 0) => page.evaluate(({ sels, ms, every, minimum }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      const svg = el?.querySelector('svg.kinetic');
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      const num = (n, a) => Number(n.getAttribute(a));
      const ball = svg.querySelector('.kn-ball');
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        demo: svg.dataset.knDemo, held: svg.dataset.knHeld === '1', bounces: Number(svg.dataset.knBounces),
        ball: ball ? [Math.round(num(ball, 'cx')), Math.round(num(ball, 'cy'))] : null,
        squash: svg.querySelector('.knm-squash')?.getAttribute('transform') ?? '',
        heat: all('.knm-heat').map((c) => num(c, 'r')), core: all('.knm-core').length,
        ghosts: all('.knm-ghost').length, arrow: all('.knm-arrow').length,
        wall: all('.knm-wall').length, rings: all('.knm-ring').length,
        count: svg.querySelector('.knm-count')?.textContent.trim() ?? '',
        cross: all('.knm-cross').length, speed: all('.knm-speed').map((r) => Math.round(num(r, 'height'))),
        gate: all('.knm-gate[data-lit="1"]').length, gates: all('.knm-gate').length,
        hand: all('.knm-hand').length,
        moving: el.getAnimations({ subtree: true }).filter((a) => a.playState === 'running').map((a) => a.animationName),
      });
    });
    // Asked for every frame (20 ms or less), on each frame the page draws: a busy page runs a short
    // timer late, and a flash drawn between two late samples was not seen (CI, 2026-12-17).
    // A busy editor can deliver fewer than six samples in 800 ms. Keep all
    // observations and bound the extra wait so a missing control still fails.
    const elapsed = performance.now() - t0;
    if (elapsed >= ms && (out.every(run => run.length >= minimum) || elapsed >= ms + 3000)) resolve(out);
    else if (every <= 20) requestAnimationFrame(snap);
    else setTimeout(snap, every);
  };
  snap();
}), { sels: ids.map(where), ms, every, minimum });

/** Press on a box in Preview where its real ball is (or anywhere in it), drag a little, and let go (or not). */
async function fling(id, { release = true } = {}) {
  const b = await page.locator(`${inPreview(id)} svg.kinetic`).first().boundingBox();
  const x = b.x + b.width / 2;
  const y = b.y + b.height / 2;
  await page.mouse.move(x, y);
  await page.mouse.down();
  for (let i = 1; i <= 6; i += 1) { await page.mouse.move(x + i * 6, y - i * 3); await wait(30); }
  if (release) await page.mouse.up();
}
const distinct = (run, key) => new Set(run.map((s) => JSON.stringify(s[key]))).size;
const ONLY = String(process.env.KINETIC_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Fling, ids.Tilt], 800, 60, onCanvas, 6);
    check('No Demo moves a ball on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => s.demo === ''));
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    const run = await sample([ids.Fling, ids.Tilt], 7000, 40);
    await shot('kinetic-1-demo');
    const sent = await kit.sent();
    check('Demo: a ball of its own flung by a hand of its own; one falling as the box tips', () => {
      assert.ok(run[0].every((s) => s.demo === 'fling') && run[0].some((s) => s.hand) && distinct(run[0], 'ball') > 30, 'flung');
      assert.ok(run[1].every((s) => s.demo === 'tilt') && distinct(run[1], 'ball') > 30, 'falling');
    });
    check('Demo: nothing is sent while it moves', () => assert.deepEqual(sent, []));
    await fling(ids.Tilt, { release: false });
    const holding = await sample([ids.Tilt], 300, 50);
    await kit.armHand();
    await page.mouse.up();
    const back = await sample([ids.Tilt], 2800, 80);
    const handAt = await kit.lastHand();
    check('Demo: a hand flinging the real ball takes over, and two seconds after it lets go the Demo moves its ball again', () => {
      assert.ok(holding[0].every((s) => s.held && s.demo === ''), JSON.stringify(holding[0][0]));
      assert.ok(back[0].filter((s) => s.at - handAt < 1500).every((s) => s.demo === '') && back[0].at(-1).demo === 'tilt');
    });
  }

  if (want('ball')) {
    ids = await open('Ball');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Squash, ids.Heat, ids.Ghosts, ids.Arrow], 4000, 25);
    await shot('kinetic-2-ball');
    check('Ball: squashed and stretched, its shape changing as it flies and hits', () => assert.ok(run[0].every((s) => s.squash) && distinct(run[0], 'squash') > 20));
    check('Ball: a heat glow round it, larger the faster', () => assert.ok(run[1].every((s) => s.heat.length === 1) && distinct(run[1], 'heat') > 5));
    check('Ball: ghosts left behind it', () => assert.ok(run[2].some((s) => s.ghosts >= 4)));
    check('Ball: an arrow the way it flies', () => assert.ok(run[3].some((s) => s.arrow === 1)));
  }

  if (want('walls')) {
    ids = await open('Walls');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.WallFlash, ids.ImpactRing, ids.BounceCount], 6000, 25);
    await shot('kinetic-3-walls');
    check('Walls: the wall it hits flashes, and not between', () => assert.ok(run[0].some((s) => s.wall) && run[0].some((s) => !s.wall)));
    check('Walls: a ring from the impact, and gone', () => assert.ok(run[1].some((s) => s.rings) && run[1].some((s) => !s.rings)));
    check('Walls: the bounces counted up', () => {
      const counts = run[2].map((s) => Number(s.count));
      assert.ok(Math.max(...counts) >= 2 && counts.every((c, i) => i === 0 || c >= counts[i - 1]), counts.join(' '));
    });
  }

  if (want('output')) {
    ids = await open('Output');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Crosshair, ids.SpeedMeter, ids.GateLamp], 6000, 25);
    await shot('kinetic-4-output');
    check('Output: lines from the ball to the edges where x and y are read', () => assert.ok(run[0].every((s) => s.cross === 2)));
    check('Output: a meter of how fast it goes', () => assert.ok(run[1].every((s) => s.speed.length === 1) && distinct(run[1], 'speed') > 3));
    check('Output: the bounce gate\'s lamp lit as it fires, and not between', () => assert.ok(run[2].every((s) => s.gates === 1) && run[2].some((s) => s.gate) && run[2].some((s) => !s.gate)));
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole box; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1).moving));
      assert.ok(attention.every((run) => run.every((s) => s.demo === '')));
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Ball');
    await kit.preview(true);
    const ball = await sample([ids.Squash, ids.Ghosts], 1200, 60);
    ids = await open('Output');
    await kit.preview(true);
    const output = await sample([ids.Crosshair, ids.SpeedMeter], 1200, 60);
    check('Reduced motion: no squash, no ghosts; the crosshair and the meter are there', () => {
      assert.ok(ball[0].every((s) => !s.squash) && ball[1].every((s) => !s.ghosts));
      assert.ok(output[0].every((s) => s.cross === 2) && output[1].every((s) => s.speed.length === 1));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('kineticShowcase: all checks passed');
} finally {
  await kit.close();
}
