/**
 * sceneClock.js — a scene whose playhead is a gesture, not time (step 5c; docs/design/animation-designer.md,
 * "Gestures that drive a scene"). The input sets where the scene should be, 0 to 1 (`target`); this
 * moves what is shown (`shown`) after it, exactly, smoothly, on a spring or fluidly, and carries a
 * released drag on with its speed. Pure: the runtime (sceneRuntime.js) feeds it inputs and frame times.
 *
 * FLUIDLY is for a scene a hand travels through, a notch or a flick at a time. `smooth` eases into
 * each new target, fast then slow, so a hand turning a wheel steadily (a notch every 200 ms) moved the
 * scene in surges, from 12 notches a second down to 1.4 and back, five times a second: it slowed down
 * after every notch (the Deep Zoom's dive, 2026-12-03). `fluid` follows critically damped: its speed
 * rises and falls without a jump, so a steady hand moves it at a nearly steady speed (5 notches a
 * second within a quarter, faster within 4 %), and it comes to rest where the hand left it about half
 * a second after the hand stops, without passing it. A drag let go carries on longer, a new throw
 * adds to what is still moving rather than stopping it dead, and holding the drag still brakes it:
 * flicked again and again, a road keeps rolling (the Night Drive).
 *
 * With reduced motion a driven scene still follows the hand — it is the hand — but exactly, and a
 * drag let go does not carry on.
 */

import { resolvePartPixelRect } from './customComponentLayout.js';

/** How fast `smooth` closes the gap: about 63 % of it in this many milliseconds. */
export const SMOOTH_MS = 90;
/** The spring: stiffness and damping per second; damped a little under critical, so it settles with a small overshoot. */
export const SPRING = Object.freeze({ stiffness: 260, damping: 26 });
/** The longest step the spring takes: a longer frame is taken in several (clockStep). */
export const SPRING_STEP_MS = 16;
/** A released drag's speed falls to about 37 % in this many milliseconds. */
export const CARRY_MS = 300;
/** `fluid`: critically damped at this many radians a second (rests about half a second after the hand). */
export const FLUID_OMEGA = 7;
/** `fluid`: a released drag's speed falls to about 37 % in this many milliseconds, */
export const FLUID_CARRY_MS = 900;
/** and while the drag is held again, in this many: a quick flick keeps most of it, a hold brakes. */
export const FLUID_HOLD_MS = 250;

const clamp01 = (value) => Math.max(0, Math.min(1, Number(value) || 0));

/** How far a drag moved the way the clock goes forward, in pixels. */
export function along(dx, dy, direction = 'up') {
  if (direction === 'down') return Number(dy) || 0;
  if (direction === 'left') return -(Number(dx) || 0);
  if (direction === 'right') return Number(dx) || 0;
  return -(Number(dy) || 0);
}

/**
 * Where one of a control's parts is, in the control's own pixels, for a clock heard on that part
 * alone: from the part's layout and the control's size. Null when it has no such part, or no layout.
 */
export function partRectOf(control, part) {
  const node = control?._children?.Parts?._children?.[part];
  const transform = control?._children?.Transform ?? {};
  const rect = node?._children?.Layout ? resolvePartPixelRect(node._children.Layout, Number(transform.width) || 0, Number(transform.height) || 0) : null;
  return rect && rect.width > 0 && rect.height > 0 ? rect : null;
}

/** Whether a point in the control's pixels is inside a rect. */
export const pointInRect = (point, rect) => !!point && !!rect
  && point.x >= rect.x && point.x <= rect.x + rect.width && point.y >= rect.y && point.y <= rect.y + rect.height;

/** The pointer over a part, as a pointer clock hears it: 0 to 1 across and down the part, and whether it is over it. */
export function pointerInRect(point, rect) {
  if (!point || !rect) return { x: 0, y: 0, inside: false };
  return { x: (point.x - rect.x) / rect.width, y: (point.y - rect.y) / rect.height, inside: pointInRect(point, rect) };
}

export function createClockState() {
  return { target: 0, shown: 0, velocity: 0, carry: 0, startTarget: 0, holding: false, seen: false };
}

/**
 * Feed one input to a clock's state. `kind` is 'value' { normalized }, 'pointer' { x, y, inside },
 * 'press', 'drag' { dx, dy }, 'release' { vx, vy } (pixels a millisecond) or 'wheel' { notches }.
 * Returns whether it changed anything.
 */
export function clockInput(state, clock, kind, payload = {}, { reducedMotion = false } = {}) {
  const before = state.target;
  const exact = reducedMotion || clock.follow === 'exact';
  switch (clock.source) {
    case 'value':
      if (kind !== 'value') return false;
      state.target = clamp01(payload.normalized);
      // The first look is where the scene starts, not something to animate up to.
      if (!state.seen) { state.shown = state.target; state.seen = true; }
      break;
    case 'pointerX':
    case 'pointerY':
      if (kind !== 'pointer') return false;
      if (payload.inside) state.target = clamp01(clock.source === 'pointerX' ? payload.x : payload.y);
      else if (clock.release === 'back') state.target = 0;
      else return false;
      break;
    case 'drag':
      // Fluidly, what is still moving is kept, held back while the hand is on it (clockStep).
      if (kind === 'press') { state.startTarget = state.target; state.holding = true; if (clock.follow !== 'fluid') state.carry = 0; return false; }
      if (kind === 'drag' && state.holding) {
        state.target = clamp01(state.startTarget + along(payload.dx, payload.dy, clock.direction) / clock.span);
        break;
      }
      if (kind === 'release' && state.holding) {
        state.holding = false;
        if (clock.release === 'back') state.target = 0;
        else if (clock.release === 'carry' && !reducedMotion) {
          // Fluidly, a throw adds to what is still moving: thrown again the same way it keeps going.
          state.carry = (clock.follow === 'fluid' ? state.carry : 0) + along(payload.vx, payload.vy, clock.direction) / clock.span;
        } else state.carry = 0;
        break;
      }
      return false;
    case 'wheel':
      if (kind !== 'wheel') return false;
      state.target = clamp01(state.target + (Number(payload.notches) || 0) / clock.span);
      break;
    default:
      return false;
  }
  if (exact) { state.shown = state.target; state.velocity = 0; }
  return state.target !== before || state.carry !== 0 || exact;
}

/** Move a clock's state on by `dt` milliseconds. Returns whether it is still moving. */
export function clockStep(state, clock, dt, { reducedMotion = false } = {}) {
  const ms = Math.max(0, Math.min(64, Number(dt) || 0));
  const fluid = clock.follow === 'fluid' && !reducedMotion;
  if (state.carry) {
    if (state.holding) state.carry *= Math.exp(-ms / FLUID_HOLD_MS);
    else {
      state.target = clamp01(state.target + state.carry * ms);
      state.carry *= Math.exp(-ms / (fluid ? FLUID_CARRY_MS : CARRY_MS));
    }
    if (Math.abs(state.carry) < 2e-5 || (state.target === 0 && state.carry < 0) || (state.target === 1 && state.carry > 0)) state.carry = 0;
  }
  if (reducedMotion || clock.follow === 'exact') {
    state.shown = state.target;
    state.velocity = 0;
  } else if (fluid) {
    // Critically damped toward the target, solved exactly over the step: no jump in speed, no overshoot.
    const t = ms / 1000;
    const w = FLUID_OMEGA;
    const c1 = state.shown - state.target;
    const c2 = state.velocity + w * c1;
    const decay = Math.exp(-w * t);
    state.shown = state.target + (c1 + c2 * t) * decay;
    state.velocity = (c2 - w * (c1 + c2 * t)) * decay;
  } else if (clock.follow === 'spring') {
    // In steps of SPRING_STEP_MS or less. Stepped once a frame, the spring is steady only for frames
    // under about 59 ms (4 - 26s - 260s^2 > 0, s in seconds): on a page drawing fewer than seventeen
    // frames a second each frame overshot further than the last, and a scene following a value swung
    // to its ends and stayed there (the Slider Together panel's followers, at 0 and 1).
    const steps = Math.ceil(ms / SPRING_STEP_MS);
    const s = ms / steps / 1000;
    for (let i = 0; i < steps; i += 1) {
      state.velocity += (SPRING.stiffness * (state.target - state.shown) - SPRING.damping * state.velocity) * s;
      state.shown += state.velocity * s;
    }
  } else {
    state.shown += (state.target - state.shown) * (1 - Math.exp(-ms / SMOOTH_MS));
  }
  const settled = !state.carry && Math.abs(state.target - state.shown) < 1e-4 && Math.abs(state.velocity) < 1e-3;
  if (settled) { state.shown = state.target; state.velocity = 0; }
  return !settled;
}
