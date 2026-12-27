/**
 * The Components showcase's Curve Display panels (CE/panels/Components/Curve Display/,
 * scripts/componentPanels.js), opened as File > Open opens them and played in Preview. Each display wears
 * one built-in preset (utils/curvePresets.js), and this holds what its caption promises, read from what it
 * draws:
 *
 *   - Demo: a filter swept, an equaliser's bands toured, a waveform's shapes cycled, each by itself; no
 *     value of the display changes while it does; a hand takes the dot over and the value is the hand's;
 *     let go, it waits, then the Demo comes back; none of it on the editor's canvas.
 *   - Curve: drawn on as Preview starts; a new type eased into, the old one left as a ghost; the line lit
 *     while it changes.
 *   - Dot: the dot under the pointer grows, more while held; a ring from a touch; guides and a readout
 *     while dragged, gone when let go.
 *   - Filter: the peak lit by the resonance, a line down from the cutoff with its hertz, the stop band
 *     starting at the cutoff.
 *   - EQ: the band in hand's own bell, its gain thrown up as it is let go, a tick as one crosses flat.
 *   - Wave: scrolled, a dot crossing it, the shading swelling as a script changes its level.
 *   - Attention: Look here when its script plays it.
 *   - Reduced motion: no Demo moves a curve; what only says where the curve is, is still drawn; with
 *     the app's Play Panel Motion Always the Demos move all the same.
 *
 *   node browser-checks/curveShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2100, height: 1100 });
const { page } = kit;
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const PANELS = new URL('../../panels/Components/Curve Display/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Curve Display ${name}.conspire`, PANELS);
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

/** Every `every` ms for `ms`, what each named display draws. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      const svg = el?.querySelector('svg.curve');
      if (!svg) return;
      const one = (q) => svg.querySelector(q);
      const all = (q) => [...svg.querySelectorAll(q)];
      const num = (node, attr) => (node ? Number(node.getAttribute(attr)) : null);
      const line = one('.curve-line');
      out[i].push({
        t: performance.now() - t0,
        line: line?.getAttribute('points') ?? '',
        // How much of the plot the curve is let out into (Draw on): the clip's width over the plot's.
        drawn: num(one('clipPath rect'), 'width') / num(one(':scope > rect'), 'width'),
        type: svg.dataset.filterType ?? '', wave: svg.dataset.wave ?? '',
        dot: one('.curve-dot') ? { x: num(one('.curve-dot'), 'cx'), y: num(one('.curve-dot'), 'cy'), r: num(one('.curve-dot'), 'r') } : null,
        bands: all('.curve-band').map((c) => ({ x: num(c, 'cx'), y: num(c, 'cy'), r: num(c, 'r') })),
        ghost: num(one('.curve-ghost'), 'opacity') ?? 0,
        glow: num(one('.curve-glow'), 'opacity') ?? 0,
        peak: one('.curve-peak') ? num(one('.curve-peak'), 'opacity') : null,
        cutoffX: num(one('.curve-cutoff'), 'x1'), cutoffHz: one('.curve-cutoff-hz')?.textContent ?? '',
        stops: all('.curve-stop').map((r) => ({ x: num(r, 'x'), w: num(r, 'width') })),
        bell: !!one('.curve-band-lit'),
        thrown: one('.curve-thrown') ? { text: one('.curve-thrown').textContent, y: num(one('.curve-thrown'), 'y') } : null,
        tick: num(one('.curve-flat-tick'), 'opacity') ?? 0,
        scroll: line?.parentElement?.getAttribute('transform') ?? '',
        scan: one('.curve-scan') ? { x: num(one('.curve-scan'), 'cx'), y: num(one('.curve-scan'), 'cy') } : null,
        breath: num(one('.curve-breath'), 'opacity') ?? 0,
        guides: all('.curve-guide').length,
        ripple: num(one('.curve-ripple'), 'r'),
        dragWords: one('.curve-drag-readout')?.textContent ?? '',
        readout: one('.curve-readout')?.textContent ?? '',
        plot: { x: num(one(':scope > rect'), 'x'), w: num(one(':scope > rect'), 'width') },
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
const distinct = (run, of) => new Set(run.map(of)).size;

/** What the open panel's display stores: its own values, which no Demo may change. */
const stored = (id) => page.evaluate(async (id) => {
  const { activePanel } = await window.__ceImport('/src/CE_Application/stores/panels.js');
  let panel = null;
  activePanel.subscribe((v) => { panel = v; })();
  const curve = panel.controls.find((c) => c._children.Core.id === id)._children.Curve;
  return JSON.stringify({ cutoff: curve.cutoff, resonance: curve.resonance, bands: curve.bands, waveShape: curve.waveShape, waveLevel: curve.waveLevel });
}, id);

/** Where on the screen a display's dot (or its band `band`, from 0) is drawn. */
const dotAt = (id, band = -1) => page.evaluate(({ sel, band }) => {
  const svg = document.querySelector(sel).querySelector('svg.curve');
  const node = band < 0 ? svg.querySelector('.curve-dot') : svg.querySelectorAll('.curve-band')[band];
  const r = node.getBoundingClientRect();
  return { x: r.x + r.width / 2, y: r.y + r.height / 2 };
}, { sel: inPreview(id), band });

const ONLY = String(process.env.CURVE_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Sweep, ids.BandTour, ids.ShapeCycle], 800, 60, onCanvas);
    check('Nothing moves on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && distinct(run, (s) => s.line) === 1, `${distinct(run, (s) => s.line)} curves`);
    });
    const before = await Promise.all([ids.Sweep, ids.BandTour, ids.ShapeCycle].map(stored));
    // Watched from before Preview opens: the tour has the first band in hand for the first 1.8 s and
    // the second from 2.3 s (demoTour), and a sample begun after kit.preview() and 300 ms more on a busy
    // runner missed the first, whose turn did not come round again inside it (CI, 2026-12-14 and 12-17).
    const sampling = sample([ids.Sweep, ids.BandTour, ids.ShapeCycle], 6000, 40);
    await kit.preview(true);
    const run = await sampling;
    await shot('curve-1-demo');
    const after = await Promise.all([ids.Sweep, ids.BandTour, ids.ShapeCycle].map(stored));
    check('Demo: a filter is swept, an equaliser toured and a waveform cycled, each by itself', () => {
      const xs = run[0].map((s) => s.dot.x);
      assert.ok(Math.max(...xs) - Math.min(...xs) > 40, `the cutoff moves ${Math.round(Math.max(...xs) - Math.min(...xs))} px`);
      assert.ok(distinct(run[0], (s) => s.readout) > 10, 'its readout says where it is drawn');
      for (const band of [0, 1]) {
        const ys = run[1].map((s) => s.bands[band].y);
        assert.ok(Math.max(...ys) - Math.min(...ys) > 15, `band ${band + 1} lifted and dropped`);
      }
      assert.ok(run[1].some((s) => / dB$/.test(s.readout)) && run[1].some((s) => s.readout === ''), 'a band in hand, then none');
      assert.ok(distinct(run[2], (s) => s.wave) >= 3, [...new Set(run[2].map((s) => s.wave))].join(' '));
    });
    check('Demo: no value of a display changes while its Demo moves what it draws', () => {
      assert.deepEqual(after, before);
    });
    // A hand takes the swept filter's dot: it goes where the hand goes, and the value is the hand's.
    const at = await dotAt(ids.Sweep);
    await page.mouse.move(at.x, at.y);
    await page.mouse.down();
    const held0 = await sample([ids.Sweep], 500, 40);
    await page.mouse.move(at.x - 30, at.y, { steps: 6 });
    const held1 = await sample([ids.Sweep], 300, 40);
    await page.mouse.up();
    const let0 = await sample([ids.Sweep], 900, 40);
    const let1 = await sample([ids.Sweep], 2600, 40);
    check('Demo: a hand takes the dot over; let go, it waits, then the Demo comes back', () => {
      assert.equal(distinct(held0[0].slice(2), (s) => s.dot.x.toFixed(1)), 1, 'held still, it stays still');
      assert.ok(held1[0].at(-1).dot.x < held0[0].at(-1).dot.x - 15, 'and follows the hand');
      assert.equal(distinct(let0[0].slice(2), (s) => s.dot.x.toFixed(1)), 1, 'it waits where it was left');
      assert.ok(distinct(let1[0], (s) => s.dot.x.toFixed(1)) > 8, 'and is swept again');
    });
    const moved = await stored(ids.Sweep);
    check('Demo: what the hand did is the display\'s own value', () => {
      assert.notEqual(JSON.parse(moved).cutoff, JSON.parse(before[0]).cutoff);
    });
  }

  if (want('curve')) {
    ids = await open('Curve');
    // Watched from before Preview opens: started after kit.preview(), which waits for the page and then
    // 110 ms more, a busy runner's sample began with the curve half let out (CI, 2026-12-17: 0.56 and
    // 0.73). A display is sampled from the first frame it is in Preview; a second more covers the
    // opening the sample now includes.
    const sampling = sample([ids.DrawOn, ids.Morph, ids.Ghost, ids.LineGlow], 5600, 25);
    await kit.preview(true);
    const opening = await sampling;
    await shot('curve-2-curve');
    check('Curve: Draw on lets the curve out from the left as Preview starts', () => {
      const run = opening[0];
      assert.ok(run[0].drawn < 0.5, `starts at ${run[0].drawn.toFixed(2)}`);
      assert.ok(run.some((s) => s.drawn > 0.3 && s.drawn < 0.95), 'part of the way');
      assert.equal(run.at(-1).drawn, 1);
      assert.ok(run.every((s, i) => i === 0 || s.drawn >= run[i - 1].drawn), 'never back');
      assert.equal(opening[1][0].drawn, 1, 'a display without it is drawn whole');
    });
    check('Curve: Morph eases a new type in; Ghost leaves the old one, fading; Line glow lights a line that moves', () => {
      const change = opening[1].findIndex((s, i) => i > 0 && s.type !== opening[1][i - 1].type);
      assert.ok(change > 0, 'the script changed its type');
      const eased = opening[1].slice(change, change + 10);
      assert.ok(distinct(eased, (s) => s.line) > 4, `${distinct(eased, (s) => s.line)} shapes on the way`);
      const settled = opening[1].filter((s) => s.t > opening[1][change].t + 500 && s.t < opening[1][change].t + 1200);
      assert.equal(distinct(settled, (s) => s.line), 1, 'then still');
      const ghosts = opening[2].map((s) => s.ghost);
      assert.ok(ghosts[0] === 0 && Math.max(...ghosts) === 0.5 && ghosts.some((g) => g > 0 && g < 0.4), 'held, then fading');
      const last = ghosts.lastIndexOf(0.5);
      assert.ok(ghosts.slice(last).some((g) => g === 0) || opening[2].at(-1).t - opening[2][last].t < 1100, 'and gone');
      assert.equal(distinct(opening[2].slice(0, 20), (s) => s.line), 1, 'a ghost eases nothing');
      assert.ok(opening[3].filter((s) => s.glow > 0.2).length > opening[3].length / 2, 'lit while the sweep moves it');
      assert.ok(opening[1].every((s) => s.glow === 0), 'and no other line is');
    });
  }

  if (want('dot')) {
    ids = await open('Dot');
    await kit.preview(true);
    await kit.settle(400);
    const rest = (await sample([ids.GrowUnderHand], 100, 40))[0].at(-1);
    const band = await dotAt(ids.GrowUnderHand, 1);
    await page.mouse.move(band.x, band.y);
    const over = (await sample([ids.GrowUnderHand], 250, 40))[0].at(-1);
    await page.mouse.down();
    const holding = (await sample([ids.GrowUnderHand], 250, 40))[0].at(-1);
    await page.mouse.up();
    await page.mouse.move(band.x, band.y + 200);
    const left = (await sample([ids.GrowUnderHand], 250, 40))[0].at(-1);
    check('Dot: the band under the pointer grows, more while it is held, and no other does', () => {
      assert.ok(over.bands[1].r > rest.bands[1].r * 1.2, `${rest.bands[1].r} -> ${over.bands[1].r}`);
      assert.ok(holding.bands[1].r > over.bands[1].r * 1.1, `${over.bands[1].r} -> ${holding.bands[1].r}`);
      for (const i of [0, 2, 3]) assert.equal(holding.bands[i].r, rest.bands[i].r, `band ${i + 1}`);
      assert.equal(left.bands[1].r, rest.bands[1].r, 'back as the pointer leaves');
    });

    let at = await dotAt(ids.Ripple);
    await page.mouse.move(at.x, at.y);
    await page.mouse.down();
    const rings = (await sample([ids.Ripple], 800, 25))[0].map((s) => s.ripple);
    await page.mouse.up();
    check('Dot: a ring spreads from the dot as it is taken, and is gone', () => {
      const seen = rings.filter((r) => r !== null);
      assert.ok(seen.length > 5 && seen.at(-1) > seen[0] * 2, seen.slice(0, 4).join(' '));
      assert.equal(rings.at(-1), null);
    });

    at = await dotAt(ids.Guides);
    await page.mouse.move(at.x, at.y);
    await page.mouse.down();
    await page.mouse.move(at.x + 20, at.y + 6, { steps: 4 });
    const guided = (await sample([ids.Guides], 200, 40))[0].at(-1);
    await page.mouse.up();
    const unguided = (await sample([ids.Guides], 200, 40))[0].at(-1);
    at = await dotAt(ids.DragReadout);
    await page.mouse.move(at.x, at.y);
    await page.mouse.down();
    await page.mouse.move(at.x - 20, at.y + 10, { steps: 4 });
    const worded = (await sample([ids.DragReadout], 200, 40))[0].at(-1);
    await shot('curve-3-dot');
    await page.mouse.up();
    const unworded = (await sample([ids.DragReadout], 200, 40))[0].at(-1);
    check('Dot: guides to both axes and a readout while a dot is dragged, gone when it is let go', () => {
      assert.equal(guided.guides, 2);
      assert.equal(unguided.guides, 0);
      assert.match(worded.dragWords, /^Pulse \d+% {2}\d+%$/);
      assert.equal(unworded.dragWords, '');
    });
  }

  if (want('filter')) {
    ids = await open('Filter');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.PeakGlow, ids.CutoffLine, ids.StopBand], 4000, 40);
    await shot('curve-4-filter');
    check('Filter: the peak lit by its resonance; a line down from the cutoff, its hertz at the foot; the stop band from the cutoff on', () => {
      const lit = run[0].map((s) => s.peak);
      assert.ok(lit.every((v) => v !== null && v >= 0 && v <= 1) && Math.max(...lit) - Math.min(...lit) > 0.2, `${Math.min(...lit).toFixed(2)}..${Math.max(...lit).toFixed(2)}`);
      assert.ok(run[1].every((s) => Math.abs(s.cutoffX - s.dot.x) < 0.01), 'the line is at the dot');
      assert.ok(run[1].every((s) => /^\d+(\.\d+)? (Hz|kHz)$/.test(s.cutoffHz)) && distinct(run[1], (s) => s.cutoffHz) > 10, run[1][0].cutoffHz);
      assert.ok(run[1].every((s) => s.cutoffHz === s.readout), 'and says what the readout says');
      for (const s of run[2]) {
        assert.equal(s.stops.length, 1);
        assert.ok(Math.abs(s.stops[0].x - s.dot.x) < 0.01 && Math.abs(s.stops[0].x + s.stops[0].w - (s.plot.x + s.plot.w)) < 0.01, JSON.stringify(s.stops));
      }
    });
  }

  if (want('eq')) {
    ids = await open('EQ');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.BandLit, ids.GainThrown, ids.FlatTick], 5200, 30);
    await shot('curve-5-eq');
    check('EQ: the band in hand drawn as its own bell; its gain thrown up as it is let go; a tick as one crosses flat', () => {
      assert.ok(run[0].some((s) => s.bell) && run[0].some((s) => !s.bell), 'while a band is in hand, and not between two');
      assert.ok(run[0].every((s) => s.bell === (s.readout !== '')), 'the bell is the band the readout names');
      const thrown = run[1].map((s) => s.thrown).filter(Boolean);
      assert.ok(thrown.length > 8 && thrown.every((w) => / dB$/.test(w.text)), JSON.stringify(thrown.slice(0, 2)));
      const first = thrown.findIndex((w, i) => i > 0 && w.y < thrown[i - 1].y);
      assert.ok(first > 0, 'it rises');
      // It starts as the band is let go, and is still on its way up when the next is taken.
      const starts = run[1].filter((s, i) => i > 0 && s.thrown && (!run[1][i - 1].thrown || run[1][i - 1].thrown.text !== s.thrown.text));
      assert.ok(starts.length >= 2 && starts.every((s) => s.readout === ''), 'it starts once the band is let go');
      assert.ok(run[2].some((s) => s.tick > 0.3) && run[2].some((s) => s.tick === 0), 'ticks come and go');
    });
  }

  if (want('wave')) {
    ids = await open('Wave');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Scroll, ids.ScanDot, ids.LevelBreath], 4400, 30);
    await shot('curve-6-wave');
    check('Wave: the waveform scrolls; a dot crosses it, on the line; the shading swells as its level changes', () => {
      assert.ok(distinct(run[0], (s) => s.scroll) > 30 && run[0].every((s) => /^translate\(-/.test(s.scroll) || s.scroll === ''), run[0][3].scroll);
      assert.equal(distinct(run[0], (s) => s.line), 1, 'moved, not redrawn');
      const xs = run[1].map((s) => s.scan.x);
      assert.ok(Math.max(...xs) - Math.min(...xs) > run[1][0].plot.w * 0.8, 'across the plot');
      assert.ok(distinct(run[1], (s) => s.scan.y.toFixed(0)) > 10, 'up and down the triangle');
      assert.ok(run[1].every((s) => s.scroll === ''), 'a wave that does not scroll stays put');
      assert.ok(run[2].some((s) => s.breath > 0.15) && run[2].some((s) => s.breath === 0), 'swells, and rests');
      assert.ok(distinct(run[2], (s) => s.line) >= 2, 'the script changed its level');
    });
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.LookHere], 5200, 100);
    check('Attention: Look here moves the whole display when its script plays it', () => {
      assert.ok(attention[0].some((s) => s.moving.length), JSON.stringify(attention[0].at(-1).moving));
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Demo');
    await kit.preview(true);
    const still = await sample([ids.Sweep, ids.ShapeCycle], 1500, 60);
    check('Reduced motion: no Demo moves a curve', () => {
      for (const run of still) assert.equal(distinct(run, (s) => s.line), 1);
    });
    // What only says where the curve is stays: a still picture of it moves nothing.
    ids = await open('Filter');
    await kit.preview(true);
    const said = await sample([ids.PeakGlow, ids.CutoffLine, ids.StopBand], 800, 60);
    check('Reduced motion: the peak\'s light, the cutoff\'s line and the stop band are still drawn, where the dot is', () => {
      for (const run of said) assert.equal(distinct(run, (s) => s.line), 1, 'nothing sweeps it');
      assert.ok(said[0].every((s) => s.peak !== null));
      assert.ok(said[1].every((s) => Math.abs(s.cutoffX - s.dot.x) < 0.01 && s.cutoffHz === s.readout), JSON.stringify(said[1][0]));
      assert.ok(said[2].every((s) => s.stops.length === 1 && Math.abs(s.stops[0].x - s.dot.x) < 0.01), JSON.stringify(said[2][0]));
    });
    // The app's setting plays a panel's motion whatever the system asks (utils/motionPreference.js),
    // and takes hold in a Preview that is already running.
    // The store comes in through a module script: once a scripted panel has run, the page's eval
    // refuses an import() (the script sandbox's lockdown), and page.evaluate is an eval.
    await page.addScriptTag({ type: 'module', content: "import { playPanelMotionAlways } from '/src/CE_Application/stores/runtimePreferences.js'; window.__playPanelMotionAlways = (value) => playPanelMotionAlways.set(value);" });
    await page.waitForFunction(() => typeof window.__playPanelMotionAlways === 'function');
    const playAlways = (on) => page.evaluate((value) => {
      window.__playPanelMotionAlways(value);
      return document.documentElement.classList.contains('ce-reduced-motion');
    }, on);
    ids = await open('Demo');
    await kit.preview(true);
    const stillClass = await playAlways(false);
    const classWithSetting = await playAlways(true);
    const played = await sample([ids.Sweep, ids.ShapeCycle], 1500, 60);
    const classAfter = await playAlways(false);
    const stopped = await sample([ids.Sweep, ids.ShapeCycle], 1200, 60);
    check('Reduced motion with Play Panel Motion Always: the Demos move, and stop again when it is turned off', () => {
      assert.equal(stillClass, true, 'the system asks, so <html> says so for the CSS');
      assert.equal(classWithSetting, false, 'the setting takes the class away');
      assert.ok(distinct(played[0], (s) => s.line) > 3, 'the Sweep moves its curve');
      assert.ok(distinct(played[1], (s) => s.line) > 1, 'the Shape cycle steps to another shape');
      assert.equal(classAfter, true);
      for (const run of stopped) assert.ok(distinct(run.slice(4), (s) => s.line) === 1, 'and holds still again');
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('curveShowcase: all checks passed');
} finally {
  await kit.close();
}
