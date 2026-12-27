/**
 * The Components showcase's Turing machine panels (CE/panels/Components/Turing machine/,
 * scripts/componentPanels.js), opened as File > Open opens them and played in Preview. Each machine wears
 * one built-in preset (utils/turingPresets.js), and this holds what its caption promises, read from what
 * the drawing says (`data-tg-demo`, `data-tg-held`, `data-tg-head`) and what it draws:
 *
 *   - Demo: a register drawn across by a hand of its own, and one evolving by itself; nothing sent while
 *     they do; a hand on the bars takes over, and two seconds after it lets go the Demo draws again; none
 *     of it on the editor's canvas.
 *   - Step: the step playing glowing and flashing, the steps just played lit behind it, each value thrown.
 *   - Chance: a changed step flashing, its old height a ghost; the lock as the Drift demo loosens it; the
 *     seam as the head comes round.
 *   - Gate: the gate's light as a step opens it, the threshold across the bars, a ring from the gate.
 *   - Attention: the whole machine moves; Look here when its script plays it.
 *   - Reduced motion: no Demo, no glow, no trail, no flash; the lock and the threshold are there.
 *
 *   node browser-checks/turingShowcase.mjs [screenshot-dir]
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
const PANELS = new URL('../../panels/Components/Turing%20machine/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Turing machine ${name}.conspire`, PANELS);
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

/** Every `every` ms for `ms`, what each named machine draws. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      const svg = el?.querySelector('svg.turing');
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      const num = (n, a) => Number(n.getAttribute(a));
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        demo: svg.dataset.tgDemo, held: svg.dataset.tgHeld === '1', head: Number(svg.dataset.tgHead),
        // The value bars, as tall as their steps (the wells beside them are a faint white, the head's rim unfilled).
        bars: all(':scope > rect[rx="2"]').filter((r) => r.getAttribute('fill') !== 'rgba(255,255,255,0.04)' && r.getAttribute('fill') !== 'none').map((r) => Math.round(num(r, 'height'))),
        glow: all('.tgm-glow').length, flash: all('.tgm-flash').length, trail: all('.tgm-trail').length,
        thrown: all('.tgm-thrown').map((x) => x.textContent.trim()),
        change: all('.tgm-change').length, ghost: all('.tgm-ghost').length,
        locked: all('.tgm-lock-meter').map((r) => Number(r.dataset.locked)), padlock: all('.tgm-lock-body').length,
        seam: all('.tgm-seam').length,
        gateFlash: all('.tgm-gate-flash').map((c) => num(c, 'r')), threshold: all('.tgm-threshold').length, above: all('.tgm-above').length,
        ring: all('.tgm-gate-ring').length, pen: all('.tgm-pen').length,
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

/** What a run saw, for a failure's message: how often it looked, its longest gap, and how the register moved. */
const told = (run, lit) => {
  const gaps = run.slice(1).map((s, i) => s.t - run[i].t);
  return `${run.length} samples over ${run.at(-1)?.t ?? 0} ms, longest gap ${Math.max(0, ...gaps)} ms; lit in ${run.filter(lit).length}; `
    + `${new Set(run.map((s) => s.bars.join(','))).size} registers seen, demo "${run[0]?.demo}", held ${run.some((s) => s.held)}`;
};

/** Press on a machine's third bar in Preview and paint across two more, hold, and let go (or not). */
async function paint(id, { release = true } = {}) {
  const b = await page.locator(`${inPreview(id)} svg.turing`).first().boundingBox();
  const y = b.y + (b.height - 10) * 0.45;
  const x0 = b.x + 8 + (b.width - 16) * (2.5 / 8);
  await page.mouse.move(x0, y);
  await page.mouse.down();
  for (let i = 1; i <= 8; i += 1) { await page.mouse.move(x0 + ((b.width - 16) * 2 * i) / 64, y - i * 3); await wait(30); }
  if (release) await page.mouse.up();
}
const distinct = (run, key) => new Set(run.map((s) => JSON.stringify(s[key]))).size;
const ONLY = String(process.env.TURING_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Seed, ids.Drift], 800, 60, onCanvas);
    check('No Demo draws a register on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => s.demo === '' && JSON.stringify(s.bars) === JSON.stringify(run[0].bars)));
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    const run = await sample([ids.Seed, ids.Drift], 7000, 40);
    await shot('turing-1-demo');
    const sent = await kit.sent();
    check('Demo: a register drawn across by a hand of its own; one evolving by itself', () => {
      assert.ok(run[0].every((s) => s.demo === 'seed') && run[0].some((s) => s.pen) && run[0].some((s) => !s.pen), 'the hand draws, then lets it play');
      assert.ok(distinct(run[0], 'bars') > 5, 'new shapes');
      assert.ok(run[1].every((s) => s.demo === 'drift') && distinct(run[1], 'bars') > 3, 'it evolves');
    });
    check('Demo: nothing is sent while it draws', () => assert.deepEqual(sent, []));
    await paint(ids.Seed, { release: false });
    const holding = await sample([ids.Seed], 300, 50);
    await kit.armHand();
    await page.mouse.up();
    const back = await sample([ids.Seed], 2800, 80);
    const handAt = await kit.lastHand();
    check('Demo: a hand on the bars takes over, and two seconds after it lets go the Demo draws again', () => {
      assert.ok(holding[0].every((s) => s.held && s.demo === ''), JSON.stringify(holding[0][0]));
      assert.ok(back[0].filter((s) => s.at - handAt < 1500).every((s) => s.demo === '') && back[0].at(-1).demo === 'seed');
    });
  }

  if (want('step')) {
    ids = await open('Step');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.HeadGlow, ids.StepFlash, ids.Trail, ids.ValueThrown], 4000, 20);
    await shot('turing-2-step');
    check('Step: the head walks the register, the step it plays glowing', () => {
      assert.ok(new Set(run[0].map((s) => s.head)).size >= 6);
      assert.ok(run[0].every((s) => s.glow === 1));
    });
    check('Step: each step flashes as the head reaches it, and not between', () => {
      assert.ok(run[1].some((s) => s.flash) && run[1].some((s) => !s.flash));
    });
    check('Step: the steps just played lit behind the head', () => assert.ok(run[2].every((s) => s.trail === 3)));
    check('Step: each value thrown up as it plays', () => {
      const words = new Set(run[3].flatMap((s) => s.thrown));
      assert.ok(words.size >= 4 && [...words].every((w) => /^\d+$/.test(w)), [...words].join(' '));
    });
  }

  if (want('chance')) {
    ids = await open('Chance');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.ChangeFlash, ids.Ghost, ids.Lock, ids.LoopSeam], 6500, 25);
    await shot('turing-3-chance');
    check('Chance: a step that changes as it plays flashes; its old height left as a ghost, fading', () => {
      assert.ok(run[0].some((s) => s.change) && run[0].some((s) => !s.change));
      // Fading: a ghost that was there is gone. A register that changes by chance may change again
      // before its last ghost is out, so a moment with none at all is not promised; one fewer is.
      const fewer = run[1].some((s, i) => i > 0 && s.ghost < run[1][i - 1].ghost);
      assert.ok(run[1].some((s) => s.ghost) && (fewer || run[1].some((s) => !s.ghost)), told(run[1], (s) => s.ghost));
    });
    check('Chance: the lock loosening as the Drift demo goes wild', () => {
      assert.ok(run[2].every((s) => s.locked.length === 1 && s.padlock === 1));
      const locked = run[2].map((s) => s.locked[0]);
      assert.ok(Math.max(...locked) - Math.min(...locked) > 0.4, `${Math.min(...locked)}..${Math.max(...locked)}`);
    });
    check('Chance: the field flashes as the head comes round', () => assert.ok(run[3].some((s) => s.seam) && run[3].some((s) => !s.seam)));
  }

  if (want('gate')) {
    ids = await open('Gate');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.GateFlash, ids.Threshold, ids.GateRing], 4500, 20);
    await shot('turing-4-gate');
    check('Gate: the gate\'s light flashes as a step opens it', () => {
      const r = run[0].flatMap((s) => s.gateFlash);
      assert.ok(r.length > 10 && Math.max(...r) > 5 && Math.min(...r) < 4.5, `${Math.min(...r)}..${Math.max(...r)}`);
    });
    check('Gate: the threshold across the bars, the parts above it outlined', () => {
      assert.ok(run[1].every((s) => s.threshold === 1 && s.above > 0));
    });
    check('Gate: a ring from the gate as it opens, and gone', () => assert.ok(run[2].some((s) => s.ring) && run[2].some((s) => !s.ring)));
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole machine; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1).moving));
      assert.ok(attention.every((run) => run.every((s) => s.demo === '')));
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Step');
    await kit.preview(true);
    const step = await sample([ids.HeadGlow, ids.Trail, ids.StepFlash], 1200, 60);
    ids = await open('Chance');
    await kit.preview(true);
    const chance = await sample([ids.Lock], 1200, 60);
    ids = await open('Gate');
    await kit.preview(true);
    const gate = await sample([ids.Threshold], 1200, 60);
    check('Reduced motion: no Demo, no glow, no trail, no flash; the lock and the threshold are there', () => {
      assert.ok(step[0].every((s) => !s.glow) && step[1].every((s) => !s.trail) && step[2].every((s) => !s.flash));
      assert.ok(chance[0].every((s) => s.demo === '' && s.padlock === 1));
      assert.ok(gate[0].every((s) => s.threshold === 1));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('turingShowcase: all checks passed');
} finally {
  await kit.close();
}
