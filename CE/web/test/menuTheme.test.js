// menuTheme.test.js — what a control set makes of the panel's menus (utils/menuTheme.js).
//
// One renderer draws every menu a panel shows, and a set colours it from roles it already has. What
// is held here: Graphite and a set with nothing to say leave the menu alone, every other built-in
// set gives a sheet whose text, dim text and greyed text can all be read on it, and a translucent
// field is made opaque, since a menu floats over controls.

import test from 'node:test';
import assert from 'node:assert/strict';

import { menuThemeForSet } from '../src/CE_Application/utils/menuTheme.js';
import { BUILT_IN_CONTROL_SETS, getControlSet } from '../src/CE_Application/models/controlSets.js';

const rgb = (hex) => [1, 3, 5].map((at) => parseInt(hex.slice(at, at + 2), 16));
const linear = (c) => { const v = c / 255; return v <= 0.03928 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4; };
const luminance = (hex) => { const [r, g, b] = rgb(hex).map(linear); return 0.2126 * r + 0.7152 * g + 0.0722 * b; };
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

test('Graphite, no set and a set that says nothing about a Menu Bar keep the menu\'s own look', () => {
  assert.equal(menuThemeForSet(getControlSet('graphite')), null);
  assert.equal(menuThemeForSet(null), null);
  assert.equal(menuThemeForSet({ id: 'mine', tokens: { 'control.field': 'FFEEEEEE' }, families: {} }), null);
});

test('every other built-in set gives a sheet that can be read', () => {
  let light = 0, dark = 0;
  for (const set of BUILT_IN_CONTROL_SETS) {
    if (set.id === 'graphite') continue;
    const theme = menuThemeForSet(set);
    assert.ok(theme, `${set.id} themes its menus`);
    for (const key of ['bg', 'text', 'dim', 'off', 'border', 'rule', 'danger']) assert.match(theme[key], /^#[0-9A-F]{6}$/, `${set.id} ${key}`);
    assert.ok(contrast(theme.text, theme.bg) >= 7, `${set.id}: text on the sheet (${contrast(theme.text, theme.bg).toFixed(1)})`);
    assert.ok(contrast(theme.dim, theme.bg) >= 3, `${set.id}: a hint on the sheet (${contrast(theme.dim, theme.bg).toFixed(1)})`);
    assert.ok(contrast(theme.off, theme.bg) >= 1.8, `${set.id}: a greyed row is still there (${contrast(theme.off, theme.bg).toFixed(1)})`);
    assert.ok(contrast(theme.off, theme.bg) < contrast(theme.dim, theme.bg), `${set.id}: and is fainter than a hint`);
    assert.ok(contrast(theme.danger, theme.bg) >= 3, `${set.id}: a warning row (${contrast(theme.danger, theme.bg).toFixed(1)})`);
    assert.ok(theme.radius >= 0 && theme.radius <= 12);
    const [r, g, b] = rgb(theme.danger);
    assert.ok(r > g + 40 && r > b + 40, `${set.id}: a warning row is red (${theme.danger})`);
    if (theme.light) light += 1; else dark += 1;
  }
  assert.ok(light > 3 && dark > 3, `the sets make both light and dark sheets (${light} light, ${dark} dark)`);
});

test('a translucent field is laid over the panel and made opaque', () => {
  const theme = menuThemeForSet({
    id: 'glass', panel: { colour: 'FFFFFFFF' }, tokens: { 'control.field': 'CC000000', accent: 'FF00FF00' },
    families: { MenuBar: { component: { 'Background.Corners.radius': 30, 'MenuBar.fontFamily': "Geo'rgia" } } },
  });
  assert.equal(theme.bg, '#333333');
  assert.equal(theme.accent, '#00FF00');
  assert.equal(theme.radius, 12, 'a sheet is never rounder than a menu can be');
  assert.equal(theme.font, 'Georgia', 'and a font name is only a name');
});

test('a field too middling to read on is moved until its text reads', () => {
  const theme = menuThemeForSet({
    id: 'mid', panel: { colour: 'FF808080' }, tokens: { 'control.field': 'FF808080' },
    families: { MenuBar: { component: {} } },
  });
  assert.notEqual(theme.bg, '#808080');
  assert.ok(contrast(theme.text, theme.bg) >= 7);
});
