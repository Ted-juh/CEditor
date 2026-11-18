import test from 'node:test';
import assert from 'node:assert/strict';
import commands from '../../shared/stageSafeCommands.json' with { type: 'json' };
import { stageCommandAllowed } from '../src/CE_Application/utils/stageLock.js';

test('the shared stage command list has unique command IDs', () => {
  assert.equal(new Set(commands).size, commands.length);
  assert.ok(commands.every(command => /^[a-z][a-zA-Z0-9]+$/.test(command)));
});

test('Stage Lock permits performance and escape actions and rejects structural edits', () => {
  for (const command of ['getState', 'setMasterEq', 'panic', 'closeEditor']) {
    assert.equal(stageCommandAllowed(true, command), true, command);
  }
  for (const command of ['removePart', 'loadInstrument', 'unknown']) {
    assert.equal(stageCommandAllowed(true, command), false, command);
    assert.equal(stageCommandAllowed(false, command), true, command);
  }
});
