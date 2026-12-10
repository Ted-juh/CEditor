/**
 * loopBudgetStore.js — the open panel's loops against the budget (utils/loopBudget.js), for the three
 * places that say so: the status bar, the Animation tab's chips and the Export tab. Each one's click
 * goes to the next thing that loops, one at a time, with the Animation tab open on it.
 */
import { derived, get, readable } from 'svelte/store';
import { activePanel, openAnimationDesigner } from './panels.js';
import { activateEditorTargetOnPanel } from './editorTarget.js';
import { displayTabRequest } from './displayTab.js';
import { panelLoops, loopLines, loopStops } from '../utils/loopBudget.js';
import { samePlain } from '../utils/keptIfSame.js';

/**
 * `{ count, over, budget, items }` for the open panel. Told again only when it says something else: a
 * derived store tells its subscribers of every new object, and every write to the panel made one, so
 * the status bar, its tooltip and the chips worked themselves out again at every value a script wrote.
 */
export const panelLoopSummary = readable(panelLoops([]), (set) => {
  let last = null;
  return activePanel.subscribe(($panel) => {
    const next = panelLoops($panel?.controls ?? [], undefined, { scenes: $panel?.animationScenes ?? [] });
    if (last && samePlain(last, next)) return;
    last = next;
    set(next);
  });
});

/** The tooltip every place shows: what loops, one a line. */
export const panelLoopLines = derived(panelLoopSummary, ($summary) => loopLines($summary.items));

let cursor = 0;

/** Select the next looping control and open the Animation tab on it (on the loop, where it is one). */
export function showNextLoop() {
  const items = loopStops(get(panelLoopSummary).items);
  const panel = get(activePanel);
  if (!items.length || !panel) return null;
  const item = items[cursor % items.length];
  cursor += 1;
  // A scene's loop is the Animation Designer's to show: the scene and its clips on one timeline.
  if (item.kind === 'scene') { openAnimationDesigner(panel.id); return item; }
  activateEditorTargetOnPanel(panel.id, 'animation', item.controlId, { focus: item.animation ?? null });
  displayTabRequest.set({ tab: 'animation' });
  return item;
}
