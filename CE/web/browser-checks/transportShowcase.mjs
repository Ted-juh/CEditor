/**
 * The Components showcase's Transport panels (CE/panels/Components/Transport/, scripts/componentPanels.js),
 * opened as File > Open opens them and played in Preview. Each transport wears one built-in preset
 * (utils/transportPresets.js), and this holds what its caption promises, read from what the drawing says
 * (`data-tr-demo`, `data-tr-beats`, `data-tr-running`) and what it draws:
 *
 *   - Demo: a clock drawn running by itself, and one counting in first; the panel's real clock never
 *     starts and nothing is sent while they do; Play runs the real one, which every transport then shows;
 *     Stop, and two seconds on the Demos run again; none of it on the editor's canvas.
 *   - Beat: the face flashing, the lamps counting the bar, the pendulum end to end, a ring each bar.
 *   - Position: the bar rolling over, the line through the bar, the loop going round, the count-in thrown.
 *   - Tempo: the tempo pulsing on the beat; the eighths, the one playing lit, the off-beats late.
 *   - Attention: the whole transport moves; Look here when its script plays it.
 *   - Reduced motion: no Demo clock runs, and the lamps are still there.
 *
 *   node browser-checks/transportShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2100, height: 1100 });
const { page } = kit;
await page.clock.install();
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const PANELS = new URL('../../panels/Components/Transport/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Transport ${name}.conspire`, PANELS);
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

/** Every `every` ms for `ms`, what each named transport draws. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      const svg = el?.querySelector('svg.transport');
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      const texts = all('text').map((t) => t.textContent.trim());
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        demo: svg.dataset.trDemo === '1', running: svg.dataset.trRunning === '1', beats: Number(svg.dataset.trBeats),
        flash: Number(svg.querySelector('.tr-flash')?.getAttribute('opacity') ?? 0),
        lit: all('.tr-lamp').findIndex((c) => c.dataset.lit === '1'), lamps: all('.tr-lamp').length,
        angle: Number(svg.querySelector('.tr-pendulum')?.dataset.angle ?? NaN),
        ring: !!svg.querySelector('.tr-ring'), roll: !!svg.querySelector('.tr-roll-in'),
        progress: Number(svg.querySelector('.tr-progress')?.getAttribute('width') ?? NaN),
        loopHead: Number(svg.querySelector('.tr-loop-head')?.getAttribute('x') ?? NaN),
        counts: all('.tr-count').map((c) => c.textContent),
        countingIn: texts.some((t) => t.startsWith('−')),
        pulse: svg.querySelector('.tr-bpm')?.getAttribute('transform') ?? '',
        swingLit: all('.tr-swing').findIndex((l) => l.dataset.lit === '1'), swingTicks: all('.tr-swing').map((l) => Number(l.getAttribute('x1'))),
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
const realRunning = () => page.evaluate(async () => {
  const { transport } = await window.__ceImport('/src/CE_Application/stores/transport.js');
  let state = {};
  transport.subscribe((v) => { state = v; })();
  return state.running === true || state.countingIn === true;
});
const pressPlay = async (id) => { const b = await page.locator(inPreview(id)).first().boundingBox(); await page.mouse.click(b.x + 18, b.y + b.height / 2); };
const distinct = (run, key) => new Set(run.map((s) => s[key]).filter((v) => !Number.isNaN(v))).size;
const ONLY = String(process.env.TRANSPORT_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Run, ids.CountInAndRun], 800, 60, onCanvas);
    check('No Demo clock runs on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => !s.demo && !s.running));
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    const run = await sample([ids.Run, ids.CountInAndRun], 3500, 40);
    await shot('transport-1-demo');
    const sent = await kit.sent();
    const busy = await realRunning();
    check('Demo: a clock drawn running by itself; another counting in first, then running', () => {
      assert.ok(run[0].every((s) => s.demo && s.running) && Math.max(...run[0].map((s) => s.beats)) > 4, 'running, past a bar');
      assert.ok(run[1].some((s) => s.countingIn) && run[1].some((s) => s.running), 'counted in, then running');
    });
    check('Demo: the panel\'s real clock never starts, and nothing is sent', () => {
      assert.equal(busy, false);
      assert.deepEqual(sent, []);
    });
    await pressPlay(ids.Run);
    await kit.settle(600);
    const real = await sample([ids.Run, ids.CountInAndRun], 600, 60);
    const nowBusy = await realRunning();
    check('Demo: Play runs the real clock, and both transports show it, not their Demos', () => {
      assert.equal(nowBusy, true);
      for (const r of real) assert.ok(r.every((s) => !s.demo), JSON.stringify(r[0]));
      assert.ok(real[0].at(-1).beats > real[0][0].beats, 'and it moves');
    });
    await kit.armHand();
    await pressPlay(ids.Run);
    const back = await sample([ids.Run], 2800, 80);
    const handAt = await kit.lastHand();
    check('Demo: Stop, and two seconds on the Demo runs again', () => {
      assert.ok(back[0].filter((s) => s.at - handAt < 1500).every((s) => !s.demo) && back[0].at(-1).demo);
    });
  }

  if (want('beat')) {
    ids = await open('Beat');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.BeatFlash, ids.BeatLamps, ids.Pendulum, ids.DownbeatRing], 4500, 20);
    await shot('transport-2-beat');
    check('Beat: the face flashes on the beat; the lamps count the bar; the pendulum swings end to end; a ring each bar', () => {
      // Counted as flashes, each a rise from dark: a beat's flash lasts a quarter of it (150 ms at 100
      // bpm), and some seven beats come in the 4.5 s. Not as a flash over 0.2, which only the first
      // 25 ms of a downbeat reaches, twice in the run: three checks at once on CI drew no frame in either.
      const flashes = run[0].filter((s, i) => i && s.flash > 0 && run[0][i - 1].flash === 0).length;
      assert.ok(flashes >= 4 && run[0].some((s) => s.flash === 0), `${flashes} flashes`);
      assert.deepEqual([...new Set(run[1].map((s) => s.lit))].sort(), [0, 1, 2, 3]);
      const angles = run[2].map((s) => s.angle);
      assert.ok(Math.min(...angles) < -24 && Math.max(...angles) > 24, `${Math.min(...angles)} to ${Math.max(...angles)}`);
      assert.ok(run[3].some((s) => s.ring) && run[3].some((s) => !s.ring));
    });
  }

  if (want('position')) {
    ids = await open('Position');
    // Count-in starts as Preview mounts. Its first number can be gone by
    // the time Preview returns to Node, so collect the actual text changes.
    // Give the first beat a frame before a slow mount can consume it.
    await page.clock.pauseAt(await page.evaluate(() => Date.now() + 1000));
    const countIn = await page.evaluateHandle(sel => {
      const counts = new Set();
      const mount = new MutationObserver(() => {
        const control = document.querySelector(sel);
        if (!control) return;
        mount.disconnect();
        const collect = () => {
          for (const text of control.querySelectorAll('.tr-count')) counts.add(text.textContent);
        };
        collect();
        changes = new MutationObserver(collect);
        changes.observe(control, { subtree: true, childList: true, characterData: true });
      });
      let changes;
      mount.observe(document.body, { subtree: true, childList: true });
      return { counts, stop() { mount.disconnect(); changes?.disconnect(); } };
    }, inPreview(ids.CountInThrown));
    let run, counts;
    try {
      await kit.preview(true);
      const sampling = sample([ids.BarOdometer, ids.BarProgress, ids.LoopSweep, ids.CountInThrown], 6000, 20);
      await page.clock.runFor(6016);
      run = await sampling;
      counts = await countIn.evaluate(state => [...state.counts]);
    } finally {
      await page.clock.resume();
      await countIn.evaluate(state => state.stop());
      await countIn.dispose();
    }
    await shot('transport-3-position');
    check('Position: the bar rolls over; the line fills through each bar; the loop goes round; all four count-in numbers appear', () => {
      assert.ok(run[0].some((s) => s.roll) && run[0].some((s) => !s.roll));
      const widths = run[1].map((s) => s.progress);
      assert.ok(widths.some((w, i) => i && w < widths[i - 1] - 50), 'fills and starts again');
      const heads = run[2].map((s) => s.loopHead);
      assert.ok(heads.some((x, i) => i && x < heads[i - 1] - 50), 'comes round');
      assert.ok(run[2].every((s) => s.beats < 8.01), 'inside its two bars');
      assert.deepEqual([...new Set([...counts, ...run[3].flatMap((s) => s.counts)])].sort(), ['1', '2', '3', '4']);
    });
  }

  if (want('tempo')) {
    ids = await open('Tempo');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.TempoPulse, ids.SwingLean], 3000, 15);
    await shot('transport-4-tempo');
    check('Tempo: the tempo pulses on the beat; the eighths lit in turn, the off-beats late by the swing', () => {
      assert.ok(run[0].some((s) => /scale\(1\.1/.test(s.pulse)) && run[0].some((s) => s.pulse === ''));
      assert.ok(distinct(run[1], 'swingLit') >= 6);
      const ticks = run[1][0].swingTicks;
      const onBeat = ticks[2] - ticks[0];
      assert.ok(ticks[1] - ticks[0] > onBeat * 0.55, `the off-beat ${(ticks[1] - ticks[0]).toFixed(1)} px after a beat of ${onBeat.toFixed(1)}`);
    });
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole transport; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1).moving));
      assert.ok(attention.every((run) => run.every((s) => !s.demo && !s.running)));
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Beat');
    await kit.preview(true);
    const still = await sample([ids.BeatFlash, ids.BeatLamps], 1500, 60);
    check('Reduced motion: no Demo clock runs, and the lamps are still there', () => {
      for (const run of still) assert.ok(run.every((s) => !s.demo && !s.running));
      assert.ok(still[1].every((s) => s.lamps === 4 && s.lit === -1));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('transportShowcase: all checks passed');
} finally {
  await kit.close();
}
