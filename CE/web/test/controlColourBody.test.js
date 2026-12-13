// A colour frame on a control with no face of its own paints the part that stands for it.
//
// A knob or a slider has no Background section: its set draws it with its parts, and each part sets
// its own colour channels. Measured in Preview (2026-12-10), a colour frame on the whole knob or slider
// changed no pixel in Ember, Graphite or Phosphor, nor on an Iris knob drawn in code; a frame aimed
// at the cap, the housing or the track did. utils/partsBody.js names the part; CanvasControl moves the
// control's frames onto it; ControlAnatomy's forms drawn in code mark their body `data-body`.

import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { getControlSet } from '../src/CE_Application/models/controlSets.js';
import { resolveControlForSet } from '../src/CE_Application/models/controlSetFamilies.js';
import { bodyPartOf, bodyPartLabel } from '../src/CE_Application/utils/partsBody.js';
import { controlColoursOnBody } from '../src/CE_Application/utils/keyframeAnimation.js';

const source = (path) => readFileSync(new URL(`../src/CE_Application/${path}`, import.meta.url), 'utf8');
const inSet = (type, set) => resolveControlForSet(createControl(type), getControlSet(set));

test('a knob paints its cap, else its housing; a slider its track; a control with a face, nothing', () => {
  assert.equal(bodyPartOf(inSet('Knob', 'ember')), 'bodyCap');
  assert.equal(bodyPartOf(inSet('Knob', 'graphite')), 'bodyCap', 'Graphite\'s knob has no housing');
  assert.equal(bodyPartOf(inSet('Knob', 'phosphor')), 'bodyHousing', 'Phosphor\'s has no cap');
  assert.equal(bodyPartOf(inSet('Slider', 'ember')), 'bodyTrackBase');
  assert.equal(bodyPartOf(inSet('Knob', 'iris')), '', 'a form drawn in code paints its own body');
  assert.equal(bodyPartOf(inSet('Number', 'ember')), '', 'a number field already takes it');
  assert.equal(bodyPartOf(createControl('Label')), '');
  assert.equal(bodyPartLabel('bodyCap'), 'cap');
  assert.equal(bodyPartLabel('housing'), 'housing', 'a meter\'s or a button\'s part is named as it is');
});

test('a rendered part takes the paint, shape and stroke a frame aimed at it would', () => {
  const colours = new Map([['', { paint: ['p'], shape: ['s'], stroke: ['k'], text: ['t'] }], ['bodyCap', { shape: ['own'] }]]);
  const moved = controlColoursOnBody(colours, 'bodyCap', ['paint', 'shape', 'stroke']);
  assert.deepEqual(moved.get('bodyCap').paint, ['p']);
  assert.deepEqual(moved.get('bodyCap').shape, ['s', 'own'], 'the control\'s first, the part\'s own over it');
  assert.deepEqual(moved.get('bodyCap').stroke, ['k']);
  assert.deepEqual(moved.get('bodyCap').text, [], 'the text is the control\'s own');
  assert.deepEqual(controlColoursOnBody(colours, 'bodyCap').get('bodyCap').paint, [], 'an SVG part moves shape alone');
  assert.equal(controlColoursOnBody(new Map([['', { paint: [], shape: [], stroke: [] }]]), 'bodyCap', ['paint']).get('bodyCap'), undefined, 'nothing on the control, nothing moved');
});

test('the canvas hands the knob and slider renderers, and every rendered part, the body colours', () => {
  const canvas = source('editor/CanvasControl.svelte');
  assert.match(canvas, /<SliderFamilyRenderer[\s\S]{0,600}partColours=\{bodyColours\}/);
  assert.match(canvas, /colourChannels=\{bodyColours \? \(bodyColours\.get\(partName\)/);
  assert.match(canvas, /controlColoursOnBody\(keyframeColours, bodyPart, \['paint', 'shape', 'stroke'\]\)/);
  assert.match(source('editor/ControlAnatomy.svelte'), /\.anatomy :global\(\[data-body\]\)\{animation:var\(--ce-kf-shape, none\)\}/);
  const drawn = source('editor/AdditionalAnatomy.svelte');
  for (const design of ['iris', 'satellite']) {
    const at = drawn.indexOf(`design==='${design}'`);
    assert.ok(at >= 0 && drawn.slice(at, drawn.indexOf('{:else if', at + 10)).includes('data-body'), `${design}'s knob marks its body`);
  }
});
