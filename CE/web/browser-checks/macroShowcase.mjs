/**
 * The Components showcase's Macro panels (CE/panels/Components/Macro/, scripts/componentPanels.js),
 * opened as File > Open opens them and played in Preview. Each macro wears one built-in preset
 * (utils/macroPresets.js), and this holds what its caption promises, read from what the drawing says
 * (`data-mc-demo`, `data-mc-held`, `data-drawn`) and what it draws:
 *
 *   - Demo: the knob swept, recalled by a hand of its own, wandering, and the set's knob turning with
 *     it; nothing sent while it does; a hand on the knob takes over, and two seconds after it lets go the
 *     Demo turns it again; none of it on the editor's canvas.
 *   - Knob: the ring's glow by the turn, its ticks lit as the turn passes, a trail behind the pointer,
 *     the value thrown as the Recall hand lets go, and as a real hand does.
 *   - Lanes: light running along a lane as it moves, the lanes following one another, each lane's reach,
 *     the curve it follows with a dot riding it.
 *   - Links: a wire to each lane, lit as it moves; a flash as a lane reaches an end; chevrons running
 *     back along the lanes that go the other way.
 *   - Attention: the whole macro moves; Look here when its script plays it.
 *   - Reduced motion: no Demo, no trail, no flow; the ring, the reach, the curves and the wires are there.
 *
 *   node browser-checks/macroShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';
import { installPageClock, sampleDemo } from './playFrames.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2100, height: 1100 });
const { page } = kit;
await installPageClock(page);
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
const PANELS = new URL('../../panels/Components/Macro/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Macro ${name}.conspire`, PANELS);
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

/** Every `every` ms for `ms`, what each named macro draws. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      const svg = el?.querySelector('svg.macro');
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      const num = (n, a) => Number(n.getAttribute(a));
      const bars = all(':scope > rect[height="8"]');
      // The set's knob the canvas hosts under the macro's own drawing: where it draws its value.
      const knob = [...el.querySelectorAll('svg[data-drawn]')].find((n) => !n.classList.contains('macro'))?.dataset.drawn ?? '';
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        demo: svg.dataset.mcDemo, held: svg.dataset.mcHeld === '1', drawn: Number(svg.dataset.drawn),
        readout: all(':scope > text').map((x) => x.textContent.trim()).find((x) => /^\d+$/.test(x)) ?? '',
        // Each lane's track and fill, in turn: the fills' share of their tracks, and what each lane reads.
        lanes: bars.filter((_, k) => k % 2 === 1).map((b, k) => num(b, 'width') / Math.max(1, num(bars[k * 2], 'width'))),
        reads: all(':scope > text').map((x) => x.textContent.trim()).filter((x) => /%$/.test(x)).map((x) => Number(x.slice(0, -1)) / 100),
        knob,
        glow: Math.max(0, ...all('.mcm-glow').map((p) => num(p, 'opacity'))),
        ticks: all('.mcm-tick').length, lit: all('.mcm-tick[data-lit="1"]').length,
        trail: all('.mcm-trail').length,
        thrown: all('.mcm-thrown').map((x) => x.textContent.trim()),
        flow: all('.mcm-flow').map((r) => num(r, 'x')),
        reach: all('.mcm-reach').length,
        curves: all('.mcm-curve').length, dots: all('.mcm-curve-dot').map((c) => num(c, 'cx')),
        wires: all('.mcm-wire').map((p) => num(p, 'opacity')), wireDots: all('.mcm-wire-dot').length,
        ends: all('.mcm-end').length,
        chevrons: all('.mcm-chevron').map((p) => p.getAttribute('points').split(',')[0]),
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

/** Press a macro's knob in Preview and turn it by `dy` px (up is more), hold, and let go (or not). */
async function turn(id, dy, { hold = 300, release = true } = {}) {
  const b = await page.locator(`${inPreview(id)} svg.macro`).first().boundingBox();
  const knobBox = Math.min(b.height - 28, b.width * 0.44);
  const x = b.x + 14 + knobBox / 2;
  const y = b.y + b.height / 2 - 4;
  await page.mouse.move(x, y);
  await page.mouse.down();
  for (let i = 1; i <= 10; i += 1) { await page.mouse.move(x, y + (dy * i) / 10); await wait(30); }
  await wait(hold);
  if (release) await page.mouse.up();
}
const distinct = (run, key) => new Set(run.map((s) => JSON.stringify(s[key]))).size;
const ONLY = String(process.env.MACRO_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Sweep, ids.Recall, ids.Wander], 800, 60, onCanvas);
    check('No Demo turns a knob on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => s.demo === '' && s.drawn === run[0].drawn));
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    const run = await sample([ids.Sweep, ids.Recall, ids.Wander], 5000, 40);
    await shot('macro-1-demo');
    const sent = await kit.sent();
    check('Demo: swept end to end, recalled place to place by a hand of its own, wandering', () => {
      const swept = run[0].map((s) => s.drawn);
      assert.ok(run[0].every((s) => s.demo === 'sweep') && Math.max(...swept) - Math.min(...swept) > 0.6, `${Math.min(...swept)}..${Math.max(...swept)}`);
      const held = new Set(run[1].map((s) => s.drawn.toFixed(2)));
      assert.ok(run[1].every((s) => s.demo === 'recall') && ['0.20', '0.85'].every((v) => held.has(v)), [...held].slice(0, 8).join(' '));
      assert.ok(run[2].every((s) => s.demo === 'wander') && distinct(run[2], 'drawn') > 20);
    });
    check('Demo: the numbers say where the Demo has it, and the set\'s knob turns with it', () => {
      for (const r of run) assert.ok(r.every((s) => Math.abs(Number(s.readout) / 100 - s.drawn) <= 0.011), JSON.stringify(r[0]));
      assert.ok(distinct(run[0], 'knob') > 10, 'the hosted knob redrawn as it turns');
    });
    check('Demo: nothing is sent while it turns', () => assert.deepEqual(sent, []));
    await turn(ids.Sweep, -30, { release: false });
    const holding = await sample([ids.Sweep], 300, 50);
    await kit.armHand();
    await page.mouse.up();
    const back = await sample([ids.Sweep], 2800, 80);
    const handAt = await kit.lastHand();
    check('Demo: a hand on the knob takes over, and two seconds after it lets go the Demo turns it again', () => {
      assert.ok(holding[0].every((s) => s.held && s.demo === ''), JSON.stringify(holding[0][0]));
      assert.ok(back[0].filter((s) => s.at - handAt < 1500).every((s) => s.demo === '') && back[0].at(-1).demo === 'sweep');
    });
  }

  if (want('knob')) {
    ids = await open('Knob');
    const run = await sampleDemo(kit, sample, [ids.RingGlow, ids.RingTicks, ids.Trail, ids.ValueThrown], 5500, 25);
    await shot('macro-2-knob');
    check('Knob: a glow along the ring, brighter the further round', () => {
      const lit = run[0].filter((s) => s.glow > 0);
      assert.ok(lit.length > 20);
      const far = lit.filter((s) => s.drawn > 0.8).map((s) => s.glow);
      const near = lit.filter((s) => s.drawn < 0.3).map((s) => s.glow);
      assert.ok(far.length && near.length && Math.min(...far) > Math.max(...near), `${Math.min(...far)} over ${Math.max(...near)}`);
    });
    check('Knob: ticks round the ring, as many lit as the turn has passed', () => {
      assert.ok(run[1].every((s) => s.ticks > 12));
      assert.ok(new Set(run[1].map((s) => s.lit)).size > 8);
    });
    check('Knob: a trail behind the pointer as it turns', () => {
      assert.ok(run[2].some((s) => s.trail > 2) && run[2].filter((s) => s.trail).length > run[2].length / 2);
    });
    check('Knob: the value the Recall hand lets go of, thrown up', () => {
      const words = new Set(run[3].flatMap((s) => s.thrown));
      assert.ok(words.has('20') && words.has('85'), [...words].join(' '));
      assert.ok(run[3].some((s) => !s.thrown.length));
    });
    await turn(ids.ValueThrown, -40, { hold: 200 });
    const after = await sample([ids.ValueThrown], 500, 20);
    check('Knob: a real hand\'s value thrown as it lets go', () => {
      const words = after[0].flatMap((s) => s.thrown);
      assert.ok(words.length > 3 && words.every((w) => /^\d+$/.test(w) && w === after[0][0].readout), `${words.slice(0, 3).join(' ')} / ${after[0][0].readout}`);
    });
  }

  if (want('lanes')) {
    ids = await open('Lanes');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Flow, ids.Cascade, ids.Reach, ids.Curve], 4500, 25);
    await shot('macro-3-lanes');
    check('Lanes: light running along a lane as it moves', () => {
      const moving = run[0].filter((s) => s.flow.length);
      assert.ok(moving.length > run[0].length / 3 && distinct(moving, "flow") > 15, `${moving.length} of ${run[0].length}, ${distinct(moving, "flow")} distinct`);
    });
    check('Lanes: each lane following a moment after the one above, the numbers saying where each is', () => {
      const lag = (s, k) => Math.abs(s.lanes[k] - s.reads[k]);
      assert.ok(run[1].every((s) => lag(s, 0) < 0.03), 'the first keeps up');
      assert.ok(run[1].some((s) => lag(s, 3) > 0.05), `the last a moment behind: ${Math.max(...run[1].map((s) => lag(s, 3))).toFixed(3)}`);
    });
    check('Lanes: each lane\'s reach outlined; the curve each follows, a dot riding it', () => {
      assert.ok(run[2].every((s) => s.reach === 4));
      assert.ok(run[3].every((s) => s.curves === 4 && s.dots.length === 4) && distinct(run[3], 'dots') > 15);
    });
  }

  if (want('links')) {
    ids = await open('Links');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Wires, ids.EndFlash, ids.ReverseMarks], 6000, 25);
    await shot('macro-4-links');
    check('Links: a wire to each lane, lit while it moves', () => {
      assert.ok(run[0].every((s) => s.wires.length === 4));
      assert.ok(run[0].some((s) => Math.max(...s.wires) > 0.5) && run[0].some((s) => s.wireDots > 0));
    });
    check('Links: a lane flashes as it reaches an end, and not between', () => {
      assert.ok(run[1].some((s) => s.ends > 0) && run[1].some((s) => s.ends === 0));
    });
    check('Links: chevrons along the lanes going the other way, running back as it turns', () => {
      assert.ok(run[2].every((s) => s.chevrons.length > 4));
      assert.ok(distinct(run[2], 'chevrons') > 10);
    });
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    // Look here plays when the panel's script plays it, 1.5 s after the script starts and every 4 s
    // after, and the script starts once its language has loaded: on a busy runner that was later than
    // the 5.2 s above took to pass (CI, 2026-12-10). So it is also waited for, up to a round more.
    const lookedAt = attention[2].some((s) => s.moving.length) || await page.waitForFunction(
      (sel) => document.querySelector(sel)?.getAnimations({ subtree: true }).some((a) => a.playState === 'running'),
      inPreview(ids.LookHere), { timeout: 9000, polling: 50 }).then(() => true, () => false);
    check('Attention: Pulse and Breathe move the whole macro; Look here when its script plays it', () => {
      for (const run of attention.slice(0, 2)) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1).moving));
      assert.ok(lookedAt, 'Look here played');
      assert.ok(attention.every((run) => run.every((s) => s.demo === '' && s.drawn === run[0].drawn)));
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Knob');
    await kit.preview(true);
    const knob = await sample([ids.RingGlow, ids.RingTicks, ids.Trail], 1200, 60);
    ids = await open('Lanes');
    await kit.preview(true);
    const lanes = await sample([ids.Flow, ids.Reach, ids.Curve], 1200, 60);
    check('Reduced motion: no Demo, no trail, no flow; the ring, the reach and the curves are there', () => {
      for (const run of [...knob, ...lanes]) assert.ok(run.every((s) => s.demo === '' && s.drawn === run[0].drawn));
      assert.ok(knob[0].every((s) => s.glow > 0) && knob[1].every((s) => s.ticks > 12) && knob[2].every((s) => !s.trail));
      assert.ok(lanes[0].every((s) => !s.flow.length) && lanes[1].every((s) => s.reach === 4) && lanes[2].every((s) => s.curves === 4));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('macroShowcase: all checks passed');
} finally {
  await kit.close();
}
