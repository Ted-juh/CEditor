import test from 'node:test';
import assert from 'node:assert/strict';

import { deserializePanel, serializePanel, createPanel } from '../src/CE_Application/stores/panelModel.js';

test('deserializePanel returns null on malformed JSON instead of throwing', () => {
  assert.equal(deserializePanel('{ not valid json', 'C:/tmp/broken.conspire', null), null);
  assert.equal(deserializePanel('', 'C:/tmp/empty.conspire', null), null);
});

test('deserializePanel returns null when the JSON is not a panel object', () => {
  assert.equal(deserializePanel('42', 'C:/tmp/number.conspire', null), null);
  assert.equal(deserializePanel('null', 'C:/tmp/null.conspire', null), null);
  assert.equal(deserializePanel('[1,2,3]', 'C:/tmp/array.conspire', null), null);
});

test('deserializePanel round-trips a valid panel document', () => {
  const json = serializePanel(createPanel());
  const panel = deserializePanel(json, 'C:/tmp/ok.conspire', 'Round Trip');
  assert.ok(panel);
  assert.equal(panel.filePath, 'C:/tmp/ok.conspire');
  assert.equal(panel.name, 'Round Trip');
  assert.equal(panel.modified, false);
});

test('malformed component lists are refused without throwing during open', () => {
  for (const controls of [{}, 'components', [null], [42], [[]]]) {
    assert.equal(deserializePanel(JSON.stringify({ controls }), 'broken.conspire', null), null);
  }
});
