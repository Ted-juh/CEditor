// keptIfSame.js — the props a surface worked out for a control last time, when this time's are the
// same.
//
// WHY. The preview surface works out each control's props in its template (PanelPreviewSurface,
// previewPropsFor), and that runs again for EVERY control whenever anything it reads changes: the
// panel, which any write to any control replaces. Each run made new objects (the control as drawn,
// its runtime, its editable fields) and new handlers, so every CanvasControl on the panel took all
// of it as new and worked itself out again from scratch: its control set, its text laid out, its
// styles. A meter's value written four times a second cost 300 ms a write with Storm's 380 controls
// on the panel, three frames a second, 2026-12-03. Handing a control back the very props it already
// has, when nothing in them changed, leaves it alone, and it is only the one that changed that does
// the work.
//
// SAME. Two values are the same when they are identical, or are plain objects or arrays with the
// same keys in the same order whose values are the same, or Maps or Sets holding the same in the
// same order (a control's runtime keeps its transitions in Maps, made afresh each time). Anything
// else (a class, a date) is the same only as itself, so nothing is called unchanged that might not
// be. A handler is the same as the handler before it: the caller keeps props only for the same
// control object, and the surface's handlers do nothing with what they close over but that control
// and the event.

const plain = (value) => {
  if (Array.isArray(value)) return true;
  const proto = Object.getPrototypeOf(value);
  return proto === Object.prototype || proto === null;
};

/** Whether `a` and `b` hold the same thing, as above. */
export function samePlain(a, b) {
  if (Object.is(a, b)) return true;
  if (a === null || b === null || typeof a !== 'object' || typeof b !== 'object') return false;
  if (a instanceof Map || a instanceof Set) return sameEntries(a, b);
  if (Array.isArray(a) !== Array.isArray(b) || !plain(a) || !plain(b)) return false;
  const keys = Object.keys(a);
  const others = Object.keys(b);
  if (keys.length !== others.length) return false;
  for (let i = 0; i < keys.length; i += 1) {
    if (keys[i] !== others[i] || !samePlain(a[keys[i]], b[keys[i]])) return false;
  }
  return true;
}

/** Two Maps, or two Sets, holding the same keys and values in the same order. */
function sameEntries(a, b) {
  if (Object.getPrototypeOf(a) !== Object.getPrototypeOf(b) || a.size !== b.size) return false;
  const others = b.entries();
  for (const [key, value] of a.entries()) {
    const [otherKey, otherValue] = others.next().value;
    if (!samePlain(key, otherKey) || !samePlain(value, otherValue)) return false;
  }
  return true;
}

/**
 * `previous` when it says what `next` says, key for key (a handler matching any handler), else
 * `next`. For props worked out again for the same control.
 */
export function keptIfSame(previous, next) {
  if (!previous || !next || previous === next) return next;
  const keys = Object.keys(next);
  if (keys.length !== Object.keys(previous).length) return next;
  for (const key of keys) {
    if (!Object.hasOwn(previous, key)) return next;
    const was = previous[key];
    const now = next[key];
    if (typeof now === 'function') { if (typeof was !== 'function') return next; continue; }
    if (!samePlain(was, now)) return next;
  }
  return previous;
}

