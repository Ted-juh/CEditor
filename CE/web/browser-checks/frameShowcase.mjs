/**
 * The Components showcase's Group and Container panels (CE/panels/Components/Group and Container/, scripts/
 * componentPanels.js), opened as File > Open opens them and played in Preview. Each frame wears one built-in
 * preset (utils/framePresets.js) and holds three knobs and a button, nothing bound. This holds what each
 * caption promises, read from what FrameMotion.svelte draws over the frame and from what it holds.
 *
 *   - Frame (Containers): a light running round the border; brackets drawn in at the corners; a glow breathing.
 *   - Inside (Groups): the frame lit while a hand is on a knob in it, and dark after; what it holds arriving
 *     one after another, in reading order, as the panel opens.
 *   - Demo: a ring going from control to control; never on the canvas; a hand on a knob takes over, and a
 *     while after it lets go, the ring carries on.
 *   - Attention: the whole frame moves; Look here when its script plays it.
 *   - Reduced motion: nothing moves, the brackets whole; the frame still lit while a hand is in it.
 *
 *   node browser-checks/frameShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2100, height: 1100 });
const { page } = kit;
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const PANELS = new URL('../../panels/Components/Group and Container/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; every control's id by name, nested ones too. */
async function open(file) {
  await kit.preview(false);
  const path = new URL(`${file}.conspire`, PANELS);
  const text = readFileSync(path, 'utf8');
  const ids = await page.evaluate(async ({ text, path }) => {
    const { deserializePanel } = await window.__ceImport('/src/CE_Application/stores/panelModel.js');
    const { addPanel } = await window.__ceImport('/src/CE_Application/stores/panels.js');
    const panel = deserializePanel(text, path, null);
    addPanel(panel);
    const ids = {};
    const walk = (list) => list.forEach((c) => {
      ids[c._children.Core.name] = c._children.Core.id;
      walk(Object.values(c._children.Children?._children ?? {}).filter((x) => x?._children?.Core));
    });
    walk(panel.controls);
    return ids;
  }, { text, path: decodeURIComponent(path.pathname) });
  await kit.settle(600);
  const trust = page.getByRole('button', { name: 'Enable scripts for this session' });
  if (await trust.count()) { await trust.first().click(); await kit.settle(500); }
  return ids;
}
const inPreview = (id) => `.preview-surface [data-control-id="${id}"]`;
const onCanvas = (id) => `.panel-surface:not(.preview-surface) [data-control-id="${id}"]`;

/** Every `every` ms for `ms`, what each named frame draws. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const NAMES = ['frm-trace', 'frm-bracket', 'frm-glow'];
  const names = (el) => (el ? el.getAnimations({ subtree: true }).filter((a) => a.playState === 'running').map((a) => NAMES.find((n) => String(a.animationName ?? '').endsWith(n)) ?? '').filter(Boolean) : []);
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      if (!el) return;
      const frm = el.querySelector(':scope > .frm');
      const layer = el.querySelector(':scope > .children-clip > .children-origin');
      const kids = layer ? [...layer.children] : [];
      const ring = frm?.querySelector('.frm-spot');
      const box = el.getBoundingClientRect();
      const bracket = frm?.querySelector('.frm-bracket');
      out[i].push({
        t: Math.round(performance.now() - t0),
        live: !!frm,
        playing: frm?.dataset.framePlaying === '1',
        spot: frm ? Number(frm.dataset.frameSpot) : -1,
        running: [...new Set(names(frm))],
        trace: frm?.querySelector('.frm-trace') ? Number.parseFloat(getComputedStyle(frm.querySelector('.frm-trace')).strokeDashoffset) : null,
        brackets: frm ? frm.querySelectorAll('.frm-bracket').length : 0,
        bracketOffset: bracket ? Number.parseFloat(getComputedStyle(bracket).strokeDashoffset) : null,
        glow: frm?.querySelector('.frm-glow') ? Number(getComputedStyle(frm.querySelector('.frm-glow')).opacity) : null,
        lit: frm?.querySelector('.frm-lit') ? Number(getComputedStyle(frm.querySelector('.frm-lit')).opacity) : 0,
        kids: kids.map((k) => { const r = k.getBoundingClientRect(); return { y: Math.round(r.top - box.top), x: Math.round(r.left - box.left), o: Number(getComputedStyle(k).opacity) }; }),
        ring: ring ? (() => { const r = ring.getBoundingClientRect(); return { x: r.left - box.left, y: r.top - box.top, w: r.width, h: r.height }; })() : null,
        whole: el.getAnimations({ subtree: true }).filter((a) => a.playState === 'running' && !a.effect?.target?.closest?.('.frm, .children-clip')).length,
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

const ONLY = String(process.env.FRAME_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);
/** Press a control (a knob inside a frame) and hold it. */
async function press(id) {
  const b = await kit.box(id);
  await page.mouse.move(b.x + b.w / 2, b.y + b.h / 2);
  await page.mouse.down();
}

try {
  let ids = {};
  if (want('frame')) {
    ids = await open('Container Frame');
    await kit.preview(true);
    const run = await sample([ids.Trace, ids.Brackets, ids.Glow], 3200, 30);
    await shot('frame-1-frame');
    check('Frame: a light running round the border, on and on', () => {
      assert.ok(run[0].every((s) => s.running.includes('frm-trace')) && new Set(run[0].map((s) => s.trace.toFixed(2))).size > 20);
    });
    check('Frame: brackets drawn in at the four corners as the panel opens, and whole after', () => {
      assert.ok(run[1].every((s) => s.brackets === 4));
      assert.ok(run[1][0].bracketOffset > 0.5 && run[1].at(-1).bracketOffset === 0, `${run[1][0].bracketOffset} ${run[1].at(-1).bracketOffset}`);
    });
    check('Frame: the border glowing, breathing', () => {
      const g = run[2].map((s) => s.glow);
      assert.ok(Math.max(...g) - Math.min(...g) > 0.3 && run[2].every((s) => s.running.includes('frm-glow')));
    });
  }

  if (want('inside')) {
    ids = await open('Group Inside');
    await kit.preview(true);
    const cascade = await sample([ids.Cascade], 1400, 20);
    await press(ids.LitKnob2);
    const held = await sample([ids.Lit], 500, 50);
    await shot('frame-2-inside');
    await page.mouse.up();
    const after = await sample([ids.Lit], 1000, 40);
    check('Inside: what it holds arriving one after another, in reading order, as the panel opens', () => {
      const first = cascade[0][0].kids;
      assert.equal(first.length, 4, 'three knobs and a button');
      // Each child's first frame fully there; the knobs (one row) before the button below them.
      const arrived = first.map((_, k) => cascade[0].find((s) => s.kids[k].o > 0.95)?.t ?? Infinity);
      assert.ok(cascade[0][0].kids.every((k) => k.o < 0.2), JSON.stringify(cascade[0][0].kids));
      assert.ok(arrived.every((t) => Number.isFinite(t)), JSON.stringify(arrived));
      const byX = [0, 1, 2].sort((a, b) => first[a].x - first[b].x);
      assert.ok(arrived[byX[0]] <= arrived[byX[1]] && arrived[byX[1]] <= arrived[byX[2]] && arrived[byX[2]] <= arrived[3], JSON.stringify(arrived));
    });
    check('Inside: the frame lit while a hand is on a knob in it, and dark after', () => {
      assert.ok(held[0].every((s) => s.lit === 1), JSON.stringify(held[0].map((s) => s.lit)));
      assert.ok(after[0].at(-1).lit === 0 && after[0].some((s) => s.lit > 0 && s.lit < 1), 'fading');
    });
  }

  if (want('demo')) {
    ids = await open('Group Demo');
    const editing = await sample([ids.Spotlight], 800, 60, onCanvas);
    check('No Demo lights a frame on the editor\'s canvas', () => assert.ok(editing[0].length > 5 && editing[0].every((s) => !s.live)));
    await kit.preview(true);
    await kit.settle(900);
    const run = await sample([ids.Spotlight], 6000, 60);
    await shot('frame-3-demo');
    check('Demo: a ring going from control to control, round each in turn', () => {
      // In turn, round the controls, from wherever the round was when the watching began: a busy runner
      // opened Preview slowly enough that the ring had left the first (CI saw 1 2 3 0 1, 2026-12-10).
      const seen = run[0].map((s) => s.spot).filter((v, i, all) => i === 0 || v !== all[i - 1]);
      const last = Math.max(...seen);
      assert.ok(seen.length >= 4 && last >= 3 && seen.slice(1).every((v, i) => v === seen[i] + 1 || (v === 0 && seen[i] === last)), seen.join(' '));
      // Settled on a control: the ring a little outside its box.
      const settled = run[0].filter((s, i) => i > 10 && run[0][i - 10].spot === s.spot && s.ring);
      assert.ok(settled.length > 10 && settled.every((s) => s.kids.some((k) => Math.abs(s.ring.x + 4 - k.x) < 2 && Math.abs(s.ring.y + 4 - k.y) < 2)), JSON.stringify(settled[0]));
    });
    await press(ids.SpotlightKnob1);
    const held = await sample([ids.Spotlight], 800, 60);
    await page.mouse.up();
    const back = await sample([ids.Spotlight], 3200, 80);
    check('Demo: a hand on a knob takes it over; a while after it lets go, the ring carries on', () => {
      assert.ok(held[0].every((s) => !s.playing && !s.ring), JSON.stringify(held[0][0]));
      assert.ok(back[0].slice(0, 15).every((s) => !s.playing) && back[0].some((s) => s.playing && s.ring));
    });
  }

  if (want('attention')) {
    ids = await open('Group Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole frame; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.whole > 0), JSON.stringify(run.at(-1)));
      assert.ok(attention.every((run) => run.every((s) => !s.live)), 'no Frame motion on them');
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Container Frame');
    await kit.preview(true);
    const frame = await sample([ids.Trace, ids.Brackets, ids.Glow], 1200, 80);
    ids = await open('Group Inside');
    await kit.preview(true);
    const inside = await sample([ids.Cascade], 600, 40);
    await press(ids.LitKnob1);
    const held = await sample([ids.Lit], 400, 50);
    await page.mouse.up();
    const after = await sample([ids.Lit], 300, 50);
    ids = await open('Group Demo');
    await kit.preview(true);
    const demo = await sample([ids.Spotlight], 1600, 100);
    check('Reduced motion: nothing moves, the brackets whole, nothing arrives, no Spotlight', () => {
      assert.ok(frame.every((r) => r.every((s) => !s.running.length)));
      assert.ok(frame[1].every((s) => s.brackets === 4 && s.bracketOffset === 0));
      assert.ok(inside[0].every((s) => s.kids.every((k) => k.o === 1)));
      assert.ok(demo[0].every((s) => !s.playing && !s.ring));
    });
    check('Reduced motion: the frame still lit while a hand is in it, and dark at once after', () => {
      assert.ok(held[0].every((s) => s.lit === 1) && after[0].every((s) => s.lit === 0));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('frameShowcase: all checks passed');
} finally {
  await kit.close();
}
