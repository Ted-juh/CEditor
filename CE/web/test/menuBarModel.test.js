// menuBarModel.test.js — the Menu Bar component's model, and the two members a script has for it.
//
// A Menu Bar's rows are a menu's rows one level taller (utils/menuBarModel.js): a row under nothing
// is a title, and what hangs under it is that title's menu, built by the model every menu is built
// by. What is checked here is the part that is the bar's own: which rows are titles, what one
// title's menu is, where the keyboard goes next, and that the type is a real, insertable control.
// The bar in a browser is browser-checks/playerMenuBar.mjs.

import test from 'node:test';
import assert from 'node:assert/strict';
import { get } from 'svelte/store';

import {
  MENU_BAR_LEVELS, MENU_BAR_MORE, MENU_BAR_TITLE_STYLES, fitTitles, mnemonicAt, readMenuBar, barTitles, barMenu, nextTitle, starterBarRows,
} from '../src/CE_Application/utils/menuBarModel.js';
import {
  MENU_LEVELS, buildMenu, parentChoices, updateRow, addRowUnder, withRowState, rowLevel, shortcutRows, newRow,
} from '../src/CE_Application/utils/menuModel.js';
import { createControl, COMPONENT_TYPES } from '../src/CE_Application/models/componentTypes.js';
import { findInsertItem } from '../src/CE_Application/models/insertCatalog.js';
import { BUILT_IN_CONTROL_SETS } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { panels, activePanelId } from '../src/CE_Application/stores/panels.js';
import { scriptApiForTesting } from '../src/CE_Application/scripting/panelRuntime.js';
import { scriptTrace, clearScriptTrace } from '../src/CE_Application/stores/scriptConsole.js';
import {
  menuShortcutText, setKeysHost, keysCapture, listShortcuts, addShortcut, resetKeys,
} from '../src/CE_Application/scripting/scriptKeys.js';
import {
  clearScriptUi, normalizeMenuItems, MENU_MAX_DEPTH, menuRowStates, menuRowStateOf, menuOpenRequest,
} from '../src/CE_Application/stores/scriptUi.js';
import {
  MEMBER_BY_ID, memberPath, memberRuntime, RUNTIME_WEBVIEW, CONTROL_EVENTS,
} from '../src/CE_Application/scripting/panelApi.js';

const row = (fields) => ({ hint: '', icon: '', iconName: '', action: 'none', target: '', value: '', run: '', enabled: true, danger: false, parent: '', ...fields });
const ROWS = [
  row({ id: 'file', label: 'File' }),
  row({ id: 'new', label: 'New', parent: 'file' }),
  { id: 'sep', separator: true, parent: 'file' },
  row({ id: 'recent', label: 'Recent', parent: 'file' }),
  row({ id: 'first', label: 'First', parent: 'recent', action: 'setValue', target: 'Knob', value: '5' }),
  row({ id: 'edit', label: 'Edit', enabled: false }),
  row({ id: 'undo', label: 'Undo', parent: 'edit' }),
  { id: 'gap', separator: true, parent: '' },
  row({ id: 'help', label: 'Help', action: 'script', run: 'help' }),
];

test('the section reads defensively: what it does not know is the default', () => {
  const bar = readMenuBar({ opens: 'right-click', density: 'huge', align: 'up', itemPadding: 900, fontSize: 'x', rows: 'no' });
  assert.equal(bar.opens, 'click');
  assert.equal(bar.density, 'normal');
  assert.equal(bar.align, 'left');
  assert.equal(bar.itemPadding, 60);
  assert.equal(bar.fontSize, 12);
  assert.deepEqual(bar.rows, []);
  assert.deepEqual(readMenuBar(null).rows, []);
  assert.equal(readMenuBar({ opens: 'hover' }).opens, 'hover');
});

test('a row under nothing is a title, and a title knows whether a menu hangs under it', () => {
  assert.deepEqual(barTitles(ROWS), [
    { id: 'file', label: 'File', icon: '', enabled: true, shortcut: '', mnemonic: -1, hasMenu: true },
    { id: 'edit', label: 'Edit', icon: '', enabled: false, shortcut: '', mnemonic: -1, hasMenu: true },
    { separator: true, id: 'gap' },
    { id: 'help', label: 'Help', icon: '', enabled: true, shortcut: '', mnemonic: -1, hasMenu: false },
  ]);
});

test('a separator at either end of the bar is dropped, as is a title with no text', () => {
  const titles = barTitles([{ id: 's0', separator: true }, row({ id: 'a', label: 'A' }), row({ id: 'b', label: '  ' }), { id: 's1', separator: true }]);
  assert.deepEqual(titles.map((title) => title.id), ['a']);
});

test('a row whose parent is gone is a title rather than lost', () => {
  assert.deepEqual(barTitles([row({ id: 'a', label: 'A', parent: 'nobody' })]).map((title) => title.id), ['a']);
});

test('one title\'s menu is the rows under it, its own children at the top, three levels as any menu', () => {
  const menu = barMenu({ rows: ROWS, density: 'roomy', accent: 'FFE0A030', menuWidth: 200 }, 'file');
  assert.deepEqual(menu.rows.map((entry) => [entry.id, entry.parent]), [['new', ''], ['sep', ''], ['recent', ''], ['first', 'recent']]);
  assert.equal(menu.density, 'roomy');
  assert.equal(menu.accent, 'FFE0A030');
  assert.equal(menu.width, 200);
  const built = buildMenu(menu, { self: '', exists: () => true, valueOf: () => 0, defaultOf: () => 0, rangeOf: () => ({ min: 0, max: 127 }), choicesOf: () => [] });
  assert.deepEqual(built.items.map((item) => item.separator ? '-' : item.id), ['new', '-', 'recent']);
  assert.deepEqual(built.items[2].items.map((item) => item.id), ['first']);
  assert.equal(built.runs.get('recent\nfirst').action, 'setValue');
  assert.equal(barMenu({ rows: ROWS }, 'nobody'), null);
  assert.deepEqual(barMenu({ rows: ROWS }, 'help').rows, [], 'a title with no rows has an empty menu: it is a plain item');
});

test('the keyboard goes round the titles that can be used, and starts at an end', () => {
  assert.equal(nextTitle(ROWS, '', 1), 'file');
  assert.equal(nextTitle(ROWS, '', -1), 'help');
  assert.equal(nextTitle(ROWS, 'file', 1), 'help', 'past the greyed title and the gap');
  assert.equal(nextTitle(ROWS, 'help', 1), 'file');
  assert.equal(nextTitle(ROWS, 'file', -1), 'help');
  assert.equal(nextTitle([], 'file', 1), '');
});

test('the row cards go one level deeper for a bar, and no deeper', () => {
  assert.equal(MENU_BAR_LEVELS, MENU_LEVELS + 1);
  const deep = [...ROWS, row({ id: 'deep', label: 'Deep', parent: 'first' })];
  const index = deep.length - 1;
  assert.equal(rowLevel(deep, deep[index]), 4);
  // 'first' is at level 3: a row may hang under it on a bar, and not in a menu.
  const another = [...ROWS, row({ id: 'x', label: 'X' })];
  assert.ok(parentChoices(another, another.length - 1, MENU_BAR_LEVELS).some((choice) => choice.id === 'first'));
  assert.ok(!parentChoices(another, another.length - 1, MENU_LEVELS).some((choice) => choice.id === 'first'));
  assert.equal(updateRow(another, another.length - 1, { parent: 'first' }, MENU_BAR_LEVELS).at(-1).parent, 'first');
  assert.equal(updateRow(another, another.length - 1, { parent: 'first' }, MENU_LEVELS).at(-1).parent, '');
});

test('a row added under a title lands after the rows already under it', () => {
  const next = addRowUnder(ROWS, 0);
  assert.equal(next.length, ROWS.length + 1);
  assert.equal(next[5].parent, 'file');
  assert.equal(next[4].id, 'first', 'after the last row of File, submenu included');
  assert.equal(next[6].id, 'edit');
  assert.equal(addRowUnder(ROWS, 2), ROWS, 'nothing hangs under a separator');
});

test('what a script changed lies over the rows without changing them', () => {
  const states = new Map([['new', { checked: true, label: 'Newer' }], ['edit', { enabled: true }]]);
  const over = withRowState(ROWS, states);
  assert.equal(over[1].label, 'Newer');
  assert.equal(over[1].checked, true);
  assert.equal(ROWS[1].label, 'New');
  assert.equal(barTitles(over)[1].enabled, true);
  assert.equal(withRowState(ROWS, null), ROWS);
});

test('Menu Bar is a control type with a section of its own, and Insert gives it rows to start from', () => {
  // States and Animations as every type has them: quiet states an animation can wait for (quietStates.test.js).
  assert.deepEqual(COMPONENT_TYPES.MenuBar.sections, ['Background', 'MenuBar', 'Effects', 'States', 'Animations', 'Scripts']);
  assert.deepEqual(COMPONENT_TYPES.MenuBar.exportValues, [], 'nothing for a host to automate');
  const plain = createControl('MenuBar', { Core: { id: 'b', name: 'Bar' } });
  assert.equal(plain._children.MenuBar.opens, 'click');
  assert.deepEqual(plain._children.MenuBar.rows, []);
  const item = findInsertItem('MenuBar');
  assert.equal(item.label, 'Menu Bar');
  const titles = barTitles(item.overrides.MenuBar.rows);
  assert.deepEqual(titles.map((title) => [title.label, title.hasMenu]), [['File', true], ['Edit', true], ['Help', false]]);
  assert.deepEqual(item.overrides.MenuBar.rows, starterBarRows());
});

/* ------------------------------------------------------------------ ce.ui.menuRow, ce.ui.menuOpen */

function withBar(fn) {
  const bar = createControl('MenuBar', { Core: { id: 'bar1', name: 'Bar' }, MenuBar: { rows: ROWS } });
  const knob = createControl('Knob', { Core: { id: 'k1', name: 'Knob', menu: { opens: 'right-click', rows: [row({ id: 'own', label: 'Own' })] } } });
  const bare = createControl('Knob', { Core: { id: 'k2', name: 'Bare' } });
  panels.set([{ id: 'p', name: 'P', width: 400, height: 300, controls: [bar, knob, bare], scripts: [], scripting: { modules: ['ce.ui'] } }]);
  activePanelId.set('p');
  clearScriptUi();
  clearScriptTrace();
  try { return fn(scriptApiForTesting('', 'bar-script')); } finally { clearScriptUi(); panels.set([]); }
}
const errors = () => get(scriptTrace).filter((line) => line.kind === 'error').map((line) => line.message);

test('the two members are declared under ce.ui, panel view only, and onMenuPick says what a bar adds', () => {
  for (const [id, path] of [['uiMenuRow', 'ce.ui.menuRow'], ['uiMenuOpen', 'ce.ui.menuOpen']]) {
    assert.equal(memberPath(id), path);
    assert.equal(memberRuntime(MEMBER_BY_ID[id]), RUNTIME_WEBVIEW);
  }
  assert.match(CONTROL_EVENTS.find((event) => event.fn === 'onMenuPick').summary, /Menu Bar.*info\.menu/);
});

test('menuRow changes a row of a bar and of a control\'s own menu, by the control\'s name in any case', () => {
  withBar((api) => {
    assert.equal(api.uiMenuRow('bar', 'new', { checked: true }), true);
    assert.equal(api.uiMenuRow('Bar', 'new', { label: 'Newer', hint: 'N' }), true);
    assert.equal(api.uiMenuRow('Bar', 'file', { enabled: false }), true, 'a title is a row too');
    assert.equal(api.uiMenuRow('Knob', 'own', { enabled: false }), true);
    const bar = menuRowStateOf(get(menuRowStates), 'Bar');
    assert.deepEqual(bar.get('new'), { checked: true, label: 'Newer', hint: 'N' }, 'a later change keeps an earlier one');
    assert.deepEqual(bar.get('file'), { enabled: false });
    assert.deepEqual(menuRowStateOf(get(menuRowStates), 'Knob').get('own'), { enabled: false });
    assert.deepEqual(errors(), []);
  });
});

test('menuRow refuses what is not there, and says which', () => {
  withBar((api) => {
    assert.equal(api.uiMenuRow('Nobody', 'new', { checked: true }), false);
    assert.equal(api.uiMenuRow('Bar', 'nope', { checked: true }), false);
    assert.equal(api.uiMenuRow('Bare', 'own', { checked: true }), false);
    assert.equal(api.uiMenuRow('Bar', 'new', {}), false);
    assert.equal(api.uiMenuRow('Bar', 'new', { colour: 'red' }), false);
    const said = errors().join('\n');
    assert.match(said, /no control is named "Nobody"/);
    assert.match(said, /"Bar" has no row with the id "nope"/);
    assert.match(said, /"Bare" has no menu/);
    assert.equal(menuRowStateOf(get(menuRowStates), 'Bar'), null, 'and nothing was changed');
  });
});

test('what a script changed is forgotten when the panel closes', () => {
  withBar((api) => {
    api.uiMenuRow('Bar', 'new', { checked: true });
    clearScriptUi();
    assert.equal(menuRowStateOf(get(menuRowStates), 'Bar'), null);
  });
});

test('menuOpen asks the surface for a title\'s menu: the one named, or the first', () => {
  withBar((api) => {
    assert.equal(api.uiMenuOpen('Bar', 'help'), true);
    assert.deepEqual({ ...get(menuOpenRequest), n: 0 }, { controlId: 'bar1', part: 'help', n: 0 });
    const first = get(menuOpenRequest).n;
    assert.equal(api.uiMenuOpen('Bar'), true);
    assert.equal(get(menuOpenRequest).part, 'file');
    assert.ok(get(menuOpenRequest).n > first, 'the same request made again is a new one');
    assert.equal(api.uiMenuOpen('Knob'), true, 'a control\'s own menu opens the same way');
    assert.deepEqual({ ...get(menuOpenRequest), n: 0 }, { controlId: 'k1', part: '', n: 0 });
    assert.deepEqual(errors(), []);
  });
});

test('menuOpen refuses a control with no menu, and a title the bar does not have', () => {
  withBar((api) => {
    assert.equal(api.uiMenuOpen('Bare'), false);
    assert.equal(api.uiMenuOpen('Bar', 'nope'), false);
    assert.equal(api.uiMenuOpen(''), false);
    assert.equal(get(menuOpenRequest), null);
    assert.match(errors().join('\n'), /"Bar" has no title with the id "nope"/);
  });
});

/* ------------------------------------------------------------------ a row's own key */

test('a row can have a key, found with the ids from the top down to it', () => {
  const rows = ROWS.map((entry) => (entry.id === 'first' ? { ...entry, shortcut: 'Alt+1' } : entry.id === 'help' ? { ...entry, shortcut: 'F2' } : entry));
  assert.deepEqual(shortcutRows(rows), [
    { id: 'first', keys: 'Alt+1', label: 'First', path: ['file', 'recent', 'first'] },
    { id: 'help', keys: 'F2', label: 'Help', path: ['help'] },
  ]);
  assert.deepEqual(shortcutRows(ROWS), []);
  assert.equal(newRow([]).shortcut, '');
});

test('a row shows its key where a hint goes, unless it has a hint of its own', () => {
  const world = { self: '', exists: () => true, valueOf: () => 0, defaultOf: () => 0, rangeOf: () => ({ min: 0, max: 127 }), choicesOf: () => [] };
  const built = buildMenu({ opens: 'click', rows: [row({ id: 'a', label: 'A', shortcut: 'Alt+A' }), row({ id: 'b', label: 'B', shortcut: 'Alt+B', hint: 'mine' })] }, world);
  assert.deepEqual(built.items.map((item) => item.hint), ['Alt+A', 'mine']);
});

test('a key is spelled one way, and one that cannot be a row\'s says why', () => {
  assert.equal(menuShortcutText('alt+n').keys, 'Alt+N');
  assert.equal(menuShortcutText(' f2 ').keys, 'F2');
  assert.deepEqual(menuShortcutText(''), { keys: '' });
  assert.match(menuShortcutText('Ctrl+').problem, /is not a key/);
  assert.match(menuShortcutText('Shift').problem, /is not a key/);
  assert.match(menuShortcutText('Ctrl+S').problem, /editor's own keys/);
  assert.equal(menuShortcutText(starterBarRows().find((entry) => entry.id === 'new').shortcut).keys, 'Alt+N', 'the starter bar\'s key is one a row can have');
});

test('the key runs the row, a script\'s shortcut on the same key wins, and ce.keys.list names both', () => {
  const ran = [];
  const key = (letter) => ({ key: letter, code: `Key${letter.toUpperCase()}`, altKey: true, ctrlKey: false, shiftKey: false, metaKey: false });
  resetKeys();
  setKeysHost({ menuShortcuts: () => [
    { keys: 'Alt+L', label: 'Cutoff low', run: () => ran.push('low') },
    { keys: 'Alt+M', label: 'Mine', run: () => ran.push('mine') },
    { keys: 'Ctrl+S', label: 'Refused', run: () => ran.push('refused') },
  ] });
  try {
    assert.equal(keysCapture(key('l')), true);
    assert.deepEqual(ran, ['low']);
    assert.equal(keysCapture({ ...key('l'), repeat: true }), true, 'a held key is kept, and does not pick again');
    assert.deepEqual(ran, ['low']);
    assert.equal(keysCapture(key('l'), { typing: true }), false, 'not while typing in a field');
    addShortcut('s', 'Alt+M', () => ran.push('script'), {}, () => {});
    assert.equal(keysCapture(key('m')), true);
    assert.deepEqual(ran, ['low', 'script']);
    const listed = listShortcuts();
    assert.ok(listed.some((entry) => entry.id === 'menu' && entry.keys === 'Alt+L' && entry.description === 'Cutoff low'));
    assert.ok(!listed.some((entry) => entry.id === 'menu' && entry.keys === 'Alt+M'), 'the script has that key');
    assert.ok(!listed.some((entry) => entry.keys === 'Ctrl+S'), 'a key that cannot be a row\'s is not one');
  } finally { setKeysHost(null); resetKeys(); }
});

/* ------------------------------------------------------------------ control sets */

test('the lit title has four forms, a corner and a font, and what is unknown is the default', () => {
  assert.deepEqual(MENU_BAR_TITLE_STYLES, ['fill', 'outline', 'underline', 'pill']);
  const plain = readMenuBar({});
  assert.deepEqual([plain.titleStyle, plain.titleRadius, plain.fontFamily], ['fill', 3, '']);
  const odd = readMenuBar({ titleStyle: 'neon', titleRadius: 900, fontFamily: ' Georgia ' });
  assert.deepEqual([odd.titleStyle, odd.titleRadius, odd.fontFamily], ['fill', 40, 'Georgia']);
});

test('every set but Graphite draws the bar its own way, in colours the renderer can read', () => {
  const styles = new Set();
  for (const set of BUILT_IN_CONTROL_SETS) {
    const drawn = resolveControlForSet(createControl('MenuBar'), set)._children.MenuBar;
    const bar = readMenuBar(drawn);
    if (set.id === 'graphite') { assert.equal(bar.titleStyle, 'fill'); assert.equal(bar.litColour, 'FF3A5A80'); continue; }
    styles.add(bar.titleStyle);
    for (const key of ['textColour', 'litColour', 'litTextColour', 'accent']) {
      assert.match(bar[key], /^[0-9A-F]{8}$/i, `${set.id} ${key} is a colour, not a role left unresolved: ${bar[key]}`);
    }
    assert.notEqual(bar.textColour.slice(-6), drawn.litColour.slice(-6), `${set.id}: the lit title can be told from the others`);
  }
  assert.deepEqual([...styles].sort(), ['fill', 'outline', 'pill', 'underline'], 'between them the sets use every form of the lit title');
});

test('a script can give a row a key and take it away, and is refused one the panel cannot have', () => {
  withBar((api) => {
    assert.equal(api.uiMenuRow('Bar', 'new', { shortcut: 'alt+d' }), true);
    assert.equal(menuRowStateOf(get(menuRowStates), 'Bar').get('new').shortcut, 'Alt+D', 'spelled the panel\'s way');
    assert.deepEqual(shortcutRows(withRowState(ROWS, menuRowStateOf(get(menuRowStates), 'Bar'))).map((entry) => [entry.id, entry.keys]), [['new', 'Alt+D']]);
    assert.equal(api.uiMenuRow('Bar', 'new', { shortcut: 'Ctrl+S' }), false);
    assert.match(errors().join('\n'), /the shortcut cannot be used: Ctrl\+S is one of the editor's own keys/);
    assert.equal(menuRowStateOf(get(menuRowStates), 'Bar').get('new').shortcut, 'Alt+D', 'and the row keeps the key it had');
    assert.equal(api.uiMenuRow('Bar', 'new', { shortcut: '' }), true);
    assert.deepEqual(shortcutRows(withRowState(ROWS, menuRowStateOf(get(menuRowStates), 'Bar'))), []);
  });
});

test('a title whose key is Alt and a character of its label shows it underlined there', () => {
  assert.equal(mnemonicAt('File', 'Alt+F'), 0);
  assert.equal(mnemonicAt('Edit', 'alt+d'), 1);
  assert.equal(mnemonicAt('Bank 2', 'Alt+2'), 5);
  assert.equal(mnemonicAt('File', 'Alt+X'), -1, 'a key that is not in the label');
  assert.equal(mnemonicAt('File', 'Ctrl+F'), -1, 'only Alt and one character is a mnemonic');
  assert.equal(mnemonicAt('File', 'Alt+Shift+F'), -1);
  assert.equal(mnemonicAt('File', ''), -1);
  const [title] = barTitles([row({ id: 'file', label: 'File', shortcut: 'Alt+F' })]);
  assert.deepEqual([title.shortcut, title.mnemonic], ['Alt+F', 0]);
});

test('a bar shows the titles that fit and then "»", and never fewer than one', () => {
  // Four titles of 40 with 2 between them are 166; "»" is 20.
  const widths = [40, 40, 40, 40];
  assert.equal(fitTitles(widths, 166, 20, 2), 4, 'they fit exactly: all of them, and no "»"');
  assert.equal(fitTitles(widths, 165, 20, 2), 3, 'one pixel short: three and "»" (126 + 20)');
  assert.equal(fitTitles(widths, 145, 20, 2), 2, 'three and "»" need 146');
  assert.equal(fitTitles(widths, 61, 20, 2), 1);
  assert.equal(fitTitles(widths, 10, 20, 2), 1, 'too narrow for the first title: it shows all the same, cut short');
  assert.equal(fitTitles([400], 100, 20, 2), 1, 'a bar of one title has nothing to put under "»"');
  assert.equal(fitTitles([], 100, 20, 2), 0);
  // A gap between two groups is no title: the bar does not end on its rule.
  assert.equal(fitTitles([40, 9, 40, 40], 80, 20, 2, (i) => i === 1), 1, 'File, the rule and "»" would fit; the rule goes under with its group');
});

test('with titles under "»" the keyboard passes over them and stops on "»" after the last', () => {
  const rows = [row({ id: 'a', label: 'A' }), row({ id: 'b', label: 'B' }), row({ id: 'c', label: 'C' }), row({ id: 'd', label: 'D', enabled: false })];
  const hidden = ['c', 'd'];
  assert.equal(nextTitle(rows, 'b', 1, hidden), MENU_BAR_MORE);
  assert.equal(nextTitle(rows, MENU_BAR_MORE, 1, hidden), 'a', 'and round to the first');
  assert.equal(nextTitle(rows, 'a', -1, hidden), MENU_BAR_MORE);
  assert.equal(nextTitle(rows, '', -1, hidden), MENU_BAR_MORE, 'End is "»"');
  assert.equal(nextTitle(rows, 'b', 1), 'c', 'a bar that fits has no "»"');
  assert.match(MENU_BAR_MORE, /^[\u0000-\u001f]/, 'its id is one a row is not given: a row\'s is typed text');
});

test('the menu under "»" may go one level deeper than a script\'s menu, and only when the surface says', () => {
  const deep = (levels) => { let items = [{ id: 'leaf', label: 'Leaf' }]; for (let n = 1; n < levels; n += 1) items = [{ id: `l${n}`, label: `L${n}`, items }]; return items; };
  assert.match(normalizeMenuItems(deep(MENU_MAX_DEPTH + 1)).problem, /levels down/);
  const read = normalizeMenuItems(deep(MENU_BAR_LEVELS), 1, [], MENU_BAR_LEVELS);
  assert.equal(read.problem, undefined);
  assert.deepEqual(read.items[0].items[0].items[0].items[0].path, ['l3', 'l2', 'l1', 'leaf'], 'a row\'s path starts at the title it is under');
  assert.match(normalizeMenuItems(deep(MENU_BAR_LEVELS + 1), 1, [], MENU_BAR_LEVELS).problem, /levels down/);
});

test('a bar\'s font can have a weight of its own, and none leaves it to Bold', () => {
  assert.equal(readMenuBar({}).fontWeight, 0);
  assert.equal(readMenuBar({ fontWeight: 300 }).fontWeight, 300);
  assert.equal(readMenuBar({ fontWeight: '650' }).fontWeight, 650);
  assert.equal(readMenuBar({ fontWeight: 5000 }).fontWeight, 900);
  assert.equal(readMenuBar({ fontWeight: 40 }).fontWeight, 100);
  assert.equal(readMenuBar({ fontWeight: 'heavy' }).fontWeight, 0);
  assert.equal(readMenuBar({ fontWeight: -1 }).fontWeight, 0);
});
