/**
 * The Components showcase's Router panels (CE/panels/Components/Router/, scripts/componentPanels.js), opened
 * as File > Open opens them and played in Preview. Each router wears one built-in preset
 * (utils/routerPresets.js), and this holds what its caption promises, read from what the drawing says
 * (`data-rt-demo`, `data-rt-held`) and what it draws:
 *
 *   - Demo: the input rolled up and down by a hand of its own, and swelling as a breath; nothing sent while
 *     they move; a hand on a curve node takes over, and two seconds after it lets go the Demo moves the
 *     input again; none of it on the editor's canvas.
 *   - Input: its last two seconds across its bar, the source's lamp flaring, its value 0 to 127.
 *   - Curve: the output's path along the curve, the curve lit up to the input, a node flashing as passed.
 *   - Lanes: wires to each lane lit as the value flows, each lane's peak held, each lane glowing.
 *   - Attention: the whole router moves; Look here when its script plays it.
 *   - Reduced motion: no Demo, no history; the value and the lanes' glow are there.
 *
 *   node browser-checks/routerShowcase.mjs [screenshot-dir]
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
const PANELS = new URL('../../panels/Components/Router/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Router ${name}.conspire`, PANELS);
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
      const svg = el?.querySelector('svg.router');
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      const num = (n, a) => Number(n.getAttribute(a));
      const dot = svg.querySelector('.rt-dot');
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        demo: svg.dataset.rtDemo, held: svg.dataset.rtHeld === '1',
        dot: dot ? [Math.round(num(dot, 'cx')), Math.round(num(dot, 'cy'))] : null,
        history: svg.querySelector('.rtm-history')?.getAttribute('d') ?? '',
        lamp: all('.rtm-lamp').length, value: svg.querySelector('.rtm-value')?.textContent.trim() ?? '',
        trace: all('.rtm-trace').length, glow: svg.querySelector('.rtm-glow')?.getAttribute('d') ?? '',
        flashes: all('.rtm-node-flash').length,
        wires: all('.rtm-wire').length, lights: all('.rtm-wire-light').length,
        peaks: all('.rtm-peak').map((r) => Math.round(num(r, 'x'))),
        laneGlow: all('.rtm-lane-glow').map((r) => Math.round(num(r, 'width'))),
        hand: all('.rtm-hand').length,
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

/** Press on a router's middle curve node in Preview, drag it a little, and let go (or not). */
async function drag(id, { release = true } = {}) {
  const node = await page.evaluate((sel) => {
    const nodes = [...document.querySelectorAll(`${sel} svg.router g circle[r="4"]`)];
    const r = nodes[1]?.getBoundingClientRect();
    return r ? [r.x + r.width / 2, r.y + r.height / 2] : null;
  }, inPreview(id));
  await page.mouse.move(node[0], node[1]);
  await page.mouse.down();
  for (let i = 1; i <= 6; i += 1) { await page.mouse.move(node[0] + i, node[1] - i * 2); await wait(30); }
  if (release) await page.mouse.up();
}
const distinct = (run, key) => new Set(run.map((s) => JSON.stringify(s[key]))).size;
const ONLY = String(process.env.ROUTER_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Sweep, ids.Breath], 800, 60, onCanvas);
    check('No Demo moves an input on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => s.demo === '' && distinct(run, 'dot') === 1));
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    const run = await sample([ids.Sweep, ids.Breath], 7000, 40);
    await shot('router-1-demo');
    const sent = await kit.sent();
    check('Demo: the input rolled up and down by a hand of its own; swelling and let go as a breath', () => {
      assert.ok(run[0].every((s) => s.demo === 'sweep' && s.hand === 1) && distinct(run[0], 'dot') > 30, 'swept');
      assert.ok(run[1].every((s) => s.demo === 'breath' && !s.hand) && distinct(run[1], 'dot') > 20, 'breathed');
      assert.ok(run[1].filter((s) => JSON.stringify(s.dot) === JSON.stringify(run[1][0].dot)).length > 3 || new Set(run[1].map((s) => s.dot[1])).size > 10, 'rests between breaths');
    });
    check('Demo: nothing is sent while it moves', () => assert.deepEqual(sent, []));
    await drag(ids.Sweep, { release: false });
    const holding = await sample([ids.Sweep], 300, 50);
    await kit.armHand();
    await page.mouse.up();
    const back = await sample([ids.Sweep], 2800, 80);
    const handAt = await kit.lastHand();
    check('Demo: a hand on a curve node takes over, and two seconds after it lets go the Demo moves the input again', () => {
      assert.ok(holding[0].every((s) => s.held && s.demo === ''), JSON.stringify(holding[0][0]));
      assert.ok(back[0].filter((s) => s.at - handAt < 1500).every((s) => s.demo === '') && back[0].at(-1).demo === 'sweep');
    });
  }

  if (want('input')) {
    ids = await open('Input');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.History, ids.Lamp, ids.Value], 5000, 30);
    await shot('router-2-input');
    check('Input: its last two seconds across its bar', () => assert.ok(run[0].some((s) => s.history.split('L').length > 10) && distinct(run[0], 'history') > 20));
    check('Input: the source\'s lamp flaring as it moves', () => assert.ok(run[1].some((s) => s.lamp) && distinct(run[1], 'dot') > 20));
    check('Input: its value as the controller sends it, 0 to 127', () => {
      const values = run[2].map((s) => Number(s.value));
      assert.ok(values.every((v) => Number.isInteger(v) && v >= 0 && v <= 127) && new Set(values).size > 20 && Math.max(...values) > 100, values.slice(0, 8).join(' '));
    });
  }

  if (want('curve')) {
    ids = await open('Curve');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Trace, ids.Light, ids.NodeFlash], 6000, 30);
    await shot('router-3-curve');
    check('Curve: the output\'s path along the curve, fading', () => assert.ok(run[0].some((s) => s.trace >= 4)));
    check('Curve: lit up to where the input is, growing and shrinking with it', () => assert.ok(run[1].some((s) => s.glow) && distinct(run[1], 'glow') > 20));
    check('Curve: a node flashing as the input passes it, and not between', () => assert.ok(run[2].some((s) => s.flashes) && run[2].some((s) => !s.flashes)));
  }

  if (want('lanes')) {
    ids = await open('Lanes');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Wires, ids.PeakHold, ids.Glow], 6000, 30);
    await shot('router-4-lanes');
    check('Lanes: a wire to each lane, lit as the value flows', () => assert.ok(run[0].every((s) => s.wires === 3) && run[0].some((s) => s.lights === 3)));
    check('Lanes: each lane\'s peak held, then falling', () => assert.ok(run[1].some((s) => s.peaks.length === 3) && distinct(run[1], 'peaks') > 5));
    check('Lanes: each lane glowing with what it sends', () => assert.ok(run[2].every((s) => s.laneGlow.length === 3) && distinct(run[2], 'laneGlow') > 10));
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole router; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1).moving));
      assert.ok(attention.every((run) => run.every((s) => s.demo === '')));
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Input');
    await kit.preview(true);
    const input = await sample([ids.History, ids.Value], 1500, 60);
    ids = await open('Lanes');
    await kit.preview(true);
    const lanes = await sample([ids.Glow], 1200, 60);
    check('Reduced motion: no Demo, no history; the value and the lanes\' glow are there', () => {
      assert.ok(input[0].every((s) => !s.history && s.demo === '' && distinct(input[0], 'dot') === 1));
      assert.ok(input[1].every((s) => s.value !== '') && lanes[0].every((s) => s.laneGlow.length === 3));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('routerShowcase: all checks passed');
} finally {
  await kit.close();
}
