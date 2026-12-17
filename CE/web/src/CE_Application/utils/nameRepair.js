// nameRepair.js — a name read off a picture, mended where one reading of it is a word and the
// reading taken is not.
//
// Recognition gets a name right or gets it nearly right in one predictable way: a glyph swapped for
// its look-alike. "Oscl" for "Osc1", "Controll" for "Control1", "0SC" for "OSC". The review screen
// is the check for that, and it still is; this takes the ones a vocabulary can settle off the list.
//
// THE VOCABULARY is the words the device profiles in this repository use in their parameter names
// (generated/parameterVocabulary.json, written by scripts/generate-name-vocabulary.mjs). Only words
// that two profiles or more use: a word only one device has is as likely to be its own oddity as a
// word of the trade, and the list is there to say what names look like, not what one synth is called.
//
// THE RULE is narrow on purpose, because a wrong mend reads as a right name:
//
//   - Only a word the vocabulary does NOT have is touched. "Al" is in it (two profiles say so), so a
//     "Drawbar Al" stays as read, though "A1" was meant: a word that is a word is not ours to doubt.
//   - Only by swapping look-alike glyphs, every way at once and at most two of them, never by
//     adding, dropping or reordering letters. A misread is a different glyph in the same place.
//   - Only when exactly ONE spelling that way is in the vocabulary. Two is a coin toss, and a coin
//     toss is left for the person with the page.
//   - Letters keep their case; only the swapped glyphs change.
//   - A word with no letter in it is a number, and is never touched: "1 3/5" is what the page says.
//
// Every mend says so on its row, with what was read, and the row stays as ticked as it was: it is a
// reading of the page, and the page is beside it.

/** Glyphs recognition takes for one another, each way round. */
const LOOK_ALIKES = {
  l: ['1', 'I'], I: ['1', 'l'], 1: ['l', 'I'], i: ['1', 'l'],
  O: ['0'], o: ['0'], 0: ['O', 'o'],
  S: ['5'], s: ['5'], 5: ['S', 's'],
  B: ['8'], 8: ['B'],
  Z: ['2'], z: ['2'], 2: ['Z', 'z'],
  G: ['6'], 6: ['G'],
  q: ['9'], g: ['9'], 9: ['g', 'q'],
};

/** At most this many glyphs swapped in one word: three would make most short words reachable. */
const MOST_SWAPS = 2;

/** Splits a name into words and what lies between them, so it can be put back exactly. */
const WORD = /[A-Za-z0-9]+(?:'[A-Za-z]+)?/g;

/** The words of a name, as the vocabulary keeps them: lower case, letters and digits. */
export function nameWords(text) {
  return (String(text ?? '').match(WORD) ?? [])
    .map((word) => word.toLowerCase())
    .filter((word) => word.length >= 2 && /[a-z]/.test(word));
}

/**
 * The words used by at least `minSources` of the given sources, each source a list of names.
 * Sorted, so a vocabulary written to a file is the same file each time.
 */
export function buildVocabulary(sources, { minSources = 2 } = {}) {
  const count = new Map();
  for (const names of sources ?? []) {
    const own = new Set((names ?? []).flatMap(nameWords));
    for (const word of own) count.set(word, (count.get(word) ?? 0) + 1);
  }
  return [...count].filter(([, n]) => n >= minSources).map(([word]) => word).sort();
}

/** Every spelling of `word` reachable by swapping up to MOST_SWAPS look-alike glyphs. */
function spellings(word) {
  let found = new Set();
  const walk = (at, text, swaps) => {
    if (at === text.length) { if (swaps) found.add(text); return; }
    walk(at + 1, text, swaps);
    if (swaps === MOST_SWAPS) return;
    for (const other of LOOK_ALIKES[text[at]] ?? []) {
      walk(at + 1, text.slice(0, at) + other + text.slice(at + 1), swaps + 1);
    }
  };
  walk(0, word, 0);
  return found;
}

/**
 * The one spelling of `word` the vocabulary knows, or null: when the word is known as read, when
 * none is, and when more than one is.
 */
export function mendWord(word, known) {
  const lower = String(word).toLowerCase();
  // A word of digits alone is a number ("2 2/3", "Osc 1"), and a number is not spelt: it is read.
  if (lower.length < 2 || known.has(lower) || !/[a-z]/.test(lower)) return null;
  const hits = new Set();
  for (const spelling of spellings(word)) {
    if (known.has(spelling.toLowerCase())) hits.add(spelling.toLowerCase());
  }
  if (hits.size !== 1) return null;
  // Put the vocabulary's spelling back in the case it was read in: the swaps only. A digit read for
  // a letter has no case of its own, so it takes the word's: capital in a word of capitals or at
  // its start ("0SC" and "0sc" are "OSC" and "Osc"), small inside a word of small letters.
  const [target] = hits;
  const capitals = !/[a-z]/.test(word);
  let out = '';
  for (let i = 0; i < word.length; i += 1) {
    if (word[i].toLowerCase() === target[i]) out += word[i];
    else if (/\d/.test(word[i]) && /[a-z]/.test(target[i])) out += capitals || i === 0 ? target[i].toUpperCase() : target[i];
    else out += target[i];
  }
  return out;
}

/** A name with each word `mendWord` can settle mended: `{ text, mended: [[read, now], ...] }`. */
export function mendName(text, known) {
  const mended = [];
  const out = String(text ?? '').replace(WORD, (word) => {
    const now = mendWord(word, known);
    if (!now) return word;
    mended.push([word, now]);
    return now;
  });
  return { text: out, mended };
}

/**
 * Mend the names and groups of the rows read off a picture (`row.scanned`), in place, noting each.
 * Rows read from a text layer are left alone: what a PDF's text says is what the page says.
 * `vocabulary`: an array or Set of lower-case words. Returns the rows.
 */
export function repairNames(rows, vocabulary) {
  const known = vocabulary instanceof Set ? vocabulary : new Set(vocabulary ?? []);
  if (!known.size) return rows;
  for (const row of rows ?? []) {
    if (!row.scanned) continue;
    for (const field of ['name', 'group']) {
      if (!row[field]) continue;
      const { text, mended } = mendName(row[field], known);
      if (!mended.length) continue;
      row[field] = text;
      row.notes.push(`Read ${mended.map(([read, now]) => `\u201c${read}\u201d as \u201c${now}\u201d`).join(' and ')}: `
        + 'the only spelling with look-alike letters swapped that other profiles use. Check it against the page.');
    }
  }
  return rows;
}
