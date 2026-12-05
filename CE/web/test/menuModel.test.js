// menuModel.test.js — a control's own menu: the rows an author writes, and what a pick does.
//
// The model is pure, so the panel here is a table of controls: a value, optionally a default, a
// range and value rows. The surface supplies the real ones (PanelPreviewSurface.svelte), and the
// playerMenu browser check drives those in the built Player.

import test from 'node:test';
import assert from 'node:assert/strict';

import {
  MENU_DEFAULT, MENU_LEVELS, readMenu, menuOpensOn, newRow, newSeparator, updateRow, removeRow,
  moveRow, parentChoices, rowLevel, typedValue, sameValue, buildMenu, performMenuRow, menuIsButton,
} from '../src/CE_Application/utils/menuModel.js';
import { normalizeMenuItems } from '../src/CE_Application/stores/scriptUi.js';
import { SECTION_DEFAULTS } from '../src/CE_Application/models/sectionDefaults.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { shrinkControl, expandControl } from '../src/CE_Application/stores/documentShape.js';
import { panelIconReferences } from '../src/CE_Application/utils/documentIcons.js';
import { fingerprintCustomComponent } from '../src/CE_Application/utils/customComponentPackage.js';

function world(controls, self = 'Cutoff') {
  const log = [];
  return {
    log,
    self,
    exists: (name) => name in controls,
    valueOf: (name) => controls[name]?.value,
    defaultOf: (name) => controls[name]?.default,
    choicesOf: (name) => controls[name]?.choices ?? [],
    rangeOf: (name) => controls[name]?.range ?? null,
    setValue: (name, value) => { controls[name].value = value; log.push(`set ${name} ${value}`); },
    runAction: (ref, pick) => log.push(`run ${ref} ${pick?.id}`),
  };
}

const row = (fields) => ({ hint: '', icon: '', iconName: '', action: 'none', target: '', value: '', run: '', enabled: true, danger: false, parent: '', ...fields });

test('every control starts with a menu that is off, and a control that never had one reads the same', () => {
  assert.deepEqual(SECTION_DEFAULTS.Core.menu, { ...MENU_DEFAULT, rows: [] });
  assert.deepEqual(readMenu(undefined), { opens: 'off', title: '', width: 0, density: 'normal', accent: '', reset: false, rows: [] });
  assert.equal(readMenu({ density: 'roomy' }).density, 'roomy');
  assert.equal(readMenu({ accent: ' FFE0A030 ' }).accent, 'FFE0A030');
  for (const opens of ['click', 'press', 'hover']) {
    assert.equal(menuOpensOn({ opens, reset: true }), opens);
    assert.equal(menuIsButton(opens), true, `${opens} makes a menu button`);
  }
  assert.equal(menuIsButton('right-click'), false);
  assert.equal(menuIsButton('off'), false);
  assert.equal(readMenu({ density: 'huge' }).density, 'normal', 'a height it does not know is the usual one');
  assert.equal(buildMenu({ opens: 'click', density: 'compact', rows: [] }, { self: '', exists: () => false }).density, 'compact');
  assert.equal(readMenu({ opens: 'shout' }).opens, 'off', 'a way of opening nobody offers is off');
  assert.equal(createControl('Knob')._children.Core.menu.opens, 'off');
});

test('a menu switched on with nothing to show does not open', () => {
  assert.equal(menuOpensOn({ opens: 'right-click', rows: [] }), 'off');
  assert.equal(menuOpensOn({ opens: 'right-click', rows: [{ id: 's', separator: true }] }), 'off');
  assert.equal(menuOpensOn({ opens: 'right-click', reset: true, rows: [] }), 'right-click');
  assert.equal(menuOpensOn({ opens: 'click', rows: [row({ id: 'a', label: 'A' })] }), 'click');
});

test('a saved control writes its menu down only when it has one, and reads it back whole', () => {
  const plain = createControl('Knob');
  assert.equal(JSON.stringify(shrinkControl(plain)).includes('menu'), false, 'an untouched menu is not written');
  const control = createControl('Knob');
  control._children.Core.menu = {
    opens: 'right-click', title: 'Cutoff', width: 0, reset: true,
    rows: [row({ id: 'lock', label: 'Locked', action: 'toggleValue', target: 'Lock' }), { id: 'sep1', separator: true, parent: '' }],
  };
  const back = expandControl(JSON.parse(JSON.stringify(shrinkControl(control))));
  assert.deepEqual(back._children.Core.menu, control._children.Core.menu);
});

test('new rows take free ids, and a rename keeps what hangs under a row under it', () => {
  let rows = [];
  rows = [...rows, newRow(rows)];
  rows = [...rows, newRow(rows, 'row1')];
  rows = [...rows, newSeparator(rows)];
  assert.deepEqual(rows.map((r) => r.id), ['row1', 'row2', 'sep1']);
  const renamed = updateRow(rows, 0, { id: 'curve' });
  assert.equal(renamed[1].parent, 'curve');
  assert.equal(updateRow(rows, 0, { id: 'row2' }), rows, 'an id already taken is refused');
  assert.equal(updateRow(rows, 0, { id: '  ' }), rows, 'and so is none at all');
});

test('a row can hang under any row but itself, its own rows, and one too deep', () => {
  const rows = [
    row({ id: 'a', label: 'A' }),
    row({ id: 'b', label: 'B', parent: 'a' }),
    row({ id: 'c', label: 'C', parent: 'b' }),
    row({ id: 'd', label: 'D' }),
    { id: 's', separator: true, parent: '' },
  ];
  assert.equal(MENU_LEVELS, 3);
  assert.deepEqual(rows.map((r) => rowLevel(rows, r)), [1, 2, 3, 1, 1]);
  assert.deepEqual(parentChoices(rows, 3).map((r) => r.id), ['a', 'b'], 'under c would be a fourth level');
  assert.deepEqual(parentChoices(rows, 0).map((r) => r.id), [], 'a carries two levels, so it fits under nothing');
  assert.deepEqual(parentChoices(rows, 1).map((r) => r.id), ['a', 'd'], 'b cannot go under its own row c');
  assert.equal(updateRow(rows, 3, { parent: 'c' })[3].parent, '', 'a parent that is not allowed is the top');
  assert.equal(updateRow(rows, 3, { parent: 'b' })[3].parent, 'b');
});

test('removing a row moves its rows up to where it hung, and rows move one place at a time', () => {
  const rows = [row({ id: 'a', label: 'A' }), row({ id: 'b', label: 'B', parent: 'a' }), row({ id: 'c', label: 'C', parent: 'b' })];
  assert.deepEqual(removeRow(rows, 1).map((r) => [r.id, r.parent]), [['a', ''], ['c', 'a']]);
  assert.deepEqual(moveRow(rows, 0, 1).map((r) => r.id), ['b', 'a', 'c']);
  assert.equal(moveRow(rows, 0, -1), rows, 'the first row has nowhere to go up to');
  assert.equal(moveRow(rows, 2, 1), rows);
});

test('values compare as an author means them', () => {
  assert.equal(typedValue(' 0.5 '), 0.5);
  assert.equal(typedValue('true'), true);
  assert.equal(typedValue('Saw'), 'Saw');
  assert.equal(sameValue(1, '1'), true);
  assert.equal(sameValue(0.5, 0.50000001), true);
  assert.equal(sameValue(true, 1), true);
  assert.equal(sameValue('A', 'a'), false);
  assert.equal(sameValue(undefined, ''), false);
});

test('the menu is built as ce.ui.menu takes it: submenus, ticks, greyed rows and the reset row', () => {
  const controls = {
    Cutoff: { value: 0.3, default: 0.5, range: { min: 0, max: 1, step: 0 } },
    Lock: { value: true },
    Wave: { value: 'saw', choices: [{ label: 'Sine', value: 'sine' }, { label: 'Saw', value: 'saw' }] },
  };
  const menu = {
    opens: 'right-click', title: 'Cutoff', width: 180, reset: true,
    rows: [
      row({ id: 'half', label: 'Half', action: 'setValue', value: '0.3' }),
      row({ id: 'lock', label: 'Locked', action: 'toggleValue', target: 'Lock', hint: 'L', icon: 'i1', iconName: 'Lock' }),
      { id: 'sep', separator: true, parent: '' },
      row({ id: 'wave', label: 'Wave', action: 'chooseValue', target: 'Wave' }),
      row({ id: 'more', label: 'More' }),
      row({ id: 'gone', label: 'Gone', action: 'setValue', target: 'NoSuch', value: '1', parent: 'more' }),
      row({ id: 'kill', label: 'Remove', action: 'script', run: 'removeIt', danger: true, parent: 'more' }),
      row({ id: 'blank', label: '   ' }),
    ],
  };
  const built = buildMenu(menu, world(controls));
  assert.equal(built.title, 'Cutoff');
  assert.equal(built.width, 180);
  const read = normalizeMenuItems(built.items);
  assert.equal(read.problem, undefined, 'the store takes it as it is');
  const [reset, , half, lock, , wave, more] = read.items;
  assert.deepEqual([reset.id, reset.enabled], ['reset', true]);
  assert.equal(read.items[1].separator, true, 'a line under the reset row');
  assert.equal(half.checked, true, 'ticked: the control holds that value');
  assert.deepEqual([lock.checked, lock.hint, lock.icon], [true, 'L', 'i1']);
  assert.deepEqual(wave.items.map((item) => [item.id, item.label, item.checked]), [['sine', 'Sine', false], ['saw', 'Saw', true]]);
  assert.deepEqual(more.items.map((item) => [item.id, item.enabled, item.danger]), [['gone', false, false], ['kill', true, true]]);
  assert.equal(read.items.length, 7, 'a row with no label is not shown');
  assert.deepEqual(built.runs.get('wave\nsine'), { action: 'setValue', target: 'Wave', value: 'sine' });
  assert.deepEqual(built.runs.get('more\nkill'), { action: 'script', target: 'Cutoff', value: '', run: 'removeIt' });
});

test('a reset row on a control with no default is greyed, and a row hung under a missing row is at the top', () => {
  const built = buildMenu({ opens: 'right-click', reset: true, rows: [row({ id: 'a', label: 'A', parent: 'nobody' })] },
    world({ Cutoff: { value: 1 } }));
  assert.deepEqual(built.items.map((item) => (item.separator ? '-' : [item.id, item.enabled])), [['reset', false], '-', ['a', true]]);
});

test('the panel\'s menu has no control of its own: a row names the one it means', () => {
  const controls = { Wave: { value: 'saw', choices: [{ label: 'Sine', value: 'sine' }, { label: 'Saw', value: 'saw' }] } };
  const built = buildMenu({ opens: 'right-click', rows: [
    row({ id: 'next', label: 'Next wave', action: 'cycleValue', target: 'Wave' }),
    row({ id: 'lost', label: 'Lost', action: 'toggleValue' }),
  ] }, world(controls, ''));
  assert.deepEqual(built.items.map((item) => [item.id, item.enabled]), [['next', true], ['lost', false]]);
});

test('a pick sets, resets, toggles, cycles and runs', () => {
  const controls = {
    Cutoff: { value: 0.3, default: 0.5, range: { min: 0, max: 1, step: 0.5 } },
    Lock: { value: false },
    Wave: { value: 'saw', choices: [{ label: 'Sine', value: 'sine' }, { label: 'Saw', value: 'saw' }, { label: 'Off', value: 'off', enabled: false }] },
    Level: { value: 3 },
  };
  const w = world(controls);
  const pick = { id: 'x', label: 'X', path: ['x'] };
  assert.equal(performMenuRow({ action: 'setValue', target: 'Cutoff', value: '0.75' }, pick, w), true);
  assert.equal(controls.Cutoff.value, 0.75);
  performMenuRow({ action: 'setValue', target: 'Cutoff', value: '' }, pick, w);
  assert.equal(controls.Cutoff.value, 0.5, 'no value is the default');
  performMenuRow({ action: 'cycleValue', target: 'Cutoff' }, pick, w);
  assert.equal(controls.Cutoff.value, 1);
  performMenuRow({ action: 'cycleValue', target: 'Cutoff' }, pick, w);
  assert.equal(controls.Cutoff.value, 0, 'past the top it starts again');
  performMenuRow({ action: 'toggleValue', target: 'Cutoff' }, pick, w);
  assert.equal(controls.Cutoff.value, 1, 'a range toggles between its ends');
  performMenuRow({ action: 'toggleValue', target: 'Lock' }, pick, w);
  assert.equal(controls.Lock.value, true);
  performMenuRow({ action: 'toggleValue', target: 'Wave' }, pick, w);
  assert.equal(controls.Wave.value, 'sine', 'two rows toggle between the two');
  performMenuRow({ action: 'cycleValue', target: 'Wave' }, pick, w);
  performMenuRow({ action: 'cycleValue', target: 'Wave' }, pick, w);
  assert.equal(controls.Wave.value, 'sine', 'a row that is off is passed over');
  performMenuRow({ action: 'toggleValue', target: 'Level' }, pick, w);
  assert.equal(controls.Level.value, 0);
  assert.equal(performMenuRow({ action: 'script', run: 'removeIt' }, pick, w), true);
  assert.equal(w.log.at(-1), 'run removeIt x');
});

test('a pick that cannot be done does nothing and says so', () => {
  const w = world({ Cutoff: { value: 1 } });
  const pick = { id: 'x', label: 'X', path: ['x'] };
  assert.equal(performMenuRow({ action: 'none' }, pick, w), false);
  assert.equal(performMenuRow(undefined, pick, w), false);
  assert.equal(performMenuRow({ action: 'setValue', target: 'NoSuch', value: '1' }, pick, w), false);
  assert.equal(performMenuRow({ action: 'setValue', target: 'Cutoff', value: 'default' }, pick, w), false, 'it has no default');
  assert.equal(performMenuRow({ action: 'script', run: '' }, pick, w), false);
  assert.deepEqual(w.log, []);
});

test('a menu row\'s icon travels with the panel, as a button\'s does', () => {
  const control = createControl('Knob');
  control._children.Core.menu = { opens: 'right-click', title: '', width: 0, reset: false,
    rows: [row({ id: 'a', label: 'A', icon: 'icon-7', iconName: 'Padlock' }), row({ id: 'b', label: 'B' })] };
  const refs = panelIconReferences({
    controls: [control],
    menu: { opens: 'right-click', rows: [row({ id: 'p', label: 'P', icon: 'icon-9', iconName: 'Gear' })] },
  });
  assert.deepEqual(refs.filter((ref) => ['icon-7', 'icon-9'].includes(ref.assetId)),
    [{ assetId: 'icon-7', name: 'Padlock' }, { assetId: 'icon-9', name: 'Gear' }]);
});

test('a menu nobody wrote leaves a component\'s fingerprint as it was before controls had menus', () => {
  const control = createControl('Knob');
  const before = JSON.parse(JSON.stringify(control));
  delete before._children.Core.menu;
  assert.equal(fingerprintCustomComponent(control), fingerprintCustomComponent(before));
  control._children.Core.menu = { ...control._children.Core.menu, opens: 'right-click', reset: true };
  assert.notEqual(fingerprintCustomComponent(control), fingerprintCustomComponent(before), 'one that was written is part of it');
});
