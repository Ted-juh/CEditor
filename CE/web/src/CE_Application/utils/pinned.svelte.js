/**
 * pinned.svelte.js — a value worked out from state that changes far more often than the value does.
 *
 * A `$derived` marks everything that reads it as possibly changed the moment anything IT reads
 * changes, before it knows whether its own value will: Svelte pushes "maybe dirty" down the graph and
 * pulls to check. For a value read by every control on a panel and worked out from the panel (the
 * panel's control set, the sets a control may name, its captions), that push reached every control on
 * every write to any one of them, since a write replaces the panel. Each control's props are one spread
 * (PanelPreviewSurface, `previewPropsFor`), and Svelte reads the spread for every prop it is asked
 * for, so one maybe-dirty value marked each control's every prop: one write to a knob on Storm visited
 * 43,000 reactions to change ten controls (animation-performance.md, item 2).
 *
 * A pinned value is state: it is set only when the value it is worked out to is not the same, so a
 * write that leaves it as it was marks nothing beyond the one effect that works it out. That effect is
 * a pre-effect of the component that pins it, so it runs before the component's template, and the
 * controls in it read the new value in the same flush.
 *
 * Read synchronously between a write and the next flush (an event handler, straight after the write
 * it made), a pinned value is still the one before the write. Pin only what such a read does not
 * depend on: a panel's set, its id, its captions, none of which a value or a press changes.
 *
 * Pin once, where many read, and count before and after. Pinned in each control instead (whether a
 * Label shows the control's caption, CanvasControl), it made a write to one knob on Storm visit 6,600
 * MORE reactions, not fewer, and the flush took longer; why was not traced, and it is not pinned there.
 *
 * Called during a component's initialisation, so its effect belongs to that component.
 */
import { untrack } from 'svelte';

/**
 * `compute` is read now and again whenever what it reads changes; `same(was, next)` says whether the
 * value is unchanged (identity by default). Returns a getter for the value.
 */
export function pinned(compute, same = Object.is) {
  let value = $state.raw(untrack(compute));
  $effect.pre(() => {
    const next = compute();
    untrack(() => { if (!same(value, next)) value = next; });
  });
  return () => value;
}
