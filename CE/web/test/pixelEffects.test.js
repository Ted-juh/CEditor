// The Pixel Display's Screen effects (utils/pixelEffects.js): the frames each plays on the dots, the
// rules a change follows, the arrivals, the phosphor, the test signal, and how the renderer, the dot
// canvas and the preview are wired to them (docs/design/component-presets.md, The Pixel Display).
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

import {
  BURN_AFTER_MS, BURN_LEVEL, BURN_HEAL_MS, DOT_PAGE_EFFECTS, PIXEL_EFFECT_MS, QUIET_MS,
  arrivalAt, arrivalDuration, arrives, changeDots, changeDuration, changePlays, changeRuns, createPhosphor,
  pageDots, pageDuration, pixelEffectsOf, pixelTestLevel, pixelTestReading, powerDim, powerDots, powerDuration,
  splashLayout,
} from '../src/CE_Application/utils/pixelEffects.js';
import { drawTextInto } from '../src/CE_Application/utils/pixelFont.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';

const W = 128;
const H = 64;
/** An element's words drawn as the canvas draws them: a dot lit per entry. */
function words(text, x = 4, y = 20, scale = 2) {
  const bits = new Uint8Array(W * H);
  drawTextInto(bits, W, H, text, x, y, scale);
  return bits;
}
const lit = (bits) => bits.reduce((n, v) => n + (v ? 1 : 0), 0);
const frameOf = (value = 0) => new Uint16Array(W * H).fill(value);
const source = (path) => readFileSync(new URL(`../src/CE_Application/${path}`, import.meta.url), 'utf8');

test('a display as it comes has no Screen effect: every new setting is off, and draws as it always did', () => {
  const pixel = createControl('PixelDisplay')._children.Pixel;
  for (const [key, off] of Object.entries({ powerOn: 'off', changeEffect: 'off', pageEffect: 'off', elementEntry: 'off', idleDim: 0, messageFlash: false, afterglowMs: 0, refreshRoll: false, burnIn: false, scrollAll: false, blinkAll: false, smoothAll: false, peakAll: false, testSignal: '' })) {
    assert.deepEqual(pixel[key], off, key);
  }
  assert.equal(pixelEffectsOf(pixel), null);
  assert.equal(pixelEffectsOf({ ...pixel, changeEffect: 'explode' }), null, 'a word it does not know is no effect');
  assert.equal(pixelEffectsOf({ ...pixel, afterglowMs: 99999 }).afterglowMs, 3000, 'three seconds at most');
  assert.equal(pixelEffectsOf({ ...pixel, idleDim: 5, idleLevel: 40 }).idleLevel, 0.4);
});

test('power: a self-test lights every dot, then a blank, then the screen', () => {
  const screen = frameOf(0);
  screen[5] = 1;
  assert.equal(lit(powerDots('selftest', screen, W, H, 100).buf), W * H);
  assert.equal(lit(powerDots('selftest', screen, W, H, 650).buf), 0);
  assert.equal(powerDots('selftest', screen, W, H, PIXEL_EFFECT_MS.selftest).done, true);
});

test('power: Power on brings the backlight up and then the rows, the top ones first; Warm up dims to full', () => {
  const screen = frameOf(1);
  assert.equal(powerDim('fade', 0), 1);
  assert.equal(powerDim('fade', 450), 0);
  assert.equal(lit(powerDots('fade', screen, W, H, 200).buf), 0, 'nothing before the backlight is up');
  const early = powerDots('fade', screen, W, H, 460).buf;
  assert.equal(lit(early), W * 8, 'the top band of rows');
  assert.ok(early[0] && !early[(H - 1) * W], 'top first');
  assert.equal(powerDots('fade', screen, W, H, PIXEL_EFFECT_MS.fade).done, true);
  assert.ok(Math.abs(powerDim('warmup', 0) - 0.85) < 1e-9);
  assert.ok(powerDim('warmup', 600) > 0 && powerDim('warmup', 600) < 0.85);
  assert.equal(powerDim('warmup', 1200), 0);
  assert.equal(powerDots('warmup', screen, W, H, 100).buf, screen, 'its dots are the screen\'s: the dim is all of it');
});

test('power: CRT on is a line across the middle, opening out to the screen with its edges lit', () => {
  const screen = frameOf(0);
  const line = powerDots('crt', screen, W, H, 70).buf;
  const rows = new Set([...line.keys()].filter((i) => line[i]).map((i) => Math.floor(i / W)));
  assert.deepEqual([...rows], [H / 2], 'one row, the middle');
  assert.ok(lit(line) > 10 && lit(line) < W, 'stretching out from the middle');
  const opening = powerDots('crt', frameOf(1), W, H, 250).buf;
  assert.ok(opening[(H / 2) * W] && !opening[0], 'the middle shown, the top not yet');
  assert.equal(powerDots('crt', screen, W, H, PIXEL_EFFECT_MS.crt).done, true);
});

test('power: a boot splash is its words centred, typed a character at a time, held, then the screen', () => {
  const { lines, glyphs } = splashLayout('', W, H);
  assert.deepEqual(lines.map((l) => l.content), ['READY'], 'READY when it has no words');
  const two = splashLayout('CE-1|VERSION 2.0', W, H);
  assert.deepEqual(two.lines.map((l) => l.content), ['CE-1', 'VERSION 2.0']);
  assert.equal(two.glyphs.length, 'CE-1VERSION2.0'.length, 'a box a character, spaces typed as nothing');
  assert.ok(two.glyphs.every((g) => g.x >= 0 && g.x + g.w <= W + 1 && g.y + g.h <= H));
  const bits = new Uint8Array(W * H).fill(1);
  const splash = { bits, glyphs };
  assert.equal(lit(powerDots('splash', frameOf(1), W, H, 100, { splash }).buf), 0, 'a blank first');
  const one = lit(powerDots('splash', frameOf(1), W, H, 220 + 50, { splash }).buf);
  const three = lit(powerDots('splash', frameOf(1), W, H, 220 + 140, { splash }).buf);
  assert.ok(one > 0 && three > one, `typed: ${one} then ${three}`);
  assert.equal(powerDots('splash', frameOf(1), W, H, powerDuration('splash', { glyphCount: glyphs.length }), { splash }).done, true);
});

test('power: on a display with a custom font, the splash is in that font, at its own size and spacing', () => {
  // Glyphs from code 65: A is 5 dots of ink, B 3; a 12-dot cell.
  const font = { src: 'sheet', glyphW: 8, glyphH: 12, cols: 16, first: 65, widths: [5, 3] };
  const { lines, glyphs } = splashLayout('AB|A', W, H, font);
  assert.deepEqual(lines.map((l) => [l.content, l.font, l.h]), [['AB', 'custom', 12], ['A', 'custom', 12]],
    'the custom face, never doubled');
  // AB is 5 + 1 + 3 = 9 dots wide, centred; its B starts a dot after A's ink.
  const left = Math.round((W - 9) / 2);
  assert.deepEqual(glyphs.slice(0, 2).map((g) => [g.x, g.w]), [[left, 6], [left + 6, 4]]);
  assert.equal(glyphs[2].y - glyphs[0].y, 14, 'a line is the cell and two dots');
  // A display whose custom font has no sheet keeps the built-in face.
  assert.equal(splashLayout('AB', W, H, { glyphH: 12 }).lines[0].font, undefined);
});

test('a change finds the characters that changed: the run of columns widened to the gaps either side', () => {
  assert.equal(changeRuns(words('120'), words('120'), W, H), null, 'the same words: nothing');
  const found = changeRuns(words('120'), words('121'), W, H);
  assert.equal(found.runs.length, 1, 'one character');
  const [run] = found.runs;
  assert.ok(run.x0 >= 4 + 2 * 12 - 1 && run.x1 <= 4 + 3 * 12, `the last cell: ${run.x0}..${run.x1}`);
  assert.equal(found.top, 20);
  assert.equal(changeRuns(words('100'), words('199'), W, H).runs.length, 2, 'a character a run: the gap between two parts them');
  assert.equal(changeRuns(words('1 0'), words('2 1'), W, H).runs.length, 2);
});

test('a change plays only in the run: a roll goes through the heights between, a flash inverts, a retype waits its turn', () => {
  const from = words('120');
  const to = words('125');
  const { runs } = changeRuns(from, to, W, H);
  // Outside the run (and the dot of margin a flash takes round it), every dot is the new words'.
  const outside = (bits) => [...bits.keys()].filter((i) => { const x = i % W; return !runs.some((r) => x >= r.x0 - 1 && x <= r.x1 + 1); }).every((i) => bits[i] === to[i]);
  const rolls = [0, 60, 120, 180].map((t) => changeDots('roll', from, to, W, H, t));
  assert.ok(rolls.every((f) => outside(f.bits)), 'nothing outside the run moves');
  assert.equal(new Set(rolls.map((f) => f.bits.join(''))).size, 4, 'four heights');
  assert.deepEqual([...rolls[0].bits], [...from], 'from the old');
  assert.equal(changeDots('roll', from, to, W, H, PIXEL_EFFECT_MS.roll).done, true);
  const flash = changeDots('flash', from, to, W, H, 50);
  assert.ok(lit(flash.bits) > lit(to), 'inverse: the run\'s dark dots lit');
  assert.ok(outside(flash.bits));
  const two = changeRuns(words('1 0'), words('2 1'), W, H);
  const typing = changeDots('type', words('1 0'), words('2 1'), W, H, PIXEL_EFFECT_MS.type + 5, two);
  assert.equal(changeDuration('type', 2), 3 * PIXEL_EFFECT_MS.type, 'blank a step, then a character a step');
  const one = changeRuns(words('120'), words('125'), W, H);
  assert.ok(lit(changeDots('type', words('120'), words('125'), W, H, 10, one).bits) < lit(words('125')), 'one character is typed over too');
  const [a, b] = two.runs;
  const inRun = (bits, r) => [...bits.keys()].some((i) => bits[i] && i % W >= r.x0 && i % W <= r.x1);
  assert.ok(inRun(typing.bits, a) && !inRun(typing.bits, b), 'the first typed, the second not yet');
});

test('a ghost fades the old dots under the new; a decode scrambles and settles; a dissolve turns the dots over', () => {
  const from = words('88');
  const to = words('11');
  const ghost = changeDots('ghost', from, to, W, H, 160);
  assert.deepEqual([...ghost.bits], [...to], 'the new words at once');
  const ghosts = [...ghost.fade.keys()].filter((i) => ghost.fade[i] > 0);
  assert.ok(ghosts.length && ghosts.every((i) => from[i] && !to[i] && Math.abs(ghost.fade[i] - 0.5) < 0.01), 'the old dots, half gone');
  const decoding = [0, 60, 120].map((t) => changeDots('decode', from, to, W, H, t).bits.join(''));
  assert.equal(new Set(decoding).size, 3, 'scrambling');
  assert.equal(changeDots('decode', from, to, W, H, changeDuration('decode', changeRuns(from, to, W, H).runs.length)).done, true);
  const turned = [0, 100, 200, 300].map((t) => [...changeDots('dissolve', from, to, W, H, t).bits].filter((v, i) => v !== from[i]).length);
  assert.ok(turned.every((n, i) => i === 0 || n >= turned[i - 1]) && turned.at(-1) > turned[0], `turning over: ${turned.join(' ')}`);
});

test('a value turned without stopping: a roll, a flash and a ghost play on each step; a retype, a decode and a dissolve wait for it to settle', () => {
  for (const kind of ['roll', 'flash', 'ghost']) assert.equal(changePlays(kind, 20), true, kind);
  for (const kind of ['type', 'decode', 'dissolve']) {
    assert.equal(changePlays(kind, QUIET_MS - 1), false, kind);
    assert.equal(changePlays(kind, QUIET_MS), true, kind);
  }
  assert.equal(changePlays('off', 9999), false);
});

test('a page change plays on the dots, from the page drawn to the new one', () => {
  const from = frameOf(1);
  const to = frameOf(2);
  assert.deepEqual(DOT_PAGE_EFFECTS, ['wipe', 'blank', 'dissolve', 'pixelate']);
  const wipe = pageDots('wipe', from, to, W, H, 60).buf;
  const edge = [...Array(W).keys()].find((x) => wipe[x] !== 2);
  assert.ok(edge > 0 && edge < W && wipe[edge] === 1 && wipe[W - 1] === 1, 'new on the left, a line, old on the right');
  assert.equal(lit(pageDots('blank', from, to, W, H, 50).buf), 0);
  const counts = [40, 160, 300].map((t) => [...pageDots('dissolve', from, to, W, H, t).buf].filter((v) => v === 2).length);
  assert.ok(counts[0] < counts[1] && counts[1] < counts[2], counts.join(' '));
  const half = frameOf(0);
  for (let i = 0; i < half.length; i += 2) half[i] = 1;
  const blocky = pageDots('pixelate', half, to, W, H, 200).buf;
  assert.ok(blocky[0] === blocky[1] && blocky[0] === blocky[W], 'blocks of dots, not dots');
  assert.equal(pageDots('wipe', from, to, W, H, pageDuration('wipe')).done, true);
  assert.equal(pageDots('cascade', from, to, W, H, 10).done, true, 'a cascade is the renderer\'s, on elements');
  const mapped = pageDots('dissolve', frameOf(3), frameOf(0), W, H, 10, (id) => id + 10).buf;
  assert.ok(mapped.some((v) => v === 13), 'old colours mapped into this frame\'s palette');
});

test('arrivals: a cascade shows each element in its turn; a slide and a bounce bring it home, one after another', () => {
  assert.equal(arrives({ page: 'off', entry: 'off' }), false);
  const cascade = { page: 'cascade', entry: 'off' };
  assert.equal(arrivalAt(cascade, 2, 100).hidden, true);
  assert.equal(arrivalAt(cascade, 2, 2 * PIXEL_EFFECT_MS.cascade).hidden, false);
  const slide = { page: 'off', entry: 'slide' };
  const box = { x: 10, y: 20, w: 30, h: 8 };
  assert.ok(arrivalAt(slide, 0, 10, box).dx < -10, 'from the left edge');
  assert.ok(arrivalAt(slide, 0, 140, box).dx > arrivalAt(slide, 0, 10, box).dx, 'coming in');
  assert.deepEqual(arrivalAt(slide, 0, PIXEL_EFFECT_MS.slide, box), { hidden: false, dx: 0, dy: 0 });
  assert.equal(arrivalAt(slide, 3, 100, box).hidden, true, 'the fourth waits its turn');
  const bounce = { page: 'off', entry: 'bounce' };
  assert.ok(arrivalAt(bounce, 0, 10, box).dy < -20, 'from above');
  assert.equal(arrivalAt(bounce, 0, PIXEL_EFFECT_MS.bounce, box).dy, 0);
  assert.equal(arrivalDuration(bounce, 4), 3 * PIXEL_EFFECT_MS.entryStep + PIXEL_EFFECT_MS.bounce);
});

test('the phosphor: a dot going out glows on over the afterglow; a dot lit a long while burns in, faintly, and heals', () => {
  const glow = createPhosphor();
  const on = frameOf(1);
  const off = frameOf(0);
  const palette = ['', '#39FF7A'];
  assert.equal(glow.step(on, palette, 0, { afterglowMs: 400 }).fade, null, 'lit is lit');
  const gone = glow.step(off, palette, 100, { afterglowMs: 400 });
  assert.equal(gone.fade[0], 1);
  assert.equal(gone.fadeCss[0], '#39FF7A', 'in the colour it was lit in');
  assert.ok(gone.busy);
  const later = glow.step(off, palette, 300, { afterglowMs: 400 });
  assert.ok(Math.abs(later.fade[0] - 0.5) < 1e-6);
  assert.equal(glow.step(off, palette, 600, { afterglowMs: 400 }).fade, null, 'and is gone');

  const burn = createPhosphor();
  burn.step(on, palette, 0, { burnIn: true });
  const brief = createPhosphor();
  brief.step(on, palette, 0, { burnIn: true });
  assert.equal(brief.step(off, palette, BURN_AFTER_MS - 1, { burnIn: true }).fade, null, 'lit a moment: nothing');
  const marked = burn.step(off, palette, BURN_AFTER_MS, { burnIn: true });
  assert.ok(Math.abs(marked.fade[0] - BURN_LEVEL) < 1e-6 && marked.slow && !marked.busy, 'faint, and only now and then');
  const healing = burn.step(off, palette, BURN_AFTER_MS + BURN_HEAL_MS / 2, { burnIn: true });
  assert.ok(Math.abs(healing.fade[0] - BURN_LEVEL / 2) < 1e-6);
  assert.equal(burn.step(off, palette, BURN_AFTER_MS + BURN_HEAL_MS, { burnIn: true }).fade, null, 'healed');
});

test('the test signal: the Meter\'s, each element a while behind the last; words step to a new reading', () => {
  assert.equal(pixelTestLevel('', 100, 0), null);
  const a = pixelTestLevel('sweep', 1000, 0);
  const b = pixelTestLevel('sweep', 1000, 1);
  assert.ok(a >= 0 && a <= 1 && b !== a, 'two bars do not move as one');
  const readings = [0, 600, 1300, 2500].map((t) => pixelTestReading('program', t, 0));
  assert.ok(readings.every((v) => v >= 0 && v <= 127));
  assert.equal(readings[0], readings[1], 'held for its step');
  assert.notEqual(readings[1], readings[2], 'then a new one');
});

test('the wiring: effects play live and never under reduced motion; the test signal only where testSignals says; the dims over the screen', () => {
  const renderer = source('editor/PixelDisplayRenderer.svelte');
  assert.match(renderer, /let fxLive = \$derived\(live && !prefersReducedMotion\(\)\);/);
  assert.match(renderer, /let fx = \$derived\(fxLive \? pixelEffectsOf\(pixel \?\? \{\}\) : null\);/);
  assert.match(renderer, /let testKind = \$derived\(pixel\?\.__testSignal === true/);
  // The dims and the flash come after the glass, so they darken what the backlight lights.
  const glass = renderer.indexOf('class="pixel-layer pixel-glass"');
  for (const layer of ['data-px-power-dim', 'data-px-idle-dim', 'data-px-flash']) assert.ok(renderer.indexOf(layer, glass) > glass, layer);
  // Svelte scopes a keyframes' name: the animations are named by class, never inline.
  assert.doesNotMatch(renderer, /style=\{[^}]*animation:px-/);
  const canvasControl = source('editor/CanvasControl.svelte');
  assert.match(canvasControl, /<PixelDisplayRenderer[\s\S]*?live=\{previewSessionOverride != null\}/);
  const surface = source('editor/PanelPreviewSurface.svelte');
  assert.match(surface, /const testing = testSignals && !!String\(pixel\.testSignal \?\? ''\);/);
  assert.match(surface, /if \(testing\) cp\.__testSignal = true;/);
  const player = readFileSync(new URL('../src/Player.svelte', import.meta.url), 'utf8');
  assert.match(player, /<PanelPreviewSurface[^>]*testSignals=\{false\}/, 'never in an exported plug-in');
});
