import test from 'node:test';
import assert from 'node:assert/strict';

import { readFileSync } from 'node:fs';

import {
  needsImageRole,
  resolveAriaLabel,
  resolveTooltip,
  performanceKindOf,
  roleWithNothingToOperate,
} from '../src/CE_Application/utils/coreAccessibility.js';
import { COMPONENT_TYPES, createControl } from '../src/CE_Application/models/componentTypes.js';

// The two Core fields that describe a control in words: a hover tooltip and a screen-reader label.
// Both shipped in the model and in the Core tab with nothing reading them — the element carried no
// `title` at all, and the surface's generated "<name> preview" was written straight over whatever
// the author had typed into the Screen reader box (then labelled A11y).

const core = (patch) => ({ _children: { Core: { name: 'Cutoff', ...patch } } });

test('resolveTooltip returns the authored text, trimmed', () => {
  assert.equal(resolveTooltip(core({ tooltip: '  Filter cutoff  ' })), 'Filter cutoff');
});

test('resolveTooltip returns empty for a control that has none, so no attribute is written', () => {
  // An empty `title` is not the same as no title: it is a tooltip that flashes a blank box.
  assert.equal(resolveTooltip(core({})), '');
  assert.equal(resolveTooltip(core({ tooltip: '   ' })), '');
  assert.equal(resolveTooltip(null), '');
});

test('resolveAriaLabel lets the author win over the surface\'s generated name', () => {
  // The point of the field. The generated name was always there, which is why this reads as a
  // default being preferred rather than as an attribute being missing.
  assert.equal(resolveAriaLabel(core({ screenReaderText: 'Filter cutoff' }), 'Cutoff preview'),
    'Filter cutoff');
});

test('resolveAriaLabel falls back when the author wrote nothing, rather than leaving it nameless', () => {
  assert.equal(resolveAriaLabel(core({}), 'Cutoff preview'), 'Cutoff preview');
  assert.equal(resolveAriaLabel(core({ screenReaderText: '  ' }), 'Cutoff preview'), 'Cutoff preview');
  assert.equal(resolveAriaLabel(null, 'Cutoff preview'), 'Cutoff preview');
});

test('the fallback is the caller\'s, because it differs by element', () => {
  // The control root says "<name> preview"; a spinner's inner input says "<name> value". Both defer
  // to the author, and neither should have to know how the other phrases itself.
  const control = core({ screenReaderText: '' });
  assert.equal(resolveAriaLabel(control, 'Cutoff value'), 'Cutoff value');
  assert.equal(resolveAriaLabel(control, ''), '');
});

test('needsImageRole only where the author wrote a label AND there is no role to displace', () => {
  // `aria-label` on a role-less div is ignored by screen readers, so a name without a role reaches
  // nobody — the same failure as a field nothing reads, one layer down.
  assert.equal(needsImageRole(core({ screenReaderText: 'Section heading' }), ''), true);
  // A control with its own semantics keeps them: the name goes on the slider, not on an image.
  assert.equal(needsImageRole(core({ screenReaderText: 'Section heading' }), 'slider'), false);
  // And no label means nothing to announce, so no role is invented for it either.
  assert.equal(needsImageRole(core({}), ''), false);
  assert.equal(needsImageRole(core({ screenReaderText: '   ' }), ''), false);
  assert.equal(needsImageRole(null, ''), false);
});

// Preview read a control without a Behavior section as a trigger, so a live Label, Meter or Progress
// bar was role="button" with a Tab stop and a hand cursor, and needsImageRole above never reached the
// meter it was written for. 2026-12-08.

test('a control with nothing to operate gets no role, and a container is a group', () => {
  for (const type of ['Background', 'Label', 'Image', 'Shape', 'Meter', 'ProgressBar']) {
    const control = createControl(type);
    assert.equal(control._children.Behavior, undefined, `${type} has no Behavior section to decide it`);
    assert.equal(roleWithNothingToOperate(control), '', type);
  }
  assert.equal(roleWithNothingToOperate(createControl('Group')), 'group');
  assert.equal(roleWithNothingToOperate(createControl('Container')), 'group');
});

test('the rest are left to their Behavior or their renderer, as before', () => {
  // The displays' edit zones take keys, the Tab container switches, the Scroll area scrolls, and the
  // performance controls take the pointer and the keys with no Behavior section at all.
  const left = ['LcdDisplay', 'PixelDisplay', 'TabContainer', 'ScrollArea', 'Keyboard', 'VectorJoystick',
    'Envelope', 'Crossfader', 'Knob', 'Slider', 'Button', 'ToggleButton', 'Combobox', 'TextInput', 'CustomComponent', 'TestBox'];
  for (const type of left) assert.equal(roleWithNothingToOperate(createControl(type)), undefined, type);
  // Every type is one or the other: a type added later is not silently a still one.
  const quiet = Object.keys(COMPONENT_TYPES).filter((type) => roleWithNothingToOperate(createControl(type)) !== undefined);
  assert.deepEqual(quiet.sort(), ['Background', 'Container', 'Group', 'Image', 'Label', 'Meter', 'ProgressBar', 'Shape']);
  // One of the six that has grown a Behavior section is decided by it.
  const grown = createControl('Label');
  grown._children.Behavior = { family: 'trigger' };
  assert.equal(roleWithNothingToOperate(grown), undefined);
  assert.equal(roleWithNothingToOperate(null), undefined);
});

test('a meter its author named is read as an image of that name, not as a button', () => {
  const meter = createControl('Meter', { Core: { screenReaderText: 'Input level' } });
  assert.equal(needsImageRole(meter, roleWithNothingToOperate(meter)), true);
  assert.equal(needsImageRole(createControl('Meter'), roleWithNothingToOperate(createControl('Meter'))), false);
});

test('Preview asks before it reads a missing Behavior as a trigger', () => {
  const source = readFileSync(new URL('../src/CE_Application/editor/PanelPreviewSurface.svelte', import.meta.url), 'utf8');
  const body = source.match(/function previewRoleFor\(control\) \{[\s\S]*?\n  \}\n/)?.[0] ?? '';
  const asked = body.indexOf('roleWithNothingToOperate(control)');
  assert.ok(asked > 0, 'previewRoleFor asks roleWithNothingToOperate');
  assert.ok(asked < body.indexOf("behavior?.family ?? 'trigger'"), 'before the trigger default');
});

// The performance controls have no Behavior section either, so Preview announced each as a button:
// "Lead keys, button". They are surfaces the pointer plays and some take keys, so they keep their Tab
// stop as a group a reader names by its kind. 2026-12-10.

test('a performance control is named by its kind, and every type without a Behavior is decided', () => {
  assert.equal(performanceKindOf(createControl('Keyboard')), 'piano keyboard');
  assert.equal(performanceKindOf(createControl('VectorJoystick')), 'XY pad');
  assert.equal(performanceKindOf(createControl('DrumPads')), 'drum pads');
  assert.equal(performanceKindOf(createControl('PitchWheel')), 'pitch wheel');
  // The Panic is a button and is announced as one; a knob or a label is no performance control.
  for (const type of ['Panic', 'Knob', 'Slider', 'Button', 'Label', 'Meter', 'LcdDisplay']) {
    assert.equal(performanceKindOf(createControl(type)), '', type);
  }
  // Given a Behavior section, its family decides, as for any control.
  const grown = createControl('Keyboard');
  grown._children.Behavior = { family: 'trigger' };
  assert.equal(performanceKindOf(grown), '');
  assert.equal(performanceKindOf(null), '');
  // Every type with no Behavior section is still, a performance control, or one of the few with a
  // role of their own: a type added later is decided here, not announced as a button by default.
  // The Curve Display's is a slider where the keys move its dots, and none where it only shows.
  const own = ['LcdDisplay', 'PixelDisplay', 'MenuBar', 'TabContainer', 'ScrollArea', 'Panic', 'CurveDisplay'];
  const undecided = Object.keys(COMPONENT_TYPES).filter((type) => {
    const control = createControl(type);
    // The Custom component's author decides; the TestBox is internal and never on a panel.
    if (control._children.Behavior || type === 'CustomComponent' || type === 'TestBox') return false;
    return roleWithNothingToOperate(control) === undefined && !performanceKindOf(control) && !own.includes(type);
  });
  assert.deepEqual(undecided, []);
});

test('Preview makes a performance control a group with its kind and its Tab stop', () => {
  const source = readFileSync(new URL('../src/CE_Application/editor/PanelPreviewSurface.svelte', import.meta.url), 'utf8');
  const role = source.match(/function previewRoleFor\(control\) \{[\s\S]*?\n  \}\n/)?.[0] ?? '';
  const kind = role.indexOf("if (performanceKindOf(control)) return 'group';");
  assert.ok(kind > 0, 'previewRoleFor makes it a group');
  assert.ok(kind < role.indexOf("behavior?.family ?? 'trigger'"), 'before the trigger default');
  const stop = source.match(/function previewTabIndexFor\(control\) \{[\s\S]*?\n  \}\n/)?.[0] ?? '';
  assert.match(stop, /if \(performanceKindOf\(control\)\) return 0;/);
  assert.match(source, /previewRoleDescription: performanceKindOf\(control\) \|\| undefined,/);
  const canvas = readFileSync(new URL('../src/CE_Application/editor/CanvasControl.svelte', import.meta.url), 'utf8');
  assert.match(canvas, /aria-roledescription=\{previewInteractive && previewRole \? previewRoleDescription : undefined\}/);
});
