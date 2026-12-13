// lcdEffects.test.js — what plays in an LCD's screen itself (utils/lcdEffects.js): the LCD's Screen
// effects, the Components showcase's LCD, phase 2 (docs/design/component-presets.md, The LCD display).
//
// The promises the owner agreed: nothing leaves its cell (every frame is a grid of the screen's own
// size, each cell one character), nothing takes a colour the screen has not got (a frame is
// characters, a dim and a flash of its own backlight, nothing else), each plays once and settles, and
// a value turned without stopping only rolls what changed. And the renderer wires it to the display's
// own clock, in Preview and the player alone.

import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

import {
  CHANGE_EFFECTS, EFFECT_MS, FLASH_MS, PAGE_EFFECTS, POWER_EFFECTS, QUIET_MS,
  changeDuration, changeFrame, changePlays, changedCells, idleDim, messageFlash,
  pageFrame, powerDuration, powerFrame, screenEffectsOf, settledCells, splashRows,
} from '../src/CE_Application/utils/lcdEffects.js';

const grid = (...rows) => rows.map((row) => [...row]);
const text = (g) => g.map((row) => row.join(''));
const SCREEN = grid('P01 INIT VOICE  ', 'BANK A          ');

/** Every frame stays in the screen: the same rows and columns, one character a cell. */
function inCells(frame, rows = 2, cols = 16) {
  assert.equal(frame.length, rows);
  for (const row of frame) {
    assert.equal(row.length, cols);
    for (const ch of row) assert.equal([...ch].length, 1, `one character a cell, not ${JSON.stringify(ch)}`);
  }
}

test('a display has Screen effects only when one is set, and keeps to the lists and ranges', () => {
  assert.equal(screenEffectsOf({}), null, 'nothing set: nothing to run');
  assert.equal(screenEffectsOf({ powerOn: 'off', changeEffect: 'off', pageEffect: 'off', idleDim: 0, messageFlash: false }), null);
  assert.deepEqual(screenEffectsOf({ changeEffect: 'roll' }), {
    power: 'off', change: 'roll', page: 'off', idleDim: 0, idleLevel: 0.3, messageFlash: false, splash: '',
  });
  const odd = screenEffectsOf({ powerOn: 'explode', changeEffect: 'roll', idleDim: 9999, idleLevel: 250 });
  assert.equal(odd.power, 'off', 'a kind it does not know is none');
  assert.equal(odd.idleDim, 600, 'ten minutes at most');
  assert.equal(odd.idleLevel, 1);
  assert.deepEqual([POWER_EFFECTS, CHANGE_EFFECTS, PAGE_EFFECTS].map((list) => list[0]), ['off', 'off', 'off']);
});

test('Power on: dark first, the backlight up, then the rows from the top; done once it has played', () => {
  const start = powerFrame('fade', SCREEN, 0);
  assert.equal(start.dim, 1);
  assert.deepEqual(text(start.grid), ['                ', '                ']);
  const lit = powerFrame('fade', SCREEN, 460);
  assert.ok(lit.dim < 0.01, 'the backlight is up');
  assert.deepEqual(text(lit.grid), ['P01 INIT VOICE  ', '                '], 'the top row first');
  assert.deepEqual(text(powerFrame('fade', SCREEN, 600).grid), text(SCREEN));
  const end = powerFrame('fade', SCREEN, powerDuration('fade', { rows: 2 }));
  assert.deepEqual([end.done, end.dim, end.grid], [true, 0, SCREEN]);
});

test('Self-test: a row of solid blocks, the rest blank; Warm up: dim to full; both settle', () => {
  const blocks = powerFrame('selftest', SCREEN, 100);
  assert.deepEqual(text(blocks.grid), ['█'.repeat(16), ' '.repeat(16)]);
  assert.equal(powerFrame('selftest', SCREEN, EFFECT_MS.selftest).done, true);
  const warm = [0, 300, 600, 900, 1199].map((t) => powerFrame('warmup', SCREEN, t).dim);
  assert.equal(warm[0], 0.85);
  for (let i = 1; i < warm.length; i += 1) assert.ok(warm[i] < warm[i - 1], 'comes up and does not go back');
  assert.deepEqual(powerFrame('warmup', SCREEN, 0).grid, SCREEN, 'a VFD warming shows its words dim, not blank');
  assert.equal(powerFrame('warmup', SCREEN, EFFECT_MS.warmup).done, true);
});

test('Boot splash: its own line, centred, typed a character at a time, held, cleared, then the screen', () => {
  assert.deepEqual(text(splashRows('CE-1|VERSION 2.0', 2, 16)), ['      CE-1      ', '  VERSION 2.0   ']);
  assert.deepEqual(text(splashRows('', 2, 16)), ['     READY      ', '                '], 'READY when it has none');
  assert.deepEqual(text(splashRows('A VERY LONG SPLASH LINE', 1, 8)), ['A VERY L'], 'cut to the screen');
  const opts = { splash: 'CE-1|VERSION 2.0' };
  const total = powerDuration('splash', { rows: 2, cols: 16, splash: opts.splash });
  assert.equal(total, 220 + 14 * 45 + 900 + 120, 'fourteen characters typed');
  assert.deepEqual(text(powerFrame('splash', SCREEN, 100, opts).grid), [' '.repeat(16), ' '.repeat(16)], 'blank a moment first');
  assert.deepEqual(text(powerFrame('splash', SCREEN, 220 + 45 * 3 + 1, opts).grid), ['      CE-       ', ' '.repeat(16)], 'typed in turn');
  assert.deepEqual(text(powerFrame('splash', SCREEN, total - 500, opts).grid), text(splashRows(opts.splash, 2, 16)), 'held');
  assert.deepEqual(text(powerFrame('splash', SCREEN, total - 60, opts).grid), [' '.repeat(16), ' '.repeat(16)], 'cleared');
  assert.equal(powerFrame('splash', SCREEN, total, opts).done, true);
});

test('a change finds only the cells that changed, in order along each row, and leaves a scrolling row alone', () => {
  const before = grid('CUTOFF   64', 'RES      12');
  const after = grid('CUTOFF   65', 'RES      20');
  assert.deepEqual(changedCells(before, after), [
    { row: 0, col: 10, from: '4', to: '5', order: 0 },
    { row: 1, col: 9, from: '1', to: '2', order: 0 },
    { row: 1, col: 10, from: '2', to: '0', order: 1 },
  ]);
  assert.deepEqual(changedCells(before, after, new Set([1])).map((cell) => cell.row), [0]);
  assert.deepEqual(changedCells(before, before), [], 'nothing changed, nothing plays');
});

test('a value turned without stopping only rolls: Type over and Decode wait for it to settle', () => {
  for (const kind of ['roll', 'flash', 'ghost']) assert.equal(changePlays(kind, 20), true, kind);
  for (const kind of ['type', 'decode']) {
    assert.equal(changePlays(kind, QUIET_MS - 1), false, `${kind} in a turn`);
    assert.equal(changePlays(kind, QUIET_MS), true, `${kind} once it settles`);
    assert.equal(changePlays(kind, Infinity), true, `${kind}, the first change`);
  }
  assert.equal(changePlays('off', Infinity), false);
});

test('once a turned value settles, a retype or a decode plays once, on all the turn changed', () => {
  // The turn's steps played nothing (changePlays); what it changed, from before it began, plays now.
  const before = [...'SEED 4821       '];
  const after = [...'SEED 6999       '];
  assert.deepEqual(settledCells(before, after, 1), [
    { row: 1, col: 5, from: '4', to: '6', order: 0 },
    { row: 1, col: 6, from: '8', to: '9', order: 1 },
    { row: 1, col: 7, from: '2', to: '9', order: 2 },
    { row: 1, col: 8, from: '1', to: '9', order: 3 },
  ]);
  assert.deepEqual(settledCells(before, before, 1), [], 'turned and back where it was: nothing');
  const renderer = readFileSync(new URL('../src/CE_Application/editor/LcdDisplayRenderer.svelte', import.meta.url), 'utf8');
  assert.match(renderer, /setTimeout\(fxSettle, QUIET_MS \+ 10\)/, 'the renderer waits for the turn to settle');
});

test('each change plays in its cell and settles on the new character', () => {
  const cell = { from: '4', to: '5', order: 0 };
  const roll = changeFrame('roll', cell, 100);
  assert.deepEqual([roll.ch, roll.from, roll.done], ['5', '4', false]);
  assert.ok(roll.roll > 0 && roll.roll < 1);
  assert.deepEqual(changeFrame('flash', cell, 100), { ch: '5', invert: true, done: false });
  const ghost = changeFrame('ghost', cell, 160);
  assert.deepEqual([ghost.ch, ghost.from], ['5', '4']);
  assert.ok(Math.abs(ghost.ghost - 0.5) < 1e-9, 'half faded halfway');
  // Type over: in turn along the run.
  assert.equal(changeFrame('type', { ...cell, order: 2 }, 50).ch, ' ', 'not yet its turn');
  assert.equal(changeFrame('type', { ...cell, order: 2 }, 95).ch, '5');
  assert.equal(changeDuration('type', 2), 135);
  // Decode: other glyphs, from the font, then the character; a blank stays blank.
  const glyphs = new Set([0, 50, 100, 150, 200, 250].map((t) => changeFrame('decode', cell, t).ch));
  assert.ok(glyphs.size > 2, 'it flickers');
  for (const ch of glyphs) assert.match(ch, /^[A-Z0-9#%&*+=<>?]$/, 'a glyph the screen has');
  assert.equal(changeFrame('decode', { from: 'A', to: ' ', order: 0 }, 100).ch, ' ');
  for (const kind of ['roll', 'flash', 'type', 'ghost', 'decode']) {
    assert.deepEqual(changeFrame(kind, cell, changeDuration(kind, 0)), { ch: '5', done: true }, `${kind} settles`);
    assert.ok(changeDuration(kind, 0) <= 400, `${kind} plays in a fraction of a second`);
  }
});

test('a graphic panel and a segment readout keep to what a character alone can say', () => {
  const cell = { from: '4', to: '5', order: 0 };
  assert.deepEqual(changeFrame('roll', cell, 50, { glyphOnly: true }), { ch: '4', done: false });
  assert.deepEqual(changeFrame('roll', cell, 150, { glyphOnly: true }), { ch: '5', done: false });
  assert.deepEqual(changeFrame('flash', cell, 50, { segment: true }), { ch: ' ', done: false }, 'a segment cell cannot invert: it blanks');
  assert.deepEqual(changeFrame('ghost', cell, 10, { glyphOnly: true }), { ch: '5', done: true });
});

test('a page change: every frame is the old page\'s characters, the new one\'s or blanks, in the screen', () => {
  const from = grid('MAIN       P01 >', 'CUTOFF 64       ');
  const to = grid('OSC 1      SAW >', 'TUNE  +0        ');
  for (const kind of ['wipe', 'slide', 'blank', 'dissolve']) {
    for (let t = 0; t < EFFECT_MS[kind]; t += 20) {
      const { grid: frame, done } = pageFrame(kind, from, to, t);
      assert.equal(done, false);
      inCells(frame);
      frame.forEach((row, r) => row.forEach((ch) => {
        assert.ok(ch === ' ' || from[r].includes(ch) || to[r].includes(ch), `${kind} at ${t}: ${ch} comes from a page`);
      }));
    }
    assert.deepEqual(pageFrame(kind, from, to, EFFECT_MS[kind]), { grid: to, done: true }, `${kind} settles on the new page`);
  }
  assert.deepEqual(text(pageFrame('wipe', from, to, 140).grid), ['OSC 1      P01 >', 'TUNE  +04       '], 'the new page a column at a time from the left');
  assert.deepEqual(text(pageFrame('blank', from, to, 50).grid), [' '.repeat(16), ' '.repeat(16)]);
  assert.deepEqual(pageFrame('off', from, to, 0), { grid: to, done: true });
  assert.deepEqual(pageFrame('wipe', [], to, 0), { grid: to, done: true }, 'nothing drawn before: straight to the page');
});

test('the backlight: dims for want of anything new, to its level, and flashes twice for a message', () => {
  const fx = screenEffectsOf({ idleDim: 10, idleLevel: 30 });
  assert.equal(idleDim(fx, 9_999), 0);
  assert.ok(idleDim(fx, 10_300) > 0 && idleDim(fx, 10_300) < 0.7, 'easing down');
  assert.ok(Math.abs(idleDim(fx, 11_000) - 0.7) < 1e-9, 'to 30%');
  assert.equal(idleDim(screenEffectsOf({ changeEffect: 'roll' }), 60_000), 0, 'not set, never dims');
  const pulses = [];
  for (let t = 0; t < FLASH_MS; t += 10) pulses.push(messageFlash(t));
  const peaks = pulses.filter((v, i) => i > 0 && i < pulses.length - 1 && v >= pulses[i - 1] && v > pulses[i + 1]);
  assert.equal(peaks.length, 2, 'two pulses');
  assert.equal(messageFlash(-1), 0);
  assert.equal(messageFlash(FLASH_MS), 0, 'and done');
});

test('the renderer plays them on its own clock, in Preview and the player only, never under reduced motion', () => {
  const renderer = readFileSync(new URL('../src/CE_Application/editor/LcdDisplayRenderer.svelte', import.meta.url), 'utf8');
  assert.match(renderer, /fx = \$derived\(live && !prefersReducedMotion\(\) \? screenEffectsOf\(display\) : null\)/);
  // The dim and the flash lie over the characters (the screen is a layer, z-index 1): a backlight
  // going down darkens what it lights.
  assert.match(renderer, /data-lcd-dim=\{[^}]+\} style=\{`z-index:2;/);
  assert.match(renderer, /data-lcd-flash=\{[^}]+\} style=\{`z-index:2;/);
  const canvas = readFileSync(new URL('../src/CE_Application/editor/CanvasControl.svelte', import.meta.url), 'utf8');
  assert.match(canvas, /<LcdDisplayRenderer[\s\S]*?live=\{previewSessionOverride != null\}/, 'not on the editor\'s canvas');
});
