/**
 * The Components showcase's Crossfader panels (CE/panels/Components/Crossfader/, scripts/componentPanels.js),
 * opened as File > Open opens them and played in Preview. Each fader wears one built-in preset
 * (utils/crossfaderPresets.js), and this holds what its caption promises, read from what the drawing says
 * (`data-xfade-mix`: where the handle is drawn; `data-xfade-held`; `data-xfade-demo`) and what it draws:
 *
 *   - Demo: each handle moves by itself; nothing is sent while it does, though its mix is bound to a
 *     synth parameter; a hand takes it over and the parameter is written; let go, it waits, then the
 *     Demo comes back; none of it on the editor's canvas.
 *   - Handle: it lifts under the hand; a tick of light through the centre; it shudders arriving at its
 *     spring's rest; ghosts where it just was.
 *   - Blend: each end lit by its gain, the gain meters, a wash, a flash at an end.
 *   - Words: the blend in percent and in decibels; a side's name thrown up at its end.
 *   - Attention: the whole fader moves; Look here when its script plays it.
 *   - Reduced motion: no Demo moves a handle, and the readout still says the blend.
 *
 *   node browser-checks/crossfaderShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';

const SHOTS = process.argv[2] ?? '';
const PARAMETER = 'crossfader_check';
const kit = await boot({ width: 2100, height: 1100 });
const { page } = kit;
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const PANELS = new URL('../../panels/Components/Crossfader/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** The Labels attached to the open panel's controls: control id -> { what it shows: the Label's id }. */
let attached = {};

/** Open a showcase panel as File > Open does; its controls' ids by name. `bound` binds a fader's mix. */
async function open(name, { bound = '' } = {}) {
  await kit.preview(false);
  const path = new URL(`Crossfader ${name}.conspire`, PANELS);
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
  if (bound) await kit.set(ids[bound], { 'DeviceBindings.bindings': [{ kind: 'deviceParameter', parameterId: PARAMETER, deviceRole: 'mainSynth', port: 'mix' }] });
  const trust = page.getByRole('button', { name: 'Enable scripts for this session' });
  if (await trust.count()) { await trust.first().click(); await kit.settle(500); }
  return ids;
}
const inPreview = (id) => `.preview-surface [data-control-id="${id}"]`;
const onCanvas = (id) => `.panel-surface:not(.preview-surface) [data-control-id="${id}"]`;

/** Every `every` ms for `ms`, what each named fader draws. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, labels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      const svg = el?.querySelector('svg.xfader');
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      const opacity = (q) => Number(svg.querySelector(q)?.getAttribute('opacity') ?? 0);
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
        v: Number(svg.dataset.xfadeMix), held: svg.dataset.xfadeHeld === '1', demo: svg.dataset.xfadeDemo === '1',
        lift: svg.querySelector('.xfade-handle')?.getAttribute('transform') ?? '',
        handleX: (() => { const r = svg.querySelector('.xfade-handle')?.getBoundingClientRect(); return r ? r.x + r.width / 2 : null; })(),
        snap: opacity('.xfade-snap'), trail: all('.xfade-trail').length,
        glowA: opacity('.xfade-glow-a'), glowB: opacity('.xfade-glow-b'),
        meters: all('[data-part="gainA"], [data-part="gainB"]').length
          ? all('[data-part="gainA"], [data-part="gainB"]').map((g) => { const r = g.getBoundingClientRect(); return Math.max(r.width, r.height); })
          : all('rect').filter((r) => r.getAttribute('height') === '3').map((r) => Number(r.getAttribute('width'))),
        // Its A and B words, which are Labels attached to it: what they read and how lit they are drawn.
        nameA: wordsOf(label('start')), nameB: wordsOf(label('end')), litA: litOf(label('start')), litB: litOf(label('end')),
        wash: !!svg.querySelector('.xfade-wash'), cut: opacity('.xfade-cut'),
        readout: svg.querySelector('.xfade-readout')?.textContent ?? '',
        thrown: svg.querySelector('.xfade-thrown') ? { text: svg.querySelector('.xfade-thrown').textContent, y: Number(svg.querySelector('.xfade-thrown').getAttribute('y')) } : null,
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
const writes = () => page.evaluate(async (parameter) => {
  const { deviceSyncFeedback } = await window.__ceImport('/src/CE_Application/stores/deviceSyncFeedback.js');
  let state = {};
  deviceSyncFeedback.subscribe((v) => { state = v; })();
  return Number(state.mainSynth?.writes?.[parameter]?.sequence ?? 0);
}, PARAMETER);
/** Take a fader's handle at `from` (0..1 along its track), move it to `to`; `release` lets go after. */
async function drag(id, from, to, { release = true } = {}) {
  const b = await page.locator(inPreview(id)).first().boundingBox();
  const x = (m) => b.x + 10 + m * (b.width - 20);
  const y = b.y + b.height / 2;
  await page.mouse.move(x(from), y);
  await page.mouse.down();
  await page.mouse.move(x(to), y, { steps: 12 });
  if (release) await page.mouse.up();
}
const ONLY = String(process.env.XFADE_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo', { bound: 'Drift' });
    const editing = await sample([ids.Sweep, ids.Cuts], 800, 60, onCanvas);
    check('Nothing moves on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && values(run) === 1, `${values(run)} values`);
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    const before = await writes();
    const run = await sample([ids.Sweep, ids.Cuts, ids.Drift], 3000, 30);
    await shot('crossfader-1-demo');
    const after = await writes();
    check('Demo: each handle moves by itself in Preview', () => {
      // Counted as moves from one sample to the next, not as positions seen: Cuts sits at an end and
      // slides to the other in 18 ms, so the positions between are only seen on a frame drawn mid-cut,
      // and with three checks at once this machine drew too few of those (4 positions, eight cuts).
      const moves = (r) => r.filter((s, i) => i && s.v !== r[i - 1].v).length;
      for (const r of run) assert.ok(r.every((s) => s.demo) && moves(r) > 5, `${moves(r)} moves, ${values(r)} values`);
    });
    check('Demo: nothing is sent while it does, though the Drift fader\'s mix is bound to a synth parameter', () => assert.equal(after, before));
    await drag(ids.Drift, 0.5, 0.15, { release: false });
    await kit.settle(200);
    const holding = await sample([ids.Drift], 400, 40);
    // When the hand let go, as the page saw it: the Demo's wait is counted from there, not from when the
    // sampling after it began, which a busy page starts late (the wheel's check failed so on CI, 2026-12-17).
    await page.evaluate(() => { window.__letGo = null; document.addEventListener('pointerup', () => { window.__letGo = performance.now(); }, { capture: true, once: true }); });
    await page.mouse.up();
    const byHand = await writes();
    check('Demo: a hand takes the handle over, and the bound parameter is written', () => {
      assert.ok(holding[0].every((s) => s.held && !s.demo) && values(holding[0]) <= 2, JSON.stringify(holding[0].slice(-2)));
      assert.ok(byHand > after, `${byHand} writes, ${after} before`);
    });
    const back = await sample([ids.Drift], 3000, 40);
    const letGo = await page.evaluate(() => window.__letGo);
    check('Demo: let go, it waits, then the Demo takes it again', () => {
      const since = (s) => s.at - letGo;
      assert.ok(letGo !== null && back[0][0].at >= letGo, 'the release was seen');
      const still = back[0].filter((s) => since(s) < 1100);
      if (still.length < 3) console.log(`  ..  Demo: the first sample came ${Math.round(back[0][0].at - letGo)} ms after the release; ${still.length} in its wait`);
      assert.ok(values(still) <= 2, `still for a moment: ${values(still)} values in ${still.length} samples`);
      // The Demo waits DEMO_RESUME_MS (1500) and eases in over DEMO_BLEND_MS (600) from where the hand
      // left the handle (0.15) to its own drift, which never comes below 0.24. Counted from the ease, not
      // after it: the drift is a slow swing, and a window of its own lands on a turning point in about one
      // phase in six, drawing two values (0.60, 0.61) while the Demo plays as it should. Where it falls
      // depends on how long the check took to get there, and on CI it fell there on every run of main
      // from 2026-12-14 on.
      const after = back[0].filter((s) => since(s) > 1600);
      assert.ok(values(after) > 3, `then moving: ${values(after)} values`);
      const drifting = back[0].filter((s) => since(s) > 2300);
      assert.ok(drifting.length && drifting.every((s) => s.demo && s.v > 0.2), `and the Demo's own: ${drifting.map((s) => s.v.toFixed(2)).join(' ')}`);
    });
  }

  if (want('handle')) {
    await page.clock.install();
    ids = await open('Handle');
    await kit.preview(true);
    await kit.settle(400);
    // A slow frame can miss the tick or the shudder at the end of a spring.
    // Start recording before release so the spring cannot finish between calls.
    async function sampleHandle(controls, ms, act = () => {}) {
      await page.clock.pauseAt(await page.evaluate(() => Date.now() + 1000));
      try {
        const recording = sample(controls, ms, 16);
        await act();
        await page.clock.runFor(ms + 16);
        return await recording;
      } finally {
        await page.clock.resume();
      }
    }
    const run = await sampleHandle([ids.DetentSnap, ids.ScratchTrail], 5600);
    check('Handle: a tick of light as it passes the centre; ghosts where it just was', () => {
      const glow = run[0].map((s) => s.snap);
      assert.ok(glow.some((v) => v > 0.3), `the tick appears: ${glow.join(' ')}`);
      assert.ok(glow.includes(0), `the tick goes dark: ${glow.join(' ')}`);
      assert.ok(run[1].some((s) => s.trail >= 2), `${Math.max(...run[1].map((s) => s.trail))} ghosts`);
    });
    await drag(ids.Lift, 0.5, 0.2, { release: false });
    await kit.settle(250);
    const lifted = await sample([ids.Lift], 200, 40);
    await page.mouse.up();
    await kit.settle(300);
    const down = await sample([ids.Lift], 100, 40);
    check('Handle: it grows while held, and settles back when let go', () => {
      assert.ok(lifted[0].every((s) => s.held && /scale\(1\.1[78]/.test(s.lift)), lifted[0][0].lift);
      assert.ok(down[0].every((s) => !s.held && s.lift === ''), down[0][0].lift);
    });
    await drag(ids.Settle, 0.5, 0.9, { release: false });
    const settling = await sampleHandle([ids.Settle], 1200, () => page.mouse.up());
    const rest = settling[0].filter((s) => Math.abs(s.v - 0.5) < 0.004);
    await shot('crossfader-2-handle');
    check('Handle: let go, it springs back to the centre and shudders as it arrives', () => {
      const xs = new Set(rest.map((s) => Math.round(s.handleX * 2)));
      assert.ok(rest.length > 5 && xs.size >= 3, `${xs.size} places at rest`);
    });
  }

  if (want('blend')) {
    ids = await open('Blend');
    await kit.preview(true);
    await kit.settle(400);
    const run = await sample([ids.SideGlow, ids.GainMeters, ids.BlendWash, ids.CutFlash], 5600, 20);
    await shot('crossfader-3-blend');
    check('Blend: each end lit by its gain; the gain meters; the wash; a flash at an end', () => {
      const glows = run[0];
      assert.ok(glows.some((s) => s.glowA > 0.6 && s.glowB < 0.1) && glows.some((s) => s.glowB > 0.6 && s.glowA < 0.1), 'A lit at A, B at B');
      // Its A and B words are Labels attached to it, and the same gains light them (utils/labelText.js shownLight).
      assert.ok(glows.every((s) => s.nameA === 'A' && s.nameB === 'B'), `${glows[0].nameA} ${glows[0].nameB}`);
      assert.ok(glows.some((s) => s.litA > 0.9 && s.litB < 0.65) && glows.some((s) => s.litB > 0.9 && s.litA < 0.65), `the names lit by their gains: ${glows.slice(0, 4).map((s) => `${s.litA.toFixed(2)}/${s.litB.toFixed(2)}`).join(' ')}`);
      assert.ok(run[1].every((s) => s.litA === 1 && s.litB === 1), 'and not on a fader without Side glow');
      assert.ok(new Set(run[1].map((s) => s.meters.map((w) => Math.round(w)).join())).size > 5, 'the meters move');
      assert.ok(run[2].every((s) => s.wash));
      assert.ok(run[3].some((s) => s.cut > 0.3) && run[3].some((s) => s.cut === 0), 'flashes come and go');
    });
  }

  if (want('words')) {
    ids = await open('Words');
    await kit.preview(true);
    await kit.settle(400);
    const run = await sample([ids.Percent, ids.Decibels, ids.SideThrown], 4000, 25);
    await shot('crossfader-4-words');
    check('Words: the blend in percent and in decibels; a side\'s name thrown up at its end', () => {
      assert.ok(run[0].every((s) => /^A \d{1,3} · B \d{1,3}$/.test(s.readout)) && new Set(run[0].map((s) => s.readout)).size > 5, run[0][0].readout);
      assert.ok(run[0].every((s) => s.readout.split(' · ').reduce((n, part) => n + Number(part.split(' ')[1]), 0) === 100), 'a hundred between them');
      assert.ok(run[1].every((s) => /^A (0\.0|−\d+\.\d|−∞) dB · B (0\.0|−\d+\.\d|−∞) dB$/.test(s.readout)), run[1][0].readout);
      const thrown = run[2].map((s) => s.thrown).filter(Boolean);
      assert.ok(thrown.some((w) => w.text === 'A') && thrown.some((w) => w.text === 'B'), JSON.stringify(thrown.slice(0, 3)));
    });
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole fader; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1).moving));
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Words');
    await kit.preview(true);
    const still = await sample([ids.Percent, ids.SideThrown], 1500, 60);
    check('Reduced motion: no Demo moves a handle, and the readout still says the blend', () => {
      for (const run of still) assert.ok(values(run) === 1 && run.every((s) => !s.demo));
      assert.ok(still[0].every((s) => s.readout === 'A 50 · B 50'), still[0][0].readout);
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('crossfaderShowcase: all checks passed');
} finally {
  await kit.close();
}
