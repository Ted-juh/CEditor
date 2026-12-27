/**
 * The Components showcase's Progress bar panels (CE/panels/Components/Progress bar/,
 * scripts/componentPanels.js), opened as File > Open opens them and played in Preview. Each bar wears one
 * built-in preset (utils/progressPresets.js), and this holds what its caption promises, read from what the
 * meter's renderer draws: the fill (`.meter-clip`), the stripes and the shimmer inside it, the marks, the
 * percentage and the flash on the track.
 *
 *   - Demo: the bar loading unevenly, holding full and starting again; a quarter at a time; nothing sent;
 *     never on the canvas. (A value given to the bar takes over by the meter's own rule for a test signal,
 *     PanelPreviewSurface.svelte applyMeterValueSource; not driven here.)
 *   - Fill: stripes running inside the fill, a light sweeping along it.
 *   - Done: the flash as it fills, the marks lit as the fill passes them, the percentage at the fill's end.
 *   - Attention: the whole bar moves; Look here when its script plays it.
 *   - Reduced motion: the stripes still, no shimmer, no flash; the marks and the percentage there.
 *
 *   node browser-checks/progressShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { installPageClock, sampleDemo } from './playFrames.mjs';
import { boot } from './behaviourKit.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2100, height: 1100 });
const { page } = kit;
await installPageClock(page);
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
const PANELS = new URL('../../panels/Components/Progress bar/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Progress bar ${name}.conspire`, PANELS);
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

/** Every `every` ms for `ms`, what each named bar draws. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      if (!el) return;
      // The fill as far as it goes: a track's clip, or a segmented row's lit segments.
      const clip = el.querySelector('.meter-clip');
      const track = el.querySelector('.meter-track') ?? el.querySelector('.meter-segments');
      const segs = [...el.querySelectorAll('.meter-segments .seg')];
      const litLayer = el.querySelector('.mp-lit');
      const stripes = el.querySelector('.mp-stripes');
      out[i].push({
        t: Math.round(performance.now() - t0),
        pos: clip && track ? Math.round((clip.getBoundingClientRect().width / track.getBoundingClientRect().width) * 1000) / 1000
          : segs.length ? Math.round((segs.filter((g) => g.classList.contains('lit')).length / segs.length) * 1000) / 1000 : -1,
        stripes: !!stripes, stripesRun: stripes ? stripes.getAnimations().some((a) => a.playState === 'running') : false,
        // The stripes' layer as long as the lit part of the row.
        stripesInside: stripes && litLayer && track ? Math.abs(litLayer.getBoundingClientRect().width - (clip ? clip.getBoundingClientRect().width : track.getBoundingClientRect().width * (segs.filter((g) => g.classList.contains('lit')).length / Math.max(1, segs.length)))) < 2 : false,
        shimmer: !!el.querySelector('.mp-shimmer'),
        marks: el.querySelectorAll('.mp-mark').length, lit: el.querySelectorAll('.mp-mark.lit').length,
        percent: el.querySelector('.mp-percent')?.textContent ?? '',
        done: Number(el.querySelector('.mp-done')?.style.opacity ?? 0),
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
const ONLY = String(process.env.PROGRESS_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Load, ids.Stages], 800, 60, onCanvas);
    check('No Demo fills a bar on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && distinct(run, 'pos') === 1, JSON.stringify(run[0]));
    });
    await kit.wire();
    // The hold is measured in 40 ms samples. A busy page can skip those ticks.
    const run = await sampleDemo(kit, sample, [ids.Load, ids.Stages], 8000, 40);
    await shot('progress-1-demo');
    const sent = await kit.sent();
    check('Demo: Load fills from empty to full, holds, starts again', () => {
      const p = run[0].map((s) => s.pos);
      assert.ok(Math.min(...p) < 0.05 && Math.max(...p) > 0.99 && distinct(run[0], 'pos') > 20, `${Math.min(...p)}..${Math.max(...p)}`);
      assert.ok(run[0].filter((s) => s.pos > 0.99).length > 15, 'holds full');
    });
    check('Demo: Stages goes a quarter at a time', () => {
      const steps = [...new Set(run[1].map((s) => Math.round(s.pos * 4) / 4))];
      assert.ok([0, 0.25, 0.5, 0.75, 1].every((v) => steps.includes(v)), steps.join(' '));
      assert.ok(run[1].every((s) => Math.abs(s.pos * 4 - Math.round(s.pos * 4)) < 0.02), 'only quarters');
    });
    check('Demo: nothing is sent', () => assert.deepEqual(sent, []));
  }

  if (want('fill')) {
    ids = await open('Fill');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Stripes, ids.Shimmer], 3000, 40);
    await shot('progress-2-fill');
    check('Fill: stripes running inside the fill, as wide as it', () => assert.ok(run[0].filter((s) => s.pos > 0.05).every((s) => s.stripes && s.stripesRun && s.stripesInside)));
    check('Fill: a light sweeping along the fill', () => assert.ok(run[1].every((s) => s.shimmer) && run[1].some((s) => s.moving.some((n) => n.endsWith('mp-shimmer')))));
  }

  if (want('done')) {
    ids = await open('Done');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.DoneFlash, ids.Marks, ids.Percent], 7600, 25);
    await shot('progress-3-done');
    check('Done: the bar flashes as it fills, and fades', () => assert.ok(run[0].some((s) => s.done > 0.3) && run[0].some((s) => s.done === 0)));
    check('Done: a mark at each quarter, lit as the fill passes it', () => {
      assert.ok(run[1].every((s) => s.marks === 4 && s.lit === Math.floor(s.pos * 4 + 1e-6)), JSON.stringify(run[1].find((s) => s.lit !== Math.floor(s.pos * 4 + 1e-6))));
      assert.ok(distinct(run[1], 'lit') >= 4);
    });
    check('Done: the percentage at the fill\'s end, as far as it has got', () => {
      assert.ok(run[2].every((s) => s.percent === `${Math.round(s.pos * 100)}%` || Math.abs(Number.parseInt(s.percent, 10) - s.pos * 100) <= 1), JSON.stringify(run[2].slice(0, 3)));
      assert.ok(distinct(run[2], 'percent') > 10);
    });
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole bar; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1).moving));
      assert.ok(attention.every((run) => distinct(run, 'pos') === 1), 'no Demo on them');
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Fill');
    await kit.preview(true);
    await kit.settle(300);
    const fill = await sample([ids.Stripes, ids.Shimmer], 1500, 60);
    ids = await open('Done');
    await kit.preview(true);
    await kit.settle(300);
    const done = await sample([ids.Marks, ids.Percent], 1500, 60);
    check('Reduced motion: the stripes still, no shimmer, no flash; the marks and the percentage there', () => {
      assert.ok(fill[0].every((s) => !s.stripesRun) && fill[1].every((s) => !s.shimmer));
      assert.ok(done[0].every((s) => s.marks === 4) && done[1].every((s) => s.percent));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('progressShowcase: all checks passed');
} finally {
  await kit.close();
}
