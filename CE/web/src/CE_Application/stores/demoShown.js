// demoShown.js — the value a control's Demo is drawing, right now.
//
// A crossfader's and a wheel's Demo (utils/crossfaderMotion.js, utils/wheelMotion.js) moves the drawn
// control by itself in Preview: drawn only, never the value its ports send, and worked out by the
// renderer on a clock of its own. A Label attached to the control (utils/labelText.js) is drawn
// elsewhere and reads the control's real value, so while a Demo plays the renderer writes what it is
// showing here, and the preview surface reads it for the Labels that show something of that control:
// a ribbon's value Label says the Demo's value, a crossfader's A and B Labels are lit by its gains.
//
// Nothing for a control means no Demo is moving it. A renderer that is unmounted clears its entry.
import { writable } from 'svelte/store';

export const demoShown = writable({});

/** What `controlId`'s Demo is showing (0..1), or null when it is not moving the control. */
export function setDemoShown(controlId, value) {
  const id = String(controlId ?? '');
  if (!id) return;
  const shown = typeof value === 'number' && Number.isFinite(value) ? value : null;
  demoShown.update((all) => {
    if (shown === null) {
      if (!(id in all)) return all;
      const next = { ...all };
      delete next[id];
      return next;
    }
    return all[id] === shown ? all : { ...all, [id]: shown };
  });
}
