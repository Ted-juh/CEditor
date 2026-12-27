/**
 * The Components showcase's Shape panels (CE/panels/Components/Shape/, scripts/componentPanels.js), opened as
 * File > Open opens them and played in Preview. Each shape wears one built-in preset (utils/shapePresets.js),
 * and this holds what its caption promises, read from the SVG the Shape renderer draws: the path's classes
 * and its stroke's dash offset, the copies (trace, ripples, glow), the animations running, the kind.
 *
 *   - Line: the outline drawn on as the panel opens, and whole after; dashes marching; a trace running.
 *   - Body: turning about its centre; rings spreading; a glow breathing.
 *   - Demo: other kinds in turn and back to its own; never on the canvas; a change written to it takes over.
 *   - Attention: the whole shape moves; Look here when its script plays it.
 *   - Reduced motion: nothing runs, the outline whole.
 *
 *   node browser-checks/shapeShowcase.mjs [screenshot-dir]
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
const PANELS = new URL('../../panels/Components/Shape/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Shape ${name}.conspire`, PANELS);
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

/** Every `every` ms for `ms`, what each named shape draws. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      const svg = el?.querySelector('svg.shape');
      if (!svg) return;
      const p = svg.querySelector('.shape-path');
      out[i].push({
        t: Math.round(performance.now() - t0),
        kind: svg.dataset.shapeKind ?? '', playing: svg.dataset.shapePlaying === '1', moves: svg.classList.contains('shape-moves'),
        d: p?.getAttribute('d')?.length ?? 0,
        offset: p ? Number.parseFloat(getComputedStyle(p).strokeDashoffset) : 0,
        trace: !!svg.querySelector('.shape-trace'), ripples: svg.querySelectorAll('.shape-ripple').length, glow: !!svg.querySelector('.shape-glow'),
        running: el.getAnimations({ subtree: true }).filter((a) => a.playState === 'running').map((a) => String(a.animationName ?? '').replace(/^s-[^-]+-/, '')),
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
const ONLY = String(process.env.SHAPE_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);
const runs = (r, name) => r.some((s) => s.running.includes(name));

try {
  let ids = {};
  if (want('line')) {
    ids = await open('Line');
    await kit.preview(true);
    const run = await sample([ids.DrawOn, ids.March, ids.Trace], 3000, 25);
    await shot('shape-1-line');
    check('Line: the outline drawn on from nothing as the panel opens, and whole after', () => {
      const o = run[0].map((s) => s.offset);
      assert.ok(Math.max(...o) > 0.9 && run[0].at(-1).offset === 0 && runs(run[0], 'shape-draw'), o.slice(0, 8).join(' '));
    });
    check('Line: dashes marching round the outline; a trace running along it', () => {
      assert.ok(runs(run[1], 'shape-march') && distinct(run[1], 'offset') > 5);
      assert.ok(run[2].every((s) => s.trace) && runs(run[2], 'shape-trace'));
    });
  }

  if (want('body')) {
    ids = await open('Body');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Spin, ids.Ripple, ids.Glow], 2500, 50);
    await shot('shape-2-body');
    check('Body: turning, rings spreading, a glow breathing', () => {
      assert.ok(runs(run[0], 'shape-spin'));
      assert.ok(run[1].every((s) => s.ripples === 2) && runs(run[1], 'shape-ripple'));
      assert.ok(run[2].every((s) => s.glow) && runs(run[2], 'shape-glow'));
    });
  }

  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Morph], 800, 60, onCanvas);
    check('No Demo morphs a shape on the editor\'s canvas', () => assert.ok(editing[0].length > 5 && editing[0].every((s) => !s.playing && s.kind === 'ellipse')));
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Morph], 7600, 80);
    await shot('shape-3-demo');
    check('Demo: other kinds in turn, from its own and back to it', () => {
      const kinds = run[0].map((s) => s.kind).filter((k, i, all) => i === 0 || k !== all[i - 1]);
      assert.ok(kinds.length >= 5 && kinds.includes('star') && kinds.includes('hexagon') && kinds.filter((k) => k === 'ellipse').length >= 2, kinds.join(' '));
    });
    await kit.set(ids.Morph, { 'Shape.fillColour': 'FF2AC3A6' });
    const held = await sample([ids.Morph], 1500, 80);
    const back = await sample([ids.Morph], 3000, 80);
    check('Demo: a change written to the shape takes it over, and a while after the Demo morphs again', () => {
      assert.ok(held[0].every((s) => !s.playing && s.kind === 'ellipse'), JSON.stringify(held[0].map((s) => [s.playing, s.kind])));
      assert.ok(back[0].some((s) => s.playing));
    });
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole shape; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.running.length), JSON.stringify(run.at(-1).running));
      assert.ok(attention.every((run) => run.every((s) => !s.moves)), 'no Shape motion on them');
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Line');
    await kit.preview(true);
    const line = await sample([ids.DrawOn, ids.March], 1200, 60);
    ids = await open('Demo');
    await kit.preview(true);
    const demo = await sample([ids.Morph], 2000, 100);
    check('Reduced motion: nothing runs, the outline whole, no Morph', () => {
      assert.ok(line.every((r) => r.every((s) => !s.running.some((n) => n.startsWith('shape-')) && s.offset === 0)));
      assert.ok(demo[0].every((s) => !s.playing && s.kind === 'ellipse'));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('shapeShowcase: all checks passed');
} finally {
  await kit.close();
}
