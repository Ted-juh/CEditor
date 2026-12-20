import test from 'node:test';
import assert from 'node:assert/strict';

import { withPixelCustomFontSource } from '../src/CE_Application/utils/pixelFont.js';

test('custom font import materialises defaults when the optional font is null', () => {
  assert.deepEqual(withPixelCustomFontSource(null, 'data:image/png;base64,font'), {
    glyphW: 6,
    glyphH: 8,
    cols: 16,
    first: 32,
    src: 'data:image/png;base64,font',
  });
});

test('custom font import preserves metrics changed while the file was loading', () => {
  assert.deepEqual(withPixelCustomFontSource({ glyphW: 9, glyphH: 12, cols: 8, first: 48, src: 'old' }, 'new'), {
    glyphW: 9,
    glyphH: 12,
    cols: 8,
    first: 48,
    src: 'new',
  });
});

import {
  isProportionalFont, customGlyphSpan, pixelTextOffsets, pixelTextWidth, pixelCharsThatFit,
  pixelCharIndexAt, wrapPixelText, measureGlyphSpans,
} from '../src/CE_Application/utils/pixelFont.js';

const custom = { font: 'custom', h: 12 };
const proportional = { src: 'sheet', glyphW: 8, glyphH: 12, cols: 16, first: 32, widths: [3, 1, 6], lefts: [0, 3, 1] };

test('a new sheet drops the widths measured from the old one', () => {
  const font = withPixelCustomFontSource({ ...proportional }, 'new');
  assert.equal(font.widths, undefined);
  assert.equal(font.lefts, undefined);
  assert.equal(font.src, 'new');
  assert.equal(font.glyphW, 8);
});

test('a font without widths is fixed-pitch: every character advances its cell and a dot', () => {
  const fixed = { src: 'sheet', glyphW: 8, glyphH: 12, first: 32 };
  assert.equal(isProportionalFont(fixed), false);
  assert.deepEqual(pixelTextOffsets(' !"', custom, fixed), [0, 9, 18, 27]);
  assert.equal(pixelTextWidth(' !"', custom, fixed), 26);
  // The built-in face is untouched: 6 dots a character, 5 of them drawn.
  assert.deepEqual(pixelTextOffsets('ab', { h: 8 }), [0, 6, 12]);
  assert.equal(pixelTextWidth('ab', { h: 8 }), 11);
});

test('a font with widths spaces each character by its own ink', () => {
  assert.equal(isProportionalFont(proportional), true);
  assert.deepEqual(customGlyphSpan(proportional, '!'), { left: 3, width: 1 });
  assert.deepEqual(pixelTextOffsets(' !"', custom, proportional), [0, 4, 6, 13]);
  assert.equal(pixelTextWidth(' !"', custom, proportional), 12);
  // At twice the size, the widths and the gap double.
  assert.deepEqual(pixelTextOffsets(' !', { font: 'custom', h: 24 }, proportional), [0, 8, 12]);
  // An element in the built-in face ignores the custom font's widths.
  assert.deepEqual(pixelTextOffsets(' !', { h: 8 }, proportional), [0, 6, 12]);
});

test('a character past the widths takes the whole cell, and a lowercase one its capital', () => {
  const caps = { src: 'sheet', glyphW: 8, first: 65, widths: [5] };
  assert.deepEqual(customGlyphSpan(caps, 'a'), { left: 0, width: 5 });
  assert.deepEqual(customGlyphSpan(caps, 'Z'), { left: 0, width: 8 });
});

test('fitting, the caret and wrapping all measure by the same widths', () => {
  assert.equal(pixelCharsThatFit(' !"', 5, custom, proportional), 2);
  assert.equal(pixelCharsThatFit(' !"', 2, custom, proportional), 0);
  assert.equal(pixelCharIndexAt(' !"', 5, custom, proportional), 1);
  assert.equal(pixelCharIndexAt(' !"', 11, custom, proportional), 3);
  // Fixed-pitch wrapping is the old character count: floor((boxW + 1) / 6) = 3 for 17 dots.
  assert.deepEqual(wrapPixelText('ab cd efgh', 17, { h: 8 }), ['ab', 'cd', 'efg', 'h']);
  assert.deepEqual(wrapPixelText('ab cd', 0, { h: 8 }), ['ab cd']);
});

test('measuring a sheet finds each glyph\'s ink, and gives an empty one half the median glyph', () => {
  // Three 6 x 6 cells: the first empty, the second lit in columns 1 and 2, the third in 0 to 5.
  const lit = (x, y) => y === 1 && (x === 7 || x === 8 || x >= 12);
  assert.deepEqual(measureGlyphSpans(lit, { glyphW: 6, glyphH: 6, cols: 3, count: 3 }), { widths: [3, 2, 6], lefts: [0, 1, 0] });
  // A sheet with no ink at all gives its spaces half a cell.
  assert.deepEqual(measureGlyphSpans(() => false, { glyphW: 6, glyphH: 6, cols: 1, count: 1 }), { widths: [3], lefts: [0] });
});
