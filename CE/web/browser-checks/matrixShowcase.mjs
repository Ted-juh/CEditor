/**
 * The Components showcase's Matrix panels (CE/panels/Components/Matrix/, scripts/componentPanels.js),
 * opened as File > Open opens them and played in Preview. Each matrix wears one built-in preset
 * (utils/matrixPresets.js), and this holds what its caption promises, read from what the drawing says
 * (`data-mx-demo`, `data-mx-held`, `data-sum`) and what it draws:
 *
 *   - Demo: the amounts swept by themselves, and routes patched in one at a time; nothing sent while they
 *     do; a hand on a cell takes over, and two seconds after it lets go the Demo moves them again; none of
 *     it on the editor's canvas.
 *   - Routes: a pulse travelling each route, never jumping as the Sweep changes its speed; each cell
 *     glowing by its depth; the sources' lamps each at a rate of their own; the sums under the destinations
 *     moving with the routes.
 *   - Hand: the Demo's hand lighting the cell it holds, its row and its column; the value it lets go of
 *     thrown up; a real hand's value thrown as it lets go; a cell set by the panel's script flashing.
 *   - Attention: the whole matrix moves; Look here when its script plays it.
 *   - Reduced motion: no Demo, no pulses, and the glow and the sums are still there.
 *
 *   node browser-checks/matrixShowcase.mjs [screenshot-dir]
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
const PANELS = new URL('../../panels/Components/Matrix/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Matrix ${name}.conspire`, PANELS);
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

/** Every `every` ms for `ms`, what each named matrix draws. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const px = (el, key) => parseFloat(el?.style?.[key] ?? '') || 0;
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      const root = el?.querySelector('.matrix');
      if (!root) return;
      const all = (q) => [...root.querySelectorAll(q)];
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        demo: root.dataset.mxDemo === '1', held: root.dataset.mxHeld === '1',
        // What each cell draws of its amount: a dot's width, a bar's height, a fill's opacity.
        cells: all('.mx-cell').map((cell) => {
          const dot = cell.querySelector('.mx-dot');
          const bar = cell.querySelector('.mx-bar');
          const fill = cell.querySelector('.mx-fill');
          return Math.round((dot ? px(dot, 'width') : bar ? px(bar, 'height') : fill ? Number(fill.style.opacity) * 20 : 0) * 10) / 10;
        }),
        pulses: all('.mxm-pulse').map((p) => [px(p, 'left'), px(p, 'top')]),
        glows: all('.mxm-glow').map((g) => Number(g.style.opacity)),
        lamps: all('.mxm-source').map((s) => Number(s.style.opacity)),
        sums: all('.mxm-dest').map((d) => Number(d.dataset.sum)),
        halo: all('.mxm-halo').length, bands: all('.mxm-band').length,
        flashes: all('.mxm-flash').length,
        thrown: all('.mxm-thrown').map((x) => x.textContent.trim()),
        svgs: root.querySelectorAll('svg').length,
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
const lit = (s) => s.cells.filter((v) => v > 0).length;
const sig = (s) => s.cells.join();

/** Press a cell (row-major index) of a matrix in Preview, drag it by `dy` px, hold, and let go. */
async function drag(id, idx, dy, { hold = 300, steps = 8, release = true } = {}) {
  const b = await page.locator(`${inPreview(id)} .mx-cell`).nth(idx).boundingBox();
  const x = b.x + b.width / 2;
  const y = b.y + b.height / 2;
  await page.mouse.move(x, y);
  await page.mouse.down();
  for (let i = 1; i <= steps; i += 1) { await page.mouse.move(x, y + (dy * i) / steps); await wait(30); }
  await wait(hold);
  if (release) await page.mouse.up();
}
const ONLY = String(process.env.MATRIX_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Sweep, ids.Patch], 800, 60, onCanvas);
    check('No Demo moves the amounts on the editor\'s canvas, and the matrix is still divs', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => !s.demo && sig(s) === sig(run[0]) && s.svgs === 0));
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    const run = await sample([ids.Sweep, ids.Patch], 5000, 40);
    await shot('matrix-1-demo');
    const sent = await kit.sent();
    check('Demo: the amounts swept by themselves; routes patched in one at a time, walking the grid', () => {
      assert.ok(run[0].every((s) => s.demo) && new Set(run[0].map(sig)).size > 20, 'swept');
      assert.ok(run[1].every((s) => s.demo && lit(s) <= 1), 'one at a time');
      const walked = new Set(run[1].filter((s) => lit(s) === 1).map((s) => s.cells.findIndex((v) => v > 0)));
      assert.ok(walked.size >= 3, [...walked].join());
    });
    check('Demo: nothing is sent while it moves them', () => assert.deepEqual(sent, []));
    await drag(ids.Sweep, 5, -30, { hold: 500, release: false });
    const holding = await sample([ids.Sweep], 400, 50);
    await kit.armHand();
    await page.mouse.up();
    const back = await sample([ids.Sweep], 2800, 80);
    const handAt = await kit.lastHand();
    check('Demo: a hand on a cell takes over, and two seconds after it lets go the Demo moves them again', () => {
      assert.ok(holding[0].every((s) => s.held && !s.demo), JSON.stringify(holding[0][0]));
      assert.ok(back[0].filter((s) => s.at - handAt < 1500).every((s) => !s.demo) && back[0].at(-1).demo);
    });
  }

  if (want('routes')) {
    ids = await open('Routes');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.RoutePulse, ids.CellGlow, ids.SourcePulse, ids.DestinationSum], 3000, 20);
    await shot('matrix-2-routes');
    check('Routes: a pulse travels each route, and never jumps as the Sweep changes its speed', () => {
      const counts = new Set(run[0].map((s) => s.pulses.length));
      assert.deepEqual([...counts], [5], 'one per route');
      let moved = 0;
      const leaps = [0, 0, 0, 0, 0];
      for (let i = 1; i < run[0].length; i += 1) {
        run[0][i].pulses.forEach(([x, y], k) => {
          const [x0, y0] = run[0][i - 1].pulses[k];
          const d = Math.hypot(x - x0, y - y0);
          if (d > 0.5) moved += 1;
          // A few px a sample along its path; a leap only as it comes round to its start again, once a lap.
          if (d > 20) leaps[k] += 1;
        });
      }
      assert.ok(moved > run[0].length, `${moved} moves`);
      const laps = Math.ceil(run[0].at(-1).t / 900) + 1;
      assert.ok(leaps.every((n) => n <= laps), `leaps ${leaps.join()} in at most ${laps} laps each: it jumped as its speed changed`);
    });
    check('Routes: each cell glows by its depth, the glow following the Sweep', () => {
      assert.ok(run[1].every((s) => s.glows.length >= 6), `${run[1][0].glows.length} glows`);
      assert.ok(new Set(run[1].map((s) => s.glows.join())).size > 10);
    });
    check('Routes: the sources\' lamps, each at a rate of its own', () => {
      assert.ok(run[2].every((s) => s.lamps.length === 4));
      const first = run[2].map((s) => s.lamps[0]);
      assert.ok(Math.max(...first) - Math.min(...first) > 0.4);
      assert.ok(run[2].some((s) => new Set(s.lamps.map((v) => v.toFixed(2))).size >= 3));
    });
    check('Routes: under each destination, how much reaches it, moving with the routes', () => {
      assert.ok(run[3].every((s) => s.sums.length === 4));
      assert.ok(new Set(run[3].map((s) => s.sums.join())).size > 10);
      assert.ok(run[3].every((s) => s.sums.every((v) => v >= -1 && v <= 1)));
    });
  }

  if (want('hand')) {
    ids = await open('Hand');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.ValueThrown, ids.ActiveHalo, ids.ChangeFlash], 4500, 20);
    await shot('matrix-3-hand');
    check('Hand: the Demo\'s hand lights the cell it holds, with its row and its column, and lets it go', () => {
      assert.ok(run[1].some((s) => s.halo === 1 && s.bands === 2) && run[1].some((s) => s.halo === 0));
    });
    check('Hand: the value it lets go of is thrown up, ±0.75 by turns', () => {
      const words = new Set(run[0].flatMap((s) => s.thrown));
      assert.ok(words.has('+0.75') && words.has('−0.75'), [...words].join());
      assert.ok(run[0].some((s) => !s.thrown.length));
    });
    check('Hand: a cell set by the panel\'s script flashes; nothing flashes between', () => {
      assert.ok(run[2].some((s) => s.flashes > 0) && run[2].some((s) => s.flashes === 0));
      assert.ok(run[2].every((s) => !s.demo));
    });
    await drag(ids.ValueThrown, 10, -60, { hold: 300 });
    const after = await sample([ids.ValueThrown], 500, 20);
    check('Hand: a real hand\'s value is thrown as it lets go', () => {
      const words = after[0].flatMap((s) => s.thrown);
      assert.ok(words.length && words.every((w) => /^[+−]?\d\.\d\d$/.test(w)) && !words.includes('+0.75'), words.join());
    });
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole matrix; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1).moving));
      assert.ok(attention.every((run) => run.every((s) => !s.demo && sig(s) === sig(run[0]))));
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Routes');
    await kit.preview(true);
    const still = await sample([ids.RoutePulse, ids.CellGlow, ids.DestinationSum], 1500, 60);
    check('Reduced motion: no Demo and no pulses, and the glow and the sums are still there', () => {
      for (const run of still) assert.ok(run.every((s) => !s.demo && !s.pulses.length && sig(s) === sig(run[0])));
      assert.ok(still[1].every((s) => s.glows.length >= 6));
      assert.ok(still[2].every((s) => s.sums.length === 4));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('matrixShowcase: all checks passed');
} finally {
  await kit.close();
}
