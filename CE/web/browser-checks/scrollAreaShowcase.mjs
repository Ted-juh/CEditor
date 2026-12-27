/**
 * The Components showcase's Scroll area panels (CE/panels/Components/Scroll area/, scripts/
 * componentPanels.js), opened as File > Open opens them and played in Preview. Each area wears one built-in
 * preset (utils/scrollPresets.js) and holds twelve patch names, more than fits; Content's and Bar's (but
 * Hint's) are browsed by a Demo. This holds what each caption promises, read from where the content is drawn
 * (the layer holding the rows), the clip's mask, the thumb the renderer draws, and what ScrollMotion.svelte
 * draws over it.
 *
 *   - Content: gliding between the stops a Browse jumps to; giving past an end and springing back; fading at
 *     an edge with more past it.
 *   - Bar: the thumb lit while it moves, over the thumb; how far it has got; a chevron until it is scrolled.
 *   - Demo: Browse a view at a time, Drift end to end; never on the canvas; the session never written; the
 *     wheel takes over, and a while after it carries on.
 *   - Attention: the whole area moves; Look here when its script plays it.
 *   - Reduced motion: no Demo, no glide or spring, the chevron still; the fade and the readout still say
 *     where it is.
 *
 *   node browser-checks/scrollAreaShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2100, height: 1100 });
const { page } = kit;
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const PANELS = new URL('../../panels/Components/Scroll area/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };
// Twelve rows 26 apart, 22 high, from 6 down, in an area 132 high: 314 of content, 182 to scroll.
const MAX = 6 + 11 * 26 + 22 - 132;
const STOPS = [0, 132 * 0.8, MAX];

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Scroll area ${name}.conspire`, PANELS);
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

/** Every `every` ms for `ms`, what each named area draws. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      if (!el) return;
      const scm = el.querySelector(':scope .scm');
      const clip = el.querySelector(':scope > .children-clip');
      const layer = clip?.querySelector(':scope > .children-origin');
      const thumb = el.querySelector('svg.scroll rect[rx="3"]');
      const lit = scm?.querySelector('.scm-thumb');
      const hint = scm?.querySelector('.scm-hint');
      out[i].push({
        t: Math.round(performance.now() - t0),
        live: !!scm,
        playing: scm?.dataset.scrollPlaying === '1',
        y: layer ? -Number.parseFloat(layer.style.top) : 0,
        mask: clip ? (clip.style.maskImage || clip.style.webkitMaskImage || '') : '',
        thumbY: thumb ? Number(thumb.getAttribute('y')) : null,
        lit: lit ? Number(getComputedStyle(lit).opacity) : 0,
        litY: lit ? Number.parseFloat(lit.style.top) : null,
        readout: scm?.querySelector('.scm-readout')?.textContent ?? '',
        readoutOn: scm?.querySelector('.scm-readout') ? Number(getComputedStyle(scm.querySelector('.scm-readout')).opacity) : 0,
        hint: !!hint,
        hintMoves: hint ? hint.getAnimations().some((a) => a.playState === 'running') : false,
        running: el.getAnimations({ subtree: true }).filter((a) => a.playState === 'running' && !a.effect?.target?.closest?.('.children-clip, .scm')).length,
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

const ONLY = String(process.env.SCROLL_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);
const near = (a, b, d = 1) => Math.abs(a - b) <= d;
const atStop = (y) => STOPS.some((s) => near(y, s, 0.6));
/** The wheel over an area, `dy` down. */
async function wheel(id, dy) {
  const b = await kit.box(id);
  await page.mouse.move(b.x + b.w / 2, b.y + b.h / 2);
  await page.mouse.wheel(0, dy);
}

try {
  let ids = {};
  if (want('content')) {
    ids = await open('Content');
    await kit.preview(true);
    const run = await sample([ids.Glide, ids.Spring, ids.Fade], 6900, 25);
    await shot('scroll-1-content');
    check('Content: each is browsed by its Demo, down to the end and back', () => {
      for (const r of run) assert.ok(r.some((s) => near(s.y, MAX, 2)) && r.some((s, i) => i > 0 && s.y < r[i - 1].y - 5), JSON.stringify(r.filter((_, i) => i % 20 === 0).map((s) => s.y)));
    });
    check('Content: Glide passes through places between the stops; the others jump to them', () => {
      assert.ok(run[0].filter((s) => !atStop(s.y)).length > 6, 'glides');
      assert.ok(run[2].every((s) => atStop(s.y)), JSON.stringify(run[2].filter((s) => !atStop(s.y)).slice(0, 3)));
    });
    check('Content: Spring gives past the end it reaches and comes back', () => {
      const past = run[1].filter((s) => s.y > MAX + 3);
      assert.ok(past.length >= 2 && Math.max(...past.map((s) => s.y)) < MAX + 20, JSON.stringify(past.map((s) => s.y)));
      assert.ok(run[1].filter((s) => s.y < -3).length >= 1, 'and past the top on the way back');
    });
    check('Content: Fade at the edges with more past them', () => {
      for (const s of run[2]) {
        // The browser drops `to bottom`, the default, as it reads the mask back.
        const top = /gradient\((to bottom, )?transparent/.test(s.mask);
        const bottom = /transparent 100%\)/.test(s.mask);
        assert.equal(top, s.y > 0.5, `${s.y} ${s.mask}`);
        assert.equal(bottom, s.y < MAX - 0.5, `${s.y} ${s.mask}`);
      }
      assert.ok(run[0].every((s) => !s.mask), 'only where asked');
    });
  }

  if (want('bar')) {
    ids = await open('Bar');
    await kit.preview(true);
    const run = await sample([ids.Light, ids.Readout, ids.Hint], 4800, 30);
    await shot('scroll-2-bar');
    check('Bar: the thumb lit over the thumb as it moves, and dark between', () => {
      const lit = run[0].filter((s) => s.lit > 0.05);
      assert.ok(lit.length >= 4 && lit.every((s) => near(s.litY, s.thumbY, 1)), JSON.stringify(lit.slice(0, 3)));
      assert.ok(run[0].some((s) => s.lit === 0));
    });
    check('Bar: how far it has got, in the corner, as it moves', () => {
      const shown = run[1].filter((s) => s.readoutOn > 0.05);
      assert.ok(shown.length >= 4 && shown.every((s) => s.readout === `${Math.round((s.y / MAX) * 100)}%`), JSON.stringify(shown.slice(0, 3)));
      assert.ok(shown.some((s) => s.readout === '100%'));
    });
    check('Bar: a chevron bobbing at the foot while there is more and it has not been scrolled', () => {
      assert.ok(run[2].every((s) => s.hint && s.hintMoves && s.y === 0 && !s.playing));
    });
    await wheel(ids.Hint, 120);
    await kit.settle(400);
    const after = await sample([ids.Hint], 600, 60);
    check('Bar: scrolled by a real wheel, the chevron goes', () => {
      assert.ok(after[0].every((s) => !s.hint && s.y > 0), JSON.stringify(after[0][0]));
    });
  }

  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Browse, ids.Drift], 900, 60, onCanvas);
    check('No Demo moves a scroll area on the editor\'s canvas', () => {
      assert.ok(editing.every((r) => r.length > 5 && r.every((s) => !s.live && s.y === 0)));
    });
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Browse, ids.Drift], 6000, 40);
    await shot('scroll-3-demo');
    check('Demo: Browse a view at a time, as a page key would; Drift end to end', () => {
      assert.ok(run[0].every((s) => atStop(s.y)) && STOPS.every((stop) => run[0].some((s) => near(s.y, stop, 0.6))), JSON.stringify(run[0].filter((_, i) => i % 15 === 0).map((s) => s.y)));
      const ys = run[1].map((s) => s.y);
      assert.ok(new Set(ys.map(Math.round)).size > 40 && Math.max(...ys) > MAX - 30, 'continuous, toward the end');
    });
    const session = await kit.session(ids.Browse);
    check('Demo: drawn only: the session\'s position never written', () => assert.equal(session?.scrollOffset, undefined, JSON.stringify(session?.scrollOffset)));
    await wheel(ids.Drift, 48);
    const held = await sample([ids.Drift], 1500, 60);
    const written = await kit.session(ids.Drift);
    const back = await sample([ids.Drift], 2600, 60);
    check('Demo: a real wheel takes it over: the position written, held; a while after, it carries on', () => {
      assert.ok(written?.scrollOffset?.y > 0, JSON.stringify(written?.scrollOffset));
      assert.ok(held[0].slice(2).every((s) => !s.playing && near(s.y, written.scrollOffset.y, 0.6)), JSON.stringify(held[0].map((s) => [s.playing, s.y])));
      assert.ok(back[0].some((s) => s.playing) && back[0].some((s) => !near(s.y, written.scrollOffset.y, 2)));
    });
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole area; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.running > 0), JSON.stringify(run.at(-1)));
      assert.ok(attention.every((run) => run.every((s) => !s.live && s.y === 0)), 'no Scroll motion on them');
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Content');
    await kit.preview(true);
    const content = await sample([ids.Glide, ids.Fade], 2400, 80);
    ids = await open('Bar');
    await kit.preview(true);
    const bar = await sample([ids.Readout, ids.Hint], 1500, 80);
    check('Reduced motion: no Demo, nothing moves; the fade, the readout and the chevron still say where it is', () => {
      assert.ok([...content, ...bar].every((r) => r.every((s) => !s.playing && s.y === 0)));
      assert.ok(content[1].every((s) => /transparent 100%\)/.test(s.mask)));
      assert.ok(bar[0].every((s) => s.readout === '0%' && s.readoutOn === 1));
      assert.ok(bar[1].every((s) => s.hint && !s.hintMoves));
    });
    ids = await open('Content');
    await kit.preview(true);
    await wheel(ids.Glide, 96);
    const moved = await sample([ids.Glide], 400, 40);
    check('Reduced motion: the wheel still scrolls it, there at once, no glide', () => {
      assert.ok(moved[0].length > 3 && moved[0].every((s) => s.y > 0 && s.y === moved[0][0].y), JSON.stringify(moved[0].map((s) => s.y)));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('scrollAreaShowcase: all checks passed');
} finally {
  await kit.close();
}
