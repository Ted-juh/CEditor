import assert from 'node:assert/strict';
import test from 'node:test';
import { openAll, openDocument } from '../../../tools/scripts/open-all.mjs';

test('every tracked panel and device profile opens through the editor', (t) => {
  const { panel, profile, warnings, failures } = openAll(() => {});
  t.diagnostic(`${panel} panels, ${profile} profiles, ${warnings} with warnings`);
  assert.deepEqual(failures, []);
});

test('a malformed document fails while a profile without test vectors only warns', (t) => {
  t.mock.method(console, 'error', () => {});
  assert.throws(() => openDocument('panel', 'invalid', '{"controls":false}'), /controls/);
  assert.throws(() => openDocument('profile', 'invalid', '{}'), /Profile id is required/);
  const source = JSON.stringify({
    id: 'example', messageRecipes: [{ id: 'cc', kind: 'cc' }],
    parameters: [{ id: 'gain', messageRecipe: 'cc' }],
  });
  assert.ok(openDocument('profile', 'example', source).some(w => w.includes('test vector')));
});
