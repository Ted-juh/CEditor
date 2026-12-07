// scriptMenu.test.js — ce.ui.menu and the onContextMenu event.
//
// A menu is a question, as a dialog is: the script waits in a callback, so the callback runs
// exactly once whatever happens to the menu. What differs from a dialog is that a menu is not
// modal, so a second one replaces the first rather than being refused.
//
// Panel view only: the C++ engines carry a stub that answers "nobody picked", and
// panelApiParity.test.js is what checks the three exist.

import test from 'node:test';
import assert from 'node:assert/strict';
import { get } from 'svelte/store';

import { scriptApiForTesting } from '../src/CE_Application/scripting/panelRuntime.js';
import { scriptTrace, clearScriptTrace } from '../src/CE_Application/stores/scriptConsole.js';
import {
  MEMBER_BY_ID, memberPath, memberRuntime, RUNTIME_WEBVIEW, CONTROL_EVENTS, PANEL_EVENTS,
} from '../src/CE_Application/scripting/panelApi.js';
import {
  scriptMenu, answerMenu, clearScriptUi, normalizeMenuItems, noteMenuPointer,
  MENU_MAX_ROWS, MENU_MAX_DEPTH,
} from '../src/CE_Application/stores/scriptUi.js';

const api = scriptApiForTesting('', 'menu-script');

function fresh(fn) {
  clearScriptUi();
  clearScriptTrace();
  try { return fn(); } finally { clearScriptUi(); }
}
const errors = () => get(scriptTrace).filter((line) => line.kind === 'error').map((line) => line.message);

test('menu is declared, panel-view only, under ce.ui, and right-click has an event of its own', () => {
  assert.ok(MEMBER_BY_ID.uiMenu, 'uiMenu is not declared');
  assert.equal(memberPath('uiMenu'), 'ce.ui.menu');
  assert.equal(memberRuntime(MEMBER_BY_ID.uiMenu), RUNTIME_WEBVIEW);
  assert.equal(MEMBER_BY_ID.menu, undefined, '"menu" must not be a flat global');
  const event = CONTROL_EVENTS.find((entry) => entry.id === 'contextMenu');
  assert.equal(event?.fn, 'onContextMenu');
  assert.equal(event?.payload, 'mouse');
});

test('a row is text or a table, and a text row is its own id', () => {
  const read = normalizeMenuItems(['Reset', { id: 'lock', label: 'Locked', checked: true, hint: 'L' }]);
  assert.equal(read.rows, 2);
  assert.deepEqual(read.items[0], { id: 'Reset', label: 'Reset', checked: false, enabled: true, hint: '', icon: '', danger: false, path: ['Reset'], items: null });
  assert.deepEqual(read.items[1], { id: 'lock', label: 'Locked', checked: true, enabled: true, hint: 'L', icon: '', danger: false, path: ['lock'], items: null });
});

test('separators at the top, the bottom and doubled are dropped; the ones between rows stay', () => {
  const sep = { separator: true };
  const read = normalizeMenuItems([sep, 'A', sep, sep, 'B', sep]);
  assert.deepEqual(read.items.map((item) => (item.separator ? '-' : item.label)), ['A', '-', 'B']);
  assert.equal(read.rows, 2, 'a separator is not a row');
});

test('a submenu row carries its rows, and each knows its path from the top', () => {
  const read = normalizeMenuItems([{ id: 'curve', label: 'Response', items: [{ id: 'exp', label: 'Exponential' }] }]);
  assert.deepEqual(read.items[0].items[0].path, ['curve', 'exp']);
  assert.equal(read.rows, 2);
  const empty = normalizeMenuItems([{ label: 'Nothing here', items: [] }]);
  assert.equal(empty.items[0].enabled, false, 'a submenu with nothing in it cannot be opened');
});

test('what cannot be a menu is refused with the reason, not shown short', () => {
  assert.match(normalizeMenuItems('Reset').problem, /not a list/);
  assert.match(normalizeMenuItems([{ id: 'x' }]).problem, /no label/);
  assert.match(normalizeMenuItems(['A', null]).problem, /neither text nor a table/);
  let deep = ['leaf'];
  for (let i = 0; i < MENU_MAX_DEPTH; i += 1) deep = [{ label: `level ${i}`, items: deep }];
  assert.match(normalizeMenuItems(deep).problem, /levels down/);
  const many = Array.from({ length: MENU_MAX_ROWS + 1 }, (_, i) => `Row ${i}`);
  assert.match(normalizeMenuItems(many).problem, /501 rows/);
  assert.equal(normalizeMenuItems(many.slice(1)).problem, undefined, 'the most is allowed');
});

test('menu opens where the pointer last was, and a pick answers with id, label and path', () => {
  fresh(() => {
    noteMenuPointer(120, 48);
    let picked = 'not called';
    assert.equal(api.uiMenu({ title: 'Cutoff', items: ['Reset', { id: 'curve', label: 'Response', items: [{ id: 'exp', label: 'Exponential' }] }] },
      (pick) => { picked = pick; }), true);
    const menu = get(scriptMenu);
    assert.equal(menu.title, 'Cutoff');
    assert.deepEqual(menu.at, { x: 120, y: 48 });
    assert.equal(api.uiState().menu, true);
    assert.equal(picked, 'not called', 'nothing is answered until something is picked');
    answerMenu(menu.items[1].items[0], menu.id);
    assert.deepEqual(picked, { id: 'exp', label: 'Exponential', path: ['curve', 'exp'] });
    assert.equal(get(scriptMenu), null);
    assert.equal(api.uiState().menu, false);
  });
});

test('a menu closed without a pick answers with nothing, once', () => {
  fresh(() => {
    const calls = [];
    api.uiMenu({ items: ['A'] }, (pick) => calls.push(pick));
    assert.equal(answerMenu(undefined), true);
    assert.equal(answerMenu(undefined), false, 'the second close finds nothing to close');
    assert.deepEqual(calls, [undefined]);
  });
});

test('a second menu replaces the first, which is answered with nothing', () => {
  fresh(() => {
    const first = [];
    const second = [];
    api.uiMenu({ items: ['A'] }, (pick) => first.push(pick));
    const firstId = get(scriptMenu).id;
    assert.equal(api.uiMenu({ items: ['B'] }, (pick) => second.push(pick)), true);
    assert.deepEqual(first, [undefined]);
    assert.equal(get(scriptMenu).items[0].label, 'B');
    // A click that was on its way to the first menu when the second opened answers neither.
    assert.equal(answerMenu({ id: 'A', label: 'A', path: ['A'] }, firstId), false);
    assert.deepEqual(second, []);
  });
});

test('a callback may open the next menu', () => {
  fresh(() => {
    api.uiMenu({ items: ['More'] }, () => { api.uiMenu({ items: ['Deeper'] }); });
    answerMenu(get(scriptMenu).items[0]);
    assert.equal(get(scriptMenu)?.items[0].label, 'Deeper');
  });
});

test('the panel closing closes the menu, and the script is told', () => {
  fresh(() => {
    const calls = [];
    api.uiMenu({ items: ['A'] }, (pick) => calls.push(pick));
    clearScriptUi();
    assert.deepEqual(calls, [undefined]);
    assert.equal(get(scriptMenu), null);
  });
});

test('a menu that cannot open says why, answers with nothing and leaves an open one alone', () => {
  fresh(() => {
    api.uiMenu({ items: ['Keep me'] });
    for (const [opts, why] of [
      [{ items: [] }, /no rows/],
      [{ items: [{ id: 'x' }] }, /no label/],
      [{ items: ['A'], at: 'noSuchControl' }, /no control is named "noSuchControl"/],
      [{ items: ['A'], at: 'self' }, /not on a control/],
      [{ items: ['A'], at: { x: 'left' } }, /not "pointer", a control's name or \{ x, y \}/],
    ]) {
      clearScriptTrace();
      const calls = [];
      assert.equal(api.uiMenu(opts, (pick) => calls.push(pick)), false);
      assert.deepEqual(calls, [undefined], 'false means the callback has already run');
      assert.match(errors().join('\n'), why);
      assert.match(errors().join('\n'), /^ce\.ui\.menu: .*so no menu was opened\.$/m);
    }
    assert.equal(get(scriptMenu).items[0].label, 'Keep me');
  });
});

test('menu opens at a place on the panel when given one', () => {
  fresh(() => {
    assert.equal(api.uiMenu({ items: ['A'], at: { x: 10, y: 20 }, width: 160 }), true);
    assert.deepEqual(get(scriptMenu).at, { x: 10, y: 20 });
    assert.equal(get(scriptMenu).width, 160);
  });
});

test('an option menu does not have is refused, as every command refuses one', () => {
  fresh(() => {
    const calls = [];
    assert.equal(api.uiMenu({ items: ['A'], colour: 'red' }, (pick) => calls.push(pick)), false);
    assert.deepEqual(calls, [undefined]);
    assert.match(errors().join('\n'), /colour/);
    assert.equal(get(scriptMenu), null);
  });
});

test('density sets the row height, and one it does not know is the usual height with a word', () => {
  fresh(() => {
    assert.equal(api.uiMenu({ items: ['A'] }), true);
    assert.equal(get(scriptMenu).density, 'normal');
    assert.equal(api.uiMenu({ items: ['A'], density: 'Compact' }), true);
    assert.equal(get(scriptMenu).density, 'compact');
    assert.equal(api.uiMenu({ items: ['A'], density: 'huge' }), true, 'the menu still opens');
    assert.equal(get(scriptMenu).density, 'normal');
    assert.match(get(scriptTrace).map((line) => line.message).join('\n'), /density "huge" is not "compact", "normal" or "roomy"/);
  });
});

test('a menu a script opens was not opened from the keyboard, and has no owner', () => {
  fresh(() => {
    assert.equal(api.uiMenu({ items: ['A'] }), true);
    assert.equal(get(scriptMenu).keyboard, false);
    assert.equal(get(scriptMenu).owner, '');
  });
});

test('the panel\'s own menu has an event of its own, panel view only', () => {
  const event = PANEL_EVENTS.find((entry) => entry.fn === 'onPanelMenuPick');
  assert.ok(event);
  assert.equal(event.runtime, RUNTIME_WEBVIEW);
  assert.match(CONTROL_EVENTS.find((entry) => entry.fn === 'onContextMenu').summary, /return true to keep that menu shut/);
});

test('accent is a colour in any form the panel reads, and one that is not keeps the menu\'s own', () => {
  fresh(() => {
    assert.equal(api.uiMenu({ items: ['A'], accent: 'FFE0A030' }), true);
    assert.equal(get(scriptMenu).accent, '#E0A030');
    assert.equal(api.uiMenu({ items: ['A'], accent: '#5B9BD5' }), true);
    assert.equal(get(scriptMenu).accent, '#5B9BD5');
    assert.equal(api.uiMenu({ items: ['A'], accent: 'not a colour' }), true, 'the menu still opens');
    assert.equal(get(scriptMenu).accent, '');
    assert.match(get(scriptTrace).map((line) => line.message).join('\n'), /ce\.ui\.menu: "not a colour" is not a colour, so the menu keeps its own colour/);
  });
});
