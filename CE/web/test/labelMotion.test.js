// The Label's motion as numbers (utils/labelMotion.js; docs/design/component-presets.md, The Label): the
// ink drawn on, the marquee's rests and travel, the Demo's words and typing, and the takeover by words
// written to it.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  LABEL_DEMOS, labelMotionOf, labelMoves, inkAt, caretOn, marqueeAt, demoWordList, wordsAt, typeAt, typeSpan, demoPlays,
  INK_MS, CARET_MS, MARQUEE_SPEED, MARQUEE_REST_MS, WORDS_MS, TYPE_LETTER_MS, TYPE_HOLD_MS, DEMO_RESUME_MS, DEMO_WORDS,
} from '../src/CE_Application/utils/labelMotion.js';
import { SECTION_DEFAULTS } from '../src/CE_Application/models/sectionDefaults.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';

test('every setting is off by default, and a label with none of it on draws as it always has', () => {
  assert.deepEqual(LABEL_DEMOS, ['off', 'words', 'type']);
  const motion = labelMotionOf(SECTION_DEFAULTS.Label);
  assert.equal(labelMoves(motion), false);
  assert.equal(labelMotionOf({ demo: 'dance' }).demo, 'off');
  assert.equal(labelMotionOf({ marker: 'yes' }).marker, false);
  assert.ok(createControl('Label')._children.Label, 'a new Label has the section');
  assert.equal(createControl('Knob')._children.Label, undefined, 'and nothing else');
});

test('Ink: drawn on from nothing to whole, easing out, whole after; the caret lit half of each blink', () => {
  assert.equal(inkAt(-1), 0);
  assert.equal(inkAt(0), 0);
  assert.ok(inkAt(INK_MS / 4) > 0.25, 'quick at first');
  assert.ok(inkAt(INK_MS / 2) < 1);
  assert.equal(inkAt(INK_MS), 1);
  assert.equal(inkAt(INK_MS * 5), 1);
  assert.equal(caretOn(0), true);
  assert.equal(caretOn(CARET_MS * 0.6), false);
  assert.equal(caretOn(CARET_MS * 1.1), true);
});

test('Marquee: rests at the start, travels at its speed to the end, rests, comes back; nothing to scroll, still', () => {
  const over = 84;
  const travel = (over / MARQUEE_SPEED) * 1000;
  assert.equal(marqueeAt(0, over), 0);
  assert.equal(marqueeAt(MARQUEE_REST_MS - 1, over), 0);
  const mid = marqueeAt(MARQUEE_REST_MS + travel / 2, over);
  assert.ok(Math.abs(mid + over / 2) < 0.01, `${mid}`);
  assert.equal(marqueeAt(MARQUEE_REST_MS + travel + 10, over), -over);
  assert.equal(marqueeAt(2 * MARQUEE_REST_MS + travel - 1, over), -over);
  assert.ok(marqueeAt(2 * MARQUEE_REST_MS + travel * 1.5, over) > -over && marqueeAt(2 * MARQUEE_REST_MS + travel * 1.5, over) < 0, 'on its way back');
  assert.equal(marqueeAt(2 * (MARQUEE_REST_MS + travel) + 5, over), 0, 'round again');
  for (let t = 0; t < 10000; t += 37) {
    const x = marqueeAt(t, over);
    assert.ok(x <= 0 && x >= -over, `${t}: ${x}`);
  }
  assert.equal(marqueeAt(5000, 0), 0);
  assert.equal(marqueeAt(5000, -20), 0);
});

test('the Demo\'s words: the label\'s own first, then its list or ours, never its own twice', () => {
  assert.deepEqual(demoWordList('Cutoff', 'Drive, Tone ,, Mix'), ['Cutoff', 'Drive', 'Tone', 'Mix']);
  assert.deepEqual(demoWordList('Drive', ''), ['Drive', ...DEMO_WORDS.filter((w) => w !== 'Drive')]);
  assert.deepEqual(demoWordList('', 'A, B'), ['A', 'B']);
  assert.deepEqual(demoWordList('A', 'A, B'), ['A', 'B']);
  const list = ['One', 'Two', 'Three'];
  assert.deepEqual(wordsAt(0, list), { text: 'One', index: 0 });
  assert.deepEqual(wordsAt(WORDS_MS + 1, list), { text: 'Two', index: 1 });
  assert.deepEqual(wordsAt(WORDS_MS * 3 + 1, list), { text: 'One', index: 0 }, 'round again');
  assert.deepEqual(wordsAt(100, []), { text: '', index: -1 });
});

test('Type: a letter at a time, held, taken back a letter at a time, a gap, the next words', () => {
  const list = ['Hi', 'Ok'];
  assert.deepEqual(typeAt(0, list), { text: 'H', typing: true, index: 0 });
  assert.deepEqual(typeAt(TYPE_LETTER_MS + 1, list), { text: 'Hi', typing: true, index: 0 });
  assert.deepEqual(typeAt(2 * TYPE_LETTER_MS + 10, list), { text: 'Hi', typing: false, index: 0 }, 'held');
  const back = 2 * TYPE_LETTER_MS + TYPE_HOLD_MS;
  assert.equal(typeAt(back + 1, list).text, 'H', 'taken back');
  assert.equal(typeAt(typeSpan('Hi') - 1, list).text, '', 'a gap');
  assert.equal(typeAt(typeSpan('Hi') + 1, list).text, 'O', 'the next words');
  assert.equal(typeAt(typeSpan('Hi') + typeSpan('Ok') + 1, list).index, 0, 'round again');
  assert.equal(typeAt(10, ['é!']).text, 'é', 'an accent stays with its letter');
  for (let t = 0; t < 8000; t += 23) assert.ok(list.some((w) => w.startsWith(typeAt(t, list).text)), `${t}`);
});

test('words written to the label take the Demo over; two seconds after, it carries on', () => {
  assert.equal(demoPlays(1000, -1), true);
  assert.equal(demoPlays(1000, -1, true), false);
  assert.equal(demoPlays(1000 + DEMO_RESUME_MS - 1, 1000), false);
  assert.equal(demoPlays(1000 + DEMO_RESUME_MS, 1000), true);
});
