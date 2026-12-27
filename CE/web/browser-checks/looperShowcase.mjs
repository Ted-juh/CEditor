/**
 * The Components showcase's Looper panels (CE/panels/Components/Looper/, scripts/componentPanels.js),
 * opened as File > Open opens them and played in Preview. Each looper wears one built-in preset
 * (utils/looperPresets.js), and this holds what its caption promises, read from what the drawing says
 * (`data-lp-demo`, `data-lp-rec`, `data-lp-laps`) and what it draws:
 *
 *   - Demo: takes drawn by a hand of its own, and takes turning from shape to shape; nothing sent while
 *     they do; a hand that records takes over, and two seconds after it lets go the Demo draws again;
 *     none of it on the editor's canvas.
 *   - Loop: the laps counted as the loop comes round; a flash each lap; a wash behind the playhead; the
 *     part played this lap lit, growing and starting again; the lamps in turn.
 *   - Curve: the bead's glow by its value; each lane's value as a number; sparks where a take turns; the
 *     level at each lane's end.
 *   - Record: the Demo's hand rimmed in red as it records, its pen and last stroke, the old take fading;
 *     then a real hand recording a take, and the take it replaced fading as it lets go.
 *   - Attention: the whole looper moves; Look here when its script plays it.
 *   - Reduced motion: no Demo, no flash, no trail, and the part played, the numbers and the levels are
 *     still there.
 *
 *   node browser-checks/looperShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';
import { installPageClock, sampleDemo } from './playFrames.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2100, height: 1100 });
const { page } = kit;
await installPageClock(page);
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
const PANELS = new URL('../../panels/Components/Looper/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Looper ${name}.conspire`, PANELS);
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

/** Every `every` ms for `ms`, what each named looper draws. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      const svg = el?.querySelector('svg.looper');
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      const num = (n, a) => Number(n.getAttribute(a));
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        demo: svg.dataset.lpDemo, rec: svg.dataset.lpRec === '1', laps: Number(svg.dataset.lpLaps),
        // Each lane's take as drawn (its curve, unclassed and unfilled), and the shared playhead.
        curves: all(':scope > path[fill="none"]:not([class*="lp-"])').map((p) => p.getAttribute('d')),
        head: all(':scope > line[stroke-width="1.5"]').map((l) => num(l, 'x1')).at(-1) ?? NaN,
        flash: Math.max(0, ...all('.lp-flash').map((r) => num(r, 'opacity'))),
        trail: all('.lp-trail').map((r) => num(r, 'x')),
        played: all('.lp-played').map((p) => p.getBBox().width),
        lamps: all('.lp-lamp').length, lit: all('.lp-lamp').findIndex((c) => c.dataset.lit === '1'),
        glows: all('.lp-bead-glow').map((c) => num(c, 'r')),
        readouts: all('.lp-readout').map((x) => x.textContent.trim()),
        sparks: all('.lp-spark').length,
        levels: all('.lp-level').map((r) => num(r, 'height')),
        rim: all('.lp-rec-rim').length, pen: all('.lp-pen').length, stroke: all('.lp-pen-stroke').length,
        ghost: all('.lp-ghost').length,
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

/** Press in a lane of a looper in Preview and draw across it, holding, then let go (or not). */
async function record(id, lane, { release = true } = {}) {
  const b = await page.locator(`${inPreview(id)} svg.looper`).first().boundingBox();
  const laneH = (b.height - 16 - 6) / 2;
  const y = b.y + 8 + lane * (laneH + 6) + laneH / 2;
  await page.mouse.move(b.x + 20, y);
  await page.mouse.down();
  for (let i = 1; i <= 16; i += 1) {
    await page.mouse.move(b.x + 20 + ((b.width - 40) * i) / 16, y + Math.sin(i / 2.5) * laneH * 0.35);
    await wait(30);
  }
  if (release) await page.mouse.up();
}
const ONLY = String(process.env.LOOPER_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Draw, ids.Shapes], 800, 60, onCanvas);
    check('No Demo draws on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => s.demo === '' && s.curves.join() === run[0].curves.join() && !s.pen));
    });
    await kit.wire();
    const run = await sampleDemo(kit, sample, [ids.Draw, ids.Shapes], 4000);
    await shot('looper-1-demo');
    const sent = await kit.sent();
    check('Demo: takes drawn a lane at a time by a hand of its own; takes turning from shape to shape', () => {
      assert.ok(run[0].every((s) => s.demo === 'draw' && !s.rec), 'drawn, not recorded');
      assert.ok(new Set(run[0].map((s) => s.curves[0])).size > 10, 'the first lane drawn');
      assert.ok(run[1].every((s) => s.demo === 'shapes') && new Set(run[1].map((s) => s.curves.join())).size > 10, 'turning');
    });
    check('Demo: nothing is sent while it draws', () => assert.deepEqual(sent, []));
    await record(ids.Draw, 1, { release: false });
    const holding = await sample([ids.Draw], 300, 50);
    await kit.armHand();
    await page.mouse.up();
    const back = await sample([ids.Draw], 2800, 80);
    const handAt = await kit.lastHand();
    check('Demo: a hand that records takes over, and two seconds after it lets go the Demo draws again', () => {
      assert.ok(holding[0].every((s) => s.rec && s.demo === ''), JSON.stringify(holding[0][0]));
      assert.ok(back[0].filter((s) => s.at - handAt < 1500).every((s) => s.demo === '') && back[0].at(-1).demo === 'draw');
    });
  }

  if (want('loop')) {
    ids = await open('Loop');
    // On the page's own clock, as the Demo is: a page at 4x CPU, drawing about every 100 ms, saw one lap in 6 s, not two
    // (2026-12-27). Paused and stepped, every frame is drawn and read however slow the page is.
    const run = await sampleDemo(kit, sample, [ids.LapFlash, ids.Trail, ids.PlayedLit, ids.LapLamps], 6000, 25);
    await shot('looper-2-loop');
    check('Loop: the laps counted as the loop comes round, the lanes flashing each lap', () => {
      assert.ok(run[0].at(-1).laps >= 2, `${run[0].at(-1).laps} laps`);
      assert.ok(run[0].some((s) => s.flash > 0.1) && run[0].some((s) => s.flash === 0));
    });
    check('Loop: a wash behind the playhead, moving with it', () => {
      assert.ok(run[1].every((s) => s.trail.length >= 16), `${run[1][0].trail.length} slices`);
      assert.ok(new Set(run[1].map((s) => Math.round(s.trail[0]))).size > 20);
    });
    check('Loop: the part played this lap lit, growing and starting again', () => {
      const widths = run[2].map((s) => s.played[0] ?? 0);
      assert.ok(Math.max(...widths) > 150, `${Math.max(...widths)}`);
      assert.ok(widths.some((w, i) => i && w < widths[i - 1] - 100), 'and again');
    });
    check('Loop: four lamps along the foot, lit in turn by the laps', () => {
      assert.ok(run[3].every((s) => s.lamps === 4));
      assert.ok(new Set(run[3].map((s) => s.lit)).size >= 3);
    });
  }

  if (want('curve')) {
    ids = await open('Curve');
    // On the page's own clock, as the Demo is: a page at 4x CPU, drawing about every 100 ms, saw a lane's level at six heights or fewer
    // (2026-12-27). Paused and stepped, every frame is drawn and read however slow the page is.
    const run = await sampleDemo(kit, sample, [ids.BeadGlow, ids.Readout, ids.Peaks, ids.Level], 3500, 25);
    await shot('looper-3-curve');
    check('Curve: the bead glows as high as the take is', () => {
      assert.ok(run[0].every((s) => s.glows.length === 2));
      const r = run[0].map((s) => s.glows[0]);
      assert.ok(Math.max(...r) - Math.min(...r) > 3);
    });
    check('Curve: each lane\'s value at the playhead, as a number', () => {
      assert.ok(run[1].every((s) => s.readouts.length === 2 && s.readouts.every((x) => /^[01]\.\d\d$/.test(x))));
      assert.ok(new Set(run[1].map((s) => s.readouts[0])).size > 10);
    });
    check('Curve: a spark where a take turns, as the playhead passes, and gone', () => {
      assert.ok(run[2].some((s) => s.sparks > 0) && run[2].some((s) => s.sparks === 0));
    });
    check('Curve: a level at each lane\'s end, what it sends', () => {
      assert.ok(run[3].every((s) => s.levels.length === 2));
      assert.ok(new Set(run[3].map((s) => Math.round(s.levels[1]))).size > 6);
    });
  }

  if (want('record')) {
    ids = await open('Record');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.RecGlow, ids.Pen, ids.TakeSwap], 5000, 25);
    await shot('looper-4-record');
    check('Record: the lane the Demo\'s hand records rimmed in red, then not', () => {
      assert.ok(run[0].some((s) => s.rim === 1) && run[0].some((s) => s.rim === 0));
    });
    check('Record: its pen and its last stroke', () => {
      assert.ok(run[1].some((s) => s.pen === 1 && s.stroke >= 5) && run[1].some((s) => s.pen === 0));
    });
    check('Record: the take it replaced fades as it lets go', () => {
      assert.ok(run[2].some((s) => s.ghost > 0) && run[2].some((s) => s.ghost === 0));
    });
    await record(ids.TakeSwap, 0, { release: false });
    const hand = (await sample([ids.TakeSwap, ids.RecGlow], 10, 10));
    await page.mouse.up();
    const after = await sample([ids.TakeSwap], 600, 20);
    check('Record: a real hand records a take, and the take it replaced fades as it lets go', () => {
      assert.ok(hand[0][0].rec && hand[0][0].demo === '', JSON.stringify(hand[0][0]));
      assert.ok(after[0].some((s) => s.ghost > 0) && !after[0][0].rec);
    });
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole looper; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1).moving));
      assert.ok(attention.every((run) => run.every((s) => s.demo === '')));
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Loop');
    await kit.preview(true);
    const loop = await sample([ids.LapFlash, ids.Trail, ids.PlayedLit, ids.LapLamps], 1500, 60);
    ids = await open('Curve');
    await kit.preview(true);
    const curve = await sample([ids.Readout, ids.Level, ids.Peaks], 1500, 60);
    ids = await open('Demo');
    await kit.preview(true);
    const demo = await sample([ids.Draw, ids.Shapes], 1200, 60);
    check('Reduced motion: no Demo, no flash, no trail, no spark; the part played, the numbers, the levels and the lamps are there', () => {
      assert.ok(loop[0].every((s) => s.flash === 0) && loop[1].every((s) => !s.trail.length));
      assert.ok(loop[2].some((s) => s.played.length === 2) && loop[3].every((s) => s.lamps === 4));
      assert.ok(curve[0].every((s) => s.readouts.length === 2) && curve[1].every((s) => s.levels.length === 2) && curve[2].every((s) => !s.sparks));
      for (const run of demo) assert.ok(run.every((s) => s.demo === '' && s.curves.join() === run[0].curves.join()));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('looperShowcase: all checks passed');
} finally {
  await kit.close();
}
