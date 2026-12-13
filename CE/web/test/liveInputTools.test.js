import assert from 'node:assert/strict';
import test from 'node:test';
import { render } from 'svelte/server';
import LiveInputTools from '../src/CE_Application/sections/LiveInputTools.svelte';
import { inputToolsState } from '../src/CE_Application/stores/hostMeters.js';

test('a recording can be stopped or cleared before its first audio callback', () => {
  try {
    for (const mode of ['Empty', 'Recording']) {
      inputToolsState.set({ mic: { mode, seconds: 0 } });
      const { body } = render(LiveInputTools, { props: { partId: 'mic' } });
      for (const label of ['Stop', 'Clear', 'Play', 'Overdub']) {
        const button = body.match(new RegExp('<button([^>]*)>' + label + '</button>'));
        assert.ok(button, label);
        assert.equal(/\bdisabled\b/.test(button[1]), mode === 'Empty' || ['Play', 'Overdub'].includes(label), label);
      }
    }
  } finally {
    inputToolsState.set({});
  }
});
