// menuEditorCard.test.js — the Menu sections at the foot of the Core tab (sections/MenuEditor.svelte).
//
// The rows are cards, as the Value tab's are, and a row in a submenu names the row it is under.
// What a pick does is menuModel.test.js; what the menu does on screen is the playerMenu browser
// check. This is the card: that every field a row has can be reached, and that the panel's card
// leaves out what only a control has.

import test from 'node:test';
import assert from 'node:assert/strict';

import { render } from 'svelte/server';
import MenuEditor from '../src/CE_Application/sections/MenuEditor.svelte';
import CoreEditor from '../src/CE_Application/sections/CoreEditor.svelte';
import { createControl } from '../src/CE_Application/models/componentTypes.js';

const row = (fields) => ({ hint: '', icon: '', iconName: '', action: 'none', target: '', value: '', run: '', enabled: true, danger: false, parent: '', ...fields });
const menu = {
  opens: 'click', title: 'Presets', width: 0, reset: true,
  rows: [
    row({ id: 'half', label: 'Half', action: 'setValue', value: '0.5' }),
    row({ id: 'more', label: 'More' }),
    row({ id: 'shout', label: 'Shout', action: 'script', run: 'shout', parent: 'more' }),
    { id: 'sep1', separator: true, parent: '' },
  ],
};
const card = (props) => render(MenuEditor, { props }).body;

test('a control\'s card offers the three ways to open, the reset row, and a card per row', () => {
  const html = card({ menu, controlNames: ['Cutoff', 'Tempo'], actionNames: ['shout'] });
  for (const word of ['off', 'right-click', 'click']) assert.match(html, new RegExp(`>${word}<`));
  assert.match(html, />Reset row</);
  assert.equal((html.match(/data-menu-row=/g) ?? []).length, 4);
  assert.match(html, /aria-label="Row value"/, 'a row that sets a value has a value field');
  assert.match(html, /aria-label="Row action name"/, 'a row that runs an action names it');
  assert.match(html, /Scripts hear onMenuPick/, 'a row that does nothing says who hears it');
  assert.match(html, />Separator</);
  assert.match(html, /<option value="Cutoff">/, 'the panel\'s controls are offered as targets');
  assert.match(html, /<option value="shout">/, 'and the scripts\' actions by name');
});

test('a row can be put under another row, and a row in a submenu is set in', () => {
  const html = card({ menu });
  assert.match(html, /aria-label="Row parent"/);
  assert.match(html, /row-card[^"]*nested[^"]*"[^>]*data-menu-row="shout"/);
  assert.match(html, />\(top of the menu\)</);
});

test('the panel\'s card has no click and no reset row: a panel is not a button and has no value', () => {
  const html = card({ menu: { ...menu, opens: 'right-click' }, forPanel: true });
  assert.ok(!/>click</.test(html));
  assert.ok(!/>Reset row</.test(html));
  assert.match(html, /placeholder="Control name"/);
});

test('an empty menu says so, and every control\'s Core tab carries the card', () => {
  assert.match(card({ menu: undefined }), /No menu rows yet/);
  const html = render(CoreEditor, { props: { control: createControl('Knob', { Core: { id: 'k', name: 'cutoff' } }) } }).body;
  assert.match(html, />Menu rows</);
});
