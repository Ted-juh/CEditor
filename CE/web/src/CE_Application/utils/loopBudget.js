/**
 * loopBudget.js — how many things a panel keeps moving, against the owner's budget of ten (the
 * Animation Designer, step 3's measurement; docs/design/animation-designer.md).
 *
 * WHY A BUDGET. A loop costs nothing while it is still and something every frame while it moves:
 * the first one keeps the window drawing sixty frames a second, each one after it adds its own
 * share (tools/scripts/measure-loop-budget.mjs has the numbers). The owner chose ten a panel, with
 * the editor saying so above it, never refusing: the status bar, the Animation tab's chips and the
 * Export tab each say it, in their own words.
 *
 * WHAT COUNTS, and how much:
 *   - a pattern that moves (patternLayers.js), on the control's background or a part's: 1;
 *   - a keyframe animation that loops — set to loop, or left to its default, which loops for an
 *     always or a state trigger (keyframeAnimation.js defaultIterations): 1, or 2 when it turns or
 *     shifts a gradient, which is repainted every frame and measured at about twice a pattern;
 *   - a text effect set to loop: 1;
 *   - a sequence set to loop: 1;
 *   - a panel scene set to loop (sceneRuntime.js, step 5b): each of its clips, 1 each — 2 for one
 *     that turns or shifts a gradient, or moves what a value draws (step 6) — since each one moves
 *     again every time the scene does.
 * A loop that plays only while a state holds counts: it is what the panel can be doing. A transition,
 * a one-shot, a still pattern, a switched-off animation or Animations section, a scene that plays
 * once, and a scene a gesture drives (it moves only while the hand does), count nothing.
 */
import { flatControls } from './containment.js';
import { patternEntries, patternLabel, readPattern } from './patternLayers.js';
import { defaultIterations } from './keyframeAnimation.js';

/** The owner's number, 2026-11-24: ten moving loops a panel. */
export const LOOP_BUDGET = 10;

const controlName = (control) => String(control?._children?.Core?.name || control?._children?.Core?.id || 'Control');

/** Whether an animation node loops, and what it weighs: 0, 1 or 2. */
export function animationLoopWeight(node) {
  if (!node || typeof node !== 'object' || node.enabled === false) return 0;
  const kind = String(node.kind ?? 'transition');
  if (kind === 'sequence') return node.loop === true ? 1 : 0;
  if (kind === 'text') return node.iterations === 'infinite' ? 1 : 0;
  // What a value draws, looping: redrawn by script every frame, as a scene's value clip is (2).
  if (kind === 'value') return node.iterations === 'infinite' || node.iterations === Infinity ? 2 : 0;
  if (kind !== 'keyframes') return 0;
  const iterations = node.iterations === undefined || node.iterations === null || node.iterations === ''
    ? defaultIterations(String(node.trigger?.type ?? 'stateChange'))
    : node.iterations;
  if (iterations !== 'infinite' && iterations !== Infinity) return 0;
  const paintsGradient = (node.frames ?? []).some((frame) => frame && (frame.turn !== undefined || frame.shift !== undefined));
  return paintsGradient ? 2 : 1;
}

function movingPatterns(background, where) {
  return patternEntries(background)
    .filter(([, node]) => { const pattern = readPattern(node); return pattern.enabled && pattern.speed > 0; })
    .map(([name]) => ({ what: `${where}${patternLabel(name)}`, kind: 'pattern', pattern: name, weight: 1 }));
}

// What one control keeps moving, by the control object: a document is immutable, so a control that
// was not written is the same object, and its loops are what they were. The status bar asks after
// every write to the panel, and a script under a hand writes it sixty times a second.
const loopsByControl = new WeakMap();
function controlLoops(control) {
  if (control && typeof control === 'object' && loopsByControl.has(control)) return loopsByControl.get(control);
  const items = [];
  const controlId = control?._children?.Core?.id ?? '';
  const name = controlName(control);
  const add = (entry) => items.push({ controlId, control: name, ...entry });
  for (const entry of movingPatterns(control?._children?.Background, '')) add(entry);
  for (const [partName, part] of Object.entries(control?._children?.Parts?._children ?? {})) {
    for (const entry of movingPatterns(part?._children?.Background, `${partName} › `)) add(entry);
  }
  const section = control?._children?.Animations;
  if (section && section.enabled !== false) {
    for (const [key, node] of Object.entries(section._children ?? {})) {
      const weight = animationLoopWeight(node);
      if (weight) add({ what: key, kind: String(node.kind ?? 'transition'), animation: key, weight });
    }
  }
  if (control && typeof control === 'object') loopsByControl.set(control, items);
  return items;
}

/**
 * Everything a panel keeps moving: `{ count, over, items: [{ controlId, control, what, kind, weight,
 * animation?, pattern? }] }`, `count` weighted, `over` when it passes the budget.
 */
export function panelLoops(controls, budget = LOOP_BUDGET, { scenes = [] } = {}) {
  const items = [];
  for (const control of flatControls(controls ?? [])) items.push(...controlLoops(control));
  const names = new Map(flatControls(controls ?? []).map((control) => [control?._children?.Core?.id, controlName(control)]));
  for (const scene of Array.isArray(scenes) ? scenes : []) {
    // A scene a gesture drives moves only while the hand does: it never loops (sceneClock.js).
    if (scene?.loop !== true || scene?.clock) continue;
    for (const clip of scene.clips ?? []) {
      const paintsGradient = clip.effect?.kind === 'keyframes'
        && (clip.effect.frames ?? []).some((frame) => frame && (frame.turn !== undefined || frame.shift !== undefined));
      // What a value draws is worked out by script and redrawn every frame (valueDrawn.js), as a
      // moving gradient is repainted: it counts as one does.
      const drawsValue = clip.effect?.kind === 'value';
      items.push({
        controlId: clip.controlId,
        control: names.get(clip.controlId) ?? clip.controlId,
        what: `scene ${scene.name} › ${clip.label || clip.target}`,
        kind: 'scene',
        scene: scene.id,
        weight: paintsGradient || drawsValue ? 2 : 1,
      });
    }
  }
  const count = items.reduce((sum, item) => sum + item.weight, 0);
  return { count, over: count > budget, budget, items };
}

/** A scene with more looping clips than this is one line of the list, not a line a clip. */
export const SCENE_LINES_MAX = 5;

/**
 * One line per loop, for a tooltip: "Wave › Pattern 1", "Chrome › sheen (counts 2)". A scene with
 * more than SCENE_LINES_MAX looping clips is one line, where its first clip was: "scene Rain › 324
 * clips (counts 324)". Storm's rain listed 333 lines, which said less than one does.
 */
export function loopLines(items) {
  const perScene = new Map();
  for (const item of items) if (item.kind === 'scene') perScene.set(item.scene, [...(perScene.get(item.scene) ?? []), item]);
  const lines = [];
  const done = new Set();
  for (const item of items) {
    const clips = item.kind === 'scene' ? perScene.get(item.scene) : null;
    if (clips && clips.length > SCENE_LINES_MAX) {
      if (done.has(item.scene)) continue;
      done.add(item.scene);
      const weight = clips.reduce((sum, clip) => sum + clip.weight, 0);
      lines.push(`${item.what.split(' › ')[0]} › ${clips.length} clips (counts ${weight})`);
      continue;
    }
    lines.push(`${item.control} › ${item.what}${item.weight > 1 ? ` (counts ${item.weight})` : ''}`);
  }
  return lines;
}

/**
 * The places "go to each in turn" stops at: every loop on a control, and each scene once, since
 * every clip of a scene is shown in the same place (the Animation Designer, the scene on its
 * timeline). Walking Storm's rain a clip a click was 324 clicks to the same view.
 */
export function loopStops(items) {
  const seen = new Set();
  return items.filter((item) => {
    if (item.kind !== 'scene') return true;
    if (seen.has(item.scene)) return false;
    seen.add(item.scene);
    return true;
  });
}
