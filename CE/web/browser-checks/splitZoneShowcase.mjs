/**
 * The Components showcase's Split Zone panels (CE/panels/Components/Split Zone/, scripts/componentPanels.js),
 * opened as File > Open opens them and played in Preview. Each splitter wears one built-in preset
 * (utils/splitZonePresets.js), and this holds what its caption promises, read from what the drawing says
 * (`data-sz-demo`, `data-sz-held`, `data-sz-note`, `data-sz-split`) and what it draws:
 *
 *   - Demo: notes played across the zones by a hand of its own, and the split dragged back and forth;
 *     nothing sent while they move; a key pressed takes over, and two seconds after it is let go the Demo
 *     plays again; none of it on the editor's canvas.
 *   - Route: a line from each key to its zone, the band flashing, the channel thrown, where it lands.
 *   - Zones: the split points marked, the keys tinted, each band's count.
 *   - Attention: the whole splitter moves; Look here when its script plays it.
 *   - Reduced motion: no Demo, no flash; the edges and the tint are there.
 *
 *   node browser-checks/splitZoneShowcase.mjs [screenshot-dir]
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
const PANELS = new URL('../../panels/Components/Split Zone/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Split Zone ${name}.conspire`, PANELS);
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
      const svg = el?.querySelector('svg.split');
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      const num = (n, a) => Number(n.getAttribute(a));
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        demo: svg.dataset.szDemo, held: svg.dataset.szHeld === '1', note: svg.dataset.szNote, split: svg.dataset.szSplit,
        lines: all('.szm-route').length, flash: all('.szm-flash').length,
        thrown: all('.szm-thrown').map((t) => t.textContent.trim()), landing: all('.szm-landing').length,
        edges: all('.szm-edge').length, tint: all('.szm-tint').length, counts: all('.szm-count').map((t) => t.textContent.trim()),
        hand: all('.szm-hand').length,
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

/** Press a key near the middle of a splitter in Preview, low on it (a white key's own part), and let go (or not). */
async function drag(id, { release = true } = {}) {
  const [x, y] = await page.evaluate((sel) => {
    const keys = [...document.querySelectorAll(`${sel} svg.split > rect[rx="2"]`)];
    const r = keys[Math.floor(keys.length / 2)].getBoundingClientRect();
    return [r.x + r.width / 2, r.y + r.height * 0.85];
  }, inPreview(id));
  await page.mouse.move(x, y);
  await page.mouse.down();
  await wait(60);
  if (release) await page.mouse.up();
}
const distinct = (run, key) => new Set(run.map((s) => JSON.stringify(s[key]))).size;
const ONLY = String(process.env.SPLIT_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Play, ids.Split], 800, 60, onCanvas);
    check('No Demo moves a splitter on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => s.demo === '' && s.note === '' && distinct(run, 'split') === 1));
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    const run = await sample([ids.Play, ids.Split], 7000, 40);
    await shot('splitzone-1-demo');
    const sent = await kit.sent();
    check('Demo: notes played across the zones by a hand of its own', () => {
      const notes = [...new Set(run[0].map((s) => s.note).filter(Boolean).map(Number))];
      const split = Number(run[0][0].split);
      assert.ok(run[0].every((s) => s.demo === 'play') && run[0].some((s) => s.hand) && notes.some((n) => n <= split) && notes.some((n) => n > split), `${notes.join(' ')} about ${split}`);
    });
    check('Demo: the split dragged back and forth', () => {
      const at = [...new Set(run[1].map((s) => Number(s.split)))];
      assert.ok(run[1].every((s) => s.demo === 'split' && s.hand) && at.length >= 6 && Math.max(...at) - Math.min(...at) >= 8, at.join(' '));
    });
    check('Demo: nothing is sent while it moves', () => assert.deepEqual(sent, []));
    await drag(ids.Play, { release: false });
    const holding = await sample([ids.Play], 300, 50);
    await kit.armHand();
    await page.mouse.up();
    const back = await sample([ids.Play], 2800, 80);
    const handAt = await kit.lastHand();
    check('Demo: a key pressed takes over, and two seconds after it is let go the Demo plays again', () => {
      assert.ok(holding[0].every((s) => s.held && s.demo === ''), JSON.stringify(holding[0][0]));
      assert.ok(back[0].filter((s) => s.at - handAt < 1500).every((s) => s.demo === '') && back[0].at(-1).demo === 'play');
    });
  }

  if (want('route')) {
    ids = await open('Route');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Lines, ids.BandFlash, ids.ChannelThrown, ids.Landing], 5000, 20);
    await shot('splitzone-2-route');
    check('Route: a line from each key held up to its zone, none between notes', () => assert.ok(run[0].every((s) => s.lines === (s.note ? s.note.split(' ').length : 0)) && run[0].some((s) => s.lines)));
    check('Route: the zone\'s band flashing as it takes a note, and not between', () => assert.ok(run[1].some((s) => s.flash) && run[1].some((s) => !s.flash)));
    check('Route: each zone\'s channel thrown up', () => {
      const words = new Set(run[2].flatMap((s) => s.thrown));
      assert.ok(words.has('ch1 −12') && words.has('ch2'), [...words].join(', '));
    });
    check('Route: where a transposed note lands, ringed (the bass zone\'s, an octave down)', () => assert.ok(run[3].some((s) => s.landing) && run[3].some((s) => !s.landing)));
  }

  if (want('zones')) {
    ids = await open('Zones');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Edges, ids.Tint, ids.Counts], 4000, 30);
    await shot('splitzone-3-zones');
    check('Zones: the split point marked', () => assert.ok(run[0].every((s) => s.edges === 1)));
    check('Zones: each zone\'s keys tinted', () => assert.ok(run[1].every((s) => s.tint === 2)));
    check('Zones: each band counting the notes it plays', () => {
      assert.ok(run[2].every((s) => s.counts.length === 2) && run[2].some((s) => s.counts.includes('1')) && run[2].some((s) => s.counts.every((c) => c === '0')));
    });
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole splitter; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1).moving));
      assert.ok(attention.every((run) => run.every((s) => s.demo === '')));
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Route');
    await kit.preview(true);
    const route = await sample([ids.BandFlash], 1200, 60);
    ids = await open('Zones');
    await kit.preview(true);
    const zones = await sample([ids.Edges, ids.Tint], 1000, 60);
    check('Reduced motion: no Demo, no flash; the edges and the tint are there', () => {
      assert.ok(route[0].every((s) => s.demo === '' && !s.flash && s.note === ''));
      assert.ok(zones[0].every((s) => s.edges === 1) && zones[1].every((s) => s.tint === 2));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('splitZoneShowcase: all checks passed');
} finally {
  await kit.close();
}
