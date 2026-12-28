import { readFileSync } from 'node:fs';
import { legacyToDpd, emitModel } from '../../dpd/from-legacy-core.mjs';
import test from 'node:test';
import assert from 'node:assert/strict';
import { modelToEmbed, preserveRecipeNames } from '../src/CE_Application/editor/dpd/saveEmbed.js';

test('a profile converted on opening and saved unedited does not carry a copy of its model', () => {
  const model = { id: 'x', scopes: { global: { parameters: [{ id: 'a' }] } } };
  const openingJson = JSON.stringify(model);
  assert.equal(modelToEmbed({ converted: true, openingJson, model }), undefined);
  // Edited, it does: the designer opens the edits next time.
  const edited = { ...model, label: 'Edited' };
  assert.equal(modelToEmbed({ converted: true, openingJson, model: edited }), edited);
  // A hand-made or adopted model always does.
  assert.equal(modelToEmbed({ converted: false, openingJson, model }), model);
});

test('editing GAIA keeps the author’s CC recipe name and all references across saves', () => {
  const source = JSON.parse(readFileSync(new URL('../../profiles/test/roland-gaia-sh01.mo-device.json', import.meta.url)));
  const { model } = legacyToDpd(source);
  model.label = 'Edited GAIA';
  let previous = source;
  for (let i = 0; i < 2; ++i) {
    const saved = emitModel(model);
    preserveRecipeNames(saved, previous);
    assert.deepEqual(saved.messageRecipes, source.messageRecipes);
    assert.equal(saved.parameters.find(p => p.id === 'master.volume').messageRecipe, 'volumeCc');
    checkRecipeReferences(saved);
    previous = saved;
  }
});

test('distinct controller aliases survive grouping without redirecting edited or new wires', () => {
  const cc = (id, controller) => ({ id, kind: 'cc', controller, value: '$encodedValue' });
  const param = (id, messageRecipe) => ({ id, messageRecipe });
  const previous = {
    messageRecipes: [cc('volume', 7), cc('level', 7), cc('cc8', 9)],
    parameters: [param('a', 'volume'), param('b', 'level'), param('c', 'volume'), param('d', 'cc8')],
  };
  const saved = {
    messageRecipes: [cc('cc7', 7), cc('cc8', 8), cc('cc9', 9)],
    parameters: [param('a', 'cc7'), param('b', 'cc7'), param('c', 'cc8'), param('d', 'cc9'), param('new', 'cc7')],
  };
  preserveRecipeNames(saved, previous);
  assert.deepEqual(saved.parameters.map(p => p.messageRecipe), ['volume', 'level', 'cc8', 'cc9', 'cc7']);
  assert.deepEqual(saved.messageRecipes, [cc('volume', 7), cc('level', 7), cc('cc7', 7), cc('cc8', 8), cc('cc9', 9)]);
});

function checkRecipeReferences(profile) {
  const messages = new Set(profile.messageRecipes.map(r => r.id));
  const requests = new Set((profile.requests ?? []).map(r => r.id));
  function visit(value, path) {
    if (!value || typeof value !== 'object') return;
    for (const [key, child] of Object.entries(value)) {
      if (key === 'messageRecipe') assert.ok(messages.has(child), `${path}.${key} → ${child}`);
      if (key === 'requestRecipe') assert.ok(requests.has(child), `${path}.${key} → ${child}`);
      visit(child, `${path}.${key}`);
    }
  }
  visit(profile, 'profile');
}

test('a nested reference outside parameters keeps the emitted controller ID alive', () => {
  const wire = { kind: 'cc', controller: 7, value: '$encodedValue' };
  const previous = {
    messageRecipes: [{ ...wire, id: 'volumeCc' }],
    parameters: [{ id: 'master.volume', messageRecipe: 'volumeCc' }],
  };
  const saved = {
    messageRecipes: [{ ...wire, id: 'cc7' }],
    parameters: [{ id: 'master.volume', messageRecipe: 'cc7' }],
    master: { actions: [{ messageRecipe: 'cc7' }] },
  };
  preserveRecipeNames(saved, previous);
  assert.equal(saved.parameters[0].messageRecipe, 'volumeCc');
  checkRecipeReferences(saved);
});
