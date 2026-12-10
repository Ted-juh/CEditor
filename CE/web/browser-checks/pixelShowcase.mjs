/**
 * The Components showcase's Pixel Display panels (CE/panels/Components/Pixel Display/,
 * scripts/componentPanels.js), opened as File > Open opens them and played in Preview. Each display
 * wears one built-in preset (utils/pixelPresets.js), and this holds what its caption promises, read
 * from what the dot canvas says it plays (`data-px-fx`, `data-px-lit`, `data-px-glowing`) and from
 * the layers over the screen:
 *
 *   - Attention: the whole display moves; Look here when its script plays it.
 *   - Screens: each display's own layer moves.
 *   - Power: as Preview opens, every dot lights for the self-test, a line opens out for CRT on, the
 *     splash is typed and held, the rows come on after the backlight; Warm up's dark lifts.
 *   - Backlight: SAVE brings a message up and the backlight flashes; with nothing new for ten
 *     seconds the screen dims, and a turn of Level wakes it.
 *   - Change: each plays in the characters that changed as the script turns the knobs; a value
 *     turned by hand plays nothing while it turns and a retype once it settles.
 *   - Pages: the dot effects play as the script turns the pages; Fade and Slide ease the screen in;
 *     Cascade brings its elements on one after another.
 *   - Every element: a marquee scrolls, a blink blinks, the bars ease, the elements of a page arrive,
 *     and the test signal moves what has nothing behind it.
 *   - Phosphor: dots glow on as they go out; a band rolls; a page shown a while burns in.
 *   - None of it on the editor's canvas.
 *
 *   node browser-checks/pixelShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2200, height: 1300 });
const { page } = kit;
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const PANELS = new URL('../../panels/Components/Pixel Display/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. Preview off. */
async function open(name, { scripts = true } = {}) {
  await kit.preview(false);
  const path = new URL(`Pixel Display ${name}.cepanel`, PANELS);
  const text = readFileSync(path, 'utf8');
  const ids = await page.evaluate(async ({ text, path, scripts }) => {
    const { deserializePanel } = await window.__ceImport('/src/CE_Application/stores/panelModel.js');
    const { addPanel } = await window.__ceImport('/src/CE_Application/stores/panels.js');
    const panel = deserializePanel(text, path, null);
    if (!scripts) panel.scripts = [];
    addPanel(panel);
    return Object.fromEntries(panel.controls.map((c) => [c._children.Core.name, c._children.Core.id]));
  }, { text, path: decodeURIComponent(path.pathname), scripts });
  await kit.settle(600);
  if (scripts) {
    const trust = page.getByRole('button', { name: 'Enable scripts for this session' });
    if (await trust.count()) { await trust.first().click(); await kit.settle(500); }
  }
  return ids;
}
const inPreview = (id) => `.preview-surface [data-control-id="${id}"]`;
const centre = (id) => page.evaluate((sel) => { const r = document.querySelector(sel).getBoundingClientRect(); return [r.x + r.width / 2, r.y + r.height / 2]; }, inPreview(id));

/**
 * Every `every` ms for `ms`, what each named display shows: what its canvas plays and how many dots
 * are lit and glowing, the dims and the flash over it, whether its elements are arriving, its
 * screen's fade, the refresh band, and the whole control's own motion.
 */
const sample = (ids, ms, every = 30) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      if (!el) return;
      const canvas = el.querySelector('canvas.lcd-graphic');
      const layer = (attr) => el.querySelector(`[${attr}]`);
      const opacity = (node) => (node ? Number(getComputedStyle(node).opacity) : 0);
      const fx = el.querySelector('.screen-fx');
      const roll = layer('data-px-roll');
      out[i].push({
        t: Math.round(performance.now() - t0),
        at: performance.now(),
        fx: String(canvas?.dataset.pxFx ?? '').split(' ').filter(Boolean),
        reporting: canvas?.dataset.pxLit !== undefined,
        lit: Number(canvas?.dataset.pxLit ?? -1),
        sig: canvas?.dataset.pxSig ?? '',
        glowing: Number(canvas?.dataset.pxGlowing ?? 0),
        powerDim: layer('data-px-power-dim') ? opacity(layer('data-px-power-dim')) : -1,
        idle: layer('data-px-idle-dim')?.dataset.pxIdleDim ?? '',
        idleDim: opacity(layer('data-px-idle-dim')),
        flash: opacity(layer('data-px-flash')),
        arriving: el.querySelector('[data-px-arriving]')?.dataset.pxArriving === '1',
        screen: fx ? Number(getComputedStyle(fx).opacity) : 1,
        rollY: roll ? new DOMMatrix(getComputedStyle(roll).transform).m42 : null,
        // The whole control's own animations running (Pulse, Look here), by name.
        moving: el.getAnimations({ subtree: true }).filter((a) => a.playState === 'running' && !String(a.animationName ?? '').startsWith('px-')).map((a) => a.animationName),
      });
    });
    if (performance.now() - t0 < ms) setTimeout(snap, every);
    else resolve(out);
  };
  snap();
}), { sels: ids.map(inPreview), ms, every });
const kinds = (run) => new Set(run.flatMap((s) => s.fx));
// PX_ONLY=change,pages runs those sections alone.
const ONLY = String(process.env.PX_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);
const distinct = (run, key) => new Set(run.map((s) => s[key])).size;

try {
  let ids = {};
  if (want('power')) {
    // --- Not on the editor's canvas ----------------------------------------------------------------
    ids = await open('Power & Backlight');
    const editing = await sample([ids.SelfTest, ids.PowerOn], 600, 60);
    check('Nothing plays on the editor\'s canvas: no power effect, no dim', () => {
      for (const run of editing) assert.ok(run.every((s) => !s.reporting && !s.fx.length && s.powerDim < 0), JSON.stringify(run.at(-1)));
    });

    // --- Power and Backlight -----------------------------------------------------------------------
    const opening = sample([ids.PowerOn, ids.SelfTest, ids.WarmUp, ids.CrtOn, ids.BootSplash], 3400, 16);
    await kit.preview(true);
    const power = await opening;
    await shot('px-power');
    check('Power: Self-test lights every dot a moment, then the screen', () => {
      const run = power[1];
      assert.ok(run.some((s) => s.fx.includes('power:selftest') && s.lit === 128 * 64), `most lit ${Math.max(...run.map((s) => s.lit))}`);
      assert.ok(!run.at(-1).fx.length && run.at(-1).lit > 100 && run.at(-1).lit < 4000, `settles: ${run.at(-1).lit} lit`);
    });
    check('Power: CRT on opens a line out to the screen', () => {
      const run = power[3].filter((s) => s.fx.includes('power:crt'));
      const lits = run.map((s) => s.lit);
      // Preview's first frames are busy, so the first sample may come with the line already opening.
      // (the frames themselves are pixelEffects.test.js's). Here: it played, and moved, and settled.
      assert.ok(run.length >= 2 && distinct(run, 'lit') >= 2 && !power[3].at(-1).fx.length, `${lits.join(' ')} to ${power[3].at(-1).lit}`);
    });
    check('Power: Boot splash types its words and holds them, then the screen', () => {
      const run = power[4].filter((s) => s.fx.includes('power:splash'));
      assert.ok(distinct(run, 'lit') > 4, `typed a character at a time: ${[...new Set(run.map((s) => s.lit))].join(' ')}`);
      assert.ok(!power[4].at(-1).fx.length && power[4].at(-1).lit > 100, 'then the screen');
    });
    check('Power: Power on brings the backlight up, then the rows; Warm up lifts its dark over a second', () => {
      const on = power[0];
      assert.ok(on.some((s) => s.fx.includes('power:fade')), 'rows come on');
      assert.ok(on[0].powerDim > 0.5 && on.at(-1).powerDim < 0.02, `dark ${on[0].powerDim} to ${on.at(-1).powerDim}`);
      const warm = power[2];
      // Timed from its own first frame, not from when sampling began: the first sample waits for
      // Preview to come up, which under load can take most of a second, and left the 500-800 ms window
      // empty (it failed one run in two alone, 2026-11-30).
      const mid = warm.find((s) => s.t - warm[0].t > 300 && s.t - warm[0].t < 700);
      assert.ok(warm[0].powerDim > 0.6 && mid && mid.powerDim > 0.05 && mid.powerDim < warm[0].powerDim && warm.at(-1).powerDim < 0.02, warm.filter((_, i) => i % 10 === 0).map((s) => s.powerDim.toFixed(2)).join(' '));
    });
    // SAVE pressed: the SAVED page comes up, and the backlight flashes.
    const save = await centre(ids.Save);
    const messaging = sample([ids.FlashOnMessage], 1000, 16);
    await page.mouse.click(save[0], save[1]);
    const message = await messaging;
    check('Backlight: SAVE brings the SAVED page up, and the backlight flashes twice as it comes', () => {
      const flashes = message[0].map((s) => s.flash);
      assert.ok(Math.max(...flashes) > 0.6, `flash ${Math.max(...flashes).toFixed(2)}`);
      const peaks = flashes.filter((v, i) => i > 0 && i < flashes.length - 1 && v > 0.5 && v >= flashes[i - 1] && v >= flashes[i + 1]).length;
      assert.ok(peaks >= 2, `${peaks} pulses: ${flashes.filter(Boolean).map((v) => v.toFixed(2)).join(' ')}`);
    });
    await page.waitForTimeout(Math.max(0, 10600 - 3400 - 1000));
    const idle = await sample([ids.DimWhenIdle], 1200, 100);
    await shot('px-backlight');
    check('Backlight: with nothing new for ten seconds, the screen dims to 30%', () => {
      const last = idle[0].at(-1);
      assert.ok(last.idle === '1' && Math.abs(last.idleDim - 0.7) < 0.03, JSON.stringify(last));
    });
    const level = await centre(ids.Level);
    await page.mouse.move(level[0], level[1]);
    await page.mouse.down();
    await page.mouse.move(level[0], level[1] - 30, { steps: 6 });
    await page.mouse.up();
    const woken = await sample([ids.DimWhenIdle], 900, 60);
    check('Backlight: a turn of Level wakes it', () => assert.ok(woken[0].at(-1).idle === '0' && woken[0].at(-1).idleDim < 0.05, woken[0].map((s) => s.idleDim.toFixed(2)).join(' ')));
  }

  if (want('change')) {
    // --- Change ------------------------------------------------------------------------------------
    ids = await open('Change');
    await kit.preview(true);
    await page.waitForTimeout(300);
    const names = ['Roll', 'Flash', 'TypeOver', 'Ghosting', 'Decode', 'Dissolve'];
    const change = await sample(names.map((n) => ids[n]), 6500, 16);
    await shot('px-change');
    check('Change: each display plays its own, in the characters that changed, as the script turns its knob', () => {
      const wanted = ['roll', 'flash', 'type', 'ghost', 'decode', 'dissolve'];
      change.forEach((run, i) => assert.ok(kinds(run).has(`change:${wanted[i]}`), `${names[i]}: ${[...kinds(run)].join(' ')}; lit ${[...new Set(run.map((s) => s.lit))].join(' ')}`));
      assert.ok(change[3].some((s) => s.glowing > 0), 'Ghosting leaves the old dots glowing');
      change.forEach((run, i) => assert.ok(!run.at(-1).fx.length || run.at(-1).t - run.findLast((s) => !s.fx.length).t < 600, `${names[i]} settles`));
    });
    check('Change: Roll moves the dots it plays on through the heights between', () => {
      const rolling = change[0].filter((s) => s.fx.includes('change:roll'));
      assert.ok(distinct(rolling, 'lit') >= 3, rolling.map((s) => s.lit).join(' '));
    });

    // A value turned by hand: a retype waits for it to settle, then plays once.
    ids = await open('Change', { scripts: false });
    await kit.preview(true);
    await page.waitForTimeout(400);
    const [cx, cy] = await centre(ids.TypeOverKnob);
    const at = (deg) => [cx + 14 * Math.sin(deg * Math.PI / 180), cy - 14 * Math.cos(deg * Math.PI / 180)];
    // Watched long enough to see it settle however long the turn takes: forty moves are 1.2 s on an
    // idle machine and nearer two on a busy one, and 2.2 s from the start then ended mid-retype.
    const watching = sample([ids.TypeOver], 4000, 16);
    await page.mouse.move(...at(-60));
    await page.mouse.down();
    const downAt = await page.evaluate(() => performance.now());
    for (let k = 1; k <= 40; k += 1) { await page.mouse.move(...at(-60 + k * 3)); await page.waitForTimeout(16); }
    await page.mouse.up();
    const upAt = await page.evaluate(() => performance.now());
    const turned = (await watching)[0];
    check('Type over: a value turned by hand plays nothing while it turns, then once as it settles', () => {
      const late = turned.filter((s) => s.at > downAt + 500 && s.at < upAt);
      const after = turned.filter((s) => s.at >= upAt);
      assert.ok(distinct(turned.filter((s) => s.at < upAt), 'lit') > 3, 'the value moved');
      assert.ok(late.length && late.every((s) => !s.fx.length), `nothing while it turns: ${late.map((s) => s.fx.join('')).join(' ')}`);
      assert.ok(after.some((s) => s.fx.includes('change:type')), 'then once');
      assert.ok(!after.at(-1).fx.length, 'and settles');
    });
  }

  if (want('pages')) {
    // --- Pages -------------------------------------------------------------------------------------
    ids = await open('Pages');
    await kit.preview(true);
    await page.waitForTimeout(300);
    const pageNames = ['Fade', 'Slide', 'Wipe', 'Blank', 'PageDissolve', 'Pixelate', 'Cascade'];
    const pages = await sample(pageNames.map((n) => ids[n]), 7000, 16);
    await shot('px-pages');
    check('Pages: Wipe, Blank, Dissolve and Pixelate play on the dots as the page turns', () => {
      ['wipe', 'blank', 'dissolve', 'pixelate'].forEach((kind, k) => {
        const run = pages[2 + k];
        assert.ok(kinds(run).has(`page:${kind}`), `${pageNames[2 + k]}: ${[...kinds(run)].join(' ')}`);
      });
      const blanked = pages[3].filter((s) => s.fx.includes('page:blank'));
      assert.ok(blanked.some((s) => s.lit === 0), 'a blank is blank');
      const pixelated = pages[5].filter((s) => s.fx.includes('page:pixelate'));
      assert.ok(distinct(pixelated, 'lit') >= 3, `blocks: ${pixelated.map((s) => s.lit).join(' ')}`);
    });
    check('Pages: Fade and Slide ease the new page in', () => {
      for (const run of [pages[0], pages[1]]) assert.ok(run.some((s) => s.screen > 0.05 && s.screen < 0.95), run.map((s) => s.screen.toFixed(2)).filter((v) => v !== '1.00').slice(0, 6).join(' '));
    });
    check('Pages: Cascade brings its elements on one after another', () => {
      const arriving = pages[6].filter((s) => s.arriving);
      assert.ok(arriving.length > 3 && distinct(arriving, 'lit') >= 3, arriving.map((s) => s.lit).join(' '));
    });
  }

  if (want('elements')) {
    // --- Every element -----------------------------------------------------------------------------
    ids = await open('Every element');
    await kit.preview(true);
    await page.waitForTimeout(300);
    const elementNames = ['Marquee', 'Blink', 'SmoothBars', 'PeakHold', 'SlideIn', 'BounceIn', 'TestSignal'];
    const elements = await sample(elementNames.map((n) => ids[n]), 5000, 30);
    await shot('px-elements');
    check('Every element: a long line scrolls; everything blinks', () => {
      assert.ok(distinct(elements[0], 'lit') > 6, `marquee: ${distinct(elements[0], 'lit')} frames`);
      const blink = elements[1].map((s) => s.lit);
      assert.ok(blink.some((v) => v === 0) && blink.some((v) => v > 100), [...new Set(blink)].join(' '));
    });
    check('Every element: the bars ease to each new value and hold their peak', () => {
      // The script jumps the knob every 900 ms: an eased bar passes through lengths between, so its
      // length changes at least twice a jump where a bar that jumped changes once. Counted as changes
      // from one sample to the next, not as lengths in five seconds: on three checks at once this
      // machine drew 13 lengths where it draws 20 alone, and a count of lengths measured the machine.
      const smooth = elements[2].map((s) => s.lit);
      const changes = smooth.filter((v, i) => i && v !== smooth[i - 1]).length;
      assert.ok(changes >= 2 * Math.floor(5000 / 900), `smooth: ${changes} changes, ${distinct(elements[2], 'lit')} lengths`);
      // A peak is a line of dots that holds, then falls on its own: the frame changes while the bar
      // stands still, which a bar without one never does. Counted as those changes, not as frames
      // over a time: CI's runner drew 13 different frames in five seconds where this machine drew 20,
      // and a count of frames measured the runner.
      const run = elements[3];
      const falls = run.filter((s, i) => i && s.sig !== run[i - 1].sig && s.lit === run[i - 1].lit).length;
      assert.ok(falls >= 2, `peak: ${falls} changes with the bar still, of ${distinct(run, 'sig')} frames`);
    });
    check('Every element: on a page shown, the elements slide in and bounce in, one after another', () => {
      for (const run of [elements[4], elements[5]]) {
        const arriving = run.filter((s) => s.arriving);
        assert.ok(arriving.length > 3 && distinct(arriving, 'lit') >= 3, arriving.map((s) => s.lit).join(' '));
      }
    });
    check('Every element: the test signal moves what has nothing behind it, in Preview', () => {
      assert.ok(distinct(elements[6], 'lit') > 15, `${distinct(elements[6], 'lit')} frames`);
    });
  }

  if (want('phosphor')) {
    // --- Phosphor ----------------------------------------------------------------------------------
    ids = await open('Phosphor');
    await kit.preview(true);
    const phosphor = await sample([ids.Afterglow, ids.RefreshRoll, ids.BurnIn], 6500, 40);
    await shot('px-phosphor');
    check('Phosphor: Afterglow leaves the dots that go out glowing, a trail behind the wave', () => {
      assert.ok(phosphor[0].filter((s) => s.glowing > 40).length > phosphor[0].length / 2, phosphor[0].map((s) => s.glowing).slice(0, 12).join(' '));
    });
    check('Phosphor: a band rolls down the glass', () => {
      const ys = phosphor[1].map((s) => s.rollY).filter((y) => y !== null);
      assert.ok(ys.length && new Set(ys.map(Math.round)).size > 10, ys.slice(0, 8).join(' '));
    });
    check('Phosphor: a page shown five seconds burns in, faint on the next', () => {
      // When the page turns is the panel script's clock (`after(5000, turn)`), which starts before
      // this sampling does, by however long Preview took to come on: on CI's runner that was enough
      // to put the turn before 4.8 s of the sample's own clock, and a correct burn read as an early
      // one. So no deadline on the sample's clock: nothing burns for the first three seconds of the
      // page, and from just after the first mark to the end every frame shows it.
      const run = phosphor[2];
      const first = run.find((s) => s.glowing > 0);
      assert.ok(first, 'nothing burnt in');
      assert.ok(first.t > 3000, `burnt ${first.t} ms after Preview came on, not five seconds`);
      const after = run.filter((s) => s.t > first.t + 300);
      assert.ok(after.length > 5 && after.every((s) => s.glowing > 50), after.map((s) => s.glowing).join(' '));
    });
  }

  if (want('attention')) {
    // --- Attention and Screens ---------------------------------------------------------------------
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.LookHere], 5000, 60);
    check('Attention: Pulse moves the whole display; Look here jumps when its script plays it', () => {
      assert.ok(attention[0].every((s) => s.moving.length), 'Pulse, always');
    const jumped = attention[1].filter((s) => s.moving.length);
    assert.ok(jumped.length && jumped.length < attention[1].length, `Look here now and then: ${jumped.length} of ${attention[1].length}`);
    });
    ids = await open('Screens');
    await kit.preview(true);
    const screenNames = ['Wave', 'Scanner', 'Rain', 'Starfield', 'Spinner', 'Plasma', 'ColourPlasma'];
    const screens = await sample(screenNames.map((n) => ids[n]), 1500, 40);
    await shot('px-screens');
    check('Screens: each display\'s own layer moves', () => {
      screens.forEach((run, i) => assert.ok(distinct(run, 'sig') > 3, `${screenNames[i]}: ${distinct(run, 'sig')} frames`));
    });
  }

  await kit.preview(false);
  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('pixelShowcase: all checks passed');
} finally {
  await kit.close();
}
