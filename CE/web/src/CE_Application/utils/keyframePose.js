/**
 * keyframePose.js — where a keyframe animation (utils/keyframeAnimation.js, played by CSS) has got to
 * at a moment of its run, worked out the way the browser draws it, so a run can be started again from
 * there instead of from its first frame (an animation's `again: 'carry'`), or eased back to rest from
 * there (`release: 'glide'`; utils/animationFollowUps.js).
 *
 * CSS draws a property between the two frames either side that set it: a frame that leaves it out is
 * passed through, and before the first or after the last frame that sets it, the property runs to
 * the element's own value, the one it has without the animation. The animation's timing function
 * applies to each of those stretches on its own, not to the whole. An iteration that goes back
 * (`alternate`, every second one) draws the same frames at the progress mirrored.
 *
 * The element's own value is known for what moves (none: scale 1, no turn, no offset) and for opacity
 * (1, what a control has unless a state says otherwise); a colour's is the colour the control paints
 * with, which only the renderer knows. A colour between the element's own and a frame is left out of
 * the pose, and the run that starts from it takes that colour from the element, as CSS does.
 */
import { easeFromCss } from './easing.js';

/** The element's own value of each number a frame can set: what CSS runs to past the last frame. */
const OWN = Object.freeze({
  scale: 1, rotate: 0, x: 0, y: 0, opacity: 1,
  turn: 0, shift: 0, panX: 0, panY: 0, zoom: 1, spin: 0,
});

/**
 * Properties CSS draws as one: `translate` is written with both offsets whenever a frame sets either
 * (keyframeAnimation.js frameDeclarations), the image's pan likewise, so a frame that sets x alone
 * sets y to 0 and the two are drawn together.
 */
const PAIRS = Object.freeze([['x', 'y'], ['panX', 'panY']]);
const SINGLES = Object.freeze(['scale', 'rotate', 'opacity', 'turn', 'shift', 'zoom', 'spin']);
const COLOURS = Object.freeze(['fill', 'text']);

/** The stretch around `p` among frames at `ats`: [index before, index after], either may be -1 for the element's own. */
function around(ats, p) {
  if (!ats.length) return null;
  let after = ats.findIndex((at) => at >= p - 1e-9);
  if (after === -1) return [ats.length - 1, -1];
  if (Math.abs(ats[after] - p) < 1e-9) return [after, after];
  return [after - 1, after];
}

function lerp(a, b, t) { return a + (b - a) * t; }

/** Where p sits between two positions, eased: 0 at `from`, 1 at `to`. */
function local(from, to, p, ease) {
  const span = to - from;
  if (!(span > 0)) return 1;
  return ease(Math.min(1, Math.max(0, (p - from) / span)));
}

/** Numbers along frames that set `keys`, at progress p: { key: value } or null when none sets them. */
function sampleNumbers(frames, keys, p, ease) {
  const setting = frames.filter((frame) => keys.some((key) => frame[key] !== undefined));
  if (!setting.length) return null;
  const valueOf = (frame, key) => (frame ? (frame[key] ?? (keys.length > 1 ? 0 : OWN[key])) : OWN[key]);
  const [i, j] = around(setting.map((frame) => frame.at), p);
  const before = i >= 0 ? setting[i] : null;
  const after = j >= 0 ? setting[j] : null;
  const fromAt = before ? before.at : 0;
  const toAt = after ? after.at : 1;
  const t = before === after ? 0 : local(fromAt, toAt, p, ease);
  const out = {};
  for (const key of keys) out[key] = lerp(valueOf(before, key), valueOf(after, key), t);
  return out;
}

const channels = (argb) => [0, 2, 4, 6].map((at) => Number.parseInt(argb.slice(at, at + 2), 16));
const hex = (value) => Math.round(Math.min(255, Math.max(0, value))).toString(16).padStart(2, '0').toUpperCase();

/** A colour along the frames that set it, AARRGGBB, or undefined where it runs to the element's own. */
function sampleColour(frames, key, p, ease) {
  const setting = frames.filter((frame) => frame[key] !== undefined);
  if (!setting.length) return undefined;
  const [i, j] = around(setting.map((frame) => frame.at), p);
  if (i < 0 || j < 0) return undefined;
  const before = setting[i];
  const after = setting[j];
  if (before === after) return before[key];
  const t = local(before.at, after.at, p, ease);
  const a = channels(before[key]);
  const b = channels(after[key]);
  return a.map((value, index) => hex(lerp(value, b[index], t))).join('');
}

const round = (value) => Number(value.toFixed(4));

/**
 * The pose `frames` draw at progress `p` (0..1 along one iteration, already turned for a backward
 * one), under the CSS timing function `easing`: a frame-shaped object of every property any frame
 * sets, except a colour on its way to or from the element's own.
 */
export function framePoseAt(frames, p, easing = 'linear') {
  const ease = typeof easing === 'function' ? easing : easeFromCss(easing);
  const at = Math.min(1, Math.max(0, Number(p) || 0));
  const pose = {};
  for (const pair of PAIRS) {
    const values = sampleNumbers(frames, pair, at, ease);
    if (values) for (const key of pair) pose[key] = round(values[key]);
  }
  for (const key of SINGLES) {
    const values = sampleNumbers(frames, [key], at, ease);
    if (values) pose[key] = round(values[key]);
  }
  for (const key of COLOURS) {
    const colour = sampleColour(frames, key, at, ease);
    if (colour) pose[key] = colour;
  }
  return pose;
}

/**
 * Where a run of `entry` (readKeyframes' shape: frames, duration, delay, iterations, direction,
 * easing) is `elapsed` ms after it began: `{ pose, progress, iteration }`, or null before it has moved
 * (still in its delay) or after it has ended. A loop never ends.
 */
export function runPoseAt(entry, elapsed) {
  const duration = Number(entry?.duration);
  const since = Number(elapsed) - (Number(entry?.delay) || 0);
  if (!(duration > 0) || !(since >= 0)) return null;
  const count = entry.iterations === 'infinite' ? Infinity : Math.max(1, Number(entry.iterations) || 1);
  const iteration = Math.floor(since / duration);
  if (iteration >= count) return null;
  const within = (since - iteration * duration) / duration;
  // CSS's four directions: every iteration back, or every second one, starting forward or back.
  const direction = String(entry.direction ?? 'normal');
  const odd = iteration % 2 === 1;
  const backward = direction === 'reverse' || (direction === 'alternate' && odd) || (direction === 'alternate-reverse' && !odd);
  const progress = backward ? 1 - within : within;
  return { pose: framePoseAt(entry.frames ?? [], progress, entry.easing), progress, iteration };
}

/**
 * The frames of a run that carries on from `pose`: the pose where the first frame was, then the rest
 * as they were. A pulse caught at 1.15 on its way to 1.2 goes on from 1.15, not back to 1.
 */
export function carriedFrames(frames, pose) {
  const rest = (frames ?? []).filter((frame) => frame.at > 0);
  return [{ at: 0, ...pose }, ...(rest.length ? rest : [{ at: 1 }])];
}

/**
 * The frames of a glide back from `pose`: the pose, then nothing, so every property runs to the
 * element's own value as CSS draws past the last frame that sets it.
 */
export function glideFrames(pose) {
  return [{ at: 0, ...pose }, { at: 1 }];
}
