// The Combobox's motion as numbers (utils/comboboxMotion.js; docs/design/component-presets.md, The
// Combobox): the flash, the rows' stagger, the choice's place, the Demo's choices, the takeover.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  COMBOBOX_DEMOS, comboboxMotionOf, comboboxMoves, comboboxListMoves, flashAt, rowDelay, placeOf, dotsFor, countText,
  demoChoice, demoPlays, FLASH_MS, ROW_STAGGER_MS, DEMO_STEP_MS, DEMO_RESUME_MS, MAX_DOTS,
} from '../src/CE_Application/utils/comboboxMotion.js';
import { SECTION_DEFAULTS } from '../src/CE_Application/models/sectionDefaults.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';

test('every setting is off by default, and a combobox with none of it on draws as it always has', () => {
  assert.deepEqual(COMBOBOX_DEMOS, ['off', 'step', 'jump']);
  const motion = comboboxMotionOf(SECTION_DEFAULTS.Combobox);
  assert.equal(comboboxMoves(motion), false);
  assert.equal(comboboxListMoves(motion), false);
  assert.equal(comboboxMotionOf({ demo: 'spin' }).demo, 'off');
  assert.equal(comboboxListMoves(comboboxMotionOf({ highlightGlide: true })), true);
  assert.ok(createControl('Combobox')._children.Combobox, 'a new Combobox has the section');
  assert.equal(createControl('Listbox')._children.Combobox, undefined, 'and nothing else');
});

test('a flash fades from whole to nothing; the rows arrive one after another', () => {
  assert.equal(flashAt(-1), 0);
  assert.equal(flashAt(0), 1);
  assert.ok(flashAt(FLASH_MS / 2) < 0.5 && flashAt(FLASH_MS / 2) > 0);
  assert.equal(flashAt(FLASH_MS), 0);
  assert.deepEqual([0, 1, 2, 5].map(rowDelay), [0, ROW_STAGGER_MS, 2 * ROW_STAGGER_MS, 5 * ROW_STAGGER_MS]);
  assert.equal(rowDelay(-3), 0);
});

test('Place: the choice found by its words; a dot an option, the chosen lit, none past twelve; the count', () => {
  const rows = ['Saw', 'Square', 'Sine'].map((displayText) => ({ displayText }));
  assert.equal(placeOf(rows, 'Square'), 1);
  assert.equal(placeOf(rows, 'Noise'), -1);
  assert.deepEqual(dotsFor(3, 1), [{ i: 0, lit: false }, { i: 1, lit: true }, { i: 2, lit: false }]);
  assert.deepEqual(dotsFor(1, 0), [], 'one option: nothing to place it among');
  assert.equal(dotsFor(MAX_DOTS, 0).length, MAX_DOTS);
  assert.deepEqual(dotsFor(MAX_DOTS + 1, 0), []);
  assert.equal(countText(8, 2), '3/8');
  assert.equal(countText(8, -1), '–/8');
});

test('the Demo: Step goes on in turn from where the choice is, round again; Jump to any other each time', () => {
  assert.equal(demoChoice(0, 5, 2), 2);
  assert.equal(demoChoice(DEMO_STEP_MS + 1, 5, 2), 3);
  assert.equal(demoChoice(DEMO_STEP_MS * 3 + 1, 5, 2), 0, 'round again');
  assert.equal(demoChoice(500, 1, 0), 0);
  assert.equal(demoChoice(500, 0, 0), -1);
  let last = demoChoice(0, 6, 4, 'jump');
  assert.equal(last, 4);
  const seen = new Set();
  for (let k = 1; k < 40; k += 1) {
    const at = demoChoice(k * DEMO_STEP_MS + 1, 6, 4, 'jump');
    assert.ok(at !== last && at >= 0 && at < 6, `${k}: ${last} -> ${at}`);
    seen.add(at);
    last = at;
  }
  assert.ok(seen.size >= 5, 'it goes everywhere');
  assert.equal(demoChoice(7 * DEMO_STEP_MS + 1, 6, 4, 'jump'), demoChoice(7 * DEMO_STEP_MS + 900, 6, 4, 'jump'), 'the same within a step');
});

test('the list open holds the Demo; two seconds after it closes, it carries on', () => {
  assert.equal(demoPlays(1000, -1), true);
  assert.equal(demoPlays(1000, -1, true), false);
  assert.equal(demoPlays(1000 + DEMO_RESUME_MS - 1, 1000), false);
  assert.equal(demoPlays(1000 + DEMO_RESUME_MS, 1000), true);
});
