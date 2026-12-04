/**
 * animationClipboard.js — the animation the Animation tab's Copy took, waiting for Paste.
 *
 * A store rather than state in the tab, because the way to another control goes through it: the
 * tab stays on the control it was opened with, so copying from one control to another means
 * copying, pointing the tab at the other, and pasting — and the dock can unmount the tab on the
 * way. It is the editor's own clipboard, not the system's: what it holds is a document node, and
 * nothing outside the editor could do anything with it.
 *
 * `{ animation, from }`: the node as it was copied (a copy, so later edits to the original do not
 * reach it) and the name of the control it came from, for the Paste button's tooltip.
 */
import { writable } from 'svelte/store';

export const animationClipboard = writable(null);

export function copyAnimationToClipboard(animation, from = '') {
  if (!animation || typeof animation !== 'object') return;
  animationClipboard.set({ animation: JSON.parse(JSON.stringify(animation)), from: String(from ?? '') });
}

export function clearAnimationClipboard() {
  animationClipboard.set(null);
}
