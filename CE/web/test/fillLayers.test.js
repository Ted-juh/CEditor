// fillLayers.test.js — which Fill layers are on, and the format 4 -> 5 step that removed `mode`.
import test from 'node:test';
import assert from 'node:assert/strict';

import { fillLayerEnabled, migrateLegacyFillModes } from '../src/CE_Application/utils/fillLayers.js';
import { PANEL_FORMAT_VERSION, migratePanelDocument } from '../src/CE_Application/utils/panelFormat.js';

const background = (mode, fill = {}) => ({ _type: 'Background', mode, _children: { Fill: { _type: 'Fill', mode, ...fill } } });

test('solid is on unless told otherwise, the other layers only when told', () => {
  assert.equal(fillLayerEnabled({}, 'solid'), true);
  assert.equal(fillLayerEnabled(undefined, 'solid'), true);
  assert.equal(fillLayerEnabled({ solidEnabled: false }, 'solid'), false);
  for (const layer of ['gradient', 'image', 'overlay']) {
    assert.equal(fillLayerEnabled({}, layer), false);
    assert.equal(fillLayerEnabled({ [`${layer}Enabled`]: 'yes' }, layer), false, 'only true switches a layer on');
    assert.equal(fillLayerEnabled({ [`${layer}Enabled`]: true }, layer), true);
  }
});

test('a part saved without flags gets the flags its mode decided', () => {
  const part = (mode, fill) => ({ _children: { Background: background(mode, fill) } });
  const doc = { controls: [{ _children: { Component: { Parts: [
    part('solid'), part('gradient'), part('none'), part('image', { solidEnabled: true }), part('overlay', { overlayEnabled: false }),
  ] } } }] };
  const fills = migrateLegacyFillModes(doc).controls[0]._children.Component.Parts.map((p) => p._children.Background._children.Fill);
  assert.deepEqual(fills[0], { _type: 'Fill' }, 'solid needs no flag: it is the rule');
  assert.deepEqual(fills[1], { _type: 'Fill', solidEnabled: false, gradientEnabled: true });
  assert.deepEqual(fills[2], { _type: 'Fill', solidEnabled: false, overlayEnabled: true }, '"none" meant the overlay layer');
  assert.deepEqual(fills[3], { _type: 'Fill', solidEnabled: true, imageEnabled: true }, 'a flag that was written is kept');
  assert.deepEqual(fills[4], { _type: 'Fill', solidEnabled: false, overlayEnabled: false });
});

test('a control keeps its flags as they are and loses only the key', () => {
  // A control is a difference from its defaults: an absent flag is the default, not unset.
  const control = { _children: { Background: background('gradient') } };
  const nested = { _children: { Background: background('image') } };
  const carried = { _children: { Background: background('overlay') } };
  const doc = { controls: [control, { _children: { Component: { Parts: [
    { Children: [nested], meta: { sliderControl: carried }, _children: { Background: background('solid') } },
  ] } } }] };
  migrateLegacyFillModes(doc);
  for (const each of [control, nested, carried]) {
    assert.deepEqual(each._children.Background, { _type: 'Background', _children: { Fill: { _type: 'Fill' } } });
  }
});

test('only a Background loses its mode', () => {
  const doc = { controls: [{ _children: {
    Layout: { mode: 'fill' },
    Text: { _children: { Fill: { mode: 'texture' } } },
    Effects: { _children: { Blend: { mode: 'multiply' } } },
  } }] };
  assert.deepEqual(migrateLegacyFillModes(structuredClone(doc)), doc);
});

test('a format 4 document is brought to format 5 by that step', () => {
  assert.ok(PANEL_FORMAT_VERSION >= 5);
  const doc = { formatVersion: 4, controls: [{ _children: { Component: { Parts: [{ _children: { Background: background('gradient') } }] } } }] };
  const { doc: migrated, changed } = migratePanelDocument(doc);
  assert.equal(changed, true);
  assert.deepEqual(migrated.controls[0]._children.Component.Parts[0]._children.Background._children.Fill,
    { _type: 'Fill', solidEnabled: false, gradientEnabled: true });
  assert.equal(doc.controls[0]._children.Component.Parts[0]._children.Background.mode, 'gradient', 'the caller\'s copy is untouched');
});
