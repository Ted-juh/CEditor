// The Listbox's motion as numbers (utils/listboxMotion.js; docs/design/component-presets.md, The Listbox):
// the flash, the cascade, the Demo's highlight, picks and scroll, the takeover.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  LISTBOX_DEMOS, listboxMotionOf, listboxMoves, flashAt, cascadeDelay, demoAt, scrollToShow, demoPlays,
  FLASH_MS, CASCADE_STAGGER_MS, CASCADE_ROWS, BROWSE_STEP_MS, PICK_EVERY, JUMP_STEP_MS, DEMO_RESUME_MS,
} from '../src/CE_Application/utils/listboxMotion.js';
import { SECTION_DEFAULTS } from '../src/CE_Application/models/sectionDefaults.js';

test('every new setting is off by default, and a listbox with none of it on draws as it always has', () => {
  assert.deepEqual(LISTBOX_DEMOS, ['off', 'browse', 'jump']);
  assert.equal(listboxMoves(listboxMotionOf(SECTION_DEFAULTS.Listbox)), false);
  assert.equal(listboxMotionOf({ demo: 'scroll' }).demo, 'off');
  assert.equal(listboxMotionOf({ cascade: 1 }).cascade, false);
  for (const key of ['hoverAnim', 'selectionAnim', 'scrollMode', 'fadeEdges']) assert.ok(key in SECTION_DEFAULTS.Listbox, `${key}: its own, older`);
});

test('a flash fades out; the rows arrive one after another, the long tail with the twelfth', () => {
  assert.equal(flashAt(0), 1);
  assert.equal(flashAt(FLASH_MS), 0);
  assert.equal(flashAt(-5), 0);
  assert.deepEqual([0, 1, 2].map(cascadeDelay), [0, CASCADE_STAGGER_MS, 2 * CASCADE_STAGGER_MS]);
  assert.equal(cascadeDelay(40), CASCADE_ROWS * CASCADE_STAGGER_MS);
});

test('Browse: the highlight a row further each step, round again, picking where it is every few steps', () => {
  const places = [1, 2, 4, 5, 7];   // a header at 0, a disabled row at 3 and 6
  assert.deepEqual(demoAt(0, places, 0), { hover: 1, pick: 1 });
  assert.deepEqual(demoAt(BROWSE_STEP_MS + 1, places, 0), { hover: 2, pick: 1 });
  assert.deepEqual(demoAt(PICK_EVERY * BROWSE_STEP_MS + 1, places, 0), { hover: places[PICK_EVERY], pick: places[PICK_EVERY] });
  assert.equal(demoAt(5 * BROWSE_STEP_MS + 1, places, 0).hover, 1, 'round again');
  assert.equal(demoAt(0, places, 2).hover, 4, 'from where the pick is');
  for (let t = 0; t < 20000; t += 97) {
    const at = demoAt(t, places, 1);
    assert.ok(places.includes(at.hover) && places.includes(at.pick), `${t}`);
  }
  assert.deepEqual(demoAt(100, [], 0), { hover: -1, pick: -1 });
});

test('Jump: any other row each time, the highlight with it', () => {
  const places = [0, 1, 2, 3, 4, 5];
  let last = demoAt(0, places, 2, 'jump').pick;
  assert.equal(last, 2);
  const seen = new Set();
  for (let k = 1; k < 30; k += 1) {
    const at = demoAt(k * JUMP_STEP_MS + 1, places, 2, 'jump');
    assert.ok(at.pick !== last && at.hover === at.pick, `${k}`);
    seen.add(at.pick);
    last = at.pick;
  }
  assert.ok(seen.size >= 5);
});

test('the scroll puts the highlighted row in the middle of the view, inside what the list can scroll', () => {
  // rows 20 high with 2 between, a view 100 high, 120 of scroll
  assert.equal(scrollToShow(0, 22, 0, 20, 100, 120), 0, 'the top cannot go higher');
  assert.equal(scrollToShow(5, 22, 0, 20, 100, 120), 5 * 22 - 40);
  assert.equal(scrollToShow(40, 22, 0, 20, 100, 120), 120, 'nor the bottom lower');
  assert.equal(scrollToShow(-1, 22, 0, 20, 100, 120), 0);
});

test('a pointer over the list holds the Demo; two seconds after it leaves, it carries on', () => {
  assert.equal(demoPlays(1000, -1), true);
  assert.equal(demoPlays(1000, -1, true), false);
  assert.equal(demoPlays(1000 + DEMO_RESUME_MS - 1, 1000), false);
  assert.equal(demoPlays(1000 + DEMO_RESUME_MS, 1000), true);
});
