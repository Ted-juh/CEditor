// scriptTrustBanner.test.js — "Scripts are paused" and Edit on Panel are cards over the panel canvas,
// and rows of the window everywhere else.
//
// Typed code pauses a panel's scripts until someone trusts it. The banner that says so was first
// fixed to the bottom of the window, over whatever was there: the Behavior Designer's footer, with
// its Save file button and Live switch, so code could not be saved until it was trusted. It became a
// row of App.svelte's grid, above the status bar, which covered nothing but made the canvas shorter
// while scripts were paused: enabling them took the row away, the canvas grew and centred the panel
// again, and the panel moved 26 pixels under the pointer that had pressed Enable. Edit on Panel's
// banner (layout/SetEditBanner.svelte) shared the row, and moved the panel the same way when a set's
// control was placed to style and again when Apply or Cancel ended it.
//
// On the panel canvas both are cards now, stacked in its bottom-left corner
// (components/CanvasNotices.svelte), each folding to a chip (components/NoticeCard.svelte), and the
// row stays empty while they show. The designer is a tab of its own, and the canvas holding the
// cards is not on screen while it is, so they cover nothing of it; there, and in every other tab,
// the row is what shows. showcases.mjs holds the cards in the browser: inside the canvas, the row
// empty, one under the other, folded to chips and back, and the panel where it was once the scripts
// are enabled. authoringScripts.mjs holds the designer's Save file reachable with the row showing.

import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';
import { render } from 'svelte/server';

import { scriptExecutionStatus } from '../src/CE_Application/scripting/scriptTrust.js';
import { panels } from '../src/CE_Application/stores/panels.js';
import { createPanel } from '../src/CE_Application/stores/panelModel.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { setEditSession } from '../src/CE_Application/stores/setFromControl.js';
import ScriptTrustBanner from '../src/CE_Application/components/ScriptTrustBanner.svelte';
import SetEditBanner from '../src/CE_Application/layout/SetEditBanner.svelte';

const here = dirname(fileURLToPath(import.meta.url));
const read = (...parts) => readFileSync(join(here, '..', 'src', ...parts), 'utf8');
const banner = read('CE_Application', 'components', 'ScriptTrustBanner.svelte');
const setEdit = read('CE_Application', 'layout', 'SetEditBanner.svelte');
const notices = read('CE_Application', 'components', 'CanvasNotices.svelte');
const rule = (source, selector) => new RegExp(`${selector.replace(/[.]/g, '\\.')}\\s*\\{([^}]*)\\}`).exec(source)?.[1] ?? '';

function rendered(props) {
  scriptExecutionStatus.set({ blocked: true, name: 'Domino Run', hasNative: false, nativeRequired: false });
  try { return render(ScriptTrustBanner, { props }).body; }
  finally { scriptExecutionStatus.set({ blocked: false, name: '' }); }
}

test('the row is laid out, not floated', () => {
  const row = rule(banner, '.script-trust');
  assert.ok(row, 'the banner has its rule');
  assert.doesNotMatch(row, /position\s*:\s*fixed/);
  assert.doesNotMatch(row, /position\s*:\s*absolute/);
  assert.doesNotMatch(row, /z-index/);
  const html = rendered({});
  assert.match(html, /<aside class="script-trust[^"]*" role="status">/);
  assert.doesNotMatch(html, /class="script-trust[^"]*\bcard\b/);
  assert.match(html, /Enable scripts for this session/);
  assert.doesNotMatch(html, /Hide this notice/, 'the row has nothing to fold');
});

test('the window gives the row a place of its own above the status bar', () => {
  const app = read('App.svelte');
  assert.match(app, /grid-template-rows:\s*28px 1fr auto 24px;/);
  assert.match(app, /"trust\s+trust\s+trust\s+trust"\s*\n\s*"status\s+status\s+status\s+status"/);
  // The row also holds the Edit on Panel banner (layout/SetEditBanner.svelte): another notice
  // about the open panel, laid out the same way and empty unless a family is being styled.
  assert.match(app, /<div class="trust-area">\s*<ScriptTrustBanner \/>\s*<SetEditBanner \/>\s*<\/div>/);
  assert.equal(app.match(/<ScriptTrustBanner\b/g).length, 1, 'mounted once in the window, as the row');
});

test('on the panel canvas it is a card over the canvas, and the row stays empty', () => {
  const stack = rule(notices, '.canvas-notices');
  assert.match(stack, /position\s*:\s*absolute/, 'placed in the canvas, which is its containing block');
  assert.doesNotMatch(stack, /position\s*:\s*fixed/, 'not over the window');
  assert.match(stack, /left\s*:/, 'the left corner: the script toasts take the bottom right');
  assert.match(stack, /pointer-events\s*:\s*none/, 'the gap between two cards is the canvas\'s');
  const html = rendered({ placement: 'card' });
  assert.match(html, /<aside class="[^"]*\bscript-trust\b[^"]*" role="status">/);
  assert.match(html, /<aside class="[^"]*\bcard\b[^"]*" role="status">/);
  assert.match(html, /Enable scripts for this session/);
  assert.match(html, /aria-label="Hide the paused-scripts notice"/, 'the × folds it to a chip');
  // The row shows only while no card does: one notice, where the panel is.
  for (const source of [banner, setEdit]) {
    assert.match(source, /if \(placement !== 'card'\) return;\s*cards\.update\(\(n\) => n \+ 1\);\s*return \(\) => cards\.update\(\(n\) => n - 1\);/);
  }
  assert.match(banner, /const shown = \$derived\(status\.blocked && \(card \|\| \$cards === 0\)\);/);
  assert.match(setEdit, /const shown = \$derived\(!!\(session && placed\) && \(card \|\| \$cards === 0\)\);/);
});

test('Edit on Panel is a card in the same place, with Apply to Set and Cancel, and a row elsewhere', () => {
  const control = createControl('Knob', { Core: { id: 'k1', name: 'Knob 1', zIndex: 0 } });
  const panel = { ...createPanel('Set Edit'), controls: [control] };
  panels.set([panel]);
  setEditSession.set({ panelId: panel.id, controlId: 'k1', setId: 'tolex', type: 'Knob' });
  try {
    const card = render(SetEditBanner, { props: { placement: 'card' } }).body;
    assert.match(card, /<aside class="[^"]*\bset-edit\b[^"]*" role="status">/);
    assert.match(card, /<aside class="[^"]*\bcard\b[^"]*\bblue\b[^"]*" role="status">/);
    assert.match(card, /Editing Tolex's Knob\./);
    assert.match(card, />Apply to Set<\/button>/);
    assert.match(card, />Cancel<\/button>/);
    assert.match(card, /aria-label="Hide the Edit on Panel notice"/);
    const row = render(SetEditBanner, { props: {} }).body;
    assert.match(row, /<aside class="set-edit[^"]*" role="status" data-testid="set-edit-banner">/);
    assert.doesNotMatch(row, /Hide the Edit on Panel notice/);
  } finally {
    setEditSession.set(null);
    panels.set([]);
  }
});

test('the canvas mounts the cards over the panel, in the split view too, and never over the designer', () => {
  const canvas = read('CE_Application', 'editor', 'EditorCanvas.svelte');
  assert.equal(canvas.match(/<CanvasNotices\b/g)?.length, 2, 'the canvas, and the panel pane of a split');
  assert.match(canvas, /<div class="designer-panel-pane">[\s\S]*?<CanvasNotices \/>\s*<\/div>/);
  assert.match(notices, /<ScriptTrustBanner placement="card" \/>\s*<SetEditBanner placement="card" \/>/);
  const scriptTab = /\{:else if \$activeEditorTab\?\.type === 'script'\}([\s\S]*?)\{:else if/.exec(canvas)?.[1] ?? '';
  assert.match(scriptTab, /<BehaviorDesigner/);
  assert.doesNotMatch(scriptTab, /CanvasNotices|ScriptTrustBanner/, 'the designer\'s footer is never covered');
});
