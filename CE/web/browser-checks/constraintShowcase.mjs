/**
 * The Components showcase's Constraint panels (CE/panels/Components/Constraint/, scripts/componentPanels.js),
 * opened as File > Open opens them and played in Preview. Each cell wears one built-in preset
 * (utils/constraintPresets.js), and this holds what its caption promises, read from what the drawing says
 * (`data-ct-demo`, `data-ct-held`, `data-ct-driver`) and what it draws:
 *
 *   - Demo: the first bar swung by a hand of its own, and each bar taken in turn, the others answering by
 *     the rule; nothing sent while they move; a hand on a bar takes over, and two seconds after it lets go
 *     the Demo moves them again; none of it on the editor's canvas.
 *   - Rule: arrows on the bars pushed, a sum stacked, light along the chain, the badge flashing.
 *   - Bars: ghosts of the heights before a move, the driven bar glowing, the deltas.
 *   - Attention: the whole cell moves; Look here when its script plays it.
 *   - Reduced motion: no Demo, no arrows; the stack is there.
 *
 *   node browser-checks/constraintShowcase.mjs [screenshot-dir]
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
const PANELS = new URL('../../panels/Components/Constraint/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Constraint ${name}.conspire`, PANELS);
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
      const svg = el?.querySelector('svg.constraint');
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      const num = (n, a) => Number(n.getAttribute(a));
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        demo: svg.dataset.ctDemo, held: svg.dataset.ctHeld === '1', driver: Number(svg.dataset.ctDriver),
        values: all(':scope > text').slice(0, 3).map((t) => t.textContent.trim()).join(' '),
        push: all('.ctm-push').length, stack: all('.ctm-stack').length, chain: all('.ctm-chain').length, badge: all('.ctm-badge').length,
        ghosts: all('.ctm-ghost').length, glow: all('.ctm-glow').length, deltas: all('.ctm-delta').map((t) => t.textContent.trim()),
        hand: all('.ctm-hand').length,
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

/** Press on a cell's middle bar in Preview, drag it up a little, and let go (or not). */
async function drag(id, { release = true } = {}) {
  const b = await page.locator(`${inPreview(id)} svg.constraint`).first().boundingBox();
  const x = b.x + b.width / 2;
  const y = b.y + b.height * 0.55;
  await page.mouse.move(x, y);
  await page.mouse.down();
  for (let i = 1; i <= 5; i += 1) { await page.mouse.move(x, y - i * 4); await wait(30); }
  if (release) await page.mouse.up();
}
const distinct = (run, key) => new Set(run.map((s) => JSON.stringify(s[key]))).size;
const ONLY = String(process.env.CONSTRAINT_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Drag, ids.Cycle], 800, 60, onCanvas);
    check('No Demo moves the bars on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => s.demo === '' && s.driver === -1 && distinct(run, 'values') === 1));
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    const run = await sample([ids.Drag, ids.Cycle], 7000, 40);
    await shot('constraint-1-demo');
    const sent = await kit.sent();
    check('Demo: the first bar swung by a hand of its own, the others answering', () => {
      assert.ok(run[0].every((s) => s.demo === 'drag' && s.driver === 0 && s.hand) && distinct(run[0], 'values') > 20);
    });
    check('Demo: each bar taken in turn', () => {
      const drivers = [...new Set(run[1].map((s) => s.driver).filter((d) => d >= 0))];
      assert.ok(run[1].every((s) => s.demo === 'cycle') && drivers.length >= 2 && run[1].some((s) => s.driver === -1), drivers.join(' '));
    });
    check('Demo: nothing is sent while it moves', () => assert.deepEqual(sent, []));
    await drag(ids.Cycle, { release: false });
    const holding = await sample([ids.Cycle], 300, 50);
    await kit.armHand();
    await page.mouse.up();
    const back = await sample([ids.Cycle], 2800, 80);
    const handAt = await kit.lastHand();
    check('Demo: a hand on a bar takes over, and two seconds after it lets go the Demo moves them again', () => {
      assert.ok(holding[0].every((s) => s.held && s.demo === ''), JSON.stringify(holding[0][0]));
      assert.ok(back[0].filter((s) => s.at - handAt < 1500).every((s) => s.demo === '') && back[0].at(-1).demo === 'cycle');
    });
  }

  if (want('rule')) {
    ids = await open('Rule');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Push, ids.Stack, ids.ChainPulse, ids.BadgeFlash], 6000, 25);
    await shot('constraint-2-rule');
    const between = (r, key) => r.some((s) => s[key]) && r.some((s) => !s[key]);
    check('Rule: arrows on the bars the rule pushed, and none at rest', () => assert.ok(between(run[0], 'push')));
    check('Rule: a sum\'s members stacked to their total, shifting as they move', () => assert.ok(run[1].every((s) => s.stack === 3) && distinct(run[1], 'values') > 10));
    check('Rule: light along the chain from the bar moved, and gone', () => assert.ok(between(run[2], 'chain')));
    check('Rule: the badge flashing as the rule acts, and not at rest', () => assert.ok(between(run[3], 'badge')));
  }

  if (want('bars')) {
    ids = await open('Bars');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Ghosts, ids.Glow, ids.Deltas], 6000, 25);
    await shot('constraint-3-bars');
    check('Bars: ghosts of the heights before a move, fading after', () => assert.ok(run[0].some((s) => s.ghosts >= 2) && run[0].some((s) => !s.ghosts)));
    check('Bars: the bar a hand drives glowing, and none between', () => assert.ok(run[1].some((s) => s.glow && s.driver >= 0) && run[1].every((s) => s.glow === (s.driver >= 0 ? 1 : 0))));
    check('Bars: each change written over its bar', () => {
      const words = new Set(run[2].flatMap((s) => s.deltas));
      assert.ok(words.size >= 4 && [...words].every((w) => /^[+−]\d+$/.test(w)), [...words].slice(0, 8).join(' '));
    });
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole cell; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1).moving));
      assert.ok(attention.every((run) => run.every((s) => s.demo === '')));
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Rule');
    await kit.preview(true);
    const rule = await sample([ids.Push, ids.Stack], 1500, 60);
    check('Reduced motion: no Demo, no arrows; the stack is there', () => {
      assert.ok(rule[0].every((s) => s.demo === '' && !s.push) && distinct(rule[0], 'values') === 1);
      assert.ok(rule[1].every((s) => s.stack === 3));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('constraintShowcase: all checks passed');
} finally {
  await kit.close();
}
