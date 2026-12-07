// scriptComponents.test.js — ce.components: reading one, and hearing back from it (design doc §44).
//
// The module was 229 members and every one of them was a WRITE that returned `undefined`. Three
// consequences, and this file pins the fix for each:
//
//  1. A script could set the arpeggiator's pattern and could not ask what it was, so "next pattern"
//     needed a shadow copy in `state` — which desyncs the moment somebody touches the control.
//  2. Success, "already that way", an unknown value, an index past the end of a list and a control
//     of the wrong type were all the same answer: nothing.
//  3. An `item` verb could edit element N of a list, nothing said how many there were, and nothing
//     could add or remove one — the canvas could grow these lists and a script could not.
//
// componentEnums.test.js covers the other half of the phase (the values a verb may offer). This one
// is behaviour, driven against real controls built by the app's own createControl.

import test from 'node:test';
import assert from 'node:assert/strict';
import { get } from 'svelte/store';

import { scriptApiForTesting, resetScriptStateForTesting } from '../src/CE_Application/scripting/panelRuntime.js';
import { scriptTrace, clearScriptTrace } from '../src/CE_Application/stores/scriptConsole.js';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { panels, activePanelId } from '../src/CE_Application/stores/panels.js';
import {
  COMPONENT_FAMILIES, COMPONENT_VERBS, LIST_KINDS,
} from '../src/CE_Application/scripting/componentVerbs.js';
import { MEMBER_BY_ID, memberPath } from '../src/CE_Application/scripting/panelApi.js';
import {
  componentListWithElement, componentListWithoutElement, uniqueElementId,
} from '../src/CE_Application/utils/componentElements.js';
import { envelopePointAdded, envelopePointRemoved } from '../src/CE_Application/utils/envelopeLayout.js';
import { toggleMute } from '../src/CE_Application/utils/arpLayout.js';

/** The component type each family drives, so a test can build one. */
const TYPE_FOR_SECTION = {
  Arp: 'Arp', ChordPad: 'ChordPad', NoteRibbon: 'NoteRibbon', DrumPads: 'DrumPads',
  Turing: 'Turing', Looper: 'Looper', Orbit: 'Orbit', Kinetic: 'Kinetic',
  Constellation: 'Constellation', Timbre: 'Timbre', Router: 'Router', Macro: 'Macro',
  Matrix: 'Matrix', Constraint: 'Constraint', Envelope: 'Envelope', Ribbon: 'Ribbon',
  Crossfader: 'Crossfader', Joystick: 'VectorJoystick', Meter: 'Meter', Transport: 'Transport',
  Panic: 'Panic', Display: 'LcdDisplay', Pixel: 'PixelDisplay',
  TabContainer: 'TabContainer', Listbox: 'Listbox', StepSequencer: 'StepSequencer',
  Keyboard: 'Keyboard', Numpad: 'Numpad', ScrollArea: 'ScrollArea',
  Shape: 'Shape', MenuBar: 'MenuBar', Curve: 'CurveDisplay',
};

/** A panel carrying one control per family, and an api with every component module declared. */
function withEveryComponent(fn) {
  const controls = COMPONENT_FAMILIES.map((fam) =>
    createControl(TYPE_FOR_SECTION[fam.section], { name: fam.id }));
  panels.set([{
    id: 'p', name: 'P', controls,
    scripting: { modules: ['ce.core', ...COMPONENT_FAMILIES.map((f) => `ce.components.${f.id}`)] },
  }]);
  activePanelId.set('p');
  try { return fn(scriptApiForTesting('', 'component-script'), controls); } finally {
    panels.set([]);
  }
}

const verbId = (family, name) =>
  COMPONENT_VERBS.find((v) => v.family === family && v.v === name)?.id;

/* ------------------------------------------------------------------------ the contract */

test('every family gained a read, and the list families the other four', () => {
  for (const fam of COMPONENT_FAMILIES) {
    const read = verbId(fam.id, 'read');
    assert.ok(read, `${fam.id} has no read`);
    assert.equal(memberPath(read), `ce.components.${fam.id}.read`);
    assert.ok(MEMBER_BY_ID[read], `${read} is not declared`);

    const hasList = fam.verbs.some((v) => LIST_KINDS.includes(v.k) && !v.clear);
    for (const name of ['size', 'fill']) {
      assert.equal(Boolean(verbId(fam.id, name)), hasList,
        `${fam.id}.${name} should exist iff the family has a list`);
    }
    // insert/remove need an element TEMPLATE, so they only apply to `item` lists. A `cell` or
    // `line` list is fixed-length and sized by a verb of its own — and an `item` list can be in
    // that position too and say so with `fixed`: the Drum Pads' overrides are sized by rows x cols.
    const growable = fam.verbs.some((v) => v.k === 'item' && !v.fixed);
    for (const name of ['insert', 'remove']) {
      assert.equal(Boolean(verbId(fam.id, name)), growable,
        `${fam.id}.${name} should exist iff the family has an item list`);
    }
  }
});

test('the five hand-written families gained a read too', () => {
  for (const [id, path] of [
    ['splitRead', 'ce.components.split.read'], ['phraseRead', 'ce.components.phrase.read'],
    ['recorderRead', 'ce.components.recorder.read'], ['harmonyRead', 'ce.components.harmony.read'],
    ['setlistRead', 'ce.components.setlist.read'],
  ]) {
    assert.ok(MEMBER_BY_ID[id], `${id} is not declared`);
    assert.equal(memberPath(id), path);
  }
});

/* ------------------------------------------------------------------ what a verb reports */

test('a verb says whether the component now holds what was asked', () => {
  withEveryComponent((api) => {
    assert.equal(api.arpPattern('arp', 'downup'), true, 'written');
    assert.equal(api.arpPattern('arp', 'downup'), true, 'already that way is still success');
    assert.equal(api.arpPattern('arp', 'converge'), false, 'a pattern the component does not have');
    assert.equal(api.arpRead('arp', 'pattern'), 'downup', '…and it did not write it');
    assert.equal(api.arpPattern('arp', 'chord'), true, 'one it does have, and used to refuse');
  });
});

test('"already that way" is success, which is the distinction the return value exists for', () => {
  withEveryComponent((api) => {
    // The failure this prevents: `if not verb(...) then warn() end` firing because the component
    // was already correct. A clamp that lands on the current value is the same case.
    api.arpOctaves('arp', 6);
    assert.equal(api.arpOctaves('arp', 6), true);
    assert.equal(api.arpOctaves('arp', 99), true, 'clamped to 6, which it already was');
    assert.equal(api.arpOctaves('arp', 'banana'), false, 'not a number at all');
  });
});

test('an index past the end of a list is refused, not silently ignored', () => {
  withEveryComponent((api) => {
    const nodes = api.orbitSize('orbit', 'node');
    assert.ok(nodes > 0);
    assert.equal(api.orbitNode('orbit', nodes, false), true);
    assert.equal(api.orbitNode('orbit', nodes + 1, false), false);
    assert.equal(api.orbitNode('orbit', 0, false), false, '0 is not an index; these are 1-based');
  });
});

test('a target of the wrong type, or no target at all, is refused', () => {
  withEveryComponent((api) => {
    assert.equal(api.arpPattern('orbit', 'up'), false);
    assert.equal(api.arpPattern('nothing-here', 'up'), false);
    assert.equal(api.arpRead('orbit'), undefined);
  });
});

test('the five hand-written families report the same three outcomes', () => {
  withEveryComponent((api, controls) => {
    const set = createControl('Setlist', { name: 'set' });
    const harm = createControl('Harmoniser', { name: 'harm' });
    panels.update((all) => { all[0].controls = [...controls, set, harm]; return all; });
    panels.update((all) => {
      all[0].scripting.modules.push('ce.components.setlist', 'ce.components.harmony');
      return all;
    });
    const a = scriptApiForTesting('', 'component-script');
    assert.equal(a.setlistWrap('set', true), true);
    assert.equal(a.setlistWrap('set', true), true, 'already that way');
    assert.equal(a.setlistGoto('set', 'no-such-scene'), false);
    assert.equal(a.harmonyOutOfKey('harm', 'mute'), true, 'a value the engine has');
    assert.equal(a.harmonyOutOfKey('harm', 'skip'), false, 'the value the docs used to name');
  });
});

/* ------------------------------------------------------------------------ read */

test('read gives back what the verbs set, by the names the verbs use', () => {
  withEveryComponent((api) => {
    api.arpSync('arp', true);
    api.arpDivision('arp', '1/8D');
    // `sync`, not `syncToTransport`: the read is in the writers' vocabulary, which is the whole
    // reason it is not just ce.core.get on the section.
    assert.equal(api.arpRead('arp', 'sync'), true);
    assert.equal(api.arpRead('arp', 'division'), '1/8D');
    const all = api.arpRead('arp');
    assert.equal(all.sync, true);
    assert.equal(all.division, '1/8D');
    assert.equal(all.syncToTransport, undefined, 'the model field name is not the verb name');
  });
});

test('read of an indexed verb is the whole list, and of one element is one value', () => {
  withEveryComponent((api) => {
    const radii = api.orbitRead('orbit', 'nodeRadius');
    assert.ok(Array.isArray(radii) && radii.length > 1);
    assert.equal(api.orbitRead('orbit', 'nodeRadius', 1), radii[0], '1-based, as everywhere else');
    assert.equal(api.orbitRead('orbit', 'nodeRadius', 0), undefined);
    assert.equal(api.orbitRead('orbit', 'nodeRadius', radii.length + 1), undefined);
  });
});

test('read undoes the one-lower storage of a 1-based verb', () => {
  withEveryComponent((api) => {
    // `sustain` is written 1-based and stored one lower. A read that handed back the stored number
    // would be a different number from the one the script wrote.
    api.envelopeSustain('envelope', 3);
    assert.equal(api.envelopeRead('envelope', 'sustain'), 3);
  });
});

test('read of an xy verb answers under the names it takes', () => {
  withEveryComponent((api) => {
    api.joystickMove('joystick', 0.25, 0.75);
    assert.deepEqual(api.joystickRead('joystick', 'move'), { x: 0.25, y: 0.75 });
  });
});

test('a grid reads back as rows of columns, the shape it is addressed in', () => {
  withEveryComponent((api) => {
    api.matrixClear('matrix');
    api.matrixCell('matrix', 2, 3, 0.5);
    const grid = api.matrixRead('matrix', 'cell');
    const { rows, cols } = api.matrixSize('matrix', 'cell');
    assert.equal(grid.length, rows);
    assert.equal(grid[0].length, cols);
    assert.equal(grid[1][2], 0.5);
    assert.equal(api.matrixRead('matrix', 'cell', 2, 3), 0.5);
  });
});

test('read names the verbs it knows when given one it does not', () => {
  withEveryComponent((api) => {
    assert.equal(api.arpRead('arp', 'syncToTransport'), undefined,
      'the model field name is deliberately not accepted — that would be two vocabularies');
  });
});

/* ------------------------------------------------------------------------ size */

test('size answers how many elements an indexed verb can address', () => {
  withEveryComponent((api) => {
    const all = api.orbitSize('orbit');
    assert.equal(typeof all.node, 'number');
    assert.equal(api.orbitSize('orbit', 'node'), all.node);
    assert.equal(api.orbitRead('orbit', 'nodeRadius').length, all.node);
    assert.equal(api.orbitSize('orbit', 'rate'), undefined, 'rate does not address a list');
  });
});

test('a grid answers with its shape, because a crosspoint takes two indices', () => {
  withEveryComponent((api) => {
    const size = api.matrixSize('matrix', 'cell');
    assert.equal(typeof size.rows, 'number');
    assert.equal(typeof size.cols, 'number');
  });
});

/* ------------------------------------------------------------------------ fill */

test('fill writes a whole list in one call', () => {
  withEveryComponent((api) => {
    const n = api.turingSize('turing', 'step');
    const wanted = Array.from({ length: n }, (_, i) => (i % 2 === 0 ? 0 : 1));
    assert.equal(api.turingFill('turing', 'step', wanted), true);
    assert.deepEqual(api.turingRead('turing', 'step'), wanted);
  });
});

test('fill writes a partial list from the front, leaving the rest alone', () => {
  withEveryComponent((api) => {
    const before = api.turingRead('turing', 'step');
    assert.equal(api.turingFill('turing', 'step', [0.125, 0.25]), true);
    const after = api.turingRead('turing', 'step');
    assert.deepEqual(after.slice(0, 2), [0.125, 0.25]);
    assert.deepEqual(after.slice(2), before.slice(2));
  });
});

test('fill refuses a list longer than the component has, rather than truncating', () => {
  withEveryComponent((api) => {
    const n = api.turingSize('turing', 'step');
    const before = api.turingRead('turing', 'step');
    // Silently dropping half a pattern is worse than not writing it, and size() is right there.
    assert.equal(api.turingFill('turing', 'step', new Array(n + 1).fill(0)), false);
    assert.deepEqual(api.turingRead('turing', 'step'), before);
  });
});

test('fill of a grid honours the shape of what it was given', () => {
  withEveryComponent((api) => {
    api.matrixClear('matrix');
    // The bug this pins: flattening first put a short second row inside the first one, so a 2x2
    // fill landed as four cells along the top.
    assert.equal(api.matrixFill('matrix', 'cell', [[0.5, 0.25], [1, -1]]), true);
    const grid = api.matrixRead('matrix', 'cell');
    assert.deepEqual(grid[0].slice(0, 2), [0.5, 0.25]);
    assert.deepEqual(grid[1].slice(0, 2), [1, -1]);
    const { rows, cols } = api.matrixSize('matrix', 'cell');
    assert.equal(api.matrixFill('matrix', 'cell', new Array(rows + 1).fill([0])), false);
    assert.equal(api.matrixFill('matrix', 'cell', [new Array(cols + 1).fill(0)]), false);
  });
});

test('fill clamps and refuses each element exactly as one call would', () => {
  withEveryComponent((api) => {
    // Same reducer, so a value written in bulk cannot land somewhere a single write could not.
    api.turingFill('turing', 'step', [-5, 5]);
    assert.deepEqual(api.turingRead('turing', 'step').slice(0, 2), [0, 1]);
  });
});

test('fill needs a list, and a name that addresses one', () => {
  withEveryComponent((api) => {
    assert.equal(api.turingFill('turing', 'step', 0.5), false);
    assert.equal(api.turingFill('turing', 'rate', [1]), false);
  });
});

/* ------------------------------------------------------------- insert and remove */

test('insert adds the element the canvas adds', () => {
  withEveryComponent((api) => {
    // Through the api, not through the control object the panel was built from: setValue writes a
    // new tree, so a snapshot taken before the insert is not what the document now holds.
    const before = api.get('orbit.Orbit.nodes');
    assert.equal(api.orbitInsert('orbit', 'node'), true);
    const after = api.get('orbit.Orbit.nodes');
    assert.equal(after.length, before.length + 1);
    // Against the app's own template, imported — not against a number copied out of it.
    const expected = componentListWithElement('Orbit', 'nodes', before, { nodes: before });
    assert.deepEqual(after.at(-1), expected.at(-1));
  });
});

test('insert can place an element before a 1-based index', () => {
  withEveryComponent((api) => {
    const before = api.orbitRead('orbit', 'nodeRadius');
    assert.equal(api.orbitInsert('orbit', 'node', 1), true);
    const after = api.orbitRead('orbit', 'nodeRadius');
    assert.equal(after.length, before.length + 1);
    assert.deepEqual(after.slice(1), before);
  });
});

test('remove takes the last when no index is given, and refuses one that is not there', () => {
  withEveryComponent((api) => {
    const before = api.orbitRead('orbit', 'nodeRadius');
    assert.equal(api.orbitRemove('orbit', 'node'), true);
    assert.deepEqual(api.orbitRead('orbit', 'nodeRadius'), before.slice(0, -1));
    assert.equal(api.orbitRemove('orbit', 'node', 99), false);
    assert.equal(api.orbitRemove('orbit', 'node', 0), false);
  });
});

test('the envelope keeps its endpoints, and its new point lands where the canvas puts it', () => {
  withEveryComponent((api, controls) => {
    const cfg = controls.find((c) => c._children?.Core?.name === 'envelope')._children.Envelope;
    const before = cfg.points.map((p) => p.x);
    assert.equal(api.envelopeInsert('envelope', 'pointX'), true);
    // The widest-gap placement, from the envelope's own function rather than a number copied here.
    assert.deepEqual(api.envelopeRead('envelope', 'pointX'),
      envelopePointAdded(before.map((x, i) => ({ id: `e${i}`, x, y: 0, curve: 'linear' }))).map((p) => p.x));

    const n = api.envelopeSize('envelope', 'pointX');
    assert.equal(api.envelopeRemove('envelope', 'pointX', 1), false, 'the first point is fixed');
    assert.equal(api.envelopeRemove('envelope', 'pointX', n), false, 'and so is the last');
    assert.equal(api.envelopeRemove('envelope', 'pointX', 2), true);
    assert.equal(api.envelopeSize('envelope', 'pointX'), n - 1);
  });
});

test('a list with no template cannot be grown, and says so', () => {
  withEveryComponent((api) => {
    // The Turing's step count is its `length` verb and the LCD's row count is the display's rows,
    // so growing either from here would fight the verb that owns it. Neither has an insert at all.
    assert.equal(api.turingInsert, undefined);
    assert.equal(api.lcdInsert, undefined);
  });
});

test('element ids are the lowest unused number, not a timestamp', () => {
  // They were `${prefix}${Date.now()}`, which collides when two are added inside a millisecond —
  // reachable from a script in a way it never was from a mouse.
  assert.equal(uniqueElementId('n', []), 'n0');
  assert.equal(uniqueElementId('n', [{ id: 'n0' }, { id: 'n1' }]), 'n2');
  assert.equal(uniqueElementId('n', [{ id: 'n1' }]), 'n0', 'the LOWEST unused, not the next');
  const grown = componentListWithElement('Orbit', 'nodes', [], {});
  const twice = componentListWithElement('Orbit', 'nodes', grown, {});
  assert.notEqual(twice[0].id, twice[1].id);
});

test('a list this build does not know how to grow yields nothing rather than a wrong element', () => {
  assert.equal(componentListWithElement('Arp', 'mutes', [], {}), null);
  assert.equal(componentListWithoutElement('Arp', 'mutes', [1], 0), null);
});

/* ------------------------------------------------- the fields the phase-7 spec skipped */

test('phase reaches the Arpeggiator and the Turing, as it already did the Orbit', () => {
  withEveryComponent((api) => {
    for (const [family, verb] of [['arp', 'arpPhase'], ['turing', 'turingPhase'],
                                  ['looper', 'looperPhase'], ['orbit', 'orbitPhase']]) {
      assert.equal(api[verb](family, 0.25), true, `${verb} should write`);
      assert.equal(api[`${family}Read`](family, 'phase'), 0.25);
    }
  });
});

test('the arp’s per-step mutes agree with the grid’s own toggle', () => {
  withEveryComponent((api, controls) => {
    for (const step of [3, 5, 3]) {
      // The app's function, imported — the muted steps are a SET of indices, not a boolean per
      // step, so a script writing one and a click on the grid have to agree about the shape. Fed
      // the CURRENT mutes each time, because the third call toggles step 3 back off. read counts the
      // steps from 1, as mute() does, and the grid stores them from 0.
      const stored = api.arpRead('arp', 'mute').map((n) => n - 1);
      const expected = toggleMute({ _children: { Arp: { mutes: stored } } }, step - 1).map((n) => n + 1);
      assert.equal(api.arpMute('arp', step), true);
      assert.deepEqual(api.arpRead('arp', 'mute'), expected);
    }
    assert.equal(api.arpMute('arp', 2, true), true);
    assert.equal(api.arpMute('arp', 2, true), true, 'already muted is still success');
    assert.equal(api.arpMute('arp', 2, false), true);
    assert.equal(api.arpMute('arp', 0), false, '0 is not a step; these are 1-based');
  });
});

test('the meter’s own range is reachable, so `value` means something a script chose', () => {
  withEveryComponent((api) => {
    assert.equal(api.meterValueMin('meter', -60), true);
    assert.equal(api.meterValueMax('meter', 6), true);
    assert.equal(api.meterRead('meter', 'valueMin'), -60);
    assert.equal(api.meterRead('meter', 'valueMax'), 6);
  });
});

test('the arp listens where a script tells it to', () => {
  withEveryComponent((api) => {
    assert.equal(api.arpInputChannel('arp', 0), true, '0 is omni, not an absent value');
    assert.equal(api.arpSource('arp', 'input'), true);
    assert.equal(api.arpSource('arp', 'nonsense'), false);
    assert.equal(api.arpBaseOctave('arp', -1), true);
  });
});

/* --------------------------------------------------- the catch-all, for the new kinds */

test('every read, size, fill, insert and remove answers on a real control', () => {
  // The sibling of componentVerbs.test.js's catch-all, which covers the kinds that go through the
  // reducer. A verb that silently does nothing for every input is the failure mode a spec-driven
  // surface is most prone to, and it is invisible one verb at a time.
  withEveryComponent((api) => {
    const dead = [];
    for (const fam of COMPONENT_FAMILIES) {
      const list = fam.verbs.find((v) => LIST_KINDS.includes(v.k) && !v.clear);
      const item = fam.verbs.find((v) => v.k === 'item' && !v.fixed);

      const read = api[verbId(fam.id, 'read')](fam.id);
      if (!read || typeof read !== 'object' || !Object.keys(read).length) {
        dead.push(`${fam.id}.read: nothing back`);
      }
      if (!list) continue;

      const size = api[verbId(fam.id, 'size')](fam.id, list.v);
      if (size === undefined) dead.push(`${fam.id}.size("${list.v}"): nothing back`);

      const current = api[verbId(fam.id, 'read')](fam.id, list.v);
      if (!Array.isArray(current)) dead.push(`${fam.id}.read("${list.v}"): not a list`);
      else if (api[verbId(fam.id, 'fill')](fam.id, list.v, current) !== true) {
        dead.push(`${fam.id}.fill("${list.v}"): refused its own contents`);
      }
      if (!item) continue;

      const before = api[verbId(fam.id, 'size')](fam.id, item.v);
      if (api[verbId(fam.id, 'insert')](fam.id, item.v) !== true) {
        dead.push(`${fam.id}.insert("${item.v}"): refused`);
      } else if (api[verbId(fam.id, 'size')](fam.id, item.v) !== before + 1) {
        dead.push(`${fam.id}.insert("${item.v}"): did not grow`);
      }
      // A middle element: the Envelope's endpoints are deliberately not removable, so removing
      // "the last" is refused there by design and would not be testing anything.
      const n = api[verbId(fam.id, 'size')](fam.id, item.v);
      const at = n >= 3 ? 2 : n;
      if (api[verbId(fam.id, 'remove')](fam.id, item.v, at) !== true) {
        dead.push(`${fam.id}.remove("${item.v}", ${at}): refused`);
      }
    }
    assert.deepEqual(dead, [], `verbs that did nothing:\n  ${dead.join('\n  ')}`);
  });
});

/* ------------------------------------------- the pixel scene, end to end (proposal 2) */

/** Give the harness's PixelDisplay a scene: one named element flat, the same name on a layout. */
function withPixelScene(fn) {
  return withEveryComponent((api) => {
    api.set('pixel.Pixel.elements', [
      { id: 'el_0', name: 'title', kind: 'static', text: 'INIT', visible: true, x: 2, y: 2, w: 0, h: 8 },
      { id: 'el_1', name: '', kind: 'vbar', visible: true, x: 40, y: 0, w: 8, h: 40 },
    ]);
    api.set('pixel.Pixel.layouts', [{
      id: 'lay_0', name: 'Page 1',
      elements: [{ id: 'el_2', name: 'title', kind: 'static', text: 'INIT', visible: true, x: 2, y: 2, w: 0, h: 8 }],
    }]);
    return fn(api);
  });
}

test('a pixel element is written by name and reads back by name', () => {
  withPixelScene((api) => {
    assert.equal(api.pixelText('pixel', 'title', 'SATURN VB'), true);
    assert.equal(api.pixelRead('pixel', 'text', 'title'), 'SATURN VB');
    // Both places: the flat scene AND the page, which is what a display with layouts actually draws.
    const layouts = api.get('pixel.Pixel.layouts');
    assert.equal(layouts[0].elements[0].text, 'SATURN VB');
  });
});

test('read("text") is also how a script discovers what the display has', () => {
  withPixelScene((api) => {
    const table = api.pixelRead('pixel', 'text');
    assert.equal(table.title, 'INIT');
    assert.ok('el_1' in table, 'an unnamed element appears under its id rather than vanishing');
  });
});

test('a name the display has not got is refused, and says so', () => {
  withPixelScene((api) => {
    assert.equal(api.pixelText('pixel', 'tempo', 'X'), false, 'refused');
    assert.equal(api.pixelText('pixel', 'title', 'INIT'), true, 'already that way is success');
    assert.equal(api.pixelRead('pixel', 'text', 'tempo'), undefined);
  });
});

test('show and blink toggle when called with nothing to set', () => {
  withPixelScene((api) => {
    assert.equal(api.pixelRead('pixel', 'show', 'title'), true);
    assert.equal(api.pixelShow('pixel', 'title'), true);
    assert.equal(api.pixelRead('pixel', 'show', 'title'), false, 'a bare call toggles');
    assert.equal(api.pixelShow('pixel', 'title', true), true);
    assert.equal(api.pixelRead('pixel', 'show', 'title'), true);
  });
});

test('read answers shown and steady for an element that stores neither, as it is drawn', () => {
  withPixelScene((api) => {
    api.set('pixel.Pixel.elements', [{ id: 'el_0', name: 'title', kind: 'static', text: 'INIT', x: 2, y: 2, w: 0, h: 8 }]);
    api.set('pixel.Pixel.layouts', []);
    assert.equal(api.pixelRead('pixel', 'show', 'title'), true);
    assert.equal(api.pixelRead('pixel', 'blink', 'title'), false);
    assert.equal(api.pixelShow('pixel', 'title'), true);
    assert.equal(api.pixelRead('pixel', 'show', 'title'), false, 'one bare call hides it');
  });
});

test('an element\'s kind and source are set by name, as the LCD\'s zones\' are', () => {
  // Item 4 of the owner's review of the pixel: what an element is and what it shows, on every page.
  withPixelScene((api) => {
    assert.equal(api.pixelKind('pixel', 'title', 'VBAR'), true, 'any case');
    assert.equal(api.pixelRead('pixel', 'kind', 'title'), 'vbar');
    assert.equal(api.get('pixel.Pixel.layouts')[0].elements[0].kind, 'vbar', 'on the page too');
    assert.equal(api.pixelKind('pixel', 'title', 'blob'), false);
    assert.equal(api.pixelSource('pixel', 'title', 'METER'), true, 'a control by name, in any case');
    assert.equal(api.pixelRead('pixel', 'source', 'title'), 'meter', 'read gives the name back');
    assert.match(api.get('pixel.Pixel.elements')[0].sourceId, /^ctrl_|^[a-z0-9_]+$/i, 'stored by id, as the picker stores it');
    assert.notEqual(api.get('pixel.Pixel.elements')[0].sourceId, 'meter');
    assert.equal(api.pixelSource('pixel', 'title', '@active#value'), true);
    assert.equal(api.pixelRead('pixel', 'source', 'title'), '@active#value');
    assert.equal(api.pixelSource('pixel', 'title', 'pixel'), false, 'not itself');
    assert.equal(api.pixelSource('pixel', 'title', ''), true, 'unlinked');
    assert.equal(api.pixelRead('pixel', 'source', 'title'), '');
  });
});

test('the scene verbs clamp like every other number verb', () => {
  withPixelScene((api) => {
    assert.equal(api.pixelX('pixel', 'title', 999999), true);
    assert.equal(api.pixelRead('pixel', 'x', 'title'), 4096);
    // Off the left edge is a legal place to park an element while it slides in.
    assert.equal(api.pixelX('pixel', 'title', -30), true);
    assert.equal(api.pixelRead('pixel', 'x', 'title'), -30);
    assert.equal(api.pixelW('pixel', 'title', -5), true, 'a width clamps to 0 rather than refusing');
    assert.equal(api.pixelRead('pixel', 'w', 'title'), 0);
  });
});

test('an element\'s number past its range is said once, and one refused says why', () => {
  // Clamped without a word, and refused with no reason, where every other number command says
  // both (item 2 of the owner's review of the pixel).
  resetScriptStateForTesting();
  withPixelScene((api) => {
    const said = (fn) => { clearScriptTrace(); fn(); return get(scriptTrace).filter((t) => t.kind !== 'log').map((t) => t.message); };
    assert.deepEqual(said(() => api.pixelX('pixel', 'title', 5000)),
      ['pixel pixel: x("title", 5000) — the x 5000 is outside -4096 to 4096, so 4096 was used. This is said only the first time.']);
    assert.deepEqual(said(() => api.pixelX('pixel', 'title', 6000)), [], 'once');
    assert.deepEqual(said(() => api.pixelH('pixel', 'title', 'big')), ['pixel pixel: h("title", "big") — refused, nothing changed. "big" is not a number.']);
    assert.deepEqual(said(() => api.pixelY('pixel', 'title')), ['pixel pixel: y("title") — refused, nothing changed. No number was given.']);
    assert.match(said(() => api.pixelW('pixel', 'tempo', -9))[0], /There is no element called "tempo"/, 'no element: refused, not clamped');
  });
});

test('the scene is not a list, so it grew no size, fill, insert or remove', () => {
  // `elem` is deliberately outside LIST_KINDS: those four all speak in positions, and a
  // name-addressed scene has no n-th anything. A size() answering the stored array's length would
  // be a number no verb takes.
  withPixelScene((api) => {
    assert.equal(verbId('pixel', 'size'), undefined);
    assert.equal(verbId('pixel', 'fill'), undefined);
    assert.equal(verbId('pixel', 'insert'), undefined);
    assert.equal(verbId('pixel', 'remove'), undefined);
    assert.ok(api.pixelRead, 'read is the one every family gets, and it answers by name');
  });
});

/* ---------------------------------------------------- the Tab Container's pages, and what is on them */

/** A Tab Container named Tabs with three pages and a control on the second and the third. */
function withTabs(fn) {
  const tabs = createControl('TabContainer', { name: 'Tabs' });
  tabs._children.TabContainer.pages = [{ id: 'a', label: 'Osc' }, { id: 'b', label: 'Filter' }, { id: 'c', label: 'Amp' }];
  const child = (name, page) => {
    const control = createControl('Button', { name });
    control._children.Core.tabPageId = page;
    return control;
  };
  tabs._children.Children._children = { cut: child('Cut', 'b'), res: child('Res', 'b'), vol: child('Vol', 'c') };
  panels.set([{ id: 'p', name: 'P', controls: [tabs], scripting: { modules: ['ce.core', 'ce.components.tabcontainer'] } }]);
  activePanelId.set('p');
  const now = () => {
    const live = get(panels)[0].controls[0];
    return { pages: live._children.TabContainer.pages.map((page) => page.label),
      page: live._children.TabContainer.pageIndex,
      kids: Object.values(live._children.Children._children ?? {}).map((kid) => kid._children.Core.name) };
  };
  try { return fn(scriptApiForTesting('', 'tabs-script'), now); } finally { panels.set([]); }
}

test('a script adds a page, and removes one keeping what was on it', () => {
  withTabs((api, now) => {
    assert.equal(api.tabContainerInsert('Tabs', 'label'), true);
    assert.deepEqual(now().pages, ['Osc', 'Filter', 'Amp', 'Page 4']);
    assert.equal(api.tabContainerSize('Tabs', 'label'), 4);

    // No third argument is "move": the page goes and its controls stay, to be drawn on the first.
    assert.equal(api.tabContainerRemove('Tabs', 'label', 2), true);
    assert.deepEqual(now().pages, ['Osc', 'Amp', 'Page 4']);
    assert.deepEqual(now().kids, ['Cut', 'Res', 'Vol']);
  });
});

test('"delete" takes the controls on the page with it, and only those', () => {
  withTabs((api, now) => {
    api.tabContainerPage('Tabs', 3);
    assert.equal(api.tabContainerRemove('Tabs', 'label', 2, 'DELETE'), true);
    assert.deepEqual(now().pages, ['Osc', 'Amp']);
    assert.deepEqual(now().kids, ['Vol']);
    // The page that was showing still is: Amp was third and is now second.
    assert.equal(now().page, 1);
  });
});

test('a word that is neither is refused, and the last page stays', () => {
  withTabs((api, now) => {
    clearScriptTrace();
    assert.equal(api.tabContainerRemove('Tabs', 'label', 2, 'keep'), false);
    assert.deepEqual(now().pages, ['Osc', 'Filter', 'Amp']);
    assert.match(get(scriptTrace).at(-1).message, /"move" or "delete"/);

    assert.equal(api.tabContainerRemove('Tabs', 'label'), true);
    assert.equal(api.tabContainerRemove('Tabs', 'label'), true);
    assert.equal(api.tabContainerRemove('Tabs', 'label'), false);
    assert.deepEqual(now().pages, ['Osc']);
    assert.deepEqual(now().kids, ['Cut', 'Res', 'Vol']);
  });
});

/* ------------------------------------------------------- the Step Sequencer's pattern and tracks */

function withSequencer(fn) {
  const seq = createControl('StepSequencer', { name: 'Beat' });
  panels.set([{ id: 'p', name: 'P', controls: [seq], scripting: { modules: ['ce.core', 'ce.components.stepsequencer'] } }]);
  activePanelId.set('p');
  const now = () => get(panels)[0].controls[0]._children.StepSequencer;
  try { return fn(scriptApiForTesting('', 'seq-script'), now); } finally { panels.set([]); }
}

test('a step is switched by track and step, counted from one, and reads back as rows', () => {
  withSequencer((api, now) => {
    const first = now().tracks[0].id;
    assert.equal(api.stepSequencerStep('Beat', 1, 5), true);
    assert.deepEqual(now().pattern[`${first}:4`], { on: true, velocity: 100 });
    assert.equal(api.stepSequencerRead('Beat', 'step', 1)[4], true);
    assert.equal(api.stepSequencerRead('Beat', 'step').length, now().tracks.length);

    // Asked for what it already is: true, and nothing rewritten. Left out: toggles.
    assert.equal(api.stepSequencerStep('Beat', 1, 5, true), true);
    assert.equal(api.stepSequencerStep('Beat', 1, 5), true);
    assert.equal(`${first}:4` in now().pattern, false, 'an off step is not stored');

    assert.equal(api.stepSequencerVelocity('Beat', 2, 1, 300), true);
    assert.equal(api.stepSequencerRead('Beat', 'velocity', 2)[0], 127);
  });
});

test('a track or a step the grid does not have is refused, in words', () => {
  withSequencer((api, now) => {
    clearScriptTrace();
    assert.equal(api.stepSequencerStep('Beat', 9, 1), false);
    assert.match(get(scriptTrace).at(-1).message, /There is no track 9: the tracks are 1 to 3\./);
    assert.equal(api.stepSequencerStep('Beat', 1, 17), false);
    assert.match(get(scriptTrace).at(-1).message, /There is no step 17: the steps are 1 to 16\./);
    assert.equal(api.stepSequencerStep('Beat', 'kick', 1), false);
    assert.deepEqual(now().pattern, {});
  });
});

test('clear empties one track or all of them, and a removed track takes its steps with it', () => {
  withSequencer((api, now) => {
    api.stepSequencerStep('Beat', 1, 1);
    api.stepSequencerStep('Beat', 2, 3);
    api.stepSequencerStep('Beat', 3, 5);
    assert.equal(api.stepSequencerClear('Beat', 2), true);
    assert.equal(Object.keys(now().pattern).length, 2);

    const third = now().tracks[2].id;
    assert.equal(api.stepSequencerRemove('Beat', 'label', 3), true);
    assert.equal(Object.keys(now().pattern).some((key) => key.startsWith(`${third}:`)), false);
    // The next track added takes the freed id, and starts empty rather than with the old steps.
    assert.equal(api.stepSequencerInsert('Beat', 'label'), true);
    assert.equal(now().tracks[2].id, third);
    assert.deepEqual(api.stepSequencerRead('Beat', 'step', 3).filter(Boolean), []);

    assert.equal(api.stepSequencerClear('Beat'), true);
    assert.deepEqual(now().pattern, {});
    api.stepSequencerRemove('Beat', 'label');
    api.stepSequencerRemove('Beat', 'label');
    assert.equal(api.stepSequencerRemove('Beat', 'label'), false, 'the last track stays');
  });
});

/* -------------------------------------------------------------- the Scroll Area's position */

test('with no preview holding it, to() writes where a Scroll Area starts, clamped to what it holds', () => {
  const area = createControl('ScrollArea', { name: 'Rack' });
  Object.assign(area._children.Transform, { width: 200, height: 100 });
  area._children.ScrollArea.scrollbarSize = 10;
  const tall = createControl('Button', { name: 'Tall' });
  Object.assign(tall._children.Transform, { x: 0, y: 0, width: 100, height: 400 });
  area._children.Children._children = { tall };
  panels.set([{ id: 'p', name: 'P', controls: [area], scripting: { modules: ['ce.core', 'ce.components.scrollarea'] } }]);
  activePanelId.set('p');
  try {
    const api = scriptApiForTesting('', 'scroll-script');
    const now = () => get(panels)[0].controls[0]._children.ScrollArea;
    assert.equal(api.scrollAreaTo('Rack', 0, 120), true);
    assert.equal(now().scrollY, 120);
    assert.deepEqual(api.scrollAreaRead('Rack', 'to'), { x: 0, y: 120 });

    // Past the end is the end: 400 of content in a 100 window scrolls 300.
    assert.equal(api.scrollAreaTo('Rack', null, 9999), true);
    assert.equal(now().scrollY, 300);
    // It scrolls up and down only, so sideways is 0 whatever is asked.
    assert.equal(api.scrollAreaTo('Rack', 50), true);
    assert.equal(now().scrollX, 0);

    clearScriptTrace();
    assert.equal(api.scrollAreaTo('Rack'), false);
    assert.match(get(scriptTrace).at(-1).message, /No point was given\./);
    assert.equal(api.scrollAreaTo('Rack', 'down'), false);
  } finally { panels.set([]); }
});
