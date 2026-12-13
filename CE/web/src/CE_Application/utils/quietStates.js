// quietStates.js — whether a control's States change anything on their own.
//
// Every control type starts with states (2026-12-08): the fourteen with looks of their own (the
// buttons, the slider and knob, the choice group...) and forty-two others with QUIET ones,
// Hover, Pressed, Focused, Dragging and Disabled with nothing in their patches
// (models/interactionDefaults.js createQuietStates). A quiet state draws nothing. It is there so
// an animation has something to play on: a Group's hover, a Label's press, a Meter switched off.
//
// (Not the Custom component, whose states are its author's, nor the internal TestBox.)
//
// So a States section counts only for what it holds, as an Animations section does
// (sceneryModel.js animationsPlay). The readers that used to ask "does it have any states" now ask
// this instead, because the honest answer to what they wanted to know did not change:
//
//   - the ground (sceneryModel.js) folds a still control into one picture. A Label with a quiet
//     Hover is as still as one without; a Label whose Hover turns it red is not. An animation that
//     plays on the hover keeps it live through animationsPlay, as before. The scenery image
//     (sceneryCompile.js) passes quiet states over the same way.
//   - the runtime (interactionRuntime.js resolveInteractiveControl) copies a control to lay its
//     states on it. A quiet state has nothing to lay, so the control keeps the fast path, and its
//     active states are still reported for the animations keyed to them.
//
// Part baking (staticPartBaking.js) still refuses a component with any state: it applies only to
// Custom components, which start with none.

function isEmptyMap(value) {
  if (value == null) return true;
  if (typeof value !== 'object' || Array.isArray(value)) return false;
  return Object.keys(value).length === 0;
}

/** Whether one state's patches change anything: a component patch, or a patch on any part. */
export function stateChangesSomething(state) {
  if (!state || typeof state !== 'object' || state.enabled === false) return false;
  const patches = state.patches;
  if (patches == null) return false;
  if (typeof patches !== 'object' || Array.isArray(patches)) return true;
  for (const [key, value] of Object.entries(patches)) {
    if (key === 'parts' && value && typeof value === 'object' && !Array.isArray(value)) {
      if (Object.values(value).some((map) => !isEmptyMap(map))) return true;
      continue;
    }
    if (!isEmptyMap(value)) return true;
  }
  return false;
}

/** Whether a States section changes anything: switched on, with a state that patches something. */
export function statesChangeSomething(statesSection) {
  if (!statesSection || typeof statesSection !== 'object' || statesSection.enabled === false) return false;
  return Object.values(statesSection._children ?? {}).some(stateChangesSomething);
}

/** Whether a States section holds any state at all, quiet or not. */
export function hasStates(statesSection) {
  return Object.keys(statesSection?._children ?? {}).length > 0;
}
