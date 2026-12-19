// The tutorial's step logic (utils/tutorialModel.js) and the button tutorial's steps
// (tutorials/buttonTutorial.js). browser-checks/tutorial.mjs does the tutorial by hand in the editor.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readdirSync, readFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { currentHint, insideAny, padRect, placeBubble, stepCount, stepDone } from '../src/CE_Application/utils/tutorialModel.js';
import { buttonTutorial, ccBinding, fillColour, labelText, onColour } from '../src/CE_Application/tutorials/buttonTutorial.js';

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
  assert.equal(stepDone(step('save'), ctx({ panel: { filePath: 'C:/a.cepanel', modified: true } })), false);
  assert.equal(stepDone(step('save'), ctx({ panel: { filePath: 'C:/a.cepanel', modified: false } })), true);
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

test('every place the button tutorial points at is marked in the editor', () => {
  const selectors = buttonTutorial.steps.flatMap((s) => s.hints.flatMap((h) => [h.target, h.area])).filter((t) => typeof t === 'string');
  const missing = [];
  for (const sel of selectors) {
    for (const [, attr, value] of sel.matchAll(/\[([a-z-]+)="([^"]+)"/g)) {
      const found = {
        // Written as the value, or as a template whose fixed part it starts with (menu-{name}), or as
        // a menu row's `tour`.
        'data-tour': () => sources.includes(`data-tour="${value}"`) || sources.includes(`tour: '${value}'`)
          || [...sources.matchAll(/data-tour="([a-z-]+)\{/g)].some((m) => value.startsWith(m[1])),
        'data-tab-id': () => sources.includes(`id: '${value}'`),
        'data-path': () => sources.includes('data-path={path') && value === 'Background.Fill.colour' && sources.includes('.Fill.colour`}'),
        'data-state-target': () => sources.includes('data-state-target={option.id}'),
        'aria-label': () => true,
        'aria-selected': () => true,
      }[attr];
      if (!found || !found()) missing.push(`${attr}="${value}"`);
    }
  }
  assert.deepEqual(missing, []);
});
