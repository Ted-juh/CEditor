// The tutorial's step logic (utils/tutorialModel.js) and the button tutorial's steps
// (tutorials/buttonTutorial.js). browser-checks/tutorial.mjs does the tutorial by hand in the editor.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readdirSync, readFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { currentHint, insideAny, padRect, placeBubble, stepCount, stepDone } from '../src/CE_Application/utils/tutorialModel.js';
import { buttonTutorial, ccBinding, fillColour, labelText, onColour } from '../src/CE_Application/tutorials/buttonTutorial.js';
import { DOCK_STAGES, dockStage, dockTour } from '../src/CE_Application/tutorials/dockTour.js';
import { knobValue, parameterBinding, synthTutorial } from '../src/CE_Application/tutorials/synthTutorial.js';
import { manualTutorial } from '../src/CE_Application/tutorials/manualTutorial.js';
import { newestValueScript, scriptTutorial } from '../src/CE_Application/tutorials/scriptTutorial.js';

const SRC = path.join(path.dirname(fileURLToPath(import.meta.url)), '../src/CE_Application');

test('a step points at its later clicks first, and at what is on screen', () => {
  const step = {
    hints: [
      { target: '#create', text: 'Create' },
      { target: '#row', text: 'Row' },
      { target: '#menu', text: 'Menu' },
    ],
  };
  const on = (...ids) => ({ find: (sel) => (ids.includes(sel) ? { id: sel } : null) });
  assert.equal(currentHint(step, on('#menu')).text, 'Menu');
  assert.equal(currentHint(step, on('#menu', '#row')).text, 'Row');
  assert.equal(currentHint(step, on('#menu', '#row', '#create')).text, 'Create');
  assert.equal(currentHint(step, on()), null);
});

test('a hint can wait for a condition, name its target from the context, and light more than it rings', () => {
  const step = {
    hints: [
      { when: (ctx) => !ctx.ready, target: '#tab', text: 'Open the tab' },
      { target: (ctx) => `#${ctx.id}`, area: '#panel', text: 'Here' },
    ],
  };
  const find = (sel) => ({ '#tab': 't', '#c1': 'c', '#panel': 'p' })[sel] ?? null;
  assert.equal(currentHint(step, { ready: false, id: 'c1', find }).text, 'Open the tab');
  const hint = currentHint(step, { ready: true, id: 'c1', find });
  assert.equal(hint.element, 'c');
  assert.equal(hint.areaElement, 'p');
  // A hint with no target at all is a sentence on its own.
  assert.equal(currentHint({ hints: [{ text: 'Just read this' }] }, { find }).text, 'Just read this');
  // A target that throws or names nothing is passed over, never an error.
  assert.equal(currentHint({ hints: [{ target: () => { throw new Error('x'); }, text: 'a' }, { target: '#tab', text: 'b' }] }, { find }).text, 'b');
});

test('a step that throws is not done', () => {
  assert.equal(stepDone({ done: () => { throw new Error('no control yet'); } }, {}), false);
  assert.equal(stepDone({ done: () => true }, {}), true);
  assert.equal(stepDone({}, {}), false);
});

test('the bubble sits beside the target, beside its whole panel, or in the middle', () => {
  const viewport = { width: 1400, height: 900 };
  const bubble = { width: 320, height: 160 };
  assert.equal(placeBubble({ x: 100, y: 300, width: 40, height: 40 }, bubble, viewport).side, 'right');
  assert.equal(placeBubble({ x: 1300, y: 300, width: 40, height: 40 }, bubble, viewport).side, 'left');
  // A target in Properties: the bubble goes left of the whole panel, not over the fields beside it.
  const zone = { x: 960, y: 60, width: 440, height: 800 };
  const left = placeBubble({ x: 1240, y: 400, width: 240, height: 30 }, bubble, viewport, 16, 8, zone);
  assert.equal(left.side, 'left');
  assert.ok(left.x + bubble.width <= zone.x, `${left.x}`);
  // No room either side: below, and always inside the window.
  const wide = placeBubble({ x: 20, y: 40, width: 1360, height: 30 }, bubble, viewport);
  assert.equal(wide.side, 'below');
  // A hint can ask for a side, and gets it where it fits.
  assert.equal(placeBubble({ x: 100, y: 300, width: 40, height: 40 }, bubble, viewport, 16, 8, null, 'below').side, 'below');
  assert.equal(placeBubble({ x: 100, y: 800, width: 40, height: 40 }, bubble, viewport, 16, 8, null, 'below').side, 'right');
  const centre = placeBubble(null, bubble, viewport);
  assert.deepEqual([centre.side, centre.x, centre.y], ['centre', 540, 370]);
});

test('the lit area takes clicks, with a little room round it', () => {
  const rect = padRect({ x: 10, y: 10, width: 20, height: 20 }, 6);
  assert.deepEqual(rect, { x: 4, y: 4, width: 32, height: 32 });
  assert.equal(insideAny({ x: 5, y: 5 }, [rect]), true);
  assert.equal(insideAny({ x: 40, y: 40 }, [rect, null]), false);
  assert.equal(stepCount(2, [1, 2, 3, 4]), 'Step 3 of 4');
});

// The button tutorial.
const toggle = (patch = {}) => ({
  _children: {
    Core: { id: 'T1', controlType: 'ToggleButton' },
    Text: { content: patch.label ?? 'Toggle' },
    Background: { _children: { Fill: { colour: patch.fill ?? '{surface}' } } },
    States: { _children: { Selected: { patches: { component: { 'Background.Fill.colour': patch.on ?? '{surface.checked}' } } } } },
    DeviceBindings: { bindings: patch.bindings ?? [] },
  },
});
const step = (id) => buttonTutorial.steps.find((s) => s.id === id);
const ctx = (over = {}) => ({ find: () => null, baseline: { fill: '{surface}', on: '{surface.checked}' }, ...over });

test('the button tutorial: ten steps, each done by what the person did', () => {
  assert.deepEqual(buttonTutorial.steps.map((s) => s.id), ['panel', 'insert', 'label', 'colour', 'on-colour', 'bind', 'try', 'monitor', 'save', 'export']);
  assert.equal(stepDone(step('panel'), ctx({ panel: { id: 'p' }, panelActive: false })), false);
  assert.equal(stepDone(step('panel'), ctx({ panel: { id: 'p' }, panelActive: true })), true);
  assert.equal(stepDone(step('insert'), ctx()), false);
  assert.equal(stepDone(step('insert'), ctx({ control: toggle() })), true);
  // Named: not empty, and not the name it came with.
  assert.equal(stepDone(step('label'), ctx({ control: toggle() })), false);
  assert.equal(stepDone(step('label'), ctx({ control: toggle({ label: '  ' }) })), false);
  assert.equal(stepDone(step('label'), ctx({ control: toggle({ label: 'Hold' }) })), true);
  // Coloured: changed from what it was when the step began.
  assert.equal(stepDone(step('colour'), ctx({ control: toggle() })), false);
  assert.equal(stepDone(step('colour'), ctx({ control: toggle({ fill: 'FF2D6CDF' }) })), true);
  assert.equal(stepDone(step('on-colour'), ctx({ control: toggle({ fill: 'FF2D6CDF' }) })), false);
  assert.equal(stepDone(step('on-colour'), ctx({ control: toggle({ on: 'FFF5B83D' }) })), true);
  // Bound: a raw CC with a controller; a binding left on controller 0 or a profile parameter is not it.
  assert.equal(stepDone(step('bind'), ctx({ control: toggle({ bindings: [{ kind: 'deviceParameter', parameterId: '' }] }) })), false);
  assert.equal(stepDone(step('bind'), ctx({ control: toggle({ bindings: [{ kind: 'midiControl', message: 'cc', controller: 0 }] }) })), false);
  assert.equal(stepDone(step('bind'), ctx({ control: toggle({ bindings: [{ kind: 'midiControl', message: 'cc', controller: 64 }] }) })), true);
  // Tried: on, in Preview.
  assert.equal(stepDone(step('try'), ctx({ previewOn: true, session: { checked: false } })), false);
  assert.equal(stepDone(step('try'), ctx({ previewOn: true, session: { checked: true } })), true);
  // Saved: a file, and nothing changed since.
  assert.equal(stepDone(step('save'), ctx({ panel: { filePath: 'C:/a.conspire', modified: true } })), false);
  assert.equal(stepDone(step('save'), ctx({ panel: { filePath: 'C:/a.conspire', modified: false } })), true);
  // The MIDI step and the last one go on by a button.
  assert.deepEqual([step('monitor').manual, step('export').manual], ['Next', 'Finish']);
  assert.equal([labelText, fillColour, onColour, ccBinding].every((fn) => fn(null) !== undefined), true);
});

test('the on colour is set on the Selected state, then the tabs go back to the button itself', () => {
  let base = false;
  step('on-colour').after({ editButtonItself: () => { base = true; } });
  assert.equal(base, true);
});

/** Every .svelte and .js file under src/CE_Application, read once. */
const sources = (() => {
  const out = [];
  const walk = (dir) => {
    for (const entry of readdirSync(dir, { withFileTypes: true })) {
      const full = path.join(dir, entry.name);
      if (entry.isDirectory()) walk(full);
      else if (/\.(svelte|js)$/.test(entry.name) && !full.includes(`${path.sep}tutorials${path.sep}`)) out.push(readFileSync(full, 'utf8'));
    }
  };
  walk(SRC);
  return out.join('\n');
})();

test('every place the tutorials point at is marked in the editor', () => {
  const dockTools = DOCK_STAGES.flatMap((stage) => stage.tools.map((t) => `[data-tour="dock-tab-${t.id}"]`));
  const selectors = [...buttonTutorial.steps, ...dockTour.steps, ...synthTutorial.steps, ...manualTutorial.steps, ...scriptTutorial.steps].flatMap((s) => s.hints.flatMap((h) => [h.target, h.area]))
    .filter((t) => typeof t === 'string').concat(dockTools);
  // The part a template fills in names something: a tab or group id, a component type, a menu.
  const named = (part) => [`id: '${part}'`, `type: '${part}'`, `    ${part}: [`].some((form) => sources.includes(form));
  const missing = [];
  for (const sel of selectors) {
    for (const [, attr, value] of sel.matchAll(/\[([a-z-]+)="([^"]+)"/g)) {
      const found = {
        // Written as the value, or as a template whose fixed part it starts with (menu-{name}), or as
        // a menu row's `tour`.
        'data-tour': () => sources.includes(`data-tour="${value}"`) || sources.includes(`tour: '${value}'`) || sources.includes(`tour="${value}"`)
          || [...sources.matchAll(/data-tour="([a-z-]+)\{/g)].some((m) => value.startsWith(m[1]) && named(value.slice(m[1].length))),
        'data-tab-id': () => sources.includes(`id: '${value}'`),
        'data-path': () => sources.includes('data-path={path') && value === 'Background.Fill.colour' && sources.includes('.Fill.colour`}'),
        'data-state-target': () => sources.includes('data-state-target={option.id}'),
        'data-tour-zone': () => sources.includes(`data-tour-zone="${value}"`),
        'data-tour-tab': () => sources.includes('data-tour-tab="{tab.tabType}:{tab.id}"'),
        'aria-label': () => true,
        role: () => true,
        'aria-selected': () => true,
      }[attr];
      if (!found || !found()) missing.push(`${attr}="${value}"`);
    }
  }
  assert.deepEqual(missing, []);
});

test('the dock tour: every tool of the dock outside the designer, in five stages, each said once', () => {
  const ids = DOCK_STAGES.flatMap((stage) => stage.tools.map((t) => t.id));
  assert.equal(ids.length, new Set(ids).size);
  // The dock's own list, less the three the Component Designer adds.
  const panel = readFileSync(path.join(SRC, 'panels/DisplayPanel.svelte'), 'utf8');
  const dock = [...panel.matchAll(/\{ id: '([a-z0-9]+)',\s+label: '[^']+',\s+icon: [A-Za-z0-9]+(, designerOnly: true)? \}/g)]
    .filter((m) => !m[2]).map((m) => m[1]);
  assert.deepEqual([...ids].sort(), [...dock].sort());
  assert.deepEqual(dockTour.steps.map((s) => s.id), ['panel', 'open', 'look', 'layout', 'special', 'midi', 'check', 'beside']);
});

test('a stage rings its tools in turn, and says what the open one is for', () => {
  const stage = dockStage({ id: 's', title: 'S', text: '', tools: [
    { id: 'a', label: 'A', says: 'A does this.' },
    { id: 'b', label: 'B', says: 'B does that.' },
  ] });
  const find = (sel) => sel;
  const at = (dockTab, visited, dockOpen = true) => currentHint(stage, { find, dockOpen, dockTab, visited: new Set(visited) });
  assert.equal(at('', [], false).text, 'Open the dock again.');
  assert.deepEqual([at('x', []).selector, at('x', []).text], ['[data-tour="dock-tab-a"]', 'Open A.']);
  assert.deepEqual([at('a', ['a']).selector, at('a', ['a']).text], ['[data-tour="dock-tab-b"]', 'A does this. Open B.']);
  assert.deepEqual([at('b', ['a', 'b']).selector, at('b', ['a', 'b']).text], ['[data-tour="dock-tab-b"]', 'B does that. Try it if you like, then click Next.']);
  assert.equal(stage.manual, 'Next');
  // Every tool's words end in a full stop, and none is left empty.
  for (const tool of DOCK_STAGES.flatMap((s) => s.tools)) assert.match(tool.says, /^\S.*\.$/, tool.id);
});

test('Connect your synth: each step done by what the person did', () => {
  const st = (id) => synthTutorial.steps.find((x) => x.id === id);
  const knob = (bindings = []) => ({ _children: { Core: { id: 'K', controlType: 'Knob' }, DeviceBindings: { bindings } } });
  const at = (over = {}) => ({ find: () => null, baseline: { profileId: 'generic-cc-dpd', knobValue: null }, ...over });
  assert.deepEqual(synthTutorial.steps.map((x) => x.id), ['panel', 'knob', 'output', 'input', 'profile', 'bind', 'dryrun', 'turn', 'sync']);
  assert.equal(stepDone(st('panel'), at({ anyPanel: true })), true);
  assert.equal(stepDone(st('knob'), at({ knob: knob() })), true);
  // A port that reaches something, not Preview Only or no input.
  assert.equal(stepDone(st('output'), at({ mapping: { midiDestination: { id: 'previewOnly' } } })), false);
  assert.equal(stepDone(st('output'), at({ mapping: { midiDestination: { id: 'out-1' } } })), true);
  assert.equal(stepDone(st('input'), at({ mapping: { midiInput: { id: 'none' } } })), false);
  assert.equal(stepDone(st('input'), at({ mapping: { midiInput: { id: 'in-1' } } })), true);
  // A profile other than the one in use as the step began.
  assert.equal(stepDone(st('profile'), at({ mapping: { profileId: 'generic-cc-dpd' } })), false);
  assert.equal(stepDone(st('profile'), at({ mapping: { profileId: 'roland-gaia-sh01' } })), true);
  // Bound to a parameter, then sending.
  assert.equal(stepDone(st('bind'), at({ knob: knob([{ kind: 'deviceParameter', parameterId: '' }]) })), false);
  const bound = knob([{ kind: 'deviceParameter', parameterId: 'cutoff', dryRun: true }]);
  assert.equal(stepDone(st('bind'), at({ knob: bound })), true);
  assert.equal(stepDone(st('dryrun'), at({ knob: bound })), false);
  assert.equal(stepDone(st('dryrun'), at({ knob: knob([{ kind: 'deviceParameter', parameterId: 'cutoff', dryRun: false }]) })), true);
  assert.equal(parameterBinding(bound).parameterId, 'cutoff');
  // Turned in Preview: a value the hand set, other than the one it began at.
  assert.equal(knobValue(null), null);
  assert.equal(knobValue({ valueOverrideEnabled: false, currentValueOverrideEnabled: false }), null);
  assert.equal(stepDone(st('turn'), at({ previewOn: true, knobSession: { valueOverrideEnabled: true, valueOverride: 0.6 } })), true);
  assert.equal(stepDone(st('turn'), at({ previewOn: false, knobSession: { valueOverrideEnabled: true, valueOverride: 0.6 } })), false);
  assert.equal(st('sync').manual, 'Finish');
});

test('A device profile from a manual: each step read from what the Designer shows', () => {
  const st = (id) => manualTutorial.steps.find((x) => x.id === id);
  // What is on screen, as the layer's find gives it.
  const at = (...shown) => ({ find: (sel) => (shown.includes(sel) ? { textContent: '' } : null) });
  assert.deepEqual(manualTutorial.steps.map((x) => x.id), ['designer', 'screen', 'open', 'chart', 'start', 'format', 'capture', 'ask', 'save']);
  assert.equal(stepDone(st('designer'), at('[data-tour="dpd-manual"]')), true);
  assert.equal(stepDone(st('screen'), at('[data-tour="dpd-manual"]')), false);
  assert.equal(stepDone(st('screen'), at('[data-tour="dpd-manual"].active')), true);
  assert.equal(stepDone(st('open'), at('.screen.active .mi-file')), true);
  assert.equal(stepDone(st('start'), at('[data-tour="manual-verify"]')), true);
  // A manual with no message format has nothing to add: the step is done; one with it, once it is added.
  assert.equal(stepDone(st('format'), at()), true);
  assert.equal(stepDone(st('format'), at('[data-tour="manual-format"]')), false);
  assert.equal(stepDone(st('format'), at('[data-tour="manual-format"]', '[data-tour="manual-verify-format"]')), true);
  assert.equal(stepDone(st('capture'), at('[data-tour="dpd-capture"].active')), true);
  const saved = { find: (sel) => (sel === '.stagefoot .ft' ? { textContent: 'Editing … · Saved ✓' } : null) };
  assert.equal(stepDone(st('save'), saved), true);
  assert.equal(stepDone(st('save'), at()), false);
  // The chart step: reading, then a scan's pages to choose, then the rows, else a word on its own.
  assert.equal(currentHint(st('chart'), at('[data-tour="manual-rows"]')).selector, '[data-tour="manual-rows"]');
  assert.equal(currentHint(st('chart'), at('[data-tour="manual-pictures"]', '[data-tour="manual-rows"]')).selector, '[data-tour="manual-pictures"]');
  assert.match(currentHint(st('chart'), at()).text, /^No rows were found/);
  assert.deepEqual([st('chart').manual, st('ask').manual], ['Next', 'Next']);
});

test('Your first script: each step done by what the person did', () => {
  const st = (id) => scriptTutorial.steps.find((x) => x.id === id);
  const knob = { _children: { Core: { id: 'K', name: 'Cutoff', controlType: 'Knob' } } };
  const at = (over = {}) => ({ find: () => null, knob, baseline: { valueScripts: 0, knobValue: null }, ...over });
  assert.deepEqual(scriptTutorial.steps.map((x) => x.id), ['panel', 'knob', 'open', 'new', 'attach', 'write', 'trust', 'back', 'try', 'trace']);
  assert.equal(stepDone(st('open'), at({ tab: { type: 'panel' } })), false);
  assert.equal(stepDone(st('open'), at({ tab: { type: 'script' } })), true);
  // A new value script, counted from what the panel had as the step began.
  const one = [{ event: 'onValueChanged', target: '*', source: 'function onValueChanged(value)\nend' }];
  assert.equal(stepDone(st('new'), at({ scripts: one, baseline: { valueScripts: 1 } })), false);
  assert.equal(stepDone(st('new'), at({ scripts: one })), true);
  // Attached to the knob by its name, in any case; the newest value script is the one read.
  assert.equal(stepDone(st('attach'), at({ scripts: one })), false);
  assert.equal(stepDone(st('attach'), at({ scripts: [...one, { event: 'onValueChanged', target: 'cutoff' }] })), true);
  assert.equal(newestValueScript([{ event: 'onClick' }, { event: 'onValueChanged', name: 'a' }, { event: 'onValueChanged', name: 'b' }]).name, 'b');
  // Written: a log call in it, in any language.
  assert.equal(stepDone(st('write'), at({ scripts: one })), false);
  assert.equal(stepDone(st('write'), at({ scripts: [{ event: 'onValueChanged', source: 'function onValueChanged(v) { log(v); }' }] })), true);
  // Trusted once the question is gone; back on the panel; the knob turned in Preview.
  assert.equal(stepDone(st('trust'), { find: (sel) => (sel === '[data-tour="scripts-trust"]' ? {} : null) }), false);
  assert.equal(stepDone(st('trust'), at()), true);
  assert.equal(stepDone(st('back'), at({ tab: { type: 'panel' } })), true);
  assert.equal(stepDone(st('try'), at({ previewOn: true, knobSession: { valueOverrideEnabled: true, valueOverride: 0.4 } })), true);
  // The code to type is shown in the box, in Lua as the new script starts.
  assert.match(st('write').hints[0].code, /log\("The knob is at " \.\. value\)/);
  // Preview is stopped before the knob is selected: a click in Preview plays it.
  const open = (over) => currentHint(st('open'), { find: (sel) => sel, knob, frontPanelId: 'p1', ...over });
  assert.match(open({ tab: { type: 'panel' }, previewOn: true }).text, /^Stop Preview/);
  assert.equal(open({ tab: { type: 'scripts' } }).selector, '[data-tour-tab="panel:p1"]');
});
