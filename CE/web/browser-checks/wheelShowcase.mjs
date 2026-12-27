/**
 * The Components showcase's pitch and mod wheel panels (CE/panels/Components/Pitch and mod wheels/,
 * scripts/componentPanels.js), opened as File > Open opens them and played in Preview. Each wheel wears
 * one built-in preset (utils/wheelPresets.js), and this holds what its caption promises, read from what
 * the drawing says (`data-wheel-value`: where the wheel is drawn; `data-wheel-held`) and what it draws:
 *
 *   - Demo: each wheel moves by itself; nothing is sent while it does, though its value is bound to a
 *     synth parameter; a hand takes it over and the parameter is written; let go, it waits, then the
 *     Demo comes back; none of it on the editor's canvas.
 *   - Wheel: the surface rolls; a sprung wheel shudders as it arrives at rest; it lifts under the hand;
 *     a tick of light passing the centre.
 *   - Light: lit by how far it is bent; a rail and LEDs to the value; the lamp lit at rest, out when
 *     bent.
 *   - Readout: semitones and MIDI words; the value thrown up as the hand lets go.
 *   - Trace: the arc, the echoes, the nearest tick lit.
 *   - Attention: the whole wheel moves; Look here when its script plays it.
 *   - Reduced motion: no Demo moves a wheel, and what shows the value still does.
 *
 *   node browser-checks/wheelShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';

const SHOTS = process.argv[2] ?? '';
const PARAMETER = 'wheel_check';
const kit = await boot({ width: 2100, height: 1100 });
const { page } = kit;
await page.clock.install();
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const PANELS = new URL('../../panels/Components/Pitch and mod wheels/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** The Labels attached to the open panel's controls: control id -> { what it shows: the Label's id }. */
let attached = {};

/** Open a showcase panel as File > Open does; its controls' ids by name. `bound` binds a wheel's value. */
async function open(name, { bound = '' } = {}) {
  await kit.preview(false);
  const path = new URL(`Pitch and mod wheels ${name}.conspire`, PANELS);
  const text = readFileSync(path, 'utf8');
  const opened = await page.evaluate(async ({ text, path }) => {
    const { deserializePanel } = await window.__ceImport('/src/CE_Application/stores/panelModel.js');
    const { addPanel } = await window.__ceImport('/src/CE_Application/stores/panels.js');
    const panel = deserializePanel(text, path, null);
    addPanel(panel);
    const shown = {};
    for (const c of panel.controls) {
      const t = c._children.Text;
      if (t?.shows && t?.showsControl) (shown[t.showsControl] ??= {})[t.shows] = c._children.Core.id;
    }
    return { ids: Object.fromEntries(panel.controls.map((c) => [c._children.Core.name, c._children.Core.id])), shown };
  }, { text, path: decodeURIComponent(path.pathname) });
  attached = opened.shown;
  const ids = opened.ids;
  await kit.settle(600);
  if (bound) await kit.set(ids[bound], { 'DeviceBindings.bindings': [{ kind: 'deviceParameter', parameterId: PARAMETER, deviceRole: 'mainSynth', port: 'value' }] });
  const trust = page.getByRole('button', { name: 'Enable scripts for this session' });
  if (await trust.count()) { await trust.first().click(); await kit.settle(500); }
  return ids;
}
const inPreview = (id) => `.preview-surface [data-control-id="${id}"]`;
const onCanvas = (id) => `.panel-surface:not(.preview-surface) [data-control-id="${id}"]`;

/** Every `every` ms for `ms`, what each named wheel draws. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, labels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      const svg = el?.querySelector('svg.ribbon');
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      const body = svg.querySelector('.wheel-body');
      const num = (n, a) => Number(n?.getAttribute(a) ?? NaN);
      const notch = svg.querySelector('.wheel-notch');
      // The Label attached to it that shows `what` of it (utils/labelShows.js): its words, and how lit it is drawn.
      const label = (what) => (labels[i]?.[what] ? document.querySelector(labels[i][what]) : null);
      const wordsOf = (node) => node?.textContent.trim() ?? '';
      const litOf = (node) => {
        let lit = 1;
        for (let at = [...(node?.querySelectorAll('*') ?? [])].findLast((n) => n.childElementCount === 0 && n.textContent.trim()); at && node.contains(at); at = at.parentElement) lit *= Number(getComputedStyle(at).opacity);
        return node ? lit : 0;
      };
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        v: Number(body?.dataset.wheelValue ?? NaN), held: body?.dataset.wheelHeld === '1',
        lift: body?.getAttribute('transform') ?? '',
        notch: notch ? notch.getBoundingClientRect().y : null,
        ridges: all('.wheel-ridges line').map((l) => Math.round(num(l, 'y1'))).join(','),
        detent: all('.wheel-detent').length, light: Number(svg.querySelector('.wheel-bend-light')?.getAttribute('opacity') ?? 0),
        rail: num(svg.querySelector('.wheel-rail'), 'height'), leds: all('.wheel-led[data-lit="1"]').length,
        lamp: svg.querySelector('.wheel-lamp')?.dataset.lit ?? '',
        words: [...all('text').map((t) => t.textContent), wordsOf(label('value'))].filter(Boolean), thrown: svg.querySelector('.wheel-thrown') ? num(svg.querySelector('.wheel-thrown'), 'y') : null,
        arc: !!svg.querySelector('.wheel-arc'), echoes: all('.wheel-echo').length,
        tick: all('.wheel-tick').findIndex((t) => t.dataset.lit === '1'),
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
}), { sels: ids.map(where), labels: ids.map((id) => Object.fromEntries(Object.entries(attached[id] ?? {}).map(([what, labelId]) => [what, where(labelId)]))), ms, every });
const values = (run) => new Set(run.map((s) => s.v.toFixed(2))).size;
// The Demo keeps moving on its own clock. Step through every frame of its
// travel so a busy page cannot collapse a sweep to a handful of readings.
async function demoFrames(ids, ms, act = () => {}) {
  await page.clock.pauseAt(await page.evaluate(() => Date.now() + 1000));
  try {
    const run = sample(ids, ms, 16);
    await act();
    await page.clock.runFor(ms + 16);
    return await run;
  } finally {
    await page.clock.resume();
  }
}
const writes = () => page.evaluate(async (parameter) => {
  const { deviceSyncFeedback } = await window.__ceImport('/src/CE_Application/stores/deviceSyncFeedback.js');
  let state = {};
  deviceSyncFeedback.subscribe((v) => { state = v; })();
  return Number(state.mainSynth?.writes?.[parameter]?.sequence ?? 0);
}, PARAMETER);
const centre = async (id) => { const b = await page.locator(inPreview(id)).first().boundingBox(); return { x: b.x + b.width / 2, y: b.y + b.height / 2 }; };
/** Grab a wheel at its middle and move it `dy` px; `release` lets go after. */
async function bend(id, dy, { release = true } = {}) {
  const at = await centre(id);
  await page.mouse.move(at.x, at.y);
  await page.mouse.down();
  await page.mouse.move(at.x, at.y + dy, { steps: 10 });
  if (release) await page.mouse.up();
}
const ONLY = String(process.env.WHEEL_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo', { bound: 'SwellMod' });
    const editing = await sample([ids.VibratoPitch, ids.SwellMod], 800, 60, onCanvas);
    check('Nothing moves on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && values(run) === 1, `${values(run)} values`);
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    const before = await writes();
    const run = await sample([ids.VibratoPitch, ids.SwellMod, ids.SweepMod], 3000, 30);
    await shot('wheel-1-demo');
    const after = await writes();
    check('Demo: each wheel moves by itself in Preview', () => {
      // Over fifteen values, or (a busy page sampling fewer times than that would need: 4x CPU
      // throttling, 14 values) a new value in at least half the samples it took.
      for (const r of run) assert.ok(values(r) > Math.min(15, r.length / 2), `${values(r)} values in ${r.length} samples`);
    });
    check('Demo: nothing is sent while it does, though the Swell wheel\'s value is bound to a synth parameter', () => assert.equal(after, before));
    await bend(ids.SwellMod, -40, { release: false });
    await kit.settle(200);
    const holding = await sample([ids.SwellMod], 400, 40);
    // When the hand let go, as the page saw it: the Demo's wait is counted from there, not from when the
    // sampling after it began, which a busy page starts late (CI, 2026-12-17: "still for a moment").
    await page.evaluate(() => { window.__letGo = null; document.addEventListener('pointerup', () => { window.__letGo = performance.now(); }, { capture: true, once: true }); });
    let byHand;
    const back = await demoFrames([ids.SwellMod], 3200, async () => {
      await page.mouse.up();
      byHand = await writes();
    });
    check('Demo: a hand takes the wheel over, and the bound parameter is written', () => {
      assert.ok(holding[0].every((s) => s.held) && values(holding[0]) <= 2, JSON.stringify(holding[0].slice(-2)));
      assert.ok(byHand > after, `${byHand} writes, ${after} before`);
    });
    const letGo = await page.evaluate(() => window.__letGo);
    check('Demo: let go, it waits, then the Demo takes it again', () => {
      // DEMO_RESUME_MS (1500) after the hand lets go, eased in over DEMO_BLEND_MS (600).
      const since = (s) => s.at - letGo;
      assert.ok(letGo !== null && back[0][0].at >= letGo, 'the release was seen');
      const still = back[0].filter((s) => since(s) < 1200);
      if (still.length < 3) console.log(`  ..  Demo: the first sample came ${Math.round(back[0][0].at - letGo)} ms after the release; ${still.length} in its wait`);
      assert.ok(values(still) <= 2, `still for a moment: ${values(still)} values in ${still.length} samples`);
      assert.ok(values(back[0].filter((s) => since(s) > 2300)) > 5, 'then moving');
    });
  }

  if (want('wheel')) {
    ids = await open('Wheel');
    await kit.preview(true);
    await kit.settle(400);
    const roll = await demoFrames([ids.RollingRidgesMod, ids.DetentTickPitch], 2500);
    // Vibrato crosses centre every 150 ms and can renew the 280 ms tick
    // before it fades. Hold the wheel off centre to stop those crossings.
    await bend(ids.DetentTickPitch, -60, { release: false });
    await page.waitForFunction(sel => {
      const wheel = document.querySelector(sel);
      const body = wheel?.querySelector('.wheel-body');
      return body?.dataset.wheelHeld === '1' && Math.abs(Number(body.dataset.wheelValue) - 0.5) > 0.01
        && !wheel.querySelector('.wheel-detent');
    }, inPreview(ids.DetentTickPitch));
    await page.mouse.up();
    check('Wheel: its surface rolls as it moves; a tick of light as it passes the centre', () => {
      assert.ok(new Set(roll[0].map((s) => s.ridges)).size > 10, 'the ridges move');
      assert.ok(roll[1].some((s) => s.detent > 0), 'the tick appears during vibrato');
    });
    await bend(ids.SettlePitch, -60, { release: false });
    const settling = await demoFrames([ids.SettlePitch], 1200, () => page.mouse.up());
    const rest = settling[0].filter((s) => Math.abs(s.v - 0.5) < 0.004);
    check('Wheel: a sprung wheel shudders as it arrives at rest', () => {
      const ys = new Set(rest.map((s) => Math.round(s.notch * 2)));
      assert.ok(rest.length > 5 && ys.size >= 3, `${ys.size} places at rest`);
    });
    await bend(ids.LiftMod, -30, { release: false });
    await kit.settle(250);
    const lifted = await sample([ids.LiftMod], 200, 40);
    await page.mouse.up();
    // The release may land between slow frames. Start the stability check
    // once the renderer has drawn the unheld wheel at its resting scale.
    await page.waitForFunction(sel => {
      const body = document.querySelector(sel + ' .wheel-body');
      return body && body.dataset.wheelHeld !== '1' && !body.getAttribute('transform');
    }, inPreview(ids.LiftMod), { timeout: 3000 });
    const down = await sample([ids.LiftMod], 100, 40);
    await shot('wheel-2-wheel');
    check('Wheel: it lifts while held, and settles back when let go', () => {
      assert.ok(lifted[0].every((s) => /scale\(1\.0[5-6]/.test(s.lift)), lifted[0][0].lift);
      assert.ok(down[0].every((s) => s.lift === ''), down[0][0].lift);
    });
  }

  if (want('light')) {
    ids = await open('Light');
    await kit.preview(true);
    await kit.settle(400);
    const run = await demoFrames([ids.BendLightPitch, ids.FillRailMod, ids.LedLadderMod], 2500);
    check('Light: lit by how far it is bent; a rail and LEDs to the value', () => {
      const lights = run[0].map((s) => s.light);
      assert.ok(Math.max(...lights) > Math.min(...lights) + 0.1, lights.slice(0, 6).join(' '));
      assert.ok(new Set(run[1].map((s) => Math.round(s.rail))).size > 10, 'the rail fills and empties');
      assert.ok(new Set(run[2].map((s) => s.leds)).size > 5, 'the LEDs count up and down');
    });
    const resting = await sample([ids.CentreLampPitch], 200, 40);
    await bend(ids.CentreLampPitch, -50, { release: false });
    await kit.settle(150);
    const bent = await sample([ids.CentreLampPitch], 200, 40);
    await page.mouse.up();
    await shot('wheel-3-light');
    check('Light: the lamp is lit at rest, and out while bent', () => {
      assert.ok(resting[0].every((s) => s.lamp === '1') && bent[0].every((s) => s.lamp === '0'));
    });
  }

  if (want('readout')) {
    ids = await open('Readout');
    await kit.preview(true);
    await kit.settle(400);
    const run = await demoFrames([ids.SemitonesPitch, ids.MidiValuePitch, ids.MidiValueMod], 2000);
    check('Readout: semitones of the bend, and the value as MIDI says it', () => {
      assert.ok(run[0].every((s) => s.words.some((w) => /^(0\.0|[+−]\d+\.\d) st$/.test(w))) && new Set(run[0].map((s) => s.words.join())).size > 5);
      assert.ok(run[1].every((s) => s.words.some((w) => /^(0|[+−]\d{1,4})$/.test(w))), JSON.stringify(run[1][0].words));
      assert.ok(run[2].every((s) => s.words.some((w) => /^\d{1,3}$/.test(w) && Number(w) <= 127)), JSON.stringify(run[2][0].words));
    });
    await bend(ids.ValuesThrownMod, -50, { release: false });
    const throwing = await demoFrames([ids.ValuesThrownMod], 700, () => page.mouse.up());
    const thrown = throwing[0].map((s) => s.thrown).filter((y) => y !== null);
    await shot('wheel-4-readout');
    check('Readout: the value thrown up as the hand lets go', () => {
      assert.ok(thrown.length > 5 && thrown.at(-1) < thrown[0], thrown.slice(0, 4).join(' '));
    });
  }

  if (want('trace')) {
    ids = await open('Trace');
    await kit.preview(true);
    await kit.settle(400);
    const run = await demoFrames([ids.BendArcPitch, ids.EchoMod, ids.TicksPitch], 2500);
    await shot('wheel-5-trace');
    check('Trace: an arc from rest; echoes where it was; the nearest tick lit, and moving', () => {
      assert.ok(run[0].some((s) => s.arc));
      assert.ok(run[1].some((s) => s.echoes >= 3), `${Math.max(...run[1].map((s) => s.echoes))} echoes`);
      assert.ok(new Set(run[2].map((s) => s.tick)).size >= 3, [...new Set(run[2].map((s) => s.tick))].join(' '));
    });
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.PulsePitch, ids.BreatheMod, ids.LookHerePitch], 5200, 100);
    check('Attention: Pulse and Breathe move the whole wheel; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1)));
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Trace');
    await kit.preview(true);
    const still = await sample([ids.BendArcPitch, ids.TicksPitch], 1500, 60);
    check('Reduced motion: no Demo moves a wheel, and the ticks still show', () => {
      for (const run of still) assert.equal(values(run), 1);
      assert.ok(still[1].every((s) => s.tick >= 0));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('wheelShowcase: all checks passed');
} finally {
  await kit.close();
}
