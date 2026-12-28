/**
 * The Components showcase's XY pad panels (CE/panels/Components/XY pad/, scripts/componentPanels.js),
 * opened as File > Open opens them and played in Preview. Each pad wears one built-in preset
 * (utils/joystickPresets.js), and this holds what its caption promises, read from what the drawing
 * says (`data-joy-x`, `-y`, `-held`: where the puck is drawn and whether a hand holds it) and from
 * what it draws:
 *
 *   - Demo: each puck moves by itself; nothing is sent while it does, though the pad's X is bound to
 *     a synth parameter, and its value is never written; a hand takes it over, and the bound parameter
 *     is written; let go, it stays where the hand left it for a moment, then the demo takes it again.
 *     (Every write goes through deviceSyncFeedback, profile or not, so its sequence is the spy.)
 *   - Trail: a comet, a ribbon and ink are drawn behind the moving puck, dots dropped along its way,
 *     echoes of it where it just was; ink stays longest.
 *   - Puck: it grows under the pointer; a ring spreads from a touch; it glows while held; it
 *     stretches along a fast move; let go, it springs back and settles with a bounce.
 *   - Field: grid lines lit near the puck; the quadrant it is in tinted, and it moves on; a ripple
 *     across the grid from a touch; the pad drawn in as Preview opens.
 *   - Corners: each corner's share in per cent, together 100; the marks grown by their shares; the
 *     nearest corner's name thrown as it changes.
 *   - Readout: X and Y beside the puck and on rulers, the axes named, X and Y thrown as a hand lets go.
 *   - Attention: the whole pad moves; Look here when its script plays it.
 *   - None of it on the editor's canvas, and under reduced motion nothing moves but what a hand moves,
 *     while what is information (the readouts) still shows.
 *   - Shadows: where the set gives the pad a bevel and a shadow, they are cast from a still
 *     silhouette and drawn once (components/ShadowCast.svelte), and nothing that moves is filtered;
 *     the pads look as they did under the live filter, to the antialiasing of a corner pixel; and
 *     File > Export Picture draws the cast live, not the bitmap made for the screen.
 *
 *   node browser-checks/joystickShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';

const SHOTS = process.argv[2] ?? '';
const PARAMETER = 'xy_check_x';
const SENDS = new Set(['triggerRawMidiAction', 'setDeviceParameter', 'compileParameterMessage', 'paramChanged', 'sendBulkDump', 'requestBulkDump']);
const kit = await boot({ width: 2000, height: 1300 });
const { page } = kit;
await page.clock.install();
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const PANELS = new URL('../../panels/Components/XY pad/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/**
 * Open a showcase panel as File > Open does; its controls' ids by name. Preview off. `pads` changes
 * named pads' Joystick settings before it opens; `bound` binds a named pad's X to a synth parameter.
 */
async function open(name, { pads = {}, bound = '' } = {}) {
  await kit.preview(false);
  const path = new URL(`XY pad ${name}.conspire`, PANELS);
  const text = readFileSync(path, 'utf8');
  const ids = await page.evaluate(async ({ text, path, pads, bound, parameter }) => {
    const { deserializePanel } = await window.__ceImport('/src/CE_Application/stores/panelModel.js');
    const { addPanel } = await window.__ceImport('/src/CE_Application/stores/panels.js');
    const panel = deserializePanel(text, path, null);
    for (const c of panel.controls) Object.assign(c._children.Joystick ?? {}, pads[c._children.Core.name] ?? {});
    addPanel(panel);
    return Object.fromEntries(panel.controls.map((c) => [c._children.Core.name, c._children.Core.id]));
  }, { text, path: decodeURIComponent(path.pathname), pads });
  await kit.settle(600);
  // Bound through the store, as the Device tab binds (one set on the file before it opened was dropped).
  if (bound) await kit.set(ids[bound], { 'DeviceBindings.bindings': [{ kind: 'deviceParameter', parameterId: PARAMETER, deviceRole: 'mainSynth', port: 'x' }] });
  const trust = page.getByRole('button', { name: 'Enable scripts for this session' });
  if (await trust.count()) { await trust.first().click(); await kit.settle(500); }
  return ids;
}
const inPreview = (id) => `.preview-surface [data-control-id="${id}"]`;
const onCanvas = (id) => `.panel-surface:not(.preview-surface) [data-control-id="${id}"]`;

/** Every `every` ms for `ms`, what each named pad draws (in Preview, or with `where`, elsewhere). */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      const svg = el?.querySelector('svg.joystick');
      if (!svg) return;
      const one = (q) => svg.querySelector(q);
      const all = (q) => [...svg.querySelectorAll(q)];
      const puck = one('.puck');
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        x: Number(svg.dataset.joyX), y: Number(svg.dataset.joyY), held: svg.dataset.joyHeld === '1',
        puck: puck?.getAttribute('transform') ?? '',
        lines: Number(one('.trail[data-segments]')?.dataset.segments ?? 0), widths: Number(one('.trail[data-widths]')?.dataset.widths ?? 0),
        runs: all('.trail[data-segments] path').length,
        dots: all('.trail-dots circle').length, echoes: all('.trail-echo circle').length,
        ripple: !!one('.touch-ripple'), glow: !!one('.held-glow'),
        lit: all('path[stroke-width="1.5"]').length, quadrant: one('.quadrant') ? `${one('.quadrant').getAttribute('x')},${one('.quadrant').getAttribute('y')}` : '',
        wave: !!one('mask'), dash: all('[stroke-dasharray]').length,
        shares: all('.corner-share').map((t) => t.textContent), radii: all('.corner-mark').map((c) => Number(c.getAttribute('r'))),
        cornerThrown: one('.thrown-corner')?.textContent ?? '',
        coords: one('.coordinates text')?.textContent ?? '', rulers: all('.rulers text').map((t) => t.textContent),
        names: all('.axis-name').map((t) => t.textContent), thrown: one('.thrown-values')?.textContent ?? '',
        // The whole control's own animations (Pulse, Look here), by name.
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
/** Where a pad's middle is on the page, and a point a fraction across and down its pad. */
const padAt = async (id, fx = 0.5, fy = 0.5) => {
  const box = await kit.box(id);
  return { x: box.x + 10 + (box.w - 20) * fx, y: box.y + 10 + (box.h - 20) * fy };
};
const positions = (run) => new Set(run.map((s) => `${s.x.toFixed(2)},${s.y.toFixed(2)}`)).size;
const storedX = (id) => page.evaluate(async (id) => {
  const { panels, activePanelId } = await window.__ceImport('/src/CE_Application/stores/panels.js');
  let list = []; let active = '';
  panels.subscribe((v) => { list = v; })();
  activePanelId.subscribe((v) => { active = v; })();
  const panel = list.find((p) => p.id === active);
  const walk = (cs) => cs.flatMap((c) => [c, ...walk(c._children?.Children?.controls ?? [])]);
  return walk(panel?.controls ?? []).find((c) => c._children.Core.id === id)?._children.Joystick.x;
}, id);
/** How many times the bound parameter has been written (deviceSyncFeedback's sequence for it). */
const writes = () => page.evaluate(async (parameter) => {
  const { deviceSyncFeedback } = await window.__ceImport('/src/CE_Application/stores/deviceSyncFeedback.js');
  let state = {};
  deviceSyncFeedback.subscribe((v) => { state = v; })();
  return Number(state.mainSynth?.writes?.[parameter]?.sequence ?? 0);
}, PARAMETER);
const ONLY = String(process.env.JOY_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    // --- Not on the editor's canvas -----------------------------------------------------------------
    ids = await open('Trail');
    const editing = await sample([ids.Comet, ids.Ink], 900, 60, onCanvas);
    check('Nothing moves on the editor\'s canvas: no demo, no trail', () => {
      for (const run of editing) assert.ok(run.length > 5 && positions(run) === 1 && run.every((s) => !s.lines), `${run.length} samples, ${positions(run)} positions`);
    });

    // --- Demo: it moves by itself and sends nothing; a hand takes over ------------------------------
    ids = await open('Demo', { bound: 'Circle' });
    await kit.wire();
    await page.evaluate(() => {
      window.__backendEvents = [];
      const backend = window.__conspire__.backend;
      const keep = backend.emitEvent.bind(backend);
      backend.emitEvent = (name, payload) => { window.__backendEvents.push({ name, payload }); keep(name, payload); };
    });
    const before = await storedX(ids.Circle);
    await kit.preview(true);
    await kit.settle(300);
    const writesBefore = await writes();
    const demo = await sample([ids.Circle, ids.FigureEight, ids.Scribble], 3000, 40);
    await shot('joy-1-demo');
    const quiet = await page.evaluate(() => window.__backendEvents.map((e) => e.name));
    const writesAfter = await writes();
    check('Demo: each puck moves by itself in Preview', () => {
      for (const run of demo) assert.ok(positions(run) > 25, `${positions(run)} positions`);
    });
    check('Demo: nothing is sent while it does, though its X is bound to a synth parameter', () => {
      assert.equal(writesAfter, writesBefore, 'the bound parameter is not written');
      assert.deepEqual(quiet.filter((name) => SENDS.has(name)), []);
    });
    const untouched = await storedX(ids.Circle);
    check('Demo: the bound pad\'s stored X is what it was before the demo ran', () => assert.equal(untouched, before));
    // A hand takes the Circle: the drawn puck is the hand's, and its parameter is written.
    const from = await padAt(ids.Circle, 0.2, 0.8);
    await page.mouse.move(from.x, from.y);
    await page.mouse.down();
    await page.mouse.move(from.x + 40, from.y - 30, { steps: 8 });
    await kit.settle(150);
    const holding = await sample([ids.Circle], 400, 40);
    await kit.armHand();
    await page.mouse.up();
    const writesByHand = await writes();
    check('Demo: a hand takes the puck over, and the bound parameter is written', () => {
      assert.ok(holding[0].every((s) => s.held) && positions(holding[0]) === 1, JSON.stringify(holding[0].slice(-2)));
      assert.ok(writesByHand > writesAfter, `${writesByHand} writes after, ${writesAfter} before`);
    });
    const after = await sample([ids.Circle], 3200, 40);
    const handAt = await kit.lastHand();
    check('Demo: let go, the puck waits where the hand left it, then the demo takes it again', () => {
      // Timed from the release, not from when sampling began: reading the writes first can start
      // the sample late, and the wait then ended inside the "first second".
      const early = after[0].filter((s) => s.at - handAt < 1200);
      const late = after[0].filter((s) => s.at - handAt > 2500);
      assert.ok(positions(early) <= 2, `${positions(early)} positions in the first second`);
      assert.ok(positions(late) > 5, `${positions(late)} positions after it came back`);
    });
    await kit.unwire();
  }

  if (want('trail')) {
    // --- Trail ------------------------------------------------------------------------------------
    ids = await open('Trail');
    await kit.preview(true);
    const trail = await sample([ids.Comet, ids.Ribbon, ids.Dots, ids.Echo, ids.Ink], 3000, 40);
    await shot('joy-2-trail');
    const most = (run, key) => Math.max(...run.map((s) => s[key]));
    check('Trail: a comet, a ribbon and ink are drawn behind the moving puck, thinning', () => {
      for (const run of [trail[0], trail[1], trail[4]]) assert.ok(most(run, 'lines') >= 6, `most ${most(run, 'lines')}`);
      for (const run of [trail[0], trail[1]]) assert.ok(most(run, 'widths') >= 3, `widths ${most(run, 'widths')}`);
      // Drawn as an outline a level of opacity, not a line a segment: a few paths, never one a segment.
      for (const run of [trail[0], trail[1], trail[4]]) assert.ok(most(run, 'runs') >= 2 && run.every((s) => s.runs <= 6), `runs ${most(run, 'runs')}`);
    });
    check('Trail: dots are dropped along its way, echoes of the puck where it just was', () => {
      assert.ok(most(trail[2], 'dots') >= 4, `dots ${most(trail[2], 'dots')}`);
      assert.ok(most(trail[3], 'echoes') >= 2, `echoes ${most(trail[3], 'echoes')}`);
    });
    check('Trail: ink stays longest', () => assert.ok(most(trail[4], 'lines') > most(trail[0], 'lines'), `${most(trail[4], 'lines')} against ${most(trail[0], 'lines')}`));
  }

  if (want('puck')) {
    // --- Puck -------------------------------------------------------------------------------------
    ids = await open('Puck');
    await kit.preview(true);
    const grow = await padAt(ids.GrowUnderHand, 0.25, 0.25);
    await page.mouse.move(grow.x, grow.y, { steps: 3 });
    await kit.settle(300);
    const grown = await sample([ids.GrowUnderHand], 10, 10);
    check('Puck: it grows under the pointer', () => assert.match(grown[0][0].puck, /scale\(1\.[23]/));
    const ripple = await padAt(ids.TouchRipple, 0.7, 0.3);
    await page.mouse.move(ripple.x, ripple.y);
    await page.mouse.down();
    const rippling = await sample([ids.TouchRipple], 300, 30);
    await page.mouse.up();
    check('Puck: a ring spreads from a touch', () => assert.ok(rippling[0].some((s) => s.ripple)));
    const glow = await padAt(ids.HeldGlow, 0.4, 0.6);
    await page.mouse.move(glow.x, glow.y);
    await page.mouse.down();
    const glowing = await sample([ids.HeldGlow], 400, 50);
    await page.mouse.up();
    await kit.settle(200);
    const after = await sample([ids.HeldGlow], 10, 10);
    check('Puck: it glows while held, and not once let go', () => assert.ok(glowing[0].every((s) => s.glow) && !after[0][0].glow));
    const stretch = await sample([ids.Stretch], 2000, 25);
    check('Puck: it stretches along a fast move (its own scribble)', () => assert.ok(stretch[0].some((s) => /rotate\(.*scale\((1\.[0-4]\d*) (0\.\d+)\)/.test(s.puck)), stretch[0].map((s) => s.puck).find(Boolean) ?? 'never'));
    const settleFrom = await padAt(ids.Settle, 0.15, 0.2);
    await page.mouse.move(settleFrom.x, settleFrom.y);
    await page.mouse.down();
    await page.mouse.move(settleFrom.x + 20, settleFrom.y + 10, { steps: 4 });
    const settling = sample([ids.Settle], 1600, 20);
    await page.mouse.up();
    const settled = await settling;
    await shot('joy-3-puck');
    check('Puck: let go, it springs back to the middle and settles with a bounce', () => {
      const last = settled[0].at(-1);
      assert.ok(Math.abs(last.x - 0.5) < 0.02 && Math.abs(last.y - 0.5) < 0.02, JSON.stringify(last));
      assert.ok(settled[0].some((s) => /scale\(1\.[01]\d*/.test(s.puck) && !/rotate\(-?[1-9]/.test(s.puck)), settled[0].map((s) => s.puck).filter(Boolean).slice(0, 4).join(' | ') || 'never');
    });
  }

  if (want('field')) {
    // --- Field ------------------------------------------------------------------------------------
    ids = await open('Field');
    // Draw On starts on the first painted frame. Give the pad its full
    // window even if mounting Preview takes longer than the animation.
    await page.clock.pauseAt(await page.evaluate(() => Date.now() + 1000));
    let drawOn;
    try {
      await kit.preview(true);
      const opening = sample([ids.DrawOn], 1600, 30);
      await page.clock.runFor(1620);
      drawOn = await opening;
    } finally {
      await page.clock.resume();
    }
    check('Field: the pad is drawn in as Preview opens, then drawn whole', () => {
      assert.ok(drawOn[0].some((s) => s.dash > 0), 'drawn in');
      assert.equal(drawOn[0].at(-1).dash, 0, 'and whole');
    });
    const field = await sample([ids.LitGrid, ids.QuadrantTint], 3000, 50);
    check('Field: grid lines near the puck are lit', () => assert.ok(field[0].every((s) => s.lit > 0) && new Set(field[0].map((s) => s.lit)).size >= 1));
    check('Field: the quadrant it is in is tinted, and the tint moves with it', () => assert.ok(new Set(field[1].map((s) => s.quadrant)).size >= 2, [...new Set(field[1].map((s) => s.quadrant))].join(' ')));
    const touch = await padAt(ids.GridRipple, 0.3, 0.7);
    await page.mouse.move(touch.x, touch.y);
    await page.mouse.down();
    const wave = await sample([ids.GridRipple], 1200, 40);
    await page.mouse.up();
    await shot('joy-4-field');
    check('Field: a ripple runs across the grid from a touch, and is gone', () => assert.ok(wave[0].some((s) => s.wave) && !wave[0].at(-1).wave));
  }

  if (want('corners')) {
    // --- Corners ----------------------------------------------------------------------------------
    ids = await open('Corners');
    await kit.preview(true);
    const corners = await sample([ids.CornerWeights, ids.NearestCorner, ids.BlendReadout], 4800, 40);
    await shot('joy-5-corners');
    check('Corners: each corner\'s share in per cent, together 100, as the puck moves', () => {
      const shares = corners[2].map((s) => s.shares.map((v) => Number(v.replace('%', ''))));
      assert.ok(shares.every((four) => four.length === 4 && Math.abs(four.reduce((a, b) => a + b, 0) - 100) <= 2), JSON.stringify(shares.slice(0, 3)));
      assert.ok(new Set(shares.map((four) => four.join())).size > 10);
    });
    check('Corners: the marks grow with their shares', () => assert.ok(corners[0].some((s) => Math.max(...s.radii) > 5) && new Set(corners[0].map((s) => s.radii.join())).size > 10));
    check('Corners: the nearest corner\'s name is thrown as it changes', () => {
      const thrown = new Set(corners[1].map((s) => s.cornerThrown).filter(Boolean));
      assert.ok(thrown.size >= 2 && [...thrown].every((w) => ['SAW', 'SQR', 'TRI', 'SIN'].includes(w)), [...thrown].join(' '));
    });
  }

  if (want('readout')) {
    // --- Readout ----------------------------------------------------------------------------------
    ids = await open('Readout');
    await kit.preview(true);
    const readout = await sample([ids.Coordinates, ids.Rulers, ids.AxisNames], 1500, 50);
    const AXIS = /^[+−]?\d\.\d\d$/;
    check('Readout: X and Y beside the puck, as the ports send them', () => {
      assert.ok(readout[0].every((s) => /^X [+−]?\d\.\d\d {3}Y [+−]?\d\.\d\d$/.test(s.coords)), readout[0][0].coords);
      assert.ok(new Set(readout[0].map((s) => s.coords)).size > 5);
    });
    check('Readout: X and Y on rulers at the edges', () => assert.ok(readout[1].every((s) => s.rulers.length === 2 && s.rulers.every((v) => AXIS.test(v))), JSON.stringify(readout[1][0].rulers)));
    check('Readout: the axes named, its own names', () => assert.deepEqual(readout[2][0].names, ['CUTOFF', 'RESONANCE']));
    const from = await padAt(ids.ValuesThrown, 0.8, 0.2);
    await page.mouse.move(from.x, from.y);
    await page.mouse.down();
    await page.mouse.move(from.x - 10, from.y + 6, { steps: 3 });
    const throwing = sample([ids.ValuesThrown], 700, 30);
    await page.mouse.up();
    const thrown = await throwing;
    await shot('joy-6-readout');
    check('Readout: X and Y thrown up from the puck as the hand lets go', () => {
      const words = thrown[0].map((s) => s.thrown).filter(Boolean);
      assert.ok(words.length && /^X [+−]?\d\.\d\d {2}· {2}Y [+−]?\d\.\d\d$/.test(words[0]), words[0] ?? 'nothing thrown');
    });
  }

  if (want('attention')) {
    // --- Attention -------------------------------------------------------------------------------
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 4500, 60);
    check('Attention: Pulse and Breathe move the whole pad; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1)));
    });
  }

  if (want('reduced')) {
    // --- Reduced motion ---------------------------------------------------------------------------
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Readout');
    await kit.preview(true);
    const still = await sample([ids.Coordinates, ids.Rulers], 1500, 60);
    check('Reduced motion: no demo moves a puck, and the readouts still show', () => {
      for (const run of still) assert.equal(positions(run), 1);
      assert.ok(still[0].every((s) => s.coords) && still[1].every((s) => s.rulers.length === 2));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  if (want('shadows')) {
    // --- Shadows cast from a still silhouette ------------------------------------------------------
    // Laboratory gives the pad a bevel and a drop shadow. The same panel drawn with the live filter
    // (the cast switched off) and cast, still, on the canvas: each pad compared pixel for pixel.
    const pads = ['Circle', 'FigureEight', 'Scribble'];
    const shots = async () => {
      const out = [];
      for (const name of pads) {
        const box = await page.locator(onCanvas(ids[name])).first().boundingBox();
        out.push(`data:image/png;base64,${(await page.screenshot({ clip: { x: box.x - 16, y: box.y - 16, width: box.width + 32, height: box.height + 32 } })).toString('base64')}`);
      }
      return out;
    };
    const castSwitch = (on) => page.evaluate(async (on) => (await window.__ceImport('/src/CE_Application/utils/shadowCast.js')).setShadowCastEnabled(on), on);
    await castSwitch(false);
    ids = await open('Demo');
    await kit.settle(800);
    const live = await shots();
    const liveFilters = await page.evaluate((sel) => getComputedStyle(document.querySelector(`${sel} [data-effect-surface="component"]`)).filter, onCanvas(ids.Circle));
    await castSwitch(true);
    ids = await open('Demo');
    await kit.settle(1200);
    const drawn = await page.evaluate((sels) => sels.map((sel) => {
      const el = document.querySelector(sel);
      const raster = [...el.querySelectorAll('.shadow-cast-raster')].map((r) => getComputedStyle(r).backgroundImage);
      return {
        filtered: [...el.querySelectorAll('*')].filter((n) => !n.closest('.shadow-cast') && getComputedStyle(n).filter !== 'none').map((n) => n.className?.baseVal ?? n.className),
        raster, liveShown: [...el.querySelectorAll('.shadow-cast')].filter((n) => getComputedStyle(n).display !== 'none').length,
      };
    }), pads.map((name) => onCanvas(ids[name])));
    check('Shadows: cast and drawn once; nothing that moves is filtered', () => {
      assert.match(liveFilters, /url\(/, 'the comparison is drawn by the live filter');
      for (const pad of drawn) {
        assert.deepEqual(pad.filtered, [], 'no filter on the pad or anything round it');
        assert.ok(pad.raster.length && pad.raster.every((url) => /blob:/.test(url)), JSON.stringify(pad.raster));
        assert.equal(pad.liveShown, 0, 'the live cast waits, hidden, for a picture');
      }
    });
    const cast = await shots();
    const cmps = await page.evaluate(async ([a, b]) => {
      const load = (src) => new Promise((resolve, reject) => { const i = new Image(); i.onload = () => resolve(i); i.onerror = reject; i.src = src; });
      const pixels = (img) => { const c = document.createElement('canvas'); c.width = img.naturalWidth; c.height = img.naturalHeight; const x = c.getContext('2d'); x.drawImage(img, 0, 0); return x.getImageData(0, 0, c.width, c.height).data; };
      const out = [];
      for (let n = 0; n < a.length; n += 1) {
        const [pa, pb] = (await Promise.all([load(a[n]), load(b[n])])).map(pixels);
        let far = 0; let sum = 0;
        for (let i = 0; i < pa.length; i += 4) {
          let worst = 0;
          for (let k = 0; k < 3; k += 1) { const d = Math.abs(pa[i + k] - pb[i + k]); sum += d; worst = Math.max(worst, d); }
          if (worst > 16) far += 1;
        }
        out.push({ far, mean: sum / (pa.length / 4 * 3), pixels: pa.length / 4 });
      }
      return out;
    }, [live, cast]);
    check('Shadows: each pad looks as it did under the live filter, to a corner pixel\'s antialiasing', () => {
      // The live filter's source is several layers stacked (fill, border, light), each half covering
      // a corner's edge pixel, so it is near opaque there; the silhouette is one: a pixel or two a
      // corner differs (64 levels at most, measured). Anything more is a different picture.
      for (const cmp of cmps) assert.ok(cmp.far <= 16 && cmp.mean < 0.2, JSON.stringify(cmp));
    });
    const picture = await page.evaluate(async (sel) => {
      const { svgOfElement } = await window.__ceImport('/src/CE_Application/utils/domPicture.js');
      return (await svgOfElement(document.querySelector(sel))).svg;
    }, onCanvas(ids.Circle));
    check('Shadows: a picture draws the cast live, at its own scale, and leaves the screen\'s bitmap out', () => {
      assert.ok(!picture.includes('shadow-cast-raster'), 'no bitmap');
      const casts = picture.match(/<div[^>]*data-shadow-cast[^>]*>/g) ?? [];
      assert.ok(casts.length && casts.every((tag) => /filter: url\(#/.test(tag) && !/display: none/.test(tag)), casts.join('\n'));
    });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('joystickShowcase: all checks passed');
} finally {
  await kit.close();
}
