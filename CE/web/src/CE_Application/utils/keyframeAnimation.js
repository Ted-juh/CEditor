/**
 * keyframeAnimation.js — the second kind of animation: a shape of its own, played by CSS.
 *
 * A transition eases a property from one style to the next when something changes; it has no
 * shape of its own and nothing to do while nothing changes. A keyframe animation is the other
 * thing — a pulse, a wobble, a lamp blinking — and plays a list of frames, while its trigger holds
 * or once each time it fires.
 *
 * The node:
 *
 *   { kind: 'keyframes', duration, delay, easing,
 *     iterations: <n> | 'infinite',     // default: infinite for always/stateChange, 1 otherwise
 *     direction: 'normal' | 'alternate',
 *     trigger: { type: 'always'|'stateChange'|'valueChange'|'beat'|'script',
 *                to, from,              // stateChange: plays WHILE a To state is active (looping),
 *                                       //   or once on entering one (a finite count)
 *                source, origin,        // valueChange: once per change
 *                every },               // beat: once every N transport beats while it runs
 *     targets: [{ path }],              // only the part matters: 'Parts.<name>…', else the control
 *     frames: [{ at: 0..1, scale, rotate, x, y, opacity,
 *                fill, text,            // colours, AARRGGBB as everywhere else in the document
 *                turn, shift }] }       // the fill gradient's angle (deg) and its stops (%), added
 *
 * HOW IT DRAWS. Frames are written with the INDIVIDUAL transform properties — `scale`, `rotate`,
 * `translate` — not `transform`. A control is already scaled and rotated by its own `transform`
 * (and a state can patch it); an animation that wrote `transform` would replace that, so a knob
 * rotated 30° would snap upright to pulse. The individual properties compose with it instead.
 *
 * HOW IT RESTARTS. A CSS animation restarts when its NAME changes, not when anything else does, so
 * every animation is written twice under two names (`…-a`, `…-b`) and a one-shot that fires again
 * flips between them — the trick utils/chromeMotion.js uses for the workspace swap.
 *
 * HOW COLOUR DRAWS. A control's colour is not painted by the element that moves: a fill sits on
 * an inner layer (`.control-content`, BackgroundRenderer's solid layer, a part's simple background,
 * a vector shape) and text on its own span, each with an inline colour of its own that a keyframe on
 * the moving element cannot reach. So colour frames become separate @keyframes — one per CHANNEL,
 * below — and travel to the layers that paint as inherited custom properties (`--ce-kf-paint` and
 * the rest, colourVariables). Every control and every part sets all four, `none` where it has
 * nothing, so a control's colour pulse does not leak into the parts drawn inside it. Where the
 * moving element is itself the painter (a part whose fill is absorbed onto it, a slider's pointer
 * shape) the renderer appends the channel's list to its own `animation` instead.
 *
 * AND A GRADIENT. `turn` and `shift` frames move a fill gradient's angle and every one of its stops
 * (utils/gradientPaint.js: the registered `--ce-g-turn` and `--ce-g-shift` it is written with). They
 * are the fifth channel, `gradient`, carried to the gradient layer as `--ce-kf-gradient` like the
 * colours, so a sheen can sweep across a chrome fill or a conic gradient spin while the control does
 * not move. 2026-11-24, the Animation Designer's step 3.
 *
 * AND AN IMAGE. `panX`, `panY`, `zoom` and `spin` frames move a fill's background image inside its
 * clip: a slow zoom and drift across a photograph, a dial face turning behind the knob. They are
 * the sixth channel, `image`, carried as `--ce-kf-image` to the element that paints the picture
 * (BackgroundRenderer's `.bg-fill-paint`), whose own `translate`, `scale` and `rotate` they animate —
 * individual properties, so they add to the rotation and flips the image is set with.
 */
import { readTrigger } from './interactionRuntime.js';
import { easingToCss } from './easing.js';
import { describeChange, matchStrength } from './transitionSelection.js';
import { textEffectRules } from './textEffects.js';
import { GRADIENT_VARS } from './gradientPaint.js';
import { cleanValueFrames } from './sceneFormat.js';
import { readOptionStagger, staggeredDelay } from './optionStagger.js';
import { AGAIN_CHOICES, GLIDE_EASING, defaultAgain, followUpsOf } from './animationFollowUps.js';
import { carriedFrames, glideFrames, runPoseAt } from './keyframePose.js';

// `event`: a gesture on the control — click, double-click, long press, flick, a wheel turn — played
// on request from where the gesture is recognised, as `script` is from ce.anim.play. Its id is in
// `trigger.event` (stateMotion.js MOTION_EVENTS); the player needs no branch for it. 2026-11-24.
//
// `valueStep`: each time the value comes to a new step, the range cut into `trigger.steps` (or the
// control's own steps). Unlike valueChange it plays during a drag, once a step however fast the hand
// goes, and it knows which way the value turned: a text effect whose direction is `turn` goes that
// way, and an emitted word (EMIT, below) knows where it came from. A detent, a stream of numbers.
// The Components showcase's Knob, phase 2 (docs/design/component-presets.md). 2026-11-26.
// A keyframe animation on it may follow the turn too (`followTurn`): played mirrored, side for side,
// when the value stepped back (mirroredEntry). A choice group leaning toward the option chosen,
// whichever side that is: the Choice group's Lean. 2026-11-27.
// `hold`: a timed button held to confirm (or waiting for its second click): plays from the moment it
// is held, over exactly as long as it must be held (interactionRuntime.js gives the entry the
// button's own hold time), and stops if it is let go early. A hold's progress, drawn by whatever
// the animation moves: a lamp that fills, a key that colours. The Components showcase's Button.
// `optionsChange`: a choice group's list of options changed (a group whose options depend on
// another's choice, choiceGroupLayout.js dependent rows). CanvasControl asks for the play itself, as
// a script would; the player needs no branch for it. The Choice group's New options. 2026-11-27.
// `clip` and `level`: a meter's level reaching where it clips (its clip lamp's level, else its top
// zone, else full scale: meterLayout.js meterClipAt), or crossing a line of the trigger's own
// (`at`, 0 to 1 along its scale, `way` up, down or both). The level is the meter's reading as it
// arrives, heard and never sent (CanvasControl gives a meter's level as its value). The Meter,
// phase 2. 2026-11-27.
export const KEYFRAME_TRIGGER_TYPES = ['always', 'stateChange', 'valueChange', 'valueStep', 'beat', 'script', 'event', 'hold', 'optionsChange', 'clip', 'level', 'noteOn', 'noteOff', 'chord'];
/** The triggers that only a meter's level fires. */
export const LEVEL_TRIGGER_TYPES = Object.freeze(['clip', 'level']);
/**
 * The triggers that only a keyboard's keys fire (the Keyboard showcase, 2026-11-28): a key going
 * down, a key let go, and three or more keys down together (a chord, again as it changes). Heard
 * from what its keys show (CanvasControl gives them as `signals.keysHeld`): played, echoed or a
 * demo's, and never sent by any of this.
 */
export const NOTE_TRIGGER_TYPES = Object.freeze(['noteOn', 'noteOff', 'chord']);
// How far under its line a level must fall before it can cross it again.
const LEVEL_SLACK = 0.02;

/** What a frame can set, and the value each has when a frame leaves it out. */
export const FRAME_PROPERTIES = ['scale', 'rotate', 'x', 'y', 'opacity'];
export const FRAME_DEFAULTS = Object.freeze({ scale: 1, rotate: 0, x: 0, y: 0, opacity: 1 });

/**
 * EMIT. The kind of animation that makes words rather than moving them: each time it plays (on a
 * step, usually), the control's value, or how far it moved, is thrown out from the pointer's tip
 * (or the dial's centre), along the pointer or straight up, and fades as it goes. Several can be in
 * the air at once. The player keeps each word while it flies; the slider renderer draws them.
 *
 *   { kind: 'emit', shows: 'value' | 'delta' | 'words' | 'count', words, from: 'tip' | 'centre',
 *     direction: 'pointer' | 'up', travel (px), size (px), colour (AARRGGBB or none: the readout's),
 *     duration, delay, easing, trigger }
 *
 * `words` throws words of its own ("SENT", "+1"), and `count` how many times it has thrown (1, 2,
 * 3…), which is what a button can say: it has no value to speak of. On a button a word rises from
 * the key (`centre`) or from its top edge (`tip`); CanvasControl draws it. The Components
 * showcase's Button.
 */
export const EMIT_KIND = 'emit';
export const EMIT_SHOWS = Object.freeze(['value', 'delta', 'words', 'count', 'note', 'chord']);
/** What a keyboard throws: the name of the note that went down ("C4"), from its key; a chord's ("Am7"). */
export const NOTE_EMIT_SHOWS = Object.freeze(['note', 'chord']);
/** Words of its own, as many as read at a glance. */
export const EMIT_WORDS_LIMIT = 24;
export const EMIT_FROM = Object.freeze(['tip', 'centre']);
export const EMIT_DIRECTIONS = Object.freeze(['pointer', 'up']);
const EMIT_LIMITS = { travel: [0, 400], size: [6, 72], duration: [80, 5000] };
const clampTo = (value, [low, high], fallback) => {
  const n = Number(value);
  return Number.isFinite(n) ? Math.min(high, Math.max(low, n)) : fallback;
};

/** An emit animation read with every field defaulted and in range; null when it is not one or is off. */
export function readEmit(animation, key = '', { timeScale = 1 } = {}) {
  if (!animation || typeof animation !== 'object' || animation.enabled === false) return null;
  if (String(animation.kind ?? '') !== EMIT_KIND) return null;
  const scale = Number(timeScale) > 0 ? Number(timeScale) : 1;
  const duration = clampTo(animation.duration, EMIT_LIMITS.duration, 700) * scale;
  const delay = Math.max(0, Number(animation.delay) || 0) * scale;
  const emit = {
    shows: EMIT_SHOWS.includes(animation.shows) ? animation.shows : 'value',
    words: String(animation.words ?? '').trim().slice(0, EMIT_WORDS_LIMIT),
    from: EMIT_FROM.includes(animation.from) ? animation.from : 'tip',
    direction: EMIT_DIRECTIONS.includes(animation.direction) ? animation.direction : 'pointer',
    travel: clampTo(animation.travel, EMIT_LIMITS.travel, 36),
    size: clampTo(animation.size, EMIT_LIMITS.size, 12),
    colour: cleanFrameColour(animation.colour),
    duration,
    delay,
    easing: easingToCss(animation),
  };
  return {
    name: String(animation.name ?? key),
    emit,
    moves: false,
    part: '',
    duration,
    delay,
    iterations: 1,
    trigger: readTrigger(animation),
    frames: [],
    span: delay + duration,
  };
}

/**
 * The limits a frame value is kept to — past them a typo, not a design. Scale went from ten to a
 * hundred (the owner, 2026-12-03): the Deep Zoom's million times took a clip a world, and nothing could
 * zoom past ten times in one clip; a hundred still catches a slip of the keyboard.
 */
const FRAME_LIMITS = { scale: [0, 100], rotate: [-3600, 3600], x: [-2000, 2000], y: [-2000, 2000], opacity: [0, 1] };

/** The colours a frame can set: the fill it paints with, and its text. */
export const FRAME_COLOURS = ['fill', 'text'];

/** What a frame can do to a fill gradient: turn it (degrees) and shift its stops (percent). */
export const FRAME_GRADIENT = ['turn', 'shift'];
const GRADIENT_LIMITS = { turn: [-3600, 3600], shift: [-200, 200] };

/**
 * What a frame can do to a fill's image (AND AN IMAGE, below): pan it across and down (percent of
 * the box), zoom it (times its size) and spin it (degrees), inside the clip it is painted in.
 */
export const FRAME_IMAGE = ['panX', 'panY', 'zoom', 'spin'];
const IMAGE_LIMITS = { panX: [-200, 200], panY: [-200, 200], zoom: [0.1, 10], spin: [-3600, 3600] };

/**
 * A frame colour as the document stores colours — AARRGGBB, upper case — or null. Six digits are
 * opaque. Nothing else is accepted, and that is not tidiness: the colour is written into a <style>
 * element, and a value that is only ever eight hex digits has nothing in it to escape.
 */
export function cleanFrameColour(value) {
  const hex = String(value ?? '').trim().replace(/^#/, '');
  if (/^[0-9a-fA-F]{8}$/.test(hex)) return hex.toUpperCase();
  if (/^[0-9a-fA-F]{6}$/.test(hex)) return `FF${hex.toUpperCase()}`;
  return null;
}

/** AARRGGBB to CSS `#RRGGBBAA`. */
const colourCss = (argb) => `#${argb.slice(2)}${argb.slice(0, 2)}`;

/**
 * Where a colour frame is painted. Fill is three channels because three kinds of element paint a
 * fill — a box (background-color), a shape (fill), a line (stroke) — and an element animates the
 * one property it paints with, not all three: a knob's arc is a path with fill="none", and filling
 * it would draw a pie.
 */
export const COLOUR_CHANNELS = Object.freeze({
  paint: { frame: 'fill', property: 'background-color' },
  shape: { frame: 'fill', property: 'fill' },
  stroke: { frame: 'fill', property: 'stroke' },
  text: { frame: 'text', property: 'color' },
});
/** The fifth channel: a fill gradient's turn and shift (see AND A GRADIENT). */
export const GRADIENT_CHANNEL = 'gradient';
/** The sixth: a fill image's pan, zoom and spin (see AND AN IMAGE). */
export const IMAGE_CHANNEL = 'image';
const CHANNEL_NAMES = [...Object.keys(COLOUR_CHANNELS), GRADIENT_CHANNEL, IMAGE_CHANNEL];

/** A new keyframe animation's frames: a gentle pulse that ends where it starts. */
export const PULSE_FRAMES = Object.freeze([
  Object.freeze({ at: 0, scale: 1 }),
  Object.freeze({ at: 0.5, scale: 1.08 }),
  Object.freeze({ at: 1, scale: 1 }),
]);

/** Loop while the trigger holds, or play a set number of times each time it fires. */
export function defaultIterations(triggerType) {
  return triggerType === 'always' || triggerType === 'stateChange' ? 'infinite' : 1;
}

/** Where a keyframe animation plays: the part its first target names, or '' for the control. */
export function keyframePart(animation) {
  for (const target of animation?.targets ?? []) {
    const path = String(target?.path ?? '').trim();
    if (!path) continue;
    if (path.startsWith('Parts.')) return path.split('.')[1] || '';
    return '';
  }
  return '';
}

/** Frames with known properties only, numbers in range, sorted by position. */
export function cleanFrames(frames) {
  const out = [];
  for (const frame of Array.isArray(frames) ? frames : []) {
    if (!frame || typeof frame !== 'object') continue;
    const at = Number(frame.at);
    if (!Number.isFinite(at)) continue;
    const clean = { at: Math.min(1, Math.max(0, at)) };
    for (const key of FRAME_PROPERTIES) {
      const value = Number(frame[key]);
      if (frame[key] === undefined || frame[key] === null || frame[key] === '' || !Number.isFinite(value)) continue;
      const [lo, hi] = FRAME_LIMITS[key];
      clean[key] = Math.min(hi, Math.max(lo, value));
    }
    for (const key of FRAME_COLOURS) {
      const colour = cleanFrameColour(frame[key]);
      if (colour) clean[key] = colour;
    }
    for (const key of FRAME_GRADIENT) {
      const value = Number(frame[key]);
      if (frame[key] === undefined || frame[key] === null || frame[key] === '' || !Number.isFinite(value)) continue;
      const [lo, hi] = GRADIENT_LIMITS[key];
      clean[key] = Math.min(hi, Math.max(lo, value));
    }
    for (const key of FRAME_IMAGE) {
      const value = Number(frame[key]);
      if (frame[key] === undefined || frame[key] === null || frame[key] === '' || !Number.isFinite(value)) continue;
      const [lo, hi] = IMAGE_LIMITS[key];
      clean[key] = Math.min(hi, Math.max(lo, value));
    }
    out.push(clean);
  }
  return out.sort((a, b) => a.at - b.at);
}

function readIterations(animation, triggerType) {
  const raw = animation?.iterations;
  if (raw === 'infinite' || raw === Infinity) return 'infinite';
  const n = Number(raw);
  if (Number.isFinite(n) && n >= 1) return Math.min(1000, Math.round(n));
  return defaultIterations(triggerType);
}

/**
 * Where an animation turns and scales a control about: `{ x, y }`, fractions of its box (0, 0 the
 * top left, 1, 1 the bottom right), or null for the middle, CSS's default. `origin` on an animation
 * or a scene's clip. A pine that bends in the wind bends about its foot (`{ x: 0.5, y: 1 }`); with no
 * origin to set, Storm drew each pine in the top half of a box twice its height (Animation Designer
 * record, item 12).
 */
export function readOrigin(animation) {
  const raw = animation?.origin;
  if (!raw || typeof raw !== 'object') return null;
  const part = (v) => { const n = Number(v); return Number.isFinite(n) ? Math.min(1, Math.max(0, n)) : 0.5; };
  const x = part(raw.x);
  const y = part(raw.y);
  return x === 0.5 && y === 0.5 ? null : { x, y };
}

/** An origin as CSS's transform-origin value: "50% 100%". */
export const originCSS = (origin) => `${+(origin.x * 100).toFixed(3)}% ${+(origin.y * 100).toFixed(3)}%`;

/**
 * One keyframe animation, read for playing. Null when it is switched off, is not a keyframe
 * animation, or has no frames to play.
 */
export function readKeyframes(animation, key = '', { timeScale = 1 } = {}) {
  if (!animation || typeof animation !== 'object' || animation.enabled === false) return null;
  if (String(animation.kind ?? '') !== 'keyframes') return null;
  const frames = cleanFrames(animation.frames);
  if (!frames.length) return null;
  const trigger = readTrigger(animation);
  const scale = Number(timeScale) > 0 ? Number(timeScale) : 1;
  const duration = Math.max(0, Number.isFinite(Number(animation.duration)) ? Number(animation.duration) : 600) * scale;
  const delay = Math.max(0, Number.isFinite(Number(animation.delay)) ? Number(animation.delay) : 0) * scale;
  const iterations = readIterations(animation, trigger.type);
  return {
    name: String(animation.name ?? key),
    // Whether any frame moves or fades it. A colour-only animation writes no motion keyframes.
    moves: frames.some((frame) => FRAME_PROPERTIES.some((property) => frame[property] !== undefined)),
    part: keyframePart(animation),
    duration,
    delay,
    easing: easingToCss(animation),
    iterations,
    direction: animation.direction === 'alternate' ? 'alternate' : 'normal',
    trigger,
    frames,
    // Each step only: mirrored, side for side, when the value stepped back (mirroredEntry, below).
    followTurn: animation.followTurn === true && trigger.type === 'valueStep',
    // Where it turns and scales the control about; null for the middle (readOrigin).
    origin: readOrigin(animation),
    // On a choice group's every option, each this many ms after the last (optionStagger.js).
    optionStagger: readOptionStagger(animation, scale),
    // How long one firing runs. Infinity for a loop, which never finishes on its own.
    span: iterations === 'infinite' ? Infinity : delay + duration * iterations,
    // Set off again while it plays, and its state ending (utils/animationFollowUps.js). `againSet`:
    // chosen, rather than the trigger's default, which a play request (a click, a script) follows.
    ...followUpsOf(animation, { timeScale: scale }),
  };
}

/**
 * A value animation (step 6, utils/valueDrawn.js) as the keyframe player plays it: the same triggers,
 * runs and restarts, with `value` holding the effect instead of CSS frames. It moves what a knob's or
 * a slider's value draws, which CanvasControl works out a frame at a time from the run's start.
 */
export function readValueAnimation(animation, key = '', { timeScale = 1 } = {}) {
  if (!animation || typeof animation !== 'object' || animation.enabled === false) return null;
  if (String(animation.kind ?? '') !== 'value') return null;
  const frames = cleanValueFrames(animation.frames);
  if (!frames) return null;
  const trigger = readTrigger(animation);
  const scale = Number(timeScale) > 0 ? Number(timeScale) : 1;
  const duration = Math.max(10, Number.isFinite(Number(animation.duration)) ? Number(animation.duration) : 1200) * scale;
  const delay = Math.max(0, Number.isFinite(Number(animation.delay)) ? Number(animation.delay) : 0) * scale;
  const iterations = readIterations(animation, trigger.type);
  const effect = { kind: 'value', easing: String(animation.easing ?? 'inOutCubic'), frames };
  if (animation.bezier !== undefined) effect.bezier = animation.bezier;
  if (animation.spring !== undefined) effect.spring = animation.spring;
  return {
    name: String(animation.name ?? key),
    value: effect,
    moves: false,
    part: '',
    duration,
    delay,
    iterations,
    trigger,
    frames: [],
    span: iterations === 'infinite' ? Infinity : delay + duration * iterations,
  };
}

const number = (value) => Number(Number(value).toFixed(4)).toString();

/** One frame as CSS declarations, using the individual transform properties. */
function frameDeclarations(frame) {
  const out = [];
  if (frame.scale !== undefined) out.push(`scale:${number(frame.scale)}`);
  if (frame.rotate !== undefined) out.push(`rotate:${number(frame.rotate)}deg`);
  if (frame.x !== undefined || frame.y !== undefined) out.push(`translate:${number(frame.x ?? 0)}px ${number(frame.y ?? 0)}px`);
  if (frame.opacity !== undefined) out.push(`opacity:${number(frame.opacity)}`);
  return out.join(';');
}

/** A short, stable name for a set of frames: equal frames share their @keyframes. */
export function framesHash(frames) {
  const text = JSON.stringify(frames);
  let h = 5381;
  for (let i = 0; i < text.length; i += 1) h = ((h * 33) ^ text.charCodeAt(i)) >>> 0;
  return h.toString(36);
}

// The hash of a read entry's frames, worked out once per list. A scene a hand or a clock drives
// poses every clip again on each frame it moves, and the name of a clip's @keyframes is in every
// pose; hashing a clip of a hundred frames each time was most of what dragging such a scene cost.
// Frames read for playing (cleanFrames, mirroredEntry, channelFramesOf) are new lists, never changed.
const hashes = new WeakMap();
function hashOf(frames) {
  let hash = hashes.get(frames);
  if (hash === undefined) { hash = framesHash(frames); hashes.set(frames, hash); }
  return hash;
}

/**
 * An entry that follows the turn (`followTurn`, on Each step) as it plays when the value stepped back:
 * its frames mirrored side for side, every sideways move and turn the other way, so a lean toward
 * the next choice leans toward the one before when the choice goes back. Its own frames hash to a
 * rule of its own. The Components showcase's Choice group, Lean (docs/design/component-presets.md).
 */
const mirrored = new WeakMap();
export function mirroredEntry(entry) {
  if (!mirrored.has(entry)) {
    mirrored.set(entry, {
      ...entry,
      frames: entry.frames.map((frame) => ({
        ...frame,
        // 0 - n rather than -n: a frame at rest stays at 0, not -0.
        ...(frame.x !== undefined ? { x: 0 - frame.x } : {}),
        ...(frame.rotate !== undefined ? { rotate: 0 - frame.rotate } : {}),
      })),
    });
  }
  return mirrored.get(entry);
}

/** The @keyframes rule for one phase of one entry. Numbers and a hash only — nothing to escape. */
export function keyframesRule(entry, phase = 'a') {
  const body = entry.frames
    .map((frame) => `${number(frame.at * 100)}%{${frameDeclarations(frame)}}`)
    .join('');
  return `@keyframes ce-kf-${hashOf(entry.frames)}-${phase}{${body}}`;
}

/**
 * The timing after an animation's name: duration, easing, delay, count, direction, fill mode.
 *
 * `at` poses it rather than plays it (the Animation Designer's playhead, step 5): the delay moves
 * back by `at` ms and the animation is paused, so the browser shows exactly where it is at that
 * moment and nothing moves. `fill` is a scene clip's: it holds its first frame before it starts and
 * its last after (`both`), where a control's own animation leaves the element as it was (`none`).
 */
function timing(entry, { at = null, fill = 'none' } = {}) {
  const count = entry.iterations === 'infinite' ? 'infinite' : String(entry.iterations);
  const posed = Number.isFinite(at);
  const delay = staggeredDelay(entry.delay - (posed ? at : 0), entry.optionStagger);
  return `${Math.round(entry.duration)}ms ${entry.easing} ${delay} ${count} ${entry.direction} ${fill}${posed ? ' paused' : ''}`;
}

/**
 * The `animation` value for an entry in a phase.
 * Fill mode none: when a run ends, the element is its own style again — a pulse that ends at scale
 * 1.08 by mistake does not stick there.
 */
export function animationValue(entry, phase = 'a', options = {}) {
  // Staggered over a choice group's options, each holds its first frame until its turn: an option
  // that cascades in is not there before it does.
  const fill = options.fill ?? (entry.optionStagger ? 'backwards' : 'none');
  return `ce-kf-${hashOf(entry.frames)}-${phase} ${timing(entry, { ...options, fill })}`;
}

/**
 * The frames that set a channel's colour, as [{ at, colour }] — empty when none do. For the gradient
 * channel, the frames that turn or shift it, as [{ at, turn?, shift? }].
 */
export function channelFrames(entry, channel) {
  if (channel === IMAGE_CHANNEL) {
    return entry.frames
      .filter((frame) => FRAME_IMAGE.some((key) => frame[key] !== undefined))
      .map((frame) => ({ at: frame.at, ...Object.fromEntries(FRAME_IMAGE.filter((key) => frame[key] !== undefined).map((key) => [key, frame[key]])) }));
  }
  if (channel === GRADIENT_CHANNEL) {
    return entry.frames
      .filter((frame) => frame.turn !== undefined || frame.shift !== undefined)
      .map((frame) => ({
        at: frame.at,
        ...(frame.turn !== undefined ? { turn: frame.turn } : {}),
        ...(frame.shift !== undefined ? { shift: frame.shift } : {}),
      }));
  }
  const key = COLOUR_CHANNELS[channel]?.frame;
  return key ? entry.frames.filter((frame) => frame[key] !== undefined).map((frame) => ({ at: frame.at, colour: frame[key] })) : [];
}

// A channel's frames of a read entry, once per entry and channel: the rule and the value below ask for
// them on every pose. Kept here, never handed out, so nothing else can change a list that is hashed.
const channelLists = new WeakMap();
function channelFramesOf(entry, channel) {
  let lists = channelLists.get(entry);
  if (!lists) { lists = new Map(); channelLists.set(entry, lists); }
  if (!lists.has(channel)) lists.set(channel, channelFrames(entry, channel));
  return lists.get(channel);
}

/**
 * One channel's @keyframes. Colour values are AARRGGBB by the time they get here (cleanFrames), so
 * like the motion rule this is numbers, hex and a hash — nothing to escape. A frame that leaves the
 * colour out is not in this rule at all, and the colour eases through it from the frames either side.
 */
export function colourKeyframesRule(entry, channel, phase = 'a') {
  const frames = channelFramesOf(entry, channel);
  if (channel === IMAGE_CHANNEL) {
    // A frame that pans writes both axes (a pan along one is none along the other); one that only
    // zooms or spins leaves translate out, so the pan eases through it from the frames either side.
    const body = frames.map((frame) => {
      const declarations = [];
      if (frame.panX !== undefined || frame.panY !== undefined) declarations.push(`translate:${number(frame.panX ?? 0)}% ${number(frame.panY ?? 0)}%`);
      if (frame.zoom !== undefined) declarations.push(`scale:${number(frame.zoom)}`);
      if (frame.spin !== undefined) declarations.push(`rotate:${number(frame.spin)}deg`);
      return `${number(frame.at * 100)}%{${declarations.join(';')}}`;
    }).join('');
    return `@keyframes ce-kf-${channel}-${hashOf(frames)}-${phase}{${body}}`;
  }
  if (channel === GRADIENT_CHANNEL) {
    const body = frames.map((frame) => {
      const declarations = [];
      if (frame.turn !== undefined) declarations.push(`${GRADIENT_VARS.turn}:${number(frame.turn)}deg`);
      if (frame.shift !== undefined) declarations.push(`${GRADIENT_VARS.shift}:${number(frame.shift)}%`);
      return `${number(frame.at * 100)}%{${declarations.join(';')}}`;
    }).join('');
    return `@keyframes ce-kf-${channel}-${hashOf(frames)}-${phase}{${body}}`;
  }
  const { property } = COLOUR_CHANNELS[channel];
  const body = frames.map((frame) => `${number(frame.at * 100)}%{${property}:${colourCss(frame.colour)}}`).join('');
  return `@keyframes ce-kf-${channel}-${hashOf(frames)}-${phase}{${body}}`;
}

/** A channel's `animation` value, on the same clock as the entry's motion: same timing, same phase. */
export function colourAnimationValue(entry, channel, phase = 'a', options = {}) {
  return `ce-kf-${channel}-${hashOf(channelFramesOf(entry, channel))}-${phase} ${timing(entry, options)}`;
}

/**
 * Whether a looping state animation should be playing in this frame: a To state is active, or —
 * for a To of "any" — any state at all is.
 */
function stateHolds(trigger, activeStates) {
  const active = new Set((activeStates ?? []).map((state) => String(state).trim().toLowerCase()).filter(Boolean));
  const to = trigger.to ?? [];
  if (!to.length || to.includes('*')) return active.size > 0;
  if (to.includes('default') && active.size === 0) return true;
  return to.some((state) => active.has(state));
}

/**
 * One control's keyframe player. Like the transition tracker it remembers the frame before, which
 * is what "fired" means; unlike it, its output is not a transition but a list of animations to
 * apply, per part ('' is the control), plus the @keyframes they need.
 *
 * `next(runtime, { reducedMotion, beats, plays })`:
 *   - `beats` is the transport position while it runs, null while it does not;
 *   - `plays` is `{ [animationName]: seq }` for this control, from ce.anim.play and the stage's
 *     Play — a seq that moved since the last frame is a request to play that animation now.
 */
export function createKeyframePlayer({ now = () => (typeof performance !== 'undefined' ? performance.now() : Date.now()) } = {}) {
  let previousFrame = null;
  let previousBeatSlot = new Map();     // name -> floor(beats / every)
  let previousStepSlot = new Map();     // name -> the step the value was on (valueStep)
  let emitted = [];                     // words in the air: [{ id, name, emit, at, value, from, turn, count }]
  let emitSeq = 0;
  const previousEmitValue = new Map();  // name -> the value when its last word was thrown
  const emitCount = new Map();          // name -> how many words it has thrown
  let previousPlays = {};
  const heldBefore = new Map();         // name -> whether a looping state animation's state held
  const runs = new Map();               // name -> { phase, startedAt } for anything that has played
  const levelSides = new Map();         // name -> 1 above its line, -1 below: a level trigger's side
  const keysBefore = new Map();         // name -> the keys down at the last frame, for a note trigger

  // Which side of its line a level is on now, and whether it just crossed the way the trigger asks.
  // Above at the line itself; below again only once a little under it (LEVEL_SLACK), so a level that
  // sits on the line does not cross it every frame.
  const levelCrossing = (name, signals, trigger) => {
    const v = Number(signals?.valueNormalized);
    if (!Number.isFinite(v)) return false;
    const at = trigger.type === 'clip' ? Number(signals?.clipAt ?? 1) : trigger.at;
    const way = trigger.type === 'clip' ? 'up' : trigger.way;
    const before = levelSides.get(name);
    const side = v >= at - 1e-9 ? 1 : (before === 1 && v > at - LEVEL_SLACK ? 1 : -1);
    levelSides.set(name, side);
    if (before === undefined || side === before) return false;
    return way === 'both' || (way === 'up' ? side > 0 : side < 0);
  };
  let last = { parts: new Map(), colours: new Map(), texts: new Map(), values: [], emits: [], rules: '', fired: [], wakeAt: null, key: '' };

  // A word thrown: the value now and the value at the last word, for a delta.
  // A word of its own or a count needs no value: a button has none.
  const throwWord = (entry, t, value, turn) => {
    // A word of its own, a count, a note's name and a chord's are their own words: none is a number
    // to throw a difference of.
    const own = entry.emit.shows === 'words' || entry.emit.shows === 'count' || NOTE_EMIT_SHOWS.includes(entry.emit.shows);
    if (!own && !Number.isFinite(value)) return;
    const from = previousEmitValue.get(entry.name) ?? value;
    previousEmitValue.set(entry.name, value);
    const count = (emitCount.get(entry.name) ?? 0) + 1;
    emitCount.set(entry.name, count);
    emitted.push({ id: (emitSeq += 1), name: entry.name, emit: entry.emit, at: t, value, from, turn, count });
  };

  // A run starts afresh in the other phase, which restarts its CSS animation. `extra` is what it plays
  // besides its own frames (`pieces`: a carried run, a glide back), how long it runs (`span`), and a
  // release under way.
  const flip = (name, t, turn = null, extra = {}) => {
    const run = runs.get(name);
    runs.set(name, { phase: run?.phase === 'a' ? 'b' : 'a', startedAt: t, turn: turn ?? run?.turn ?? 1, ...extra });
  };

  // --- Set off again, and a state ending (utils/animationFollowUps.js) ---------------------------
  //
  // A run plays its PIECES, one after the next: the entry itself as a rule has always played it
  // (mirrored on a step back; a loop finishing its round plays as many rounds as it has begun), or
  // what a follow-up gave it instead: a carried run's pose-to-end, then the rest of its count; a
  // glide back from the pose to rest. Each piece is an `animation` of its own on the element, its
  // `delay` counted from the run's start.

  const againOf = (entry) => (AGAIN_CHOICES.includes(entry.again) ? entry.again : defaultAgain(entry.trigger?.type));
  const GLIDE_CSS = easingToCss({ easing: GLIDE_EASING });

  const piecesOf = (entry, run) => {
    if (run?.pieces) return run.pieces;
    const moving = entry.followTurn && (run?.turn ?? 1) < 0 ? mirroredEntry(entry) : entry;
    return [{
      frames: moving.frames, duration: entry.duration, delay: entry.delay,
      iterations: run?.rounds ?? entry.iterations, direction: entry.direction, easing: entry.easing,
    }];
  };

  // The piece of a run playing at t, with how long the run has gone: null before its first.
  const pieceAt = (entry, run, t) => {
    const elapsed = t - run.startedAt;
    const pieces = piecesOf(entry, run);
    for (let index = pieces.length - 1; index >= 0; index -= 1) {
      if (elapsed >= pieces[index].delay) return { piece: pieces[index], elapsed };
    }
    return null;
  };

  // Where a run has got to at t, as runPoseAt says (the piece playing, the iteration it is in): null
  // before it moves or after it ends.
  const poseOfRun = (entry, run, t) => {
    const live = pieceAt(entry, run, t);
    const at = live ? runPoseAt(live.piece, live.elapsed) : null;
    return at ? { ...at, ...live } : null;
  };

  /**
   * A colour the pose could not say, because it is on its way to or from the element's own colour,
   * which only the renderer knows (keyframePose.js): its frames as the run plays them, from where
   * the run has got to (a delay as far back as the run has gone), for `iterations`. Started with a
   * new run, it goes on exactly as it was going, so it never jumps. Null when every colour is known.
   */
  const colourOnward = (at, iterations) => {
    const keys = FRAME_COLOURS.filter((key) => at.pose[key] === undefined && at.piece.frames.some((frame) => frame[key] !== undefined));
    if (!keys.length) return null;
    const frames = at.piece.frames
      .filter((frame) => keys.some((key) => frame[key] !== undefined))
      .map((frame) => ({ at: frame.at, ...Object.fromEntries(keys.filter((key) => frame[key] !== undefined).map((key) => [key, frame[key]])) }));
    return { keys, piece: { ...at.piece, frames, delay: at.piece.delay - at.elapsed, iterations } };
  };
  // Frames without the colours another piece plays.
  const without = (frames, keys) => frames.map((frame) => Object.fromEntries(Object.entries(frame).filter(([key]) => !keys.includes(key))));

  // Still playing: begun and not past its end. A release is not the animation playing.
  const busyAt = (run, t) => !!run && !run.release && t < run.startedAt + (run.span ?? 0);

  // Carry on from here: the pose it has reached, then the rest of its frames, then the rest of its
  // count as it would have played them. Null where there is no one pose to start from.
  const carriedRun = (entry, run, t, turn) => {
    if (entry.text || entry.value || entry.optionStagger || !entry.frames?.length) return null;
    const at = poseOfRun(entry, run, t);
    if (!at) return null;
    const base = entry.followTurn && (turn ?? run.turn ?? 1) < 0 ? mirroredEntry(entry).frames : entry.frames;
    const count = entry.iterations === 'infinite' ? 1 : Math.max(1, entry.iterations);
    // A colour the pose cannot say plays on as it was going, to the end of the run it was in.
    const onward = colourOnward(at, at.piece.iterations);
    const keys = onward?.keys ?? [];
    const pieces = [{ frames: without(carriedFrames(base, at.pose), keys), duration: entry.duration, delay: 0, iterations: 1, direction: 'normal', easing: entry.easing }];
    if (count > 1) {
      // The rest of its count: the second iteration onwards, which goes back first when it alternates.
      pieces.push({
        frames: without(base, keys), duration: entry.duration, delay: entry.duration, iterations: count - 1,
        direction: entry.direction === 'alternate' ? 'alternate-reverse' : entry.direction, easing: entry.easing,
      });
    }
    if (onward) pieces.push(onward.piece);
    return { pieces, span: entry.duration * count };
  };

  /**
   * Set a one-shot off, by its `again`: started over, ignored while it plays, carried on from the pose
   * it has reached, or remembered and played once more when it ends. True when it starts now.
   */
  const setOff = (entry, t, turn = null) => {
    const run = runs.get(entry.name);
    const again = againOf(entry);
    if (!busyAt(run, t) || again === 'restart') {
      flip(entry.name, t, turn, { span: entry.span });
      return true;
    }
    if (again === 'finish') return false;
    if (again === 'queue') {
      runs.set(entry.name, { ...run, queued: { turn } });
      return false;
    }
    flip(entry.name, t, turn, carriedRun(entry, run, t, turn) ?? { span: entry.span });
    return true;
  };

  // A loop's state has ended: it stops at once, finishes the round it is in, or glides back to rest.
  const releaseLoop = (entry, run, t) => {
    // A text effect's own timing, piece by piece; anything else's is the entry's.
    const duration = entry.text ? entry.text.duration : entry.duration;
    const delay = entry.text ? entry.text.delay : entry.delay;
    if (!(duration > 0)) return;
    const elapsed = t - run.startedAt - delay;
    if (!(elapsed > 0)) return;   // not moving yet: nothing to finish, nothing to glide from
    if (entry.release === 'round') {
      // The rounds it has begun; back and forth, the pair, so it ends where it began. A text effect's
      // pieces start one after another: the last of them ends that much later.
      let rounds = Math.floor(elapsed / duration) + 1;
      if (entry.direction === 'alternate' && rounds % 2 === 1) rounds += 1;
      const tail = entry.text ? (entry.text.stagger ?? 0) * 64 : 0;
      runs.set(entry.name, { ...run, release: 'round', rounds, until: run.startedAt + delay + rounds * duration + tail });
      return;
    }
    if (entry.release === 'glide' && !entry.optionStagger && !entry.text && !entry.value && entry.frames?.length) {
      const at = poseOfRun(entry, run, t);
      if (!at) return;
      // A colour the pose cannot say finishes the round it is in, back to the element's own.
      const onward = colourOnward(at, at.iteration + 1);
      const pieces = [{ frames: without(glideFrames(at.pose), onward?.keys ?? []), duration: entry.releaseMs, delay: 0, iterations: 1, direction: 'normal', easing: GLIDE_CSS }];
      let until = t + entry.releaseMs;
      if (onward) {
        pieces.push(onward.piece);
        until = Math.max(until, t + onward.piece.delay + onward.piece.duration * onward.piece.iterations);
      }
      flip(entry.name, t, null, { pieces, release: 'glide', until, span: until - t });
    }
  };

  return {
    next(runtime, { reducedMotion = false, beats = null, plays = {} } = {}) {
      const catalog = runtime?.keyframes;
      const frame = { activeStates: runtime?.activeStates ?? [], signals: runtime?.signals ?? {} };
      const change = describeChange(previousFrame, frame);
      previousFrame = frame;
      const t = now();
      const fired = [];
      const entries = catalog?.enabled && !catalog.reducedMotion && !reducedMotion ? (catalog.entries ?? []) : [];
      const playing = new Map();          // name -> phase
      // Not drawn this frame (reduced motion, the section or the animation switched off): a release
      // under way and a play waiting for its end are over. Drawn again later, the same animation name
      // would start from its top, and a loop finishing its round would play its rounds afresh long
      // after the pointer had gone (found by the exploratory run, 2026-12-02).
      const drawn = new Set(entries.map((entry) => entry.name));
      for (const [name, run] of runs) {
        if (!drawn.has(name) && (run.release || run.queued)) runs.delete(name);
      }

      for (const entry of entries) {
        const trigger = entry.trigger;
        // Finish, then once more: set off while it played, it plays again now it has ended.
        const waiting = runs.get(entry.name);
        if (waiting?.queued && t >= waiting.startedAt + (waiting.span ?? 0)) {
          flip(entry.name, t, waiting.queued.turn, { span: entry.span });
          fired.push(entry.name);
          if (entry.emit) throwWord(entry, t, Number(frame.signals?.valueNormalized), waiting.queued.turn ?? 1);
        }
        const requested = plays?.[entry.name] !== undefined && plays[entry.name] !== previousPlays?.[entry.name];
        // A request (a gesture, ce.anim.play, the stage's Play) starts it over, as it always did, unless
        // the animation says what being set off again does: then a one-shot follows that. A loop, a hold
        // and an animation that plays all the time are not set off again.
        const looping = trigger.type === 'always' || trigger.type === 'hold' || (trigger.type === 'stateChange' && entry.iterations === 'infinite');
        let startedNow = false;
        if (requested) {
          if (looping || !entry.againSet) { flip(entry.name, t, null, { span: entry.span }); startedNow = true; } else startedNow = setOff(entry, t);
          if (startedNow) fired.push(entry.name);
        }

        if (trigger.type === 'always') {
          if (!runs.has(entry.name)) runs.set(entry.name, { phase: 'a', startedAt: t });
          playing.set(entry.name, runs.get(entry.name).phase);
          continue;
        }

        if (trigger.type === 'hold') {
          // Held to confirm: from the moment the hold begins, once, for as long as it lasts. Let go
          // early, it stops where it was and the part goes back; held to the end, the button fires
          // (the Executed state) as it reaches its last frame.
          const holds = frame.signals?.pending === true;
          const held = heldBefore.get(entry.name) === true;
          heldBefore.set(entry.name, holds);
          if (holds && !held && !requested) { flip(entry.name, t); fired.push(entry.name); }
          if (holds || requested) playing.set(entry.name, runs.get(entry.name).phase);
          if (entry.emit && holds && !held) throwWord(entry, t, Number(frame.signals?.valueNormalized), 1);
          continue;
        }

        if (trigger.type === 'stateChange' && entry.iterations === 'infinite') {
          // A loop plays while its state holds and stops when it does not. A play request restarts
          // it if it is playing; it does not start a loop whose state is not there.
          const holds = stateHolds(trigger, frame.activeStates);
          const held = heldBefore.get(entry.name) === true;
          heldBefore.set(entry.name, holds);
          const run = runs.get(entry.name);
          if (holds && !held && !requested) {
            if (run?.release === 'round' && t < run.until) {
              // Back before its round was over: it never stopped, so it goes on as it was.
              const { release: _release, rounds: _rounds, until: _until, ...going } = run;
              runs.set(entry.name, going);
            } else {
              flip(entry.name, t, null, { span: entry.span });
              if (!change.first) fired.push(entry.name);
            }
          } else if (!holds && held && run && !run.release && !change.first) {
            releaseLoop(entry, run, t);
          }
          const now = runs.get(entry.name);
          if (holds || (now?.release && t < now.until)) playing.set(entry.name, now.phase);
          continue;
        }

        let fire = false;
        if (trigger.type === 'stateChange') {
          // A finite state animation plays once on the way in, by the transition rules' forward match.
          fire = !change.first && matchStrength({ trigger: { ...trigger, reverse: false } }, change, frame.signals) >= 3;
        } else if (trigger.type === 'valueChange') {
          // Once per change. While the last run is still going, what it does is its `again`, which on
          // a value change is to let it finish unless told otherwise: a knob turned by MIDI would
          // otherwise restart its pulse every frame and never get past the first one. Never during a
          // drag, by the same reasoning as the transitions.
          fire = !change.first && frame.signals?.dragging !== true
            && matchStrength({ trigger }, change, frame.signals) > 0;
        } else if (trigger.type === 'valueStep') {
          // Once a step, during a drag too: the step the value is on, rounded, so a knob of four
          // choices (0, 1/3, 2/3, 1) cut into three steps lands on each exactly.
          const v = Number(frame.signals?.valueNormalized);
          const slot = Number.isFinite(v) ? Math.round(v * Math.max(1, trigger.steps || 20)) : null;
          const before = previousStepSlot.get(entry.name);
          previousStepSlot.set(entry.name, slot);
          if (Number.isFinite(v) && !previousEmitValue.has(entry.name)) previousEmitValue.set(entry.name, v);
          if (slot !== null && before !== undefined && before !== null && slot !== before && !requested) {
            const turn = slot > before ? 1 : -1;
            if (setOff(entry, t, turn)) {
              fired.push(entry.name);
              if (entry.emit) throwWord(entry, t, v, turn);
            }
          }
          if (runs.has(entry.name)) playing.set(entry.name, runs.get(entry.name).phase);
          continue;
        } else if (trigger.type === 'clip' || trigger.type === 'level') {
          // A meter's level crossing a line: its clip point (signals.clipAt, utils/meterLayout.js), or
          // the trigger's own, the way it says. Once a crossing; the first sighting only sets which
          // side it is on, as a panel opening loud has not "clipped".
          const crossed = levelCrossing(entry.name, frame.signals, trigger);
          fire = crossed && !requested;
        } else if (NOTE_TRIGGER_TYPES.includes(trigger.type)) {
          // A keyboard's keys: once for each frame a key went down (noteOn) or came up (noteOff), and
          // for a chord once three or more are down, again each time it changes. The first sighting
          // only learns what is down, as a panel opening with a key held has not "played" it. A word
          // thrown is the note that went down, the highest if several did at once, or the chord.
          const held = Array.isArray(frame.signals?.keysHeld) ? frame.signals.keysHeld : [];
          const before = keysBefore.get(entry.name);
          keysBefore.set(entry.name, held);
          if (before) {
            const down = held.filter((n) => !before.includes(n));
            const up = before.filter((n) => !held.includes(n));
            const changed = down.length > 0 || up.length > 0;
            const word = trigger.type === 'chord' ? held : (trigger.type === 'noteOff' ? up : down).at(-1);
            fire = trigger.type === 'noteOn' ? down.length > 0
              : trigger.type === 'noteOff' ? up.length > 0
                : changed && held.length >= 3;
            if (fire && !requested && entry.emit) {
              if (setOff(entry, t)) { fired.push(entry.name); throwWord(entry, t, word, 1); }
              fire = false;
            }
          }
        } else if (trigger.type === 'beat') {
          const every = Math.max(1, trigger.every || 1);
          const slot = Number.isFinite(beats) ? Math.floor(beats / every) : null;
          const before = previousBeatSlot.get(entry.name);
          fire = slot !== null && before !== undefined && before !== null && slot !== before;
          previousBeatSlot.set(entry.name, slot);
        }
        if (fire && !requested && setOff(entry, t)) { fired.push(entry.name); startedNow = true; }
        // A word thrown on any other trigger (a click, a script): the value as it is now.
        if (entry.emit) {
          const v = Number(frame.signals?.valueNormalized);
          if (Number.isFinite(v) && !previousEmitValue.has(entry.name)) previousEmitValue.set(entry.name, v);
          if (startedNow) throwWord(entry, t, v, 1);
        }
        // A one-shot stays applied after it ends (fill mode none leaves the element as it was), so a
        // re-render never restarts it; only a flip of its name does.
        if (runs.has(entry.name)) playing.set(entry.name, runs.get(entry.name).phase);
      }
      previousPlays = { ...(plays ?? {}) };

      const parts = new Map();
      const colours = new Map();          // part -> { paint, shape, stroke, text } animation lists
      const origins = new Map();          // part -> { x, y }: what the last to move it turns about
      const texts = new Map();            // part -> [{ name, effect, phase, trigger }]: text effects
      const values = [];                  // [{ name, effect, phase, startedAt, delay, duration, iterations }]
      const rules = [];
      const keyParts = [];
      for (const entry of entries) {
        const phase = playing.get(entry.name);
        if (!phase) continue;
        if (entry.value) {
          // What the value draws (step 6): no CSS; CanvasControl works it out from when the run began.
          const startedAt = runs.get(entry.name)?.startedAt ?? t;
          // A loop finishing its round counts to the rounds it has begun.
          const rounds = runs.get(entry.name)?.rounds;
          values.push({ name: entry.name, effect: entry.value, phase, startedAt, delay: entry.delay, duration: entry.duration, iterations: rounds ?? entry.iterations });
          keyParts.push(`v:${entry.name}:${phase}:${startedAt}:${rounds ?? ''}`);
          continue;
        }
        if (entry.text) {
          // A text effect (utils/textEffects.js): the renderer cuts the text and gives each piece its
          // animation; here, which effect plays on which text, in which phase, and its rules.
          // A direction of `turn` goes the way the value last turned (valueStep).
          const effect = entry.text.direction === 'turn' ? { ...entry.text, direction: turnDirection(entry.text, runs.get(entry.name)?.turn ?? 1) } : entry.text;
          const list = texts.get(entry.part) ?? [];
          // When it started: a part with several effects plays them one at a time (an out, then the
          // in that brings the words back), and the renderer needs to know whose turn it is.
          // A loop finishing its round counts to the rounds it has begun: the same animation names
          // (textEffectHash leaves the count out), so the browser goes on with each piece's.
          const rounds = runs.get(entry.name)?.rounds;
          const played = rounds ? { ...effect, iterations: rounds } : effect;
          list.push({ name: entry.name, effect: played, phase, trigger: entry.trigger, startedAt: runs.get(entry.name)?.startedAt ?? t });
          texts.set(entry.part, list);
          rules.push(textEffectRules(effect, { phase }));
          // Words a part draws in SVG (a meter's legend, a key's) colour by their fill, inherited from
          // the part's paint and its colour frames, so the effect's own colour is played on the fill.
          if (entry.part) rules.push(textEffectRules(effect, { phase, colourProperty: 'fill' }));
          keyParts.push(`${entry.part}:tx:${entry.name}:${phase}:${effect.direction}:${rounds ?? ''}`);
          continue;
        }
        // Its pieces (piecesOf): the entry as it is, mirrored on a step back, or what a follow-up
        // gave the run instead.
        for (const piece of piecesOf(entry, runs.get(entry.name))) {
          const drawn = { ...entry, ...piece };
          if (piece.frames.some((frame) => FRAME_PROPERTIES.some((property) => frame[property] !== undefined))) {
            const list = parts.get(entry.part) ?? [];
            list.push(animationValue(drawn, phase));
            parts.set(entry.part, list);
            // One origin an element: the last animation on it that names one sets it (sceneModel.js).
            if (entry.origin) { origins.set(entry.part, entry.origin); keyParts.push(`${entry.part}:o:${originCSS(entry.origin)}`); }
            rules.push(keyframesRule(drawn, phase));
            keyParts.push(`${entry.part}:${animationValue(drawn, phase)}`);
          }
          for (const channel of CHANNEL_NAMES) {
            if (!channelFrames(drawn, channel).length) continue;
            const lists = colours.get(entry.part) ?? emptyChannels();
            lists[channel].push(colourAnimationValue(drawn, channel, phase));
            colours.set(entry.part, lists);
            rules.push(colourKeyframesRule(drawn, channel, phase));
            keyParts.push(`${entry.part}:${colourAnimationValue(drawn, channel, phase)}`);
          }
        }
      }
      // The words still in the air; the rest have faded.
      emitted = entries.length ? emitted.filter((word) => t < word.at + word.emit.delay + word.emit.duration + 200) : [];
      for (const word of emitted) keyParts.push(`w:${word.id}`);
      // When a run set off while it played ends, so it can play once more: the player only runs when
      // its control is drawn again, and nothing else may draw it then (CanvasControl wakes it).
      let wakeAt = null;
      for (const entry of entries) {
        const run = runs.get(entry.name);
        if (!run?.queued) continue;
        const at = run.startedAt + (run.span ?? 0);
        if (wakeAt === null || at < wakeAt) wakeAt = at;
      }
      const key = keyParts.join('|');
      if (key === last.key) {
        // Nothing to restyle: hand back the same objects, so a beat tick or a re-render of a control
        // whose animations did not change touches nothing downstream.
        last = { ...last, fired, wakeAt };
        return last;
      }
      last = { parts, colours, texts, values, emits: emitted, rules: [...new Set(rules)].join('\n'), fired, wakeAt, key, origins };
      return last;
    },
    reset() {
      previousFrame = null;
      previousBeatSlot = new Map();
      previousStepSlot = new Map();
      previousEmitValue.clear();
      levelSides.clear();
      emitted = [];
      previousPlays = {};
      heldBefore.clear();
      runs.clear();
      last = { parts: new Map(), colours: new Map(), texts: new Map(), values: [], emits: [], rules: '', fired: [], wakeAt: null, key: '', origins: new Map() };
    },
  };
}

/**
 * Where a text effect whose direction is `turn` goes when the value turned up (1) or down (-1): a
 * roll, a reel or an odometer rolls up when the value rose and down when it fell, as a counter's
 * digits do; a push or a wipe carries the text left as the value rises, the next word coming in
 * from the right, as a carousel does, and right as it falls.
 */
export function turnDirection(effect, turn) {
  const up = turn >= 0;
  if (['push', 'wipe'].includes(effect?.effect)) return up ? 'left' : 'right';
  return up ? 'up' : 'down';
}

const emptyChannels = () => ({ paint: [], shape: [], stroke: [], text: [], gradient: [], image: [] });

/**
 * The CSS for one part's (or the control's) animations: `animation:…;`, or ''.
 * `extra` is colour channel lists for an element that both moves and paints (see HOW COLOUR DRAWS).
 */
export function animationDeclaration(list, { svg = false, extra = [], origin = null } = {}) {
  const all = [...(list ?? []), ...(extra ?? [])];
  if (!all.length) return '';
  // An SVG shape scales and rotates about the user-space origin unless told otherwise; a pulse that
  // swings the pointer off towards the top-left corner is not a pulse. An animation's own origin
  // (readOrigin) is a point of the box, as the middle is.
  const at = origin && list?.length ? originCSS(origin) : 'center';
  const where = svg && list?.length ? `transform-box:fill-box;transform-origin:${at};` : (origin && list?.length ? `transform-origin:${at};` : '');
  return `${where}animation:${all.join(', ')};`;
}

/**
 * The control's own fill frames (`colours`, part to channels, '' the control) moved onto `body`, the
 * part that stands for a control drawn with its parts (utils/partsBody.js), ahead of the part's own
 * frames, so a frame aimed at the part still wins. `channels` are the ones moved: a meter's or a
 * button's SVG parts paint with the shape channel alone; a knob's or a slider's rendered parts
 * (editor/InteractivePartRenderer.svelte) are an HTML box, a polygon or a line, and paint with
 * whichever of paint, shape and stroke they are, as they would for a frame aimed at them. `colours`
 * unchanged where there is no body or nothing on the control.
 */
export function controlColoursOnBody(colours, body, channels = ['shape']) {
  const own = colours?.get?.('');
  if (!body || !channels.some((channel) => own?.[channel]?.length)) return colours;
  const part = colours.get(body) ?? {};
  const next = new Map(colours);
  const moved = Object.fromEntries(channels.map((channel) => [channel, [...(own[channel] ?? []), ...(part[channel] ?? [])]]));
  next.set(body, { ...Object.fromEntries(CHANNEL_NAMES.map((channel) => [channel, []])), ...part, ...moved });
  return next;
}

/**
 * The custom properties that carry one control's or part's colour animations to the layers that
 * paint it, and its gradient's turn and shift. All five, always — `none` where there is nothing — because they inherit: a part that
 * left them unset would paint with its control's pulse. `skip` names channels the element applies
 * itself and must not hand on (a part whose fill is absorbed onto it paints its own box).
 */
export function colourVariables(channels, { skip = [] } = {}) {
  return CHANNEL_NAMES
    .map((channel) => {
      const list = skip.includes(channel) ? [] : (channels?.[channel] ?? []);
      return `--ce-kf-${channel}:${list.length ? list.join(', ') : 'none'};`;
    })
    .join('');
}
