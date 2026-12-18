// Names read off a picture, mended against the words the profiles use (utils/nameRepair.js). What is
// held: a look-alike glyph is put right only where exactly one spelling is a known word, a word that
// is a word or a number is never touched, every mend says what was read, and a page read from its
// text layer is left exactly as it says. The vocabulary file is current.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { buildVocabulary, mendName, mendWord, nameWords, repairNames } from '../src/CE_Application/utils/nameRepair.js';
import { OUT, vocabularyText } from '../scripts/generate-name-vocabulary.mjs';

const known = new Set(['osc1', 'osc', 'control1', 'control', 'filter', 'cutoff', 'sustain', 'al', 'a1', 'lfo', 'lfo1', 'rate', 'bass', 'b8ss']);

test('a look-alike glyph is put right where one spelling is a word', () => {
  assert.equal(mendWord('Oscl', known), 'Osc1');
  assert.equal(mendWord('Controll', known), 'Control1');
  assert.equal(mendWord('Fiiter', known), 'Filter');
  assert.equal(mendWord('Sustaln', known), 'Sustain');
  assert.equal(mendWord('0SC', known), 'OSC', 'a digit read for a letter takes the word\'s capitals');
  assert.equal(mendWord('0sc', known), 'Osc', '...and a capital at the start');
  assert.equal(mendWord('LF01', known), 'LFO1');
});

test('nothing is guessed', () => {
  assert.equal(mendWord('Al', known), null, 'a word that is a word is not doubted');
  assert.equal(mendWord('Cutoff', known), null);
  assert.equal(mendWord('13', known), null, 'a number is read, not spelt');
  assert.equal(mendWord('Wobble', known), null, 'no known spelling');
  assert.equal(mendWord('C0ntr0ll', known), null, 'three swaps and more are out of reach');
  assert.equal(mendWord('0sc1', new Set(['osc1', 'osci'])), null, 'two known spellings is a coin toss');
  assert.equal(mendWord('Cutof', known), null, 'a dropped letter is not a swapped glyph');
  assert.equal(mendWord('B@ss', known), null);
});

test('a name keeps everything between its words', () => {
  assert.deepEqual(mendName('Oscl > Filter (Cut0ff)', known), { text: 'Osc1 > Filter (Cutoff)', mended: [['Oscl', 'Osc1'], ['Cut0ff', 'Cutoff']] });
  assert.deepEqual(nameWords("Osc 1 Tune, Drawbar 5 1/3'"), ['osc', 'tune', 'drawbar']);
});

test('rows read off a picture are mended and say so; rows from a text layer are not', () => {
  const rows = [
    { name: 'Oscl Rate', group: 'Fiiter', notes: [], scanned: true, accepted: true },
    { name: 'Oscl Rate', group: '', notes: [], accepted: true },
    { name: 'Wobble', group: '', notes: [], scanned: true, accepted: false },
  ];
  repairNames(rows, [...known]);
  assert.equal(rows[0].name, 'Osc1 Rate');
  assert.equal(rows[0].group, 'Filter');
  assert.equal(rows[0].notes.length, 2);
  assert.match(rows[0].notes[0], /^Read \u201cOscl\u201d as \u201cOsc1\u201d/);
  assert.equal(rows[0].accepted, true, 'a mend changes no tick');
  assert.equal(rows[1].name, 'Oscl Rate', 'a text layer says what the page says');
  assert.deepEqual(rows[1].notes, []);
  assert.deepEqual(rows[2].notes, []);
  assert.equal(rows[2].accepted, false);
});

test('a word goes in the vocabulary when two sources use it', () => {
  assert.deepEqual(buildVocabulary([['Osc 1 Tune', 'Osc Shape'], ['OSC SHAPE'], ['Shape', 'Tune']]), ['osc', 'shape', 'tune']);
  assert.deepEqual(buildVocabulary([['Osc Osc']]), [], 'one source saying it twice is one source');
});

test('the committed vocabulary is the one the profiles give', () => {
  assert.equal(readFileSync(OUT, 'utf8'), vocabularyText(),
    'generated/parameterVocabulary.json is stale: npm run gen:name-vocabulary');
  const words = JSON.parse(readFileSync(OUT, 'utf8'));
  for (const word of ['filter', 'cutoff', 'osc1', 'resonance', 'attack']) assert.ok(words.includes(word), word);
});
