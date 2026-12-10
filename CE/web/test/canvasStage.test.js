// canvasStage.test.js — the panel stays where it is while the context bar grows and shrinks.
//
// The context bar over the canvas wraps to more rows with a control selected: 33 to 113 pixels in
// a 1366 window, by the control's type and the facet open. Each pixel came off the canvas, which
// centred the panel in what was left, so selecting a control moved the panel under the pointer
// that had clicked it: by half the growth with room round the panel, by all of it once the panel
// filled the canvas. editor/canvasStage.js gives the growth back out of the space above the panel,
// and EditorCanvas scrolls by what that cannot cover. showcases.mjs holds it with a real click in
// a 1366 window, at 100% and zoomed in past the canvas.

import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

import {
  CONTEXT_BAR_REST_HEIGHT, STAGE_FLOOR, STAGE_MARGIN,
  contextBarGrowth, stagePadding, stageShortfall, stageTop,
} from '../src/CE_Application/editor/canvasStage.js';

const src = (path) => readFileSync(new URL(`../src/${path}`, import.meta.url), 'utf8');
const rule = (source, selector) => new RegExp(`${selector.replace(/[.]/g, '\\.')}\\s*\\{([^}]*)\\}`).exec(source)?.[1] ?? '';

/** What the stage's CSS does: a column flexbox the viewport's height, padded above, a shrinkable
 *  spacer after, and the panel centred between them by auto margins in whatever room is left. */
function flexTop(viewportHeight, panelHeight, growth) {
  const { top, tail } = stagePadding(growth);
  const spacer = Math.max(0, Math.min(tail, viewportHeight - top - panelHeight));
  return top + Math.max(0, (viewportHeight - top - panelHeight - spacer) / 2);
}

test('the stage\'s CSS puts the panel where stageTop says, for the zoom arithmetic', () => {
  for (const h of [300, 420, 507, 640, 900]) {
    for (const H of [40, 200, 360, 427, 467, 500, 800, 2400]) {
      for (const g of [0, 2, 24, 28, 32, 40, 54, 80, 120]) {
        assert.ok(Math.abs(flexTop(h, H, g) - stageTop(h, H, g)) < 1e-9, `h ${h}, H ${H}, g ${g}: ${flexTop(h, H, g)} vs ${stageTop(h, H, g)}`);
      }
    }
  }
});

test('with a one-row bar it centres as it always has, 40 pixels at least above', () => {
  for (const [h, H] of [[600, 200], [600, 520], [600, 560], [600, 1200]]) {
    assert.equal(stageTop(h, H, 0), Math.max(40, (h - H) / 2));
    assert.equal(stageShortfall(h, H, 0), 0);
  }
  assert.deepEqual(stagePadding(0), { top: STAGE_MARGIN, tail: STAGE_MARGIN });
  assert.equal(contextBarGrowth(CONTEXT_BAR_REST_HEIGHT), 0);
  assert.equal(contextBarGrowth(61), 28);
  assert.equal(contextBarGrowth(20), 0, 'a bar shorter than its row (mounting) gives nothing');
  assert.equal(contextBarGrowth(undefined), 0);
});

test('as the bar grows the panel stays put on screen: the space above, then the scroll', () => {
  // A canvas 600 tall under a one-row bar. On screen the panel's top is the canvas top (which drops
  // by the growth) plus where the stage puts it, less the scroll EditorCanvas adds.
  const h0 = 600;
  const screen = (H, g) => g + stageTop(h0 - g, H, g) - stageShortfall(h0, H, g);
  for (const H of [100, 300, 480, 520, 560, 640, 1400]) {
    const rest = screen(H, 0);
    for (const g of [2, 24, 28, 54, 80]) assert.equal(screen(H, g), rest, `panel ${H} tall, bar grown ${g}`);
  }
  // With room round it, the space above covers it all and nothing scrolls.
  assert.equal(stageShortfall(h0, 300, 80), 0);
  assert.equal(stageTop(h0 - 80, 300, 80), (h0 - 300) / 2 - 80);
  // Filling the canvas, the space above gives 32 and the scroll the rest.
  assert.equal(stageTop(h0 - 80, 1400, 80), STAGE_FLOOR);
  assert.equal(stageShortfall(h0, 1400, 80), 80 - (STAGE_MARGIN - STAGE_FLOOR));
});

test('the canvas, the app and the zoom arithmetic are wired to it', () => {
  const canvas = src('CE_Application/editor/EditorCanvas.svelte');
  assert.match(canvas, /let \{ topInset = \$bindable\(0\), barGrowth = 0 \} = \$props\(\);/);
  assert.equal(canvas.match(/<div class="canvas-stage" style:--stage-top="\{stagePad\.top\}px" style:--stage-tail="\{stagePad\.tail\}px">/g)?.length, 2,
    'the canvas and the panel pane of a split');
  assert.equal(canvas.match(/data-bar-growth=\{barGrowth\}/g)?.length, 2);
  assert.doesNotMatch(canvas, /margin-top: \{stageMarginTop\}px/, 'no measured margin, a frame late');
  const stage = rule(canvas, '.canvas-stage');
  assert.match(stage, /height:\s*100%/);
  assert.match(stage, /flex-direction:\s*column/);
  assert.match(stage, /padding-top:\s*var\(--stage-top, 40px\)/);
  assert.match(rule(canvas, '.canvas-stage::after'), /flex:\s*0 1 var\(--stage-tail, 40px\);\s*min-height:\s*0/);
  assert.match(rule(canvas, '.zoom-container'), /margin-block:\s*auto/);
  assert.match(canvas, /stageShortfall\(reference, scaledPanelHeight, growth\) - stageShortfall\(reference, scaledPanelHeight, previous\)/);

  const app = src('App.svelte');
  assert.match(app, /<EditorCanvas bind:topInset=\{canvasTopInset\} barGrowth=\{contextBarGrowthNow\} \/>/);
  assert.match(app, /const iconPanelTop = \$derived\(menuBarHeight \+ \(contextBarElement \? CONTEXT_BAR_REST_HEIGHT : 0\) \+ canvasTopInset\);/,
    'the rail keeps to the one-row bar');
  assert.match(rule(app, '.context-bar-area'), /border-bottom:\s*1px/);

  // The one-row height the growth is counted from is the bar's own: 4 + 24 + 4 and the border.
  const bar = src('CE_Application/layout/ContextBar.svelte');
  assert.match(rule(bar, '.context-bar'), /padding:\s*4px 10px/);
  assert.match(rule(bar, '.ctx-row'), /min-height:\s*24px/);
  assert.equal(CONTEXT_BAR_REST_HEIGHT, 4 + 24 + 4 + 1);

  const zoom = src('CE_Application/utils/canvasInteractions.js');
  assert.match(zoom, /const top = stageTop\(viewportEl\.clientHeight, panel\.height \* scale, viewportEl\.dataset\?\.barGrowth\);/);
});
