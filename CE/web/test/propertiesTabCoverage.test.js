// propertiesTabCoverage.test.js — every properties tab must have an editor behind it.
//
// This is the test that would have caught the Mouse tab. `allComponentTabs` in
// PropertiesPanel declared a Mouse tab; `sectionEditorLoaders` never registered
// one; SectionRenderer fell through to its `Component: {label}` placeholder;
// and the tab sat in the icon rail for months looking exactly like the other
// forty, opening onto nothing. The Scripts tab had already been removed for
// the same reason — the comment recording that is still in PropertiesPanel —
// so it had happened twice before anything failed.
//
// Nothing detects it at runtime: the placeholder is a legitimate branch, not
// an error, and a tab with no editor renders as calmly as one with. The only
// place the two halves can be compared is here, by reading both files.

import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';

const here = dirname(fileURLToPath(import.meta.url));
const read = (...parts) => readFileSync(join(here, '..', 'src', 'CE_Application', ...parts), 'utf8');

const panelSource = read('panels', 'PropertiesPanel.svelte');
const loaderSource = read('panels', 'sectionEditorLoaders.js');

function componentTabIds() {
  const start = panelSource.indexOf('const allComponentTabs = [');
  assert.notEqual(start, -1, 'allComponentTabs is gone or renamed — this test cannot see the tabs');
  const block = panelSource.slice(start, panelSource.indexOf('\n  ];', start));
  return [...block.matchAll(/\{\s*id:\s*'([a-zA-Z]+)'/g)].map((match) => match[1]);
}

function registeredEditorIds() {
  // Both registries: eager `key: Component,` and lazy `key: () => import(...)`.
  const eager = [...loaderSource.matchAll(/^ {2}([a-zA-Z]+):\s*\w+,/gm)].map((m) => m[1]);
  const lazy = [...loaderSource.matchAll(/^ {2}([a-zA-Z]+):\s*\(\)\s*=>/gm)].map((m) => m[1]);
  return new Set([...eager, ...lazy]);
}

// The keys of one object literal in sectionEditorLoaders.js, in source order and with repeats kept:
// a repeated key is the thing being looked for, and `Object.keys` on the module would have hidden it.
function loaderKeys(name) {
  const start = loaderSource.indexOf(`const ${name} = {`);
  assert.notEqual(start, -1, `${name} is gone or renamed in sectionEditorLoaders.js — this test cannot see it`);
  const block = loaderSource.slice(start, loaderSource.indexOf('\n};', start));
  return [...block.matchAll(/^ {2}([a-zA-Z]+):\s*(?:\(\)\s*=>|\w+,)/gm)].map((m) => m[1]);
}

function panelTabIds() {
  const start = panelSource.indexOf('const panelTabs = [');
  assert.notEqual(start, -1, 'panelTabs is gone or renamed — this test cannot see the panel tabs');
  const block = panelSource.slice(start, panelSource.indexOf('\n  ];', start));
  return [...block.matchAll(/\{\s*id:\s*'([a-zA-Z]+)'/g)].map((match) => match[1]);
}

// Editors registered under an id no rail tab has, because another editor mounts them itself. Each
// needs its reason; none does today (CustomReactEditor embeds the States, Bindings and Animations
// editors by import, and those keep tabs of their own for every other control).
const EMBEDDED_ONLY = {};

test('every component tab has a section editor registered', () => {
  const tabs = componentTabIds();
  const registered = registeredEditorIds();

  assert.ok(tabs.length > 20, `only found ${tabs.length} tabs — the parse is probably wrong`);

  const orphans = tabs.filter((id) => !registered.has(id));
  assert.deepEqual(orphans, [],
    `these tabs open onto SectionRenderer's "Component: …" placeholder: ${orphans.join(', ')}. `
    + 'Either register an editor in sectionEditorLoaders.js or remove the tab — a tab with '
    + 'nothing behind it reads as a broken feature, not as an absent one.');
});

test('the mouse tab in particular is wired', () => {
  // Named explicitly because it is the one that was broken, and because a
  // future refactor that drops it should have to delete this line and think.
  assert.ok(componentTabIds().includes('mouse'), 'the Mouse tab is gone from PropertiesPanel');
  assert.ok(registeredEditorIds().has('mouse'), 'the Mouse tab has no editor again');
});

// The converse, and the one that would have caught the showcase's motion sections. Seven editors
// (Label, Combobox, TextInput, Spinner, Progress, Image, Frame) were registered with no tab asking
// for them, so their Motion fields could be set only by applying a preset. The Label's was worse:
// it sat under `label`, the key the slider's Labels tab already had, and the later of two repeated
// keys in an object literal is the only one there is. Neither half of the pair is visible from the
// running app: an editor nobody asks for is never loaded, and a shadowed key is simply absent.
test('every registered editor is some tab\'s, and no loader key is repeated', () => {
  const componentTabs = new Set(componentTabIds());
  const panelTabs = new Set(panelTabIds());

  for (const name of ['PANEL_EDITORS', 'EAGER_COMPONENT_EDITORS', 'LAZY_COMPONENT_LOADERS']) {
    const keys = loaderKeys(name);
    assert.ok(keys.length > 0, `found no keys in ${name} — the parse is probably wrong`);
    const repeated = keys.filter((key, index) => keys.indexOf(key) !== index);
    assert.deepEqual(repeated, [],
      `${name} names ${repeated.join(', ')} more than once; only the last of each is registered, `
      + 'so the editor under the earlier one can never load. Give it an id of its own.');

    const tabs = name === 'PANEL_EDITORS' ? panelTabs : componentTabs;
    const unasked = keys.filter((key) => !tabs.has(key) && !(name !== 'PANEL_EDITORS' && key in EMBEDDED_ONLY));
    assert.deepEqual(unasked, [],
      `${name} registers ${unasked.join(', ')}, and no ${name === 'PANEL_EDITORS' ? 'panel' : 'component'} tab `
      + 'asks for it: the editor is unreachable from the inspector. Add a tab in PropertiesPanel.svelte, '
      + 'or, if another editor mounts it, list it in EMBEDDED_ONLY here with the reason.');
  }
});

test('the seven motion sections the showcase added each have their tab', () => {
  // Named, like the mouse tab above, because these are the ones that were missing.
  const tabs = componentTabIds();
  const block = panelSource.slice(panelSource.indexOf('const allComponentTabs = ['));
  for (const [id, section] of [['labelmotion', 'Label'], ['combobox', 'Combobox'], ['textinput', 'TextInput'],
    ['spinner', 'Spinner'], ['progress', 'Progress'], ['image', 'Image'], ['frame', 'Frame']]) {
    assert.ok(tabs.includes(id), `no ${id} tab: the ${section} section's Motion fields cannot be opened`);
    assert.match(block, new RegExp(`id: '${id}',[^\\n]*section: '${section}'`), `the ${id} tab does not show for the ${section} section`);
  }
});
