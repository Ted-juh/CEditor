/**
 * The Components showcase's LCD panels (CE/panels/Components/LCD/, scripts/componentPanels.js),
 * opened as File > Open opens them and played in Preview. Each LCD wears one built-in preset
 * (utils/lcdPresets.js) on a palette of its own, and this holds what its caption promises.
 *
 *   - Motion: a long line scrolls (Marquee, Ping-pong, Ticker once); Blink blinks; Cursor blinks a block.
 *   - Screens: a graphic panel's own layer moves, nothing written on it.
 *   - Power & Backlight, as Preview opens: Power on dark, then its rows from the top; Self-test a row
 *     of solid blocks; Warm up dim, then lit; Boot splash types CE-1 and holds it, then the screen.
 *     A press of SAVE brings SAVED up and the backlight flashes; with nothing new for ten seconds,
 *     the backlight dims, and a turn of Level wakes it.
 *   - Change: each LCD reads a knob a script turns; only the cells that changed play: roll, flash,
 *     retype, a fading ghost, a decode through other glyphs.
 *   - Pages: a script turns each LCD's pages: a wipe, a slide, a blank and a dissolve play between.
 *
 * And none of it in the editor's canvas, where a display is drawn as it is.
 *
 *   node browser-checks/lcdShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2200, height: 1200 });
const { page } = kit;
// Install before panel scripts freeze Date.prototype. Time runs normally until a hand turn.
await page.clock.install();
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const PANELS = new URL('../../panels/Components/LCD/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. Preview off. */
async function open(name, { scripts = true } = {}) {
  await kit.preview(false);
  const path = new URL(`LCD ${name}.cepanel`, PANELS);
  const text = readFileSync(path, 'utf8');
  const ids = await page.evaluate(async ({ text, path, scripts }) => {
    const { deserializePanel } = await window.__ceImport('/src/CE_Application/stores/panelModel.js');
    const { addPanel } = await window.__ceImport('/src/CE_Application/stores/panels.js');
    const panel = deserializePanel(text, path, null);
    // Without its script, so only a hand changes what the screens read.
    if (!scripts) panel.scripts = [];
    addPanel(panel);
    return Object.fromEntries(panel.controls.map((c) => [c._children.Core.name, c._children.Core.id]));
  }, { text, path: decodeURIComponent(path.pathname), scripts });
  await kit.settle(600);
  return ids;
}
const inPreview = (id) => `.preview-surface [data-control-id="${id}"]`;
async function trustScripts() {
  const button = page.getByRole('button', { name: 'Enable scripts for this session' });
  if (await button.count()) { await button.first().click(); await kit.settle(600); }
}

/**
 * Every `every` ms for `ms`, what each named LCD shows: its rows as drawn, the effect each cell is
 * playing (`data-lcd-fx`), and how dimmed and flashed its backlight is. Sampled in the page.
 */
// `until: [name, ms]` keeps sampling past `ms`, up to `maxMs`, until `ms` after the moment the check
// puts in window[name] (performance.now() of the hand letting go, say).
const sample = (ids, ms, every = 30, { until = null, maxMs = ms } = {}) => page.evaluate(({ sels, ms, every, until, maxMs }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  // Counted as each sample begins, so a check can wait for it before it acts (`sampling`).
  window.__ceSamples = (window.__ceSamples ?? 0) + 1;
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      if (!el) return;
      const rows = [...el.querySelectorAll('.lcd-line')].map((line) => [...line.querySelectorAll('.lcd-cell')].map((cell) => {
        const chars = cell.querySelectorAll('.lcd-char');
        return chars.length ? chars[chars.length - 1].textContent : ' ';
      }).join(''));
      out[i].push({
        t: Math.round(performance.now() - t0),
        at: performance.now(),
        rows,
        fx: [...el.querySelectorAll('[data-lcd-fx]')].map((c) => c.dataset.lcdFx),
        dim: Number(el.querySelector('[data-lcd-dim]')?.dataset.lcdDim ?? 0),
        flash: Number(el.querySelector('[data-lcd-flash]')?.dataset.lcdFlash ?? 0),
        blocks: el.querySelectorAll('.lcd-cursor-block').length,
        canvas: el.querySelector('canvas')?.toDataURL?.().length ?? 0,
        canvasHash: (() => { const c = el.querySelector('canvas'); if (!c) return ''; const d = c.toDataURL(); let h = 0; for (let k = 0; k < d.length; k += 97) h = (h * 31 + d.charCodeAt(k)) >>> 0; return String(h); })(),
      });
    });
    // Asked for every frame (20 ms or less), on each frame the page draws: a busy page runs a short
    // timer late, and a flash drawn between two late samples was not seen (CI, 2026-12-17).
    const t = performance.now() - t0;
    const due = t >= maxMs || (t >= ms && (!until || (typeof window[until[0]] === 'number' && performance.now() >= window[until[0]] + until[1])));
    if (due) resolve(out);
    else if (every <= 20) requestAnimationFrame(snap);
    else setTimeout(snap, every);
  };
  snap();
}), { sels: ids.map(inPreview), ms, every, until, maxMs });
const texts = (run) => run.map((s) => s.rows.join('|'));

try {
  // --- Motion ----------------------------------------------------------------------------------
  let ids = await open('Motion');
  await kit.preview(true);
  await page.waitForTimeout(400);
  const motion = await sample([ids.Marquee, ids.PingPong, ids.TickerOnce, ids.Blink, ids.Cursor], 2600, 100);
  await shot('lcd-motion');
  check('Motion: a long line scrolls across the screen (Marquee, Ping-pong, Ticker once)', () => {
    for (const [name, run] of [['Marquee', motion[0]], ['Ping-pong', motion[1]], ['Ticker once', motion[2]]]) {
      assert.ok(new Set(run.map((s) => s.rows[0])).size > 4, `${name}: ${[...new Set(run.map((s) => s.rows[0]))].slice(0, 4).join(' / ')}`);
    }
  });
  check('Motion: Blink blinks the words; Cursor blinks a block', () => {
    assert.ok(motion[3].some((s) => s.rows[0].trim() === '') && motion[3].some((s) => s.rows[0].includes('CLIPPING')), texts(motion[3]).slice(0, 6).join(' / '));
    const blocks = motion[4].map((s) => s.blocks);
    assert.ok(blocks.includes(0) && blocks.some((b) => b > 0), blocks.join(' '));
  });

  // --- Screens ---------------------------------------------------------------------------------
  ids = await open('Screens');
  await kit.preview(true);
  await page.waitForTimeout(500);
  const names = ['Wave', 'Scanner', 'Rain', 'Starfield', 'Spinner', 'Plasma'];
  const screens = await sample(names.map((n) => ids[n]), 900, 150);
  await shot('lcd-screens');
  check('Screens: each graphic panel\'s own layer moves, with nothing written on it', () => {
    screens.forEach((run, i) => assert.ok(run[0].canvas > 0 && new Set(run.map((s) => s.canvasHash)).size > 2, `${names[i]}: ${new Set(run.map((s) => s.canvasHash)).size} pictures`));
  });

  // --- Power & Backlight -------------------------------------------------------------------------
  ids = await open('Power & Backlight');
  await trustScripts();
  // The splash's top row, every time the page redraws it, and when. A letter is drawn for 45 ms
  // (SPLASH_TYPE_MS), and the samples below come from a 30 ms timer that a busy page runs late, so
  // they saw neither CE nor CE- (CI, 2026-12-14 and 12-17); seen as the page changes it, no letter
  // drawn is missed.
  const typing = page.evaluate((sel) => new Promise((resolve) => {
    const seen = [];
    const top = () => {
      const line = document.querySelector(sel)?.querySelector('.lcd-line');
      if (!line) return;
      const text = [...line.querySelectorAll('.lcd-cell')].map((cell) => {
        const chars = cell.querySelectorAll('.lcd-char');
        return chars.length ? chars[chars.length - 1].textContent : ' ';
      }).join('').trim();
      // `frame` is the time of the frame the change was made in, as every callback in that frame is
      // given it (document.timeline's time stands still through a frame).
      if (seen.at(-1)?.text !== text) seen.push({ text, at: performance.now(), frame: document.timeline.currentTime });
    };
    const watch = new MutationObserver(top);
    watch.observe(document.body, { subtree: true, childList: true, characterData: true });
    setTimeout(() => { watch.disconnect(); resolve(seen); }, 3000);
  }), `.preview-surface [data-control-id="${ids.BootSplash}"]`);
  // Watched from before Preview opens, so the first frames are seen.
  const powering = sample([ids.PowerOn, ids.SelfTest, ids.WarmUp, ids.BootSplash], 3000, 30);
  // And the page's frames, to tell a row skipped by a busy machine from a row drawn out of turn.
  const framing = page.evaluate(() => new Promise((resolve) => {
    const out = [];
    const times = [];
    const t0 = performance.now();
    const tick = (frame) => {
      out.push(performance.now());
      times.push(frame);
      if (performance.now() - t0 < 3000) requestAnimationFrame(tick); else resolve({ out, times });
    };
    requestAnimationFrame(tick);
  }));
  await kit.preview(true);
  const power = (await powering).map((run) => run.filter((s) => s.rows.length));
  const typed = await typing;
  const { out: frames, times: frameTimes } = await framing;
  await shot('lcd-power');
  check('Power: Power on comes up dark, then its rows from the top', () => {
    const run = power[0];
    assert.ok(run.some((s) => s.dim > 0.5), 'dark at first');
    assert.ok(!run.some((s) => !s.rows[0].trim() && s.rows[1].trim()), 'never the second row without the top');
    // The top row is drawn alone for 140 ms (FADE_ROW_MS in lcdEffects.js). A page that drew no frame, or
    // ran no sample, for most of that, as a busy machine's can while Preview opens, goes from no row to both
    // (it did, three checks at a time, 2026-12-10), which says nothing of the order; that is noted, not failed.
    const both = run.findIndex((s) => s.rows[0].trim() && s.rows[1].trim());
    const from = both > 0 ? run[both - 1].at - 200 : -Infinity;
    const to = both >= 0 ? run[both].at : Infinity;
    const gaps = (times) => times.slice(1).map((at, i) => [times[i], at]).filter(([a, b]) => b > from && a < to).map(([a, b]) => b - a);
    const stall = Math.max(0, ...gaps(frames), ...gaps(run.map((s) => s.at)));
    const alone = run.some((s) => s.rows[0].trim() && !s.rows[1].trim());
    if (!alone) console.log(`  ..  Power on: the top row alone was not seen; the page stalled ${Math.round(stall)} ms as the rows came on`);
    assert.ok(alone || stall > 100, `the top row before the second (the page's longest stall then was ${Math.round(stall)} ms)`);
    assert.equal(run.at(-1).dim, 0);
    assert.equal(run.at(-1).rows[0].trim(), 'CE-1 POLYSYNTH');
  });
  check('Power: Self-test shows a row of solid blocks, then the screen', () => {
    const run = power[1];
    assert.ok(run.some((s) => /^█{16}$/.test(s.rows[0])), texts(run).slice(0, 3).join(' / '));
    assert.equal(run.at(-1).rows[0].trim(), 'SYSTEM OK');
  });
  check('Power: Warm up starts dim and comes to full, on a 16-segment VFD', () => {
    const run = power[2];
    assert.ok(run[0].dim > 0.4 && run.at(-1).dim === 0, run.map((s) => s.dim).slice(0, 8).join(' '));
  });
  check('Power: Boot splash types CE-1 and holds it, then the screen', () => {
    const run = power[3];
    // The splash is drawn from how long it has run, so a page that draws no frame while the top row is
    // typed goes from nothing to CE-1: C, CE and CE- are drawn for 135 ms between them, starting
    // 220 ms in, as Preview may still be opening (CI, 2026-12-17: "/ CE-1 /"). As with Power on, that
    // is held to the page's frames: no partial row is allowed only if no frame was drawn for that long.
    const order = typed.map((s) => s.text);
    const partial = order.filter((text) => ['C', 'CE', 'CE-'].includes(text));
    // The gap between the frame CE-1 was drawn in and the frame before it, by the frames' own times.
    // That frame was once taken as whichever started 8 ms or more before the words changed, but on a
    // busy runner a frame's callbacks and the update after them ran longer than that, the frame that
    // drew CE-1 was counted as the one before, and a page that drew nothing for over 130 ms read as a
    // stall of 8 (CI, 2026-12-17).
    const drawnIn = typed.find((s) => s.text === 'CE-1')?.frame ?? null;
    const earlier = frameTimes.filter((at) => drawnIn !== null && at < drawnIn);
    const stall = earlier.length ? drawnIn - earlier.at(-1) : Infinity;
    if (!partial.length) console.log(`  ..  Boot splash: no letter seen typed; the frame that drew CE-1 came ${Math.round(stall)} ms after the one before`);
    assert.ok(partial.length ? partial.every((text, i) => !i || text.length > partial[i - 1].length) : stall >= 130,
      `typed a letter at a time: ${order.join(' / ')} (the frame that drew CE-1 came ${Math.round(stall)} ms after the one before)`);
    assert.ok(run.some((s) => s.rows[0].trim() === 'CE-1' && s.rows[1].trim() === 'VERSION 2.0'), 'held');
    assert.equal(run.at(-1).rows[0].trim(), 'P01 INIT VOICE');
  });
  // SAVE pressed: the SAVED page comes up, and the backlight flashes.
  const saveAt = await page.evaluate((sel) => { const r = document.querySelector(sel).getBoundingClientRect(); return [r.x + r.width / 2, r.y + r.height / 2]; }, inPreview(ids.Save));
  // A delayed frame can skip the first peak even when the sample starts
  // before SAVE. Advance every frame from the click through both pulses.
  await page.clock.pauseAt(await page.evaluate(() => Date.now() + 1000));
  let message;
  try {
    const begun = await page.evaluate(() => window.__ceSamples ?? 0);
    const messaging = sample([ids.FlashOnMessage], 1400, 20);
    await page.waitForFunction((n) => (window.__ceSamples ?? 0) > n, begun);
    await page.mouse.click(saveAt[0], saveAt[1]);
    await page.clock.runFor(1416);
    message = await messaging;
  } finally {
    await page.clock.resume();
  }
  // And the screen that dims has had nothing new since the panel opened.
  await page.waitForTimeout(Math.max(0, 8200 - 1400 - 3000));
  check('Backlight: SAVE brings the SAVED page up, and the backlight flashes twice as it comes', () => {
    const run = message[0];
    const up = run.findIndex((s) => s.rows[0].includes('SAVED'));
    assert.ok(up >= 0, texts(run).slice(-3).join(' / '));
    const flashes = run.map((s) => s.flash);
    assert.ok(Math.max(...flashes) > 0.6, `flash ${Math.max(...flashes).toFixed(2)}`);
    // Two pulses: up, down, up again.
    const peaks = flashes.filter((v, i) => i > 0 && i < flashes.length - 1 && v > 0.5 && v >= flashes[i - 1] && v >= flashes[i + 1]).length;
    assert.ok(peaks >= 2, `${peaks} pulses: ${flashes.filter(Boolean).map((v) => v.toFixed(2)).join(' ')}`);
  });
  const idle = await sample([ids.DimWhenIdle], 3200, 200);
  await shot('lcd-backlight');
  check('Backlight: with nothing new for ten seconds, the backlight dims to 30%', () => {
    const last = idle[0].at(-1);
    assert.ok(Math.abs(last.dim - 0.7) < 0.03, `dimmed by ${last.dim}`);
  });
  // A turn of Level is something new: it wakes.
  const level = await page.evaluate((sel) => { const r = document.querySelector(sel).getBoundingClientRect(); return [r.x + r.width / 2, r.y + r.height / 2]; }, inPreview(ids.Level));
  await page.mouse.move(level[0], level[1]);
  await page.mouse.down();
  await page.mouse.move(level[0], level[1] - 30, { steps: 6 });
  await page.mouse.up();
  const woken = await sample([ids.DimWhenIdle], 300, 50);
  check('Backlight: a turn of Level wakes it', () => assert.equal(woken[0].at(-1).dim, 0, woken[0].map((s) => s.dim).join(' ')));

  // --- Change ------------------------------------------------------------------------------------
  ids = await open('Change');
  await trustScripts();
  await kit.preview(true);
  // The panel's script turns the five knobs in turn, one every 700 ms from 1.5 s after it starts, and
  // it starts once its language has loaded: late, on a busy machine, so that a watch begun at a fixed
  // 300 ms ended before Ghosting's turn. The watch begins at the first change the script plays, as
  // the Pixel Display's does.
  await page.waitForFunction((sels) => sels.some((sel) => document.querySelector(sel)?.querySelector('[data-lcd-fx]')),
    [ids.RollDigits, ids.FlashField, ids.TypeOver, ids.Ghosting, ids.Decode].map((id) => inPreview(id)), { timeout: 15000, polling: 16 });
  const change = await sample([ids.RollDigits, ids.FlashField, ids.TypeOver, ids.Ghosting, ids.Decode], 6500, 20);
  await shot('lcd-change');
  const kinds = (run) => new Set(run.flatMap((s) => s.fx));
  check('Change: Roll digits rolls only the characters that changed', () => {
    assert.ok(kinds(change[0]).has('roll'), [...kinds(change[0])].join(' '));
    // The figures that changed, and the BPM after them when a figure more or fewer moves it along.
    const most = Math.max(...change[0].map((s) => s.fx.length));
    assert.ok(most > 0 && most <= 8, `${most} cells at once, of the screen's 32`);
  });
  check('Change: Flash field lights what changed inverse a moment; Ghosting fades the old characters', () => {
    assert.ok(kinds(change[1]).has('flash'), [...kinds(change[1])].join(' '));
    const gaps = change[3].slice(1).map((s, i) => s.t - change[3][i].t);
    assert.ok(kinds(change[3]).has('ghost'), `saw "${[...kinds(change[3])].join(' ')}" in ${change[3].length} samples over ${change[3].at(-1)?.t ?? 0} ms, `
      + `longest gap ${Math.max(0, ...gaps)} ms, ${new Set(change[3].map((s) => s.rows.join('|'))).size} different screens`);
  });
  check('Change: Type over retypes what changed; Decode flickers through other glyphs and settles', () => {
    assert.ok(kinds(change[2]).has('glyph'), `Type over: ${[...kinds(change[2])].join(' ')}`);
    const decoded = change[4].map((s) => s.rows[1].trim());
    assert.ok(decoded.some((row) => /[A-Z#%&*+=<>?]/.test(row)), `glyphs: ${[...new Set(decoded)].slice(0, 8).join(' ')}`);
    // Settled: the screen once a decode is over. The watch may end inside the next one, so it is the
    // last moment nothing was playing that is read, not the last moment watched.
    assert.ok(change[4].some((s) => s.fx.length), 'Decode played');
    const settled = change[4].findLast((s, i) => !s.fx.length && change[4].slice(0, i).some((b) => b.fx.length))?.rows[1].trim();
    assert.ok(/^\d{4}$/.test(settled ?? ''), `settles on a number: ${settled}`);
  });

  // --- A value turned by hand: a retype or a decode waits for it to settle, then plays once --------
  ids = await open('Change', { scripts: false });
  await kit.preview(true);
  await page.waitForTimeout(400);
  /** Turns a knob round by hand (a circle inside it), watching its LCD from before to after; `way` -1 turns it back. */
  const turnOnce = async (knob, lcd, way = 1) => {
    const [cx, cy] = await page.evaluate((sel) => { const r = document.querySelector(sel).getBoundingClientRect(); return [r.x + r.width / 2, r.y + r.height / 2]; }, inPreview(ids[knob]));
    const at = (deg) => [cx + 14 * Math.sin(deg * Math.PI / 180), cy - 14 * Math.cos(deg * Math.PI / 180)];
    // Long enough to see it settle after the hand lets go however long the turn took: a fixed 2.4 s from
    // before the turn ended with the effect still playing whenever a loaded machine slowed the turn
    // (three runs in four alone, 2026-11-30, beside the harness).
    await page.evaluate(() => { window.__ceMoves = []; window.__ceMoveRec = () => window.__ceMoves.push(performance.now()); window.addEventListener('pointermove', window.__ceMoveRec, true); });
    // Watched until 2.5 s after the hand lets go, not for a fixed 3.8 s: at 4x CPU throttling the turn
    // took most of that, and the sample ended with the retype still playing.
    await page.evaluate(() => { window.__ceLetGo = null; });
    const watching = sample([ids[lcd]], 1000, 16, { until: ['__ceLetGo', 2500], maxMs: 15000 });
    await page.mouse.move(...at(-60 * way));
    await page.mouse.down();
    const downAt = await page.evaluate(() => performance.now());
    for (let k = 1; k <= 40; k += 1) { await page.mouse.move(...at(way * (-60 + k * 3))); await page.waitForTimeout(16); }
    await page.mouse.up();
    const upAt = await page.evaluate(() => { window.__ceLetGo = performance.now(); return window.__ceLetGo; });
    const run = (await watching)[0];
    const moves = await page.evaluate(() => { window.removeEventListener('pointermove', window.__ceMoveRec, true); return window.__ceMoves; });
    // The longest the page went without a move of the hand, or without running at all, while it turned.
    const times = (list) => list.filter((at) => at >= downAt && at <= upAt);
    const gap = (list) => list.slice(1).reduce((most, at, i) => Math.max(most, at - list[i]), 0);
    const still = Math.round(Math.max(gap(times(moves)), gap(times(run.map((s) => s.at)))));
    // From when the value had been still QUIET_MS (180 ms), the screen is right to play: the first
    // such moment in the turn, by the hand's moves or by the page's own frames.
    const settles = (list) => list.slice(1).map((at, i) => (at - list[i] >= 180 ? list[i] + 180 : Infinity));
    const quietAt = Math.min(Infinity, ...settles(times(moves)), ...settles(times(run.map((s) => s.at))));
    const late = run.filter((s) => s.at > downAt + 600 && s.at < upAt);
    return { run, still, late, turning: late.filter((s) => s.at < quietAt - 20), after: run.filter((s) => s.at >= upAt), steps: new Set(run.filter((s) => s.at < upAt).map((s) => s.rows[1])).size };
  };
  // A turn is a run of changes each closer than QUIET_MS (180 ms) to the last, and a page that went
  // longer than that without a move, or without running, has let the value settle mid-turn, which the
  // screen rightly plays: on CI, three checks at once, it did. So a turn the machine broke is turned
  // again, back the other way, up to four times, and the checks are of the first it did not break.
  // If every turn is broken (CI, 2026-12-17: four in a row, still for 267 ms), the one kept is the one
  // with most of its turn before the break, and "nothing while it turns" is held up to the break.
  const turnByHand = async (knob, lcd) => {
    let best;
    for (let attempt = 0; attempt < 4; attempt += 1) {
      const turned = await turnOnce(knob, lcd, attempt % 2 ? -1 : 1);
      if (!best || turned.turning.length > best.turning.length) best = turned;
      if (turned.still < 120) return turned;
    }
    return best;
  };
  for (const [knob, lcd, label] of [['DecodeKnob', 'Decode', 'Decode'], ['TypeOverKnob', 'TypeOver', 'Type over']]) {
    const turned = await turnByHand(knob, lcd);
    check(`${label}: a value turned by hand plays nothing while it turns, then once as it settles`, () => {
      assert.ok(turned.steps > 6, `the value moved: ${turned.steps} readings`);
      assert.ok(turned.turning.length >= 3 && turned.turning.every((s) => !s.fx.length), `nothing while it turns (the page still for ${turned.still} ms at most; ${turned.turning.length} frames before it): ${turned.turning.map((s) => s.fx.join('')).join(' ')}`);
      assert.ok(turned.after.some((s) => s.fx.includes('glyph')), `then once: ${turned.after.map((s) => s.fx.length).join(' ')}`);
      assert.ok(!turned.after.at(-1).fx.length, 'and settles');
    });
  }

  // --- Pages -------------------------------------------------------------------------------------
  ids = await open('Pages');
  await trustScripts();
  await kit.preview(true);
  await page.waitForTimeout(300);
  const pages = await sample([ids.Wipe, ids.Slide, ids.Blank, ids.Dissolve], 6000, 16);
  await shot('lcd-pages');
  // Each page's top row, its soft key (>) in the last cell.
  const PAGE_ROWS = new Set(['MAIN       P01 >', 'OSC 1      SAW >', 'FILTER    LP24 >']);
  const between = (run) => run.filter((s) => !PAGE_ROWS.has(s.rows[0]) && s.rows[0].trim()).map((s) => s.rows[0]);
  check('Pages: Wipe, Slide and Dissolve show a page coming in over the last one', () => {
    for (const [name, run] of [['Wipe', pages[0]], ['Slide', pages[1]], ['Dissolve', pages[3]]]) {
      assert.ok(new Set(run.map((s) => s.rows[0].slice(0, 14).trim())).size >= 2, `${name} changed page`);
      assert.ok(between(run).length > 0, `${name}: nothing between pages in ${[...new Set(run.map((s) => s.rows[0]))].join(' / ')}`);
    }
  });
  check('Pages: Blank blanks the screen a moment between pages', () => {
    assert.ok(pages[2].some((s) => s.rows.every((row) => !row.trim())), 'a blank screen');
  });

  // --- Not in the editor's canvas ------------------------------------------------------------------
  await kit.preview(false);
  await page.waitForTimeout(300);
  const canvasDims = await page.evaluate(() => document.querySelectorAll('.canvas-surface [data-lcd-dim], .canvas-surface [data-lcd-fx]').length);
  check('In the editor\'s canvas the screens are drawn as they are: no effect plays', () => assert.equal(canvasDims, 0));

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('lcdShowcase: all checks passed');
} finally {
  await kit.close();
}
