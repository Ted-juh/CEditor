/**
 * The Components showcase's Image panels (CE/panels/Components/Image/, scripts/componentPanels.js), opened as
 * File > Open opens them and played in Preview. Each Image wears one built-in preset (utils/imagePresets.js)
 * on a picture of its own, drawn as SVG by the panel script. This holds what each caption promises, read from
 * what ImageMotion.svelte draws: its copy of the picture (the box no longer drawing its own), the animations
 * on its three layers, the sheen, the glare and the Demo's hand, and the tilt it hands the box.
 *
 *   - Picture: drifting (zoom and pan); developing as the panel opens, from grey and soft to itself; wiped on.
 *   - Light: a sheen across it; tilting toward a real pointer, toward the side it is on, with a glare.
 *   - Demo: a hand going round, the picture tilting after it; never on the canvas; a real pointer over it
 *     takes over, and a while after it leaves, the hand carries on.
 *   - Attention: the whole picture moves; Look here when its script plays it.
 *   - Reduced motion: the picture as it is, whole and flat: nothing drifts, develops, wipes, sweeps or tilts.
 *
 *   node browser-checks/imageShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2100, height: 1100 });
const { page } = kit;
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const PANELS = new URL('../../panels/Components/Image/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Image ${name}.conspire`, PANELS);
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

/** Every `every` ms for `ms`, what each named Image draws. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  // Svelte scopes an animation's name (s-<hash>-imm-drift), and a hash can hold a dash: what it ends with.
  const NAMES = ['imm-drift', 'imm-develop', 'imm-reveal', 'imm-sheen'];
  const anim = (el) => (el ? el.getAnimations().filter((a) => a.playState === 'running').map((a) => NAMES.find((n) => String(a.animationName ?? '').endsWith(n)) ?? String(a.animationName ?? '')) : []);
  const tiltOf = (style) => {
    const m = /rotateX\((-?[\d.]+)deg\) rotateY\((-?[\d.]+)deg\)/.exec(style ?? '');
    return m ? { rx: Number(m[1]), ry: Number(m[2]) } : { rx: 0, ry: 0 };
  };
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      if (!el) return;
      const content = el.querySelector(':scope > .control-content');
      const imm = content?.querySelector(':scope > .imm');
      const layers = imm ? [...imm.querySelectorAll('.imm-layer')] : [];
      const pic = imm?.querySelector('.imm-picture');
      const hand = imm?.querySelector('.imm-hand');
      out[i].push({
        t: Math.round(performance.now() - t0),
        live: !!imm,
        playing: imm?.dataset.imgPlaying === '1',
        own: content ? getComputedStyle(content).backgroundImage : '',
        copy: pic ? getComputedStyle(pic).backgroundImage.slice(0, 30) : '',
        clip: layers[0] ? getComputedStyle(layers[0]).clipPath : '',
        filter: layers[1] ? getComputedStyle(layers[1]).filter : '',
        fade: layers[1] ? Number(getComputedStyle(layers[1]).opacity) : 1,
        drift: pic ? getComputedStyle(pic).transform : 'none',
        running: [...layers.flatMap(anim), ...anim(imm?.querySelector('.imm-sheen'))],
        sheen: imm?.querySelector('.imm-sheen') ? getComputedStyle(imm.querySelector('.imm-sheen')).transform : '',
        glare: imm?.querySelector('.imm-glare') ? Number(getComputedStyle(imm.querySelector('.imm-glare')).opacity) : 0,
        hand: hand ? { x: Number.parseFloat(hand.style.left), y: Number.parseFloat(hand.style.top) } : null,
        tilt: tiltOf(content?.style.transform),
        whole: el.getAnimations({ subtree: true }).filter((a) => a.playState === 'running' && !a.effect?.target?.closest?.('.imm')).length,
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

const ONLY = String(process.env.IMAGE_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);
const distinct = (run, key) => new Set(run.map((s) => JSON.stringify(s[key]))).size;

try {
  let ids = {};
  if (want('picture')) {
    ids = await open('Picture');
    await kit.preview(true);
    const run = await sample([ids.Drift, ids.Develop, ids.Reveal], 3200, 40);
    await shot('image-1-picture');
    check('Picture: drawn by the motion\'s own copy, the box no longer drawing it under', () => {
      for (const r of run) assert.ok(r.every((s) => s.live && s.own === 'none' && s.copy.startsWith('url("data:image/svg')), JSON.stringify(r[0]));
    });
    check('Picture: Drift zooming and panning, on and on', () => {
      assert.ok(run[0].every((s) => s.running.includes('imm-drift')) && distinct(run[0], 'drift') > 10);
    });
    check('Picture: Develop from grey and soft to itself as the panel opens', () => {
      assert.ok(/grayscale\(1\)/.test(run[1][0].filter) && run[1][0].fade < 0.5, run[1][0].filter);
      const end = run[1].at(-1);
      assert.ok(/grayscale\(0\)/.test(end.filter) && end.fade === 1 && !end.running.length, `${end.filter} ${end.fade}`);
    });
    check('Picture: Reveal wiped on from its left edge, whole after', () => {
      // How much is cut from the right, in per cent: inset(top right bottom left), or its shorter forms.
      // The first sample is read once the panel is in Preview, and on a busy machine the wipe has begun by
      // then (CI read 99.86%), so what is held is that it starts all but hidden and only ever opens.
      const cut = (clip) => {
        if (clip === 'none') return 0;
        const sides = /^inset\(([^)]*)\)$/.exec(clip)?.[1].trim().split(/\s+/) ?? [];
        const right = sides[1] ?? sides[0] ?? '';
        return /^0(px)?$/.test(right) ? 0 : right.endsWith('%') ? parseFloat(right) : NaN;
      };
      const cuts = run[2].map((s) => cut(s.clip));
      assert.ok(cuts[0] >= 90, `it starts all but hidden: ${run[2][0].clip}`);
      assert.ok(/^inset\(0(px)? /.test(run[2][0].clip) && /( 0(px)?)\)$/.test(run[2][0].clip), `nothing cut but the right: ${run[2][0].clip}`);
      assert.ok(cuts.every((c, i) => Number.isFinite(c) && (i === 0 || c <= cuts[i - 1] + 0.5)), `it only opens: ${cuts.join(' ')}`);
      // Whole: nothing cut from any side (read back as 0px or 0%, however the browser says it).
      assert.ok(distinct(run[2], 'clip') > 5 && /^inset\(0(px|%)?( 0(px|%)?){0,3}\)$/.test(run[2].at(-1).clip), run[2].at(-1).clip);
    });
  }

  if (want('light')) {
    ids = await open('Light');
    await kit.preview(true);
    const sheen = await sample([ids.Sheen], 4800, 60);
    const box = await kit.box(ids.Tilt);
    await page.mouse.move(box.x + box.w * 0.92, box.y + box.h * 0.5);
    await kit.settle(500);
    const right = await sample([ids.Tilt], 300, 50);
    await page.mouse.move(box.x + box.w * 0.5, box.y + box.h * 0.06);
    await kit.settle(500);
    const top = await sample([ids.Tilt], 300, 50);
    await shot('image-2-light');
    await page.mouse.move(box.x + box.w + 300, box.y - 200);
    await kit.settle(800);
    const away = await sample([ids.Tilt], 300, 50);
    check('Light: a sheen sweeping across now and then', () => {
      assert.ok(sheen[0].every((s) => s.running.includes('imm-sheen')) && distinct(sheen[0], 'sheen') > 10);
    });
    check('Light: Tilt toward a real pointer on its right, then at its top, a glare where it is', () => {
      assert.ok(right[0].every((s) => s.tilt.ry > 6 && Math.abs(s.tilt.rx) < 1 && s.glare > 0.5), JSON.stringify(right[0][0]));
      assert.ok(top[0].every((s) => s.tilt.rx > 6 && Math.abs(s.tilt.ry) < 1), JSON.stringify(top[0][0]));
    });
    check('Light: and flat again once it has gone', () => {
      assert.ok(away[0].every((s) => s.tilt.rx === 0 && s.tilt.ry === 0 && s.glare === 0), JSON.stringify(away[0][0]));
    });
  }

  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.LookAround], 800, 60, onCanvas);
    check('No Demo moves an Image on the editor\'s canvas', () => {
      assert.ok(editing[0].length > 5 && editing[0].every((s) => !s.live && s.tilt.rx === 0 && s.tilt.ry === 0));
    });
    await page.mouse.move(5, 5);
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.LookAround], 4400, 60);
    await shot('image-3-demo');
    check('Demo: a hand going round, the picture tilting after it', () => {
      const hands = run[0].map((s) => s.hand).filter(Boolean);
      assert.ok(run[0].every((s) => s.playing) && hands.length === run[0].length);
      assert.ok(Math.max(...hands.map((h) => h.x)) > 75 && Math.min(...hands.map((h) => h.x)) < 25, 'right round');
      // Tilted toward the hand: the side it is on comes up.
      const late = run[0].filter((s) => s.t > 600);
      assert.ok(late.every((s) => Math.sign(s.tilt.ry || 0) === Math.sign(s.hand.x - 50) || Math.abs(s.hand.x - 50) < 12), JSON.stringify(late.find((s) => Math.sign(s.tilt.ry) !== Math.sign(s.hand.x - 50))));
    });
    const box = await kit.box(ids.LookAround);
    await page.mouse.move(box.x + box.w * 0.5, box.y + box.h * 0.5);
    await kit.settle(200);
    const held = await sample([ids.LookAround], 1200, 60);
    await page.mouse.move(5, 5);
    const left = await sample([ids.LookAround], 1500, 60);
    const back = await sample([ids.LookAround], 1500, 60);
    check('Demo: a real pointer over it takes over; a while after it leaves, the hand carries on', () => {
      assert.ok(held[0].every((s) => !s.playing && !s.hand), JSON.stringify(held[0][0]));
      assert.ok(left[0].every((s) => !s.playing));
      assert.ok(back[0].some((s) => s.playing && s.hand));
    });
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole picture; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.whole > 0), JSON.stringify(run.at(-1)));
      assert.ok(attention.every((run) => run.every((s) => !s.live && s.own.startsWith('url('))), 'no Image motion on them, the box drawing its picture');
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Picture');
    await kit.preview(true);
    const pic = await sample([ids.Drift, ids.Develop, ids.Reveal], 1200, 80);
    ids = await open('Light');
    await kit.preview(true);
    const box = await kit.box(ids.Tilt);
    await page.mouse.move(box.x + box.w * 0.92, box.y + box.h * 0.5);
    const light = await sample([ids.Sheen, ids.Tilt], 1000, 80);
    ids = await open('Demo');
    await page.mouse.move(5, 5);
    await kit.preview(true);
    const demo = await sample([ids.LookAround], 1500, 100);
    check('Reduced motion: the picture as it is, whole and flat; nothing drifts, develops, wipes, sweeps or tilts', () => {
      assert.ok([...pic, ...light, ...demo].every((r) => r.every((s) => !s.running.length && s.tilt.rx === 0 && s.tilt.ry === 0 && !s.playing && !s.hand)));
      assert.ok(pic.every((r) => r.every((s) => s.fade === 1 && s.filter === 'none' && s.drift === 'none' && s.copy.startsWith('url('))));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('imageShowcase: all checks passed');
} finally {
  await kit.close();
}
