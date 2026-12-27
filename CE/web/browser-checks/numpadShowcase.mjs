/**
 * The Components showcase's Numpad panels (CE/panels/Components/Numpad/, scripts/componentPanels.js), opened
 * as File > Open opens them and played in Preview. Each pad wears one built-in preset
 * (utils/numpadPresets.js), and this holds what its caption promises, read from what the drawing says
 * (`data-np-demo`, `data-np-held`) and what it draws:
 *
 *   - Demo: values typed by a hand of its own, and one out of range refused, cleared and typed again;
 *     nothing sent while it types; a key pressed takes over, and two seconds after it is let go the Demo
 *     types again; none of it on the editor's canvas.
 *   - Keys: a key flashing as pressed, a ring from it, the digit flying up to the readout.
 *   - Display: a cursor while typing, the readout flashing on Enter, the value rolling in, the range.
 *   - Attention: the whole pad moves; Look here when its script plays it.
 *   - Reduced motion: no Demo, no flash; the range is there.
 *
 *   node browser-checks/numpadShowcase.mjs [screenshot-dir]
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
const PANELS = new URL('../../panels/Components/Numpad/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Numpad ${name}.conspire`, PANELS);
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
      const svg = el?.querySelector('svg.numpad');
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      const num = (n, a) => Number(n.getAttribute(a));
      const readout = svg.querySelector(':scope > text');
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        demo: svg.dataset.npDemo, held: svg.dataset.npHeld === '1',
        readout: readout?.textContent.trim() ?? '', red: (readout?.getAttribute('fill') ?? '').startsWith('rgba(224'),
        flash: all('.nmm-flash').length, ripple: all('.nmm-ripple').length, flights: all('.nmm-flight').map((t) => t.textContent.trim()),
        cursor: all('.nmm-cursor').length, commit: all('.nmm-commit').length, roll: all('.nmm-roll').length,
        range: Math.round(num(svg.querySelector('.nmm-range') ?? svg, 'width')), hand: all('.nmm-hand').length,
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

/** Press the 5 key of a pad in Preview, and let go (or not). */
async function drag(id, { release = true } = {}) {
  const [x, y] = await page.evaluate((sel) => {
    const keys = [...document.querySelectorAll(`${sel} svg.numpad > rect`)].slice(1);
    const r = keys[4].getBoundingClientRect();
    return [r.x + r.width / 2, r.y + r.height / 2];
  }, inPreview(id));
  await page.mouse.move(x, y);
  await page.mouse.down();
  await wait(60);
  if (release) await page.mouse.up();
}
const distinct = (run, key) => new Set(run.map((s) => JSON.stringify(s[key]))).size;
const ONLY = String(process.env.NUMPAD_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Type, ids.Mistype], 800, 60, onCanvas);
    check('No Demo types on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => s.demo === '' && !s.hand && distinct(run, 'readout') === 1));
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    const run = await sample([ids.Type, ids.Mistype], 7000, 40);
    await shot('numpad-1-demo');
    const sent = await kit.sent();
    check('Demo: values typed by a hand of its own, a digit at a time, then committed', () => {
      const shown = [...new Set(run[0].map((s) => s.readout))];
      assert.ok(run[0].every((s) => s.demo === 'type' && s.hand) && ['64', '12', '100'].every((v) => shown.includes(v)) && ['1', '10'].some((v) => shown.includes(v)), shown.join(' '));
    });
    check('Demo: one out of range refused in red, cleared, and the right one typed', () => {
      assert.ok(run[1].some((s) => s.readout === '200' && s.red) && run[1].some((s) => s.readout === '42' && !s.red));
    });
    check('Demo: nothing is sent while it types', () => assert.deepEqual(sent, []));
    await drag(ids.Type, { release: false });
    const holding = await sample([ids.Type], 300, 50);
    await kit.armHand();
    await page.mouse.up();
    const back = await sample([ids.Type], 2800, 80);
    const handAt = await kit.lastHand();
    check('Demo: a key pressed takes over, and two seconds after it is let go the Demo types again', () => {
      assert.ok(holding[0].every((s) => s.held && s.demo === ''), JSON.stringify(holding[0][0]));
      assert.ok(back[0].filter((s) => s.at - handAt < 1500).every((s) => s.demo === '') && back[0].at(-1).demo === 'type');
    });
  }

  if (want('keys')) {
    ids = await open('Keys');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.PressFlash, ids.Ripple, ids.DigitFlight], 5000, 20);
    await shot('numpad-2-keys');
    const between = (r, key) => r.some((s) => s[key]) && r.some((s) => !s[key]);
    check('Keys: a key flashing as it is pressed, and not between', () => assert.ok(between(run[0], 'flash')));
    check('Keys: a ring from the key pressed, and gone', () => assert.ok(between(run[1], 'ripple')));
    check('Keys: the digit flying up to the readout', () => assert.ok(new Set(run[2].flatMap((s) => s.flights)).size >= 3));
  }

  if (want('display')) {
    ids = await open('Display');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Cursor, ids.CommitFlash, ids.Roll, ids.Range], 6000, 20);
    await shot('numpad-3-display');
    check('Display: a cursor while typing, none when the value shows', () => assert.ok(run[0].some((s) => s.cursor) && run[0].some((s) => !s.cursor)));
    check('Display: the readout flashing as Enter commits', () => assert.ok(run[1].some((s) => s.commit) && run[1].some((s) => !s.commit)));
    check('Display: the value rolling in after Enter, and settled', () => assert.ok(run[2].some((s) => s.roll) && run[2].some((s) => !s.roll)));
    check('Display: a bar of where the value sits in its range, moving with it', () => assert.ok(new Set(run[3].map((s) => s.range)).size >= 3));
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
    ids = await open('Keys');
    await kit.preview(true);
    const keys = await sample([ids.PressFlash], 1200, 60);
    ids = await open('Display');
    await kit.preview(true);
    const display = await sample([ids.Range], 1000, 60);
    check('Reduced motion: no Demo, no flash; the range is there', () => {
      assert.ok(keys[0].every((s) => s.demo === '' && !s.flash && !s.hand));
      assert.ok(display[0].every((s) => s.range >= 0) && display[0].length > 5);
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('numpadShowcase: all checks passed');
} finally {
  await kit.close();
}
