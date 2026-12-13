// The Text input's motion as numbers (utils/textInputMotion.js; docs/design/component-presets.md, The Text
// input): the flashes, the count, the Demo's words and typing, the takeover.
import test from 'node:test';
import assert from 'node:assert/strict';

import {
  TEXT_INPUT_DEMOS, textInputMotionOf, textInputMoves, flashAt, letterCount, demoWordList, demoAt, demoPlays,
  KEY_FLASH_MS, COMMIT_FLASH_MS, DEMO_RESUME_MS, DEMO_WORDS,
} from '../src/CE_Application/utils/textInputMotion.js';
import { typeAt, wordsAt, WORDS_MS } from '../src/CE_Application/utils/labelMotion.js';
import { SECTION_DEFAULTS } from '../src/CE_Application/models/sectionDefaults.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';

test('every setting is off by default, and a text input with none of it on draws as it always has', () => {
  assert.deepEqual(TEXT_INPUT_DEMOS, ['off', 'type', 'words']);
  assert.equal(textInputMoves(textInputMotionOf(SECTION_DEFAULTS.TextInput)), false);
  assert.equal(textInputMotionOf({ demo: 'paste' }).demo, 'off');
  assert.equal(textInputMotionOf({ focusRing: 'on' }).focusRing, false);
  assert.ok(createControl('TextInput')._children.TextInput, 'a new Text input has the section');
  assert.equal(createControl('Label')._children.TextInput, undefined);
});

test('a key\'s flash is short, a commit\'s longer, each fading out; the count counts letters', () => {
  assert.equal(flashAt(0, KEY_FLASH_MS), 1);
  assert.equal(flashAt(KEY_FLASH_MS, KEY_FLASH_MS), 0);
  assert.ok(COMMIT_FLASH_MS > KEY_FLASH_MS);
  assert.ok(flashAt(KEY_FLASH_MS, COMMIT_FLASH_MS) > 0);
  assert.equal(letterCount('Bass 02'), 7);
  assert.equal(letterCount('Café'), 4, 'an accent with its letter');
  assert.equal(letterCount(''), 0);
});

test('the Demo: its own words or ours; Type types as the Label does, Words sets each in turn', () => {
  assert.deepEqual(demoWordList('A, B ,'), ['A', 'B']);
  assert.deepEqual(demoWordList(''), [...DEMO_WORDS]);
  const words = ['Hi', 'Ok'];
  for (const t of [0, 100, 900, 2500, 4000]) {
    assert.deepEqual(demoAt(t, words, 'type'), typeAt(t, words), `${t}`);
    assert.equal(demoAt(t, words, 'words').text, wordsAt(t, words).text, `${t}`);
  }
  assert.equal(demoAt(WORDS_MS + 1, words, 'words').text, 'Ok');
  assert.deepEqual(demoAt(10, [], 'type'), { text: '', typing: false, index: -1 });
});

test('a hand in the field holds the Demo; two seconds after it leaves, it types again', () => {
  assert.equal(demoPlays(1000, -1), true);
  assert.equal(demoPlays(1000, -1, true), false);
  assert.equal(demoPlays(1000 + DEMO_RESUME_MS - 1, 1000), false);
  assert.equal(demoPlays(1000 + DEMO_RESUME_MS, 1000), true);
});
