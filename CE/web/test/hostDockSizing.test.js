import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';

import {
  clampDockHeight,
  dockHeightBounds,
  normaliseDockHeights,
  preferredDockHeight,
  restoreDockHeights,
  storeDockHeights,
} from '../src/CE_Application/utils/hostDockSizing.js';

test('the dock may take three quarters of the workspace, and stays usable in a short window', () => {
  assert.deepEqual(dockHeightBounds(1000), { minimum: 140, maximum: 750 });
  assert.deepEqual(dockHeightBounds(1800), { minimum: 140, maximum: 1350 }, 'a tall window gives the editor the room');
  assert.deepEqual(dockHeightBounds(160), { minimum: 140, maximum: 140 });
  assert.equal(clampDockHeight(600, 500), 375);
  assert.equal(clampDockHeight(20, 500), 140);
});

test('short tabs stay compact while content-heavy tabs fit up to the limit', () => {
  assert.equal(preferredDockHeight('zone', 40, 700), 170);
  assert.equal(preferredDockHeight('params', 80, 700), 240);
  assert.equal(preferredDockHeight('routing', 400, 700), 454);
  assert.equal(preferredDockHeight('macros', 900, 500), 375);
  assert.equal(preferredDockHeight('zone', 240, 700, 101), 341, 'the rows above the content count as they measure');
});

test('manual heights are remembered per tab and hostile values are ignored', () => {
  assert.deepEqual(normaliseDockHeights({ zone: 210.4, chain: '300', bad: 400, macros: null }), {
    zone: 210,
    chain: 300,
  });

  const values = new Map();
  const storage = {
    getItem: (key) => values.get(key) ?? null,
    setItem: (key, value) => values.set(key, value),
  };
  storeDockHeights({ zone: 205, params: 390 }, storage);
  assert.deepEqual(restoreDockHeights(storage), { zone: 205, params: 390 });
});

test('the host measures real dock content and exposes drag plus fit-to-content', () => {
  const source = fs.readFileSync(
    new URL('../src/CE_Application/sections/InstrumentHostView.svelte', import.meta.url),
    'utf8',
  );
  assert.match(source, /bind:clientHeight=\{buildContentHeight\}/);
  assert.match(source, /dock-body-content" bind:this=\{dockContentElement\}/);
  assert.match(source, /ondblclick=\{resetDockHeight\}/);
  assert.match(source, /dockHeights = \{ \.\.\.dockHeights, \[dockTab\]: dockHeight \}/);
});
