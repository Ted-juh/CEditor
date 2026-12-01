// componentMotion.test.js — the registry of each component's own motion (models/componentMotion.js).
//
// It is what the Animation tab reads to show a control's motion beside its animations and to count it.
// A component the showcase gives a motion section and the registry misses would move with the tab still
// saying it has nothing, which is the gap the registry closes; so would an entry whose section its type
// does not carry, or whose tab the inspector has not got.

import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';

import {
  COMPONENT_MOTION, KEYBOARD_MOTION_GROUPS, LCD_MOTION_GROUPS, PIXEL_MOTION_GROUPS,
  fieldForPath, motionOf, motionSummary, motionTabLabel, settingWords,
} from '../src/CE_Application/models/componentMotion.js';
import { COMPONENT_TYPES, createControl } from '../src/CE_Application/models/componentTypes.js';
import { COMPONENT_PRESETS } from '../src/CE_Application/stores/animationPresetLibrary.js';
import { selectOptions, selectsOffTable } from '../src/CE_Application/utils/inspectorFields.js';

const here = dirname(fileURLToPath(import.meta.url));
const source = (...parts) => readFileSync(join(here, '..', 'src', 'CE_Application', ...parts), 'utf8');

test('each entry: its types carry its section, and its fields are properties of that section', () => {
  for (const entry of COMPONENT_MOTION) {
    assert.ok(entry.types.length, entry.section);
    for (const type of entry.types) {
      assert.ok(COMPONENT_TYPES[type]?.sections?.includes(entry.section), `${type} carries no ${entry.section}`);
      const stored = createControl(type)._children[entry.section];
      const keys = entry.groups.flatMap((group) => group.fields).filter((field) => field.key).map((field) => field.key);
      assert.deepEqual(keys.filter((key) => !(key in stored)), [], `${entry.section} on ${type}`);
      assert.equal(new Set(keys).size, keys.length, `${entry.section} names a field twice`);
    }
    for (const group of entry.groups) assert.deepEqual(selectsOffTable(group.fields), [], `${entry.section} › ${group.title}`);
  }
  assert.equal(new Set(COMPONENT_MOTION.map((entry) => entry.section)).size, COMPONENT_MOTION.length, 'a section listed twice');
});

test('each entry\'s tab is the inspector\'s, by id and by name', () => {
  const panel = source('panels', 'PropertiesPanel.svelte');
  const block = panel.slice(panel.indexOf('const allComponentTabs = ['));
  for (const entry of COMPONENT_MOTION) {
    const tab = block.match(new RegExp(`\\{ id: '${entry.tab}',[^\\n]*label: '([^']*)',\\s*section: '([^']*)'`));
    assert.ok(tab, `the inspector has no ${entry.tab} tab`);
    assert.equal(tab[1], entry.tabLabel, entry.tab);
    assert.equal(tab[2], entry.section, entry.tab);
  }
  assert.equal(motionTabLabel(COMPONENT_MOTION.find((entry) => entry.section === 'Spinner'), createControl('Range')), 'Range');
});

test('every section a built-in preset switches on is in the registry', () => {
  // Knob, Slider and Meter presets also set a few of a part's or the words' settings, or the Behavior's;
  // those are not a component's motion, and the link card names them by their path.
  const shared = new Set(['Behavior', 'Parts', 'Text']);
  const known = new Set(COMPONENT_MOTION.map((entry) => entry.section));
  const missing = new Set();
  for (const { groups } of COMPONENT_PRESETS) {
    for (const { entries } of groups) {
      for (const { preset } of entries) {
        for (const path of Object.keys(preset.fields ?? {})) {
          const section = path.split('.')[0];
          if (!shared.has(section) && !known.has(section)) missing.add(section);
        }
      }
    }
  }
  assert.deepEqual([...missing], []);
});

test('a control\'s motion in words, as the inspector labels it', () => {
  const tabs = createControl('TabContainer');
  assert.deepEqual(motionSummary(tabs), { sections: [{ entry: motionOf(tabs)[0], on: [] }], count: 0 });
  tabs._children.TabContainer.indicator = true;
  tabs._children.TabContainer.demo = 'tour';
  assert.deepEqual(motionSummary(tabs).sections[0].on.map((item) => item.words), ['Slide', 'Demo: Tour']);
  assert.equal(motionSummary(tabs).count, 2);
  // A switch that is on until turned off says so when it is off; a field hidden in this state is not counted.
  const lcd = createControl('LcdDisplay');
  lcd._children.Display.cursorBlink = false;
  lcd._children.Display.animSpeed = 3;        // only shown for a preset animation
  assert.deepEqual(motionSummary(lcd).sections[0].on.map((item) => item.words), ['Cursor Blink off']);
  // A knob has no motion section of its own.
  assert.deepEqual(motionOf(createControl('Knob')), []);
  assert.equal(fieldForPath('TabContainer.indicator').label, 'Slide');
  assert.equal(settingWords('Label.demo', 'type'), 'Demo: Type');
});

/**
 * The three described here rather than drawn from data by the inspector: held to their editors, so the
 * Animation tab says what the inspector says. Each field's key is written by the editor, its label is
 * a label the editor shows, and a select's choices are the editor's.
 */
for (const [name, file, values, groups] of [
  ['LCD', 'DisplayEditor.svelte', 'display', LCD_MOTION_GROUPS],
  ['Pixel Display', 'PixelDisplayEditor.svelte', 'pixel', PIXEL_MOTION_GROUPS],
  ['Keyboard', 'KeyboardEditor.svelte', 'k', KEYBOARD_MOTION_GROUPS],
]) {
  test(`the ${name}'s motion says what its editor says`, () => {
    const editor = source('sections', file);
    for (const field of groups.flatMap((group) => group.fields)) {
      assert.match(editor, new RegExp(`(set|toggle)\\('${field.key}'`), `${file} writes no ${field.key}`);
      assert.ok(editor.includes(`label="${field.label}"`), `${file} shows no label ${field.label} (${field.key})`);
      if (field.kind !== 'select' || field.table) continue;
      // The select or segmented picker bound to the section's key (not an element's or a layout's of
      // the same name): its choices, from its binding to its end.
      const at = editor.search(new RegExp(`value=\\{${values}\\.${field.key} \\?\\? '`));
      assert.notEqual(at, -1, `${file} binds no picker to ${field.key}`);
      const end = editor.slice(at).search(/<\/select>|onchange=\{\(v\)/);
      const chunk = editor.slice(at, at + end);
      const offered = [...chunk.matchAll(/value(?:="|: ')([^"']*)["']/g)].map((match) => match[1]);
      assert.deepEqual(selectOptions(field).map(([value]) => value).sort(), [...new Set(offered)].sort(), `${file} ${field.key}`);
    }
  });
}

test('what Preview and the scenery know of a component\'s motion (utils/motionSources.js) is the registry\'s', async () => {
  const { MOTION_SOURCES, MOTION_AT_REST, movesByItself, withMotionSources } = await import('../src/CE_Application/utils/motionSources.js');
  for (const source of MOTION_SOURCES) {
    const entry = COMPONENT_MOTION.find((candidate) => candidate.section === source.section);
    assert.ok(entry, `${source.section} is in the registry`);
    for (const type of entry.types) assert.ok(source.carries(createControl(type)), `a ${type} carries its ${source.section}`);
    // At its defaults nothing moves; switched on, it does, and the surface tells its Demo whether it may play.
    const control = createControl(entry.types[0]);
    assert.equal(source.moves(control._children[source.section]), false, `${source.section} at rest`);
    const toggle = entry.groups.flatMap((group) => group.fields).find((field) => field.kind === 'toggle' && field.defaultOn === false);
    control._children[source.section][toggle.key] = true;
    assert.equal(source.moves(control._children[source.section]), true, `${source.section} with ${toggle.key} on`);
    const handed = withMotionSources(control, null, false);
    assert.equal(handed.control._children[source.section].__testSignals, false);
    assert.equal(movesByItself(control), source.stillWhenOff === true, `${source.section} keeps its control out of the still ground`);
  }
  assert.deepEqual(Object.keys(MOTION_AT_REST).sort(), ['Frame', 'Image']);
  assert.equal(withMotionSources(createControl('Label'), null, true), null, 'nothing on: handed on as it came');
});
