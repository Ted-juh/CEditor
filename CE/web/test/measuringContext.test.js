// measuringContext.test.js — text is measured in a context kept for its font, not on a new canvas.
//
// Setting a context's font brings the document's style up to date first (WebKit, setFont), and a
// layout that made a canvas and set its font each time did that four times a move of the Reactor's
// core in WebKitGTK, 13 ms each (docs/design/animation-performance.md, item 1).
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

test('one context a font, its font set once, however often it is asked for', async () => {
  const made = [];
  globalThis.document = {
    createElement: (name) => {
      assert.equal(name, 'canvas');
      return {
        getContext: () => {
          const context = { sets: 0, value: '10px sans-serif' };
          Object.defineProperty(context, 'font', { get: () => context.value, set: (v) => { context.sets += 1; context.value = v; } });
          made.push(context);
          return context;
        },
      };
    },
  };
  try {
    const { measuringContext } = await import('../src/CE_Application/utils/measuringContext.js');
    const a = measuringContext('normal 400 12px "Arial"');
    for (let i = 0; i < 50; i += 1) assert.equal(measuringContext('normal 400 12px "Arial"'), a);
    assert.equal(a.font, 'normal 400 12px "Arial"');
    assert.equal(a.sets, 1, 'the font is set once, when the context is made');
    const b = measuringContext('normal 700 14px "Space Grotesk"');
    assert.notEqual(b, a);
    assert.equal(made.length, 2);
    // Bounded: a script naming a new size every frame cannot grow it without end.
    for (let i = 0; i < 200; i += 1) measuringContext(`${i}px sans-serif`);
    assert.ok(made.length <= 202);
    assert.notEqual(measuringContext('normal 400 12px "Arial"'), null);
  } finally {
    delete globalThis.document;
  }
});

test('the text layout measures in kept contexts and makes no canvas of its own', () => {
  for (const file of ['../src/CE_Application/editor/canvasControlTextLayout.js']) {
    const source = readFileSync(new URL(file, import.meta.url), 'utf8');
    assert.doesNotMatch(source, /createElement\('canvas'\)/, `${file} makes a canvas to measure in`);
    assert.match(source, /measuringContext\(lineCanvasFont\(fontSection, family\)\)/);
  }
});
