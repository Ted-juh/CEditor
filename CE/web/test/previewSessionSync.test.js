// syncPanelPreviewSessions runs at every write to the panel in Preview, and skips a control that is
// the same object the last sync left with the session it left it (animation-performance.md, item 2).
// What it skips must be what merging again would have found: nothing. A control that was written (a
// new object) is merged as before, and a session changed since the sync is never put back.
import test from 'node:test';
import assert from 'node:assert/strict';
import { get } from 'svelte/store';

import { createControl } from '../src/CE_Application/models/componentTypes.js';
import { panelPreviewSessions, syncPanelPreviewSessions, updatePanelPreviewSession } from '../src/CE_Application/stores/interactionPreview.js';

const idOf = (control) => control._children.Core.id;

test('a sync keeps the sessions of controls that were not written, and merges the ones that were', () => {
  const previous = get(panelPreviewSessions);
  try {
    panelPreviewSessions.set({});
    const knob = createControl('Knob', { name: 'Drive' });
    const list = createControl('Listbox', { name: 'Modes' });
    syncPanelPreviewSessions([knob, list]);
    const first = get(panelPreviewSessions);
    assert.ok(first[idOf(knob)] && first[idOf(list)], 'a session for each');

    // The same objects again: nothing to do, and the store is not set.
    let sets = 0;
    const stop = panelPreviewSessions.subscribe(() => { sets += 1; });
    sets = 0;
    syncPanelPreviewSessions([knob, list]);
    assert.equal(sets, 0, 'nothing changed, nothing set');
    assert.equal(get(panelPreviewSessions)[idOf(knob)], first[idOf(knob)], 'the same session');

    // A session changed since (a press, a script's write) is kept, not put back to the one synced.
    updatePanelPreviewSession(idOf(knob), { pressed: true });
    const pressed = get(panelPreviewSessions)[idOf(knob)];
    assert.equal(pressed.pressed, true);
    syncPanelPreviewSessions([knob, list]);
    assert.equal(get(panelPreviewSessions)[idOf(knob)], pressed, 'the changed session is kept');

    // A written control is a new object: merged again, so what it now needs is added.
    const written = {
      ...list,
      _children: { ...list._children, Listbox: { ...(list._children.Listbox ?? {}), multiSelect: true } },
    };
    assert.equal(first[idOf(list)].listboxSelected, undefined, 'a single-pick list keeps no selection set');
    syncPanelPreviewSessions([knob, written]);
    const merged = get(panelPreviewSessions)[idOf(list)];
    assert.ok(Array.isArray(merged.listboxSelected), 'made a multi-pick list, it has one');
    stop();
  } finally {
    panelPreviewSessions.set(previous);
  }
});
