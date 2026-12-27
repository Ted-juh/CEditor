/**
 * The Components showcase's Number and Range panels (CE/panels/Components/Number/ and Range/,
 * scripts/componentPanels.js), opened as File > Open opens them and played in Preview. Each spinner wears one
 * built-in preset (utils/spinnerPresets.js), and this holds what its caption promises, read from what is
 * drawn: the fields' numbers, the overlay (`.spm`: the stepper flash, the thrown change, the bar).
 *
 *   - Demo: the value counted up a few steps and back, or wandering; a Range's ends spreading and closing;
 *     nothing sent; a hand pressing it takes over, and a while after it lets go the Demo moves again; none
 *     of it on the canvas.
 *   - Count: the field flashing as the value changes, the old number floating away, an edge glowing the
 *     way it went (drawn round the field: in Preview it is a native field).
 *   - Step: the − or + the value went by flashing, the change thrown up, the bar to the value (or the span).
 *   - Attention: the whole spinner moves; Look here when its script plays it.
 *   - Reduced motion: no Demo, no flash, nothing thrown; the bar is there.
 *
 *   node browser-checks/spinnerShowcase.mjs [screenshot-dir]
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
const PANELS = new URL('../../panels/Components/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(folder, name) {
  await kit.preview(false);
  const path = new URL(`${folder}/${folder} ${name}.conspire`, PANELS);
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

/** Every `every` ms for `ms`, what each named spinner draws. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      if (!el) return;
      // In Preview each field is a native field a hand can type a number into: its value is the number.
      const field = (name) => { const part = el.querySelector(`.interactive-part[data-part-name="${name}"]`); const input = part?.querySelector('input'); return (input ? input.value : (part?.textContent ?? '')).replace(/\s+/g, ''); };
      const spm = el.querySelector('.spm');
      const fill = el.querySelector('.spm-bar-fill');
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        value: field('valueField'), low: field('lowField'), high: field('highField'),
        spm: !!spm, playing: spm?.dataset.spPlaying === '1',
        flash: el.querySelector('.spm-flash')?.dataset.spAt ?? '', thrown: el.querySelector('.spm-thrown')?.textContent ?? '',
        fieldFlash: Number(el.querySelector('.spm-field-flash')?.style.opacity ?? 0), old: el.querySelector('.spm-old')?.textContent ?? '',
        glow: el.querySelector('.spm-glow')?.dataset.spSide ?? '',
        barLeft: fill ? Number.parseFloat(fill.style.left) : -1, barWidth: fill ? Number.parseFloat(fill.style.width) : -1,
        moving: el.getAnimations({ subtree: true }).filter((a) => a.playState === 'running').map((a) => a.animationName ?? 'x'),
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

const distinct = (run, key) => new Set(run.map((s) => JSON.stringify(s[key]))).size;
const ONLY = String(process.env.SPINNER_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);
const changes = (run, key) => run.map((s) => s[key]).filter((v, k, all) => k === 0 || v !== all[k - 1]);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Number', 'Demo');
    const editing = await sample([ids.Count, ids.Wander], 800, 60, onCanvas);
    check('No Demo moves a Number on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => !s.spm) && distinct(run, 'value') === 1, JSON.stringify(run[0]));
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    const run = await sample([ids.Count, ids.Wander], 7000, 40);
    await shot('spinner-1-number-demo');
    const sent = await kit.sent();
    check('Number Demo: Count goes a step at a time up from its value and back down, round again', () => {
      const values = changes(run[0], 'value').map(Number);
      assert.ok(values.length >= 10, values.join(' '));
      assert.ok(values.slice(1).every((v, k) => Math.abs(v - values[k]) === 1), values.join(' '));
      assert.ok(Math.max(...values) === 126 && Math.min(...values) === 120, values.join(' '));
    });
    check('Number Demo: Wander takes a step of one to three either way, inside its bounds', () => {
      const values = changes(run[1], 'value').map(Number);
      assert.ok(values.length >= 8 && values.slice(1).every((v, k) => Math.abs(v - values[k]) >= 1 && Math.abs(v - values[k]) <= 3) && values.every((v) => v >= -24 && v <= 24), values.join(' '));
    });
    check('Number Demo: nothing is sent while it counts', () => assert.deepEqual(sent, []));
    const b = await page.locator(inPreview(ids.Count)).first().boundingBox();
    const before = run[0].at(-1).value;
    await page.mouse.move(b.x + b.width - 8, b.y + b.height / 2);
    await page.mouse.down();
    const held = await sample([ids.Count], 900, 60);
    await kit.armHand();
    await page.mouse.up();
    const back = await sample([ids.Count], 3600, 80);
    const handAt = await kit.lastHand();
    check('Number Demo: a hand pressing it takes over, and a while after it lets go the Demo counts again', () => {
      assert.ok(held[0].every((s) => !s.playing), JSON.stringify(held[0].map((s) => [s.playing, s.value])));
      assert.ok(back[0].filter((s) => s.at - handAt < 1500).every((s) => !s.playing) && back[0].some((s) => s.playing), `${before} ${JSON.stringify(back[0].map((s) => s.value))}`);
    });

    ids = await open('Range', 'Demo');
    await kit.preview(true);
    await kit.settle(300);
    const range = await sample([ids.Count, ids.Wander], 6000, 40);
    await shot('spinner-2-range-demo');
    check('Range Demo: Count spreads the ends a step each way and closes them; Wander moves each, low never past high', () => {
      const lows = changes(range[0], 'low').map(Number);
      const highs = changes(range[0], 'high').map(Number);
      assert.ok(lows.length >= 6 && highs.length >= 6 && Math.min(...lows) < 36 && Math.max(...highs) > 84 && Math.max(...lows) === 36 && Math.min(...highs) === 84, `${lows.join(' ')} / ${highs.join(' ')}`);
      assert.ok(range[1].every((s) => Number(s.low) <= Number(s.high)) && distinct(range[1], 'low') >= 3 && distinct(range[1], 'high') >= 3);
    });
  }

  if (want('count')) {
    for (const folder of ['Number', 'Range']) {
      ids = await open(folder, 'Count');
      await kit.preview(true);
      await kit.settle(300);
      const run = await sample([ids.FieldFlash, ids.OldValue, ids.EdgeGlow], 4200, 20);
      await shot(`spinner-3-${folder.toLowerCase()}-count`);
      const key = folder === 'Number' ? 'value' : 'low';
      check(`${folder} Count: the field flashes as the value changes, the old number floats away, an edge glows the way it went`, () => {
        assert.ok(run[0].some((s) => s.fieldFlash > 0.2) && run[0].some((s) => s.fieldFlash === 0) && distinct(run[0], key) >= 3);
        const olds = run[1].filter((s) => s.old);
        assert.ok(olds.length > 5 && olds.every((s, k) => Number.isFinite(Number(s.old))), JSON.stringify(olds.slice(0, 3)));
        const sides = new Set(run[2].map((s) => s.glow).filter(Boolean));
        assert.ok(sides.has('top') && sides.has('bottom'), [...sides].join(' '));
      });
    }
  }

  if (want('step')) {
    for (const folder of ['Number', 'Range']) {
      ids = await open(folder, 'Step');
      await kit.preview(true);
      await kit.settle(300);
      const run = await sample([ids.StepFlash, ids.Throw, ids.Bar], 4000, 20);
      await shot(`spinner-4-${folder.toLowerCase()}-step`);
      check(`${folder} Step: the − or + it went by flashes, the change is thrown up, the bar follows`, () => {
        assert.ok(run[0].some((s) => s.flash === 'increment') && run[0].some((s) => s.flash === 'decrement') && run[0].some((s) => !s.flash), [...new Set(run[0].map((s) => s.flash))].join(' '));
        const thrown = [...new Set(run[1].map((s) => s.thrown).filter(Boolean))];
        assert.ok(thrown.some((w) => /^\+\d$/.test(w)) && thrown.some((w) => /^−\d$/.test(w)), thrown.join(' '));
        if (folder === 'Number') assert.ok(distinct(run[2], 'barWidth') >= 3 && run[2].every((s) => s.barLeft === 0));
        else assert.ok(distinct(run[2], 'barLeft') >= 2 && run[2].every((s) => s.barWidth > 0));
      });
    }
  }

  if (want('attention')) {
    ids = await open('Number', 'Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole spinner; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1).moving));
      assert.ok(attention.every((run) => run.every((s) => !s.spm)), 'no spinner motion on them');
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Number', 'Step');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.StepFlash, ids.Bar], 1800, 60);
    check('Reduced motion: no Demo, no flash, nothing thrown; the bar is there', () => {
      assert.ok(run.every((r) => r.every((s) => !s.playing && !s.flash && !s.thrown)) && distinct(run[0], 'value') === 1);
      assert.ok(run[1].every((s) => s.barWidth >= 0));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('spinnerShowcase: all checks passed');
} finally {
  await kit.close();
}
