/**
 * The Components showcase's Panic panels (CE/panels/Components/Panic/, scripts/componentPanels.js), opened
 * as File > Open opens them and played in Preview. Each button wears one built-in preset
 * (utils/panicPresets.js), and this holds what its caption promises, read from what the drawing says
 * (`data-pn-demo`, `data-pn-held`, `data-pn-fired`) and what it draws:
 *
 *   - Demo: a fire drill, the button pressed now and then by a hand of its own; nothing sent while it
 *     drills; a real press takes over (and is sent), and two seconds after it the Drill resumes; none of
 *     it on the editor's canvas.
 *   - Alarm: hazard stripes running round, a beacon glowing, a tick for each channel it reaches.
 *   - Fire: a shockwave as it fires, the channels lit in turn, a tick and "sent" after.
 *   - Attention: the whole button moves; Look here when its script plays it.
 *   - Reduced motion: no Drill, no stripes running; the scope's ticks are there.
 *
 *   node browser-checks/panicShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2100, height: 1100 });
const { page } = kit;
await page.clock.install();
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
const PANELS = new URL('../../panels/Components/Panic/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Panic ${name}.conspire`, PANELS);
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
      const svg = el?.querySelector('svg.panic');
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      const num = (n, a) => Number(n.getAttribute(a));
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        demo: svg.dataset.pnDemo, held: svg.dataset.pnHeld === '1', fired: svg.dataset.pnFired === '1',
        hazard: svg.querySelector('.pnm-hazard')?.getAttribute('stroke-dashoffset') ?? '', beacon: svg.querySelector('.pnm-beacon')?.getAttribute('stroke-opacity') ?? '',
        ticks: all('.pnm-tick').length, lit: all('.pnm-tick-lit').length, shock: all('.pnm-shock').length, sent: all('.pnm-sent').length,
        hand: all('.pnm-hand').length,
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

/** Press a button in Preview, and let go (or not). */
async function drag(id, { release = true } = {}) {
  const b = await page.locator(`${inPreview(id)} svg.panic`).first().boundingBox();
  await page.mouse.move(b.x + b.width / 2, b.y + b.height / 2);
  await page.mouse.down();
  await wait(60);
  if (release) await page.mouse.up();
}
const distinct = (run, key) => new Set(run.map((s) => JSON.stringify(s[key]))).size;
const ONLY = String(process.env.PANIC_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Drill], 800, 60, onCanvas);
    check('No Drill on the editor\'s canvas', () => assert.ok(editing[0].length > 5 && editing[0].every((s) => s.demo === '' && !s.fired && !s.hand)));
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    const run = await sample([ids.Drill], 7500, 30);
    await shot('panic-1-demo');
    const sent = await kit.sent();
    check('Demo: the button pressed by a hand of its own, twice in seven seconds', () => {
      const presses = run[0].filter((s, k) => s.fired && !(run[0][k - 1]?.fired)).length;
      assert.ok(run[0].every((s) => s.demo === 'drill') && run[0].some((s) => s.hand) && presses >= 2, `${presses} presses`);
    });
    check('Demo: nothing is sent while it drills', () => assert.deepEqual(sent, []));
    // data-pn-held shows the 180 ms flash, even if the mouse stays down.
    // Pause before the press so delivering it cannot use up the flash.
    await page.clock.pauseAt(await page.evaluate(() => Date.now() + 1000));
    let holding;
    try {
      await drag(ids.Drill, { release: false });
      const recording = sample([ids.Drill], 200, 40);
      await page.clock.runFor(200);
      holding = await recording;
    } finally {
      await page.clock.resume();
    }
    await kit.armHand();
    await page.mouse.up();
    const back = await sample([ids.Drill], 3200, 80);
    const handAt = await kit.lastHand();
    check('Demo: a real press takes over, and two seconds after it the Drill resumes', () => {
      assert.ok(holding[0].some((s) => s.held && s.demo === ''), JSON.stringify(holding[0][0]));
      assert.ok(back[0].filter((s) => s.at - handAt < 1500).every((s) => s.demo === '') && back[0].at(-1).demo === 'drill');
    });
  }

  if (want('alarm')) {
    ids = await open('Alarm');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Hazard, ids.Beacon, ids.ScopeTicks], 3000, 30);
    await shot('panic-2-alarm');
    check('Alarm: hazard stripes running round the border', () => assert.ok(run[0].every((s) => s.hazard !== '') && distinct(run[0], 'hazard') > 10));
    check('Alarm: a beacon glowing and falling', () => assert.ok(run[1].every((s) => s.beacon !== '') && distinct(run[1], 'beacon') > 10));
    check('Alarm: sixteen ticks, one lit for the drums\' channel', () => assert.ok(run[2].every((s) => s.ticks === 16 && s.lit === 1)));
  }

  if (want('fire')) {
    ids = await open('Fire');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Shockwave, ids.Sweep, ids.SentTick], 7000, 20);
    await shot('panic-3-fire');
    const between = (r, key) => r.some((s) => s[key]) && r.some((s) => !s[key]);
    check('Fire: a shockwave as it fires, and gone', () => assert.ok(between(run[0], 'shock')));
    check('Fire: the channels lit one after another as it sends, and gone', () => {
      const lit = [...new Set(run[1].filter((s) => s.ticks).map((s) => s.lit))];
      assert.ok(lit.length >= 4 && lit.includes(16) && run[1].some((s) => !s.ticks), lit.join(' '));
    });
    check('Fire: a tick and "sent" after it fires, then gone', () => assert.ok(between(run[2], 'sent')));
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole button; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1).moving));
      assert.ok(attention.every((run) => run.every((s) => s.demo === '')));
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Alarm');
    await kit.preview(true);
    const alarm = await sample([ids.Hazard, ids.ScopeTicks], 1200, 60);
    ids = await open('Demo');
    await kit.preview(true);
    const demo = await sample([ids.Drill], 1200, 60);
    check('Reduced motion: no Drill, no stripes running; the scope\'s ticks are there', () => {
      assert.ok(alarm[0].every((s) => s.hazard === '') && demo[0].every((s) => s.demo === '' && !s.hand));
      assert.ok(alarm[1].every((s) => s.ticks === 16));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('panicShowcase: all checks passed');
} finally {
  await kit.close();
}
