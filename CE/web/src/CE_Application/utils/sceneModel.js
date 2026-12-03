/**
 * sceneModel.js — what a scene is to the Animation Designer, and how it plays (step 5;
 * docs/design/animation-designer.md). The data and its checking are sceneFormat.js.
 *
 * TWO KINDS OF SCENE, ONE TIMELINE. A panel scene (`panel.scenes`) is clips on any controls on one
 * time axis. A control's own keyframe animations and text effects are listed as scenes too — the
 * owner's "separate AND as a scene": one animation, two views, never a copy. Retiming one of those
 * in the timeline writes the animation itself (its delay and its duration).
 *
 * HOW A SCENE PLAYS. Each clip is turned into an animation node (`clipAnimation`) that the keyframe
 * and text players already read, with the clip's start as its delay, and `sceneControlOutput` gives
 * one control what those players give it — the animations for each part, the colour channels, the
 * text effects and their @keyframes — which CanvasControl adds to its own. Played, every clip starts
 * at the scene's start and waits its delay; posed (`at`, the playhead), each is paused at that
 * moment. A clip holds its first frame before it starts and its last after (fill `both`), so a
 * control that fades in at 1.2 s is not seen before it.
 *
 * SEVERAL CLIPS ON ONE PLACE. The clip that started last decides, as a control's value clips already
 * do (valueDrawn.js): fade in, then fade out; type the words in, then out. Each element's clips are
 * laid down in the order they start, so a later one wins while it plays and after; and a clip that
 * moves a property an earlier one on the same element already moves holds only its last frame
 * (`forwards`), not its first before it starts — that frame belonged to the earlier clip, and was
 * hiding it. Words draw one text effect at a time, so of a run of words' text clips the one that has
 * started is drawn: by the playhead when posed, and while a scene runs, by `elapsed`, which the
 * control moves on as each later clip starts (textSwitchTimes), its animation counted from then.
 */
import { newSceneId, cleanClip, cleanScene, SCENE_MAX_LENGTH, VALUE_TARGET, PATTERN_PLACE, patternPlace } from './sceneFormat.js';
import {
  readKeyframes, animationValue, keyframesRule, channelFrames, colourAnimationValue, colourKeyframesRule,
  COLOUR_CHANNELS, GRADIENT_CHANNEL, IMAGE_CHANNEL,
} from './keyframeAnimation.js';
import { readTextEffect, textEffectRules, TEXT_EFFECTS, TEXT_EFFECT_NAMES } from './textEffects.js';
import { flatControls } from './containment.js';
import { patternEntries, patternLabel } from './patternLayers.js';
import { partPlace } from './targetPaths.js';
import { isSliderFamily, isSliderRendererPart } from './anatomyWords.js';
import { BUTTON_DEVICE_TYPES, isButtonDevicePart } from '../models/buttonDeviceParts.js';
import { METER_DEVICE_TYPES, isMeterDevicePart } from '../models/meterDeviceParts.js';
import { motionSummary } from '../models/componentMotion.js';

const CHANNELS = [...Object.keys(COLOUR_CHANNELS), GRADIENT_CHANNEL, IMAGE_CHANNEL];
const deepCopy = (value) => JSON.parse(JSON.stringify(value));

// --- The library's effects ------------------------------------------------------------------------

const keyframesEffect = (frames, extra = {}) => ({ kind: 'keyframes', easing: 'outCubic', iterations: 1, direction: 'normal', frames, ...extra });
// What a knob's or slider's value draws (step 6, valueDrawn.js). Each ends on the live value: the
// effect hands back to it.
const valueEffect = (frames, easing = 'inOutCubic') => ({ kind: 'value', easing, frames });

/**
 * What the library offers to drop on a track: each text effect in and out, and moves and paint as
 * keyframes. `category` is the library's filter; `target` where it goes when dropped on a control.
 */
export const SCENE_EFFECTS = Object.freeze([
  ...TEXT_EFFECT_NAMES.flatMap((name) => ['in', 'out'].map((way) => ({
    id: `text:${name}:${way}`,
    label: `${TEXT_EFFECTS[name].label} ${way}`,
    category: ['push', 'roll', 'wipe', 'crossfade', 'reel', 'odometer'].includes(name) ? 'Swap' : 'Text',
    target: 'Text',
    length: 900,
    effect: { kind: 'text', effect: name, way, iterations: 1 },
  }))),
  { id: 'move:fadeIn', label: 'Fade in', category: 'Move', target: 'Transform', length: 500, effect: keyframesEffect([{ at: 0, opacity: 0 }, { at: 1, opacity: 1 }]) },
  { id: 'move:fadeOut', label: 'Fade out', category: 'Move', target: 'Transform', length: 500, effect: keyframesEffect([{ at: 0, opacity: 1 }, { at: 1, opacity: 0 }]) },
  { id: 'move:rise', label: 'Rise in', category: 'Move', target: 'Transform', length: 600, effect: keyframesEffect([{ at: 0, y: 16, opacity: 0 }, { at: 1, y: 0, opacity: 1 }]) },
  { id: 'move:pop', label: 'Pop', category: 'Move', target: 'Transform', length: 400, effect: keyframesEffect([{ at: 0, scale: 0.6, opacity: 0 }, { at: 0.7, scale: 1.08, opacity: 1 }, { at: 1, scale: 1 }], { easing: 'outQuad' }) },
  { id: 'move:pulse', label: 'Pulse', category: 'Move', target: 'Transform', length: 500, effect: keyframesEffect([{ at: 0, scale: 1 }, { at: 0.5, scale: 1.08 }, { at: 1, scale: 1 }], { easing: 'inOutQuad' }) },
  { id: 'move:spin', label: 'Spin', category: 'Move', target: 'Transform', length: 800, effect: keyframesEffect([{ at: 0, rotate: 0 }, { at: 1, rotate: 360 }], { easing: 'inOutQuad' }) },
  { id: 'paint:sheen', label: 'Gradient sheen', category: 'Paint', target: 'Transform', length: 1600, effect: keyframesEffect([{ at: 0, shift: -100 }, { at: 1, shift: 100 }], { easing: 'linear' }) },
  { id: 'paint:turn', label: 'Gradient turn', category: 'Paint', target: 'Transform', length: 2000, effect: keyframesEffect([{ at: 0, turn: 0 }, { at: 1, turn: 360 }], { easing: 'linear' }) },
  { id: 'paint:flash', label: 'Colour flash', category: 'Paint', target: 'Transform', length: 400, effect: keyframesEffect([{ at: 0, fill: 'FFFFFFFF' }, { at: 1 }], { easing: 'outQuad' }) },
  // The fill's image, inside its clip (keyframeAnimation.js, AND AN IMAGE): a slow zoom and drift
  // across a photograph, and a face turning behind the control.
  { id: 'paint:imageDrift', label: 'Image drift', category: 'Paint', target: 'Transform', length: 6000, effect: keyframesEffect([{ at: 0, zoom: 1, panX: 0, panY: 0 }, { at: 1, zoom: 1.15, panX: -4, panY: -3 }], { easing: 'inOutQuad' }) },
  { id: 'paint:imageSpin', label: 'Image spin', category: 'Paint', target: 'Transform', length: 8000, effect: keyframesEffect([{ at: 0, spin: 0 }, { at: 1, spin: 360 }], { easing: 'linear' }) },
  // On one of the control's patterns (target 'Patterns': its first, or a part's first when it has
  // none of its own, unless dropped on another's track): the pattern as a whole, faded or moved, its
  // own scroll going on underneath.
  { id: 'pattern:fadeIn', label: 'Pattern fades in', category: 'Pattern', target: 'Patterns', length: 700, effect: keyframesEffect([{ at: 0, opacity: 0 }, { at: 1, opacity: 1 }]) },
  { id: 'pattern:fadeOut', label: 'Pattern fades out', category: 'Pattern', target: 'Patterns', length: 700, effect: keyframesEffect([{ at: 0, opacity: 1 }, { at: 1, opacity: 0 }]) },
  { id: 'pattern:rise', label: 'Pattern rises in', category: 'Pattern', target: 'Patterns', length: 800, effect: keyframesEffect([{ at: 0, y: 14, opacity: 0 }, { at: 1, y: 0, opacity: 1 }]) },
  { id: 'pattern:pulse', label: 'Pattern pulse', category: 'Pattern', target: 'Patterns', length: 600, effect: keyframesEffect([{ at: 0, scale: 1, opacity: 1 }, { at: 0.5, scale: 1.12, opacity: 0.6 }, { at: 1, scale: 1, opacity: 1 }], { easing: 'inOutQuad' }) },
  { id: 'pattern:flicker', label: 'Pattern flicker', category: 'Pattern', target: 'Patterns', length: 500, effect: keyframesEffect([{ at: 0, opacity: 1 }, { at: 0.2, opacity: 0.2 }, { at: 0.4, opacity: 0.9 }, { at: 0.6, opacity: 0.3 }, { at: 1, opacity: 1 }], { easing: 'linear' }) },
  { id: 'value:sweep', label: 'Ring sweep', category: 'Value', target: VALUE_TARGET, length: 1200, effect: valueEffect([{ at: 0, value: 0 }, { at: 0.55, value: 1 }, { at: 1 }]) },
  { id: 'value:rise', label: 'Rise to value', category: 'Value', target: VALUE_TARGET, length: 800, effect: valueEffect([{ at: 0, value: 0 }, { at: 1 }], 'outCubic') },
  { id: 'value:fall', label: 'Fall to value', category: 'Value', target: VALUE_TARGET, length: 800, effect: valueEffect([{ at: 0, value: 1 }, { at: 1 }], 'outCubic') },
  { id: 'value:reach', label: 'Reach full and back', category: 'Value', target: VALUE_TARGET, length: 900, effect: valueEffect([{ at: 0 }, { at: 0.45, value: 1 }, { at: 1 }]) },
  { id: 'value:wiggle', label: 'Wiggle', category: 'Value', target: VALUE_TARGET, length: 700, effect: valueEffect([{ at: 0 }, { at: 0.2, by: 0.06 }, { at: 0.4, by: -0.05 }, { at: 0.6, by: 0.03 }, { at: 0.8, by: -0.015 }, { at: 1 }], 'inOutQuad') },
]);
export const SCENE_EFFECT_CATEGORIES = Object.freeze(['All', 'Text', 'Swap', 'Move', 'Paint', 'Pattern', 'Value', 'Mine']);

/**
 * Whether a control's own renderer draws this part — a knob's, a button's or a meter's anatomy —
 * rather than drawing it as a part with a background of its own, as CanvasControl decides.
 */
function drawnByItsRenderer(control, part) {
  const type = String(control?._children?.Core?.controlType ?? '');
  if (isSliderFamily(control)) return isSliderRendererPart(part);
  if (BUTTON_DEVICE_TYPES.has(type)) return isButtonDevicePart(part);
  if (METER_DEVICE_TYPES.has(type)) return isMeterDevicePart(part);
  return false;
}

/**
 * The places a control's patterns give a clip, in the background's order: its own first
 * (`Patterns.<name>`), then each part's (`Parts.<part>.Patterns.<name>`), in the parts' order. Only
 * a part drawn as a part draws its background's patterns; a button's key has a pattern of its own kind.
 */
export function patternPlacesOf(control) {
  const own = patternEntries(control?._children?.Background).map(([name]) => `Patterns.${name}`);
  const parts = Object.entries(control?._children?.Parts?._children ?? {})
    .filter(([part]) => !drawnByItsRenderer(control, part))
    .flatMap(([part, node]) => patternEntries(node?._children?.Background).map(([name]) => `Parts.${part}.Patterns.${name}`));
  return [...own, ...parts].filter((place) => PATTERN_PLACE.test(place));
}

/** Whether a keyframe effect only moves and fades, which is all a pattern clip can show. */
export function effectOnlyMoves(effect) {
  if (effect?.kind !== 'keyframes') return false;
  const moves = new Set(['at', 'scale', 'rotate', 'x', 'y', 'opacity']);
  return (effect.frames ?? []).every((frame) => Object.keys(frame ?? {}).every((key) => moves.has(key)));
}
const EFFECT_BY_ID = new Map(SCENE_EFFECTS.map((entry) => [entry.id, entry]));

/** A library effect by id. */
export const sceneEffect = (id) => EFFECT_BY_ID.get(id) ?? null;

/**
 * A clip effect from one of your animation presets (animationPresetModel.js): its first keyframe,
 * text or value animation, without the trigger, targets and timing a clip gives it. Null for
 * anything else. A value animation's place is always what the value draws.
 */
export function effectFromPreset(preset) {
  const node = Object.values(preset?.animations ?? {}).find((entry) => ['keyframes', 'text', 'value'].includes(String(entry?.kind)));
  if (!node) return null;
  const { _type, name, trigger, targets, delay, enabled, preset: _link, ...effect } = deepCopy(node);
  const target = effect.kind === 'value' ? VALUE_TARGET : String(targets?.[0]?.path ?? (effect.kind === 'text' ? 'Text' : 'Transform'));
  return { effect, length: Math.max(100, Number(node.duration) || 600), target };
}

// --- Scenes and clips -----------------------------------------------------------------------------

/** A new panel scene. */
export function newScene(name = 'Scene', trigger = { type: 'panelOpen' }, { id = newSceneId('sc') } = {}) {
  return cleanScene({ id, name, trigger, length: 2400, loop: false, clips: [] });
}

/** A new clip on a control's place, from a library effect or an effect of your own. */
export function newClip({ controlId, target, start = 0, length = 600, effect, label = '' }, { id = newSceneId('cl') } = {}) {
  return cleanClip({ id, controlId, target, start, length, effect, label });
}

/** The scene with `fn` applied to one clip; `fn` returns the new clip, or null to remove it. */
function withClip(scene, clipId, fn) {
  const clips = scene.clips.map((clip) => (clip.id === clipId ? fn(clip) : clip)).filter(Boolean);
  return cleanScene({ ...scene, clips });
}

/** A time snapped to the grid, kept to the scene. */
export function snapTime(time, snap = 10) {
  const step = Math.max(1, Number(snap) || 1);
  return Math.min(SCENE_MAX_LENGTH, Math.max(0, Math.round(Number(time) / step) * step));
}

export const addClip = (scene, clip) => cleanScene({ ...scene, clips: [...scene.clips, clip] });
export const removeClip = (scene, clipId) => withClip(scene, clipId, () => null);
export const moveClip = (scene, clipId, start, snap = 10) => withClip(scene, clipId, (clip) => ({ ...clip, start: snapTime(start, snap) }));
export const resizeClip = (scene, clipId, length, snap = 10) => withClip(scene, clipId, (clip) => ({ ...clip, length: Math.max(10, snapTime(length, snap)) }));
/** A clip's effect with `patch` laid over it; a key the patch sets to undefined is taken out. */
export const setClipEffect = (scene, clipId, patch) => withClip(scene, clipId, (clip) => {
  const effect = { ...clip.effect, ...patch };
  for (const [key, value] of Object.entries(patch ?? {})) if (value === undefined) delete effect[key];
  return { ...clip, effect };
});
export const setClipTarget = (scene, clipId, target) => withClip(scene, clipId, (clip) => ({ ...clip, target }));

/** A copy of a clip, a moment later, with an id of its own: Alt+drag. */
export function duplicateClip(scene, clipId, start, snap = 10) {
  const clip = scene.clips.find((entry) => entry.id === clipId);
  if (!clip) return scene;
  return addClip(scene, { ...deepCopy(clip), id: newSceneId('cl'), start: snapTime(start, snap) });
}

/** Where on a control, as the timeline names it. */
export function targetLabel(target) {
  if (target === 'Transform') return 'Whole control';
  if (target === VALUE_TARGET) return 'What the value draws';
  const pattern = patternPlace(target);
  if (target === 'Text') return 'Text';
  const part = pattern ? pattern.part : String(target).split('.')[1] ?? '';
  const place = partPlace(part);
  const partLabel = place.group ? `${place.group} › ${place.label}` : place.label;
  if (pattern) return `${pattern.part ? `${partLabel} › ` : ''}Pattern › ${patternLabel(pattern.name)}`;
  return partLabel;
}

const nameOf = (control) => String(control?._children?.Core?.name || control?._children?.Core?.id || 'Control');
const typeOf = (control) => String(control?._children?.Core?.controlType ?? '');

/**
 * A scene's tracks: its clips grouped by control and place, in the panel's order of controls.
 * `[{ key, controlId, control, controlType, target, label, clips }]`. A clip whose control is gone
 * is kept on a track that says so, rather than dropped behind the author's back.
 */
export function tracksOf(scene, controls) {
  const order = new Map(flatControls(controls ?? []).map((control, index) => [control?._children?.Core?.id, { index, control }]));
  const tracks = new Map();
  for (const clip of scene?.clips ?? []) {
    const key = `${clip.controlId}|${clip.target}`;
    if (!tracks.has(key)) {
      const found = order.get(clip.controlId);
      tracks.set(key, {
        key,
        controlId: clip.controlId,
        control: found ? nameOf(found.control) : `${clip.controlId} (not on this panel)`,
        controlType: found ? typeOf(found.control) : '',
        missing: !found,
        target: clip.target,
        label: targetLabel(clip.target),
        order: found ? found.index : Infinity,
        clips: [],
      });
    }
    tracks.get(key).clips.push(clip);
  }
  return [...tracks.values()].sort((a, b) => a.order - b.order || a.target.localeCompare(b.target))
    .map((track) => ({ ...track, clips: [...track.clips].sort((a, b) => a.start - b.start) }));
}

/**
 * The controls' own animations, as scenes: each keyframe animation, text effect and value animation, one clip at its
 * delay for its duration. `{ id: 'own:<control>:<name>', own: true, controlId, animation, … }`.
 */
export function controlScenes(controls) {
  const out = [];
  for (const control of flatControls(controls ?? [])) {
    const controlId = control?._children?.Core?.id;
    const section = control?._children?.Animations;
    if (!controlId || !section) continue;
    for (const [name, node] of Object.entries(section._children ?? {})) {
      const kind = String(node?.kind ?? 'transition');
      if (kind !== 'keyframes' && kind !== 'text' && kind !== 'value') continue;
      const target = kind === 'value' ? VALUE_TARGET : String(node.targets?.[0]?.path ?? (kind === 'text' ? 'Text' : 'Transform'));
      const start = Math.max(0, Number(node.delay) || 0);
      const length = Math.max(10, Number(node.duration) || 600);
      const { _type, name: _name, trigger, targets, delay, duration, preset, ...effect } = deepCopy(node);
      out.push({
        id: `own:${controlId}:${name}`,
        own: true,
        controlId,
        animation: name,
        name: `${nameOf(control)} · ${name}`,
        trigger: node.trigger ?? { type: 'script' },
        length: Math.max(start + length, 1000),
        loop: node.iterations === 'infinite',
        clips: [{ id: `own:${name}`, controlId, target: target === VALUE_TARGET ? VALUE_TARGET : target.startsWith('Parts.') ? `Parts.${target.split('.')[1]}` : (target === 'Text' ? 'Text' : 'Transform'), start, length, effect: { ...effect, ...(kind === 'text' ? { duration } : {}) } }],
      });
    }
  }
  return out;
}

/**
 * What of each control's own motion has no place on a scene's clock, and so is none of its scenes: its
 * transitions, which ease a state change rather than play over time (a Knob's Lift, Grip and Readout),
 * and its component's own motion, settings of its section (models/componentMotion.js: a Tab container's
 * Slide). The Designer lists them under Controls' own, off the timeline, with the way into the
 * Animation tab, where they are edited. `[{ controlId, name, transitions, motion }]`, each a list of
 * words, for the controls that have any.
 */
export function controlsOffTimeline(controls) {
  const out = [];
  for (const control of flatControls(controls ?? [])) {
    const controlId = control?._children?.Core?.id;
    if (!controlId) continue;
    const transitions = Object.entries(control._children.Animations?._children ?? {})
      .filter(([, node]) => String(node?.kind ?? 'transition') === 'transition')
      .map(([name]) => name);
    const motion = motionSummary(control).sections.flatMap(({ on }) => on.map((item) => item.words));
    if (transitions.length || motion.length) out.push({ controlId, name: nameOf(control), transitions, motion });
  }
  return out;
}

/** The patch a control's own animation takes when its clip is retimed: its delay and duration. */
export function ownClipPatch(scene, clip) {
  const patch = { [`Animations.${scene.animation}.delay`]: clip.start };
  if (clip.effect?.kind !== 'text') patch[`Animations.${scene.animation}.duration`] = clip.length;
  return patch;
}

// --- Playing --------------------------------------------------------------------------------------

/** A clip as the animation node the keyframe and text players read, its start as its delay. */
export function clipAnimation(clip) {
  const node = {
    ...deepCopy(clip.effect),
    _type: 'Animation',
    name: clip.id,
    enabled: true,
    trigger: { type: 'script' },
    targets: [{ path: clip.target }],
    delay: clip.start,
    iterations: clip.effect?.iterations ?? 1,
  };
  if (clip.effect?.kind !== 'text') node.duration = clip.length;
  return node;
}

const partOf = (target) => (String(target).startsWith('Parts.') ? String(target).split('.')[1] : '');

// The CSS properties a clip's frames move, so two clips on one element are known to meet.
const MOVED = { scale: 'scale', rotate: 'rotate', x: 'translate', y: 'translate', opacity: 'opacity' };
const IMAGE_MOVED = { panX: 'translate', panY: 'translate', zoom: 'scale', spin: 'rotate' };
const movedBy = (frames, table) => new Set(frames.flatMap((frame) => Object.keys(table).filter((key) => frame[key] !== undefined).map((key) => table[key])));
function channelMoves(entry, channel) {
  const frames = channelFrames(entry, channel);
  if (channel === IMAGE_CHANNEL) return movedBy(frames, IMAGE_MOVED);
  if (channel === GRADIENT_CHANNEL) return movedBy(frames, { turn: 'turn', shift: 'shift' });
  return new Set(frames.length ? [channel] : []);
}

/**
 * The fill of a clip on one element (`key`) that moves `moves`: its first frame held before it starts,
 * unless a clip before it there moves one of the same properties — then that clip holds until this
 * one takes over. `seen` remembers, element by element, what the clips so far move.
 */
function fillAfter(seen, key, moves) {
  const before = seen.get(key) ?? new Set();
  const meets = [...moves].some((property) => before.has(property));
  for (const property of moves) before.add(property);
  seen.set(key, before);
  return meets ? 'forwards' : 'both';
}

/**
 * The moments, ms into a running scene, at which a run of a control's words changes text clip: the
 * start of each text clip on words that have an earlier one. A control draws its words' current clip
 * (sceneControlOutput, `elapsed`) and moves on at each.
 */
export function textSwitchTimes(scene, controlId) {
  const starts = new Map();
  for (const clip of scene?.clips ?? []) {
    if (clip.controlId !== controlId || clip.effect?.kind !== 'text') continue;
    const part = partOf(clip.target);
    starts.set(part, [...(starts.get(part) ?? []), Number(clip.start) || 0]);
  }
  const times = new Set();
  for (const list of starts.values()) if (list.length > 1) list.sort((a, b) => a - b).slice(1).forEach((ms) => times.add(ms));
  return [...times].sort((a, b) => a - b);
}

// What a clip draws that does not depend on the moment, read once per clip. A scene a hand or a clock
// drives is posed again on every frame it moves, and each control on it asks for its clips again:
// reading and cleaning every clip's frames and writing its rules each time held a drag on the Night
// Drive's road (forty clips of up to a hundred frames, Showpieces) to 13 frames a second. A clip is
// never changed in place: cleanClip copies what it reads, and the Designer and scripts write new lists.
const clipReads = new WeakMap();
function readClip(clip) {
  let read = clipReads.get(clip);
  if (read) return read;
  const node = clipAnimation(clip);
  const pattern = patternPlace(clip.target);
  read = { node, pattern, part: partOf(clip.target), text: null, entry: null, moves: null, channels: [], rules: new Map() };
  if (!pattern && clip.effect?.kind === 'text') read.text = readTextEffect(node, clip.id);
  else {
    read.entry = readKeyframes(node, clip.id);
    if (read.entry) {
      read.moves = movedBy(read.entry.frames, MOVED);
      if (!pattern) {
        read.channels = CHANNELS
          .filter((channel) => channelFrames(read.entry, channel).length)
          .map((channel) => ({ channel, moves: channelMoves(read.entry, channel) }));
      }
    }
  }
  clipReads.set(clip, read);
  return read;
}
/** One of a read clip's rules, written the first time it is asked for. */
function ruleOf(read, key, write) {
  if (!read.rules.has(key)) read.rules.set(key, write());
  return read.rules.get(key);
}
// A scene's clips on each control, in the order they start (the panel's order between equals), once
// per scene: every control asks on every frame a driven scene moves.
const sceneClips = new WeakMap();
function clipsOn(scene, controlId) {
  if (!scene || typeof scene !== 'object') return [];
  let byControl = sceneClips.get(scene);
  if (!byControl) {
    byControl = new Map();
    const ordered = (Array.isArray(scene.clips) ? scene.clips : [])
      .map((clip, index) => [clip, index])
      .sort((a, b) => ((Number(a[0].start) || 0) - (Number(b[0].start) || 0)) || a[1] - b[1]);
    for (const [clip] of ordered) {
      if (!byControl.has(clip.controlId)) byControl.set(clip.controlId, []);
      byControl.get(clip.controlId).push(clip);
    }
    sceneClips.set(scene, byControl);
  }
  return byControl.get(controlId) ?? [];
}

/** Whether a scene has a clip on the control: a play of one that has none draws nothing there. */
export function sceneTouchesControl(scene, controlId) {
  return clipsOn(scene, controlId).length > 0;
}

/** Whether a clip of a running looping scene can loop by itself (sceneControlOutput). */
function loopsAlone(scene, clip, entry, at, run) {
  if (!entry || run == null || Number.isFinite(at) || scene?.loop !== true) return false;
  const length = Number(scene.length) || 0;
  return length > 0 && (Number(clip.start) || 0) === 0 && Math.round(entry.duration) === Math.round(length)
    && (entry.delay ?? 0) === 0 && entry.iterations === 1 && entry.direction === 'normal' && !entry.optionStagger;
}

/**
 * What one control draws of a scene: `{ parts, colours, texts, patterns, partPatterns, rules }` as the
 * keyframe player gives the first four (patterns by name; a part's, by part and then name), or null
 * when the scene has nothing on it. `at` (ms) poses every clip at that moment, paused;
 * without it the clips play from the moment this is applied. `phase` restarts a played scene (and
 * each lap of a looping one); `run` only a scene started again, for the clips that loop by
 * themselves (loopsAlone).
 * `moved` says, element by element ('moves:<part>', '<channel>:<part>', 'pattern:<part>:<name>'),
 * what each of its animation values moves, in their order: what mergeKeyframeOutputs needs to let a
 * later scene take a property over.
 */
export function sceneControlOutput(scene, controlId, { at = null, phase: lapPhase = 'a', run = null, elapsed = null } = {}) {
  // In the order they start: on one element, the later clip is laid over the earlier.
  const clips = clipsOn(scene, controlId);
  if (!clips.length) return null;
  const seen = new Map();
  const parts = new Map();
  const colours = new Map();
  const texts = new Map();
  const patterns = new Map();         // pattern name -> animation values, for PatternLayers
  const partPatterns = new Map();     // part -> pattern name -> animation values: a part's patterns
  const moved = new Map();            // element key -> what each of its animation values moves, in order
  const origins = new Map();          // part -> { x, y }: what the last clip to move it turns about
  const noteMoved = (key, set) => moved.set(key, [...(moved.get(key) ?? []), new Set(set)]);
  const rules = [];
  const options = { at: Number.isFinite(at) ? at : null, fill: 'both' };
  for (const clip of clips) {
    // What the value draws is not CSS: valueDrawn.js works it out a frame at a time.
    if (clip.effect.kind === 'value') continue;
    const read = readClip(clip);
    const { pattern, part } = read;
    // A clip that is the whole of a looping scene, played once from its start with nothing else
    // to its timing, loops by itself: named for the run rather than the lap, so going round again
    // leaves it as it is instead of making every such animation afresh. Restarting Storm's 300
    // drops together each lap was a stall in the rain every 2.4 seconds (2026-12-03).
    const loops = loopsAlone(scene, clip, read.entry, at, run);
    const entry = loops ? { ...read.entry, iterations: 'infinite' } : read.entry;
    const phase = loops ? `l${run}` : lapPhase;
    if (pattern) {
      // A pattern moves and fades as a whole; it has no colours of its own to animate here.
      if (!entry?.moves) continue;
      if (pattern.part && !partPatterns.has(pattern.part)) partPatterns.set(pattern.part, new Map());
      const byName = pattern.part ? partPatterns.get(pattern.part) : patterns;
      const list = byName.get(pattern.name) ?? [];
      const key = `pattern:${pattern.part ?? ''}:${pattern.name}`;
      const fill = fillAfter(seen, key, read.moves);
      list.push(animationValue(entry, phase, { ...options, fill }));
      noteMoved(key, read.moves);
      byName.set(pattern.name, list);
      rules.push(ruleOf(read, `motion:${phase}`, () => keyframesRule(entry, phase)));
      continue;
    }
    if (clip.effect.kind === 'text') {
      const effect = read.text;
      if (!effect) continue;
      const list = texts.get(part) ?? [];
      list.push({ name: clip.id, effect, phase, trigger: read.node.trigger, at: options.at, start: Number(clip.start) || 0 });
      texts.set(part, list);
      rules.push(ruleOf(read, `text:${phase}`, () => textEffectRules(effect, { phase })));
      // On a part's SVG words, the effect's colour plays on their fill (utils/svgWords.js).
      if (part) rules.push(ruleOf(read, `fill:${phase}`, () => textEffectRules(effect, { phase, colourProperty: 'fill' })));
      continue;
    }
    if (!entry) continue;
    if (entry.moves) {
      const list = parts.get(part) ?? [];
      const fill = fillAfter(seen, `moves:${part}`, read.moves);
      list.push(animationValue(entry, phase, { ...options, fill }));
      noteMoved(`moves:${part}`, read.moves);
      parts.set(part, list);
      // An element has one origin: the last clip on it that names one sets it, and one that names none
      // (a shake, which only moves) leaves it be, so thunder does not swing a pine about its middle.
      if (entry.origin) origins.set(part, entry.origin);
      rules.push(ruleOf(read, `motion:${phase}`, () => keyframesRule(entry, phase)));
    }
    for (const { channel, moves } of read.channels) {
      const lists = colours.get(part) ?? { paint: [], shape: [], stroke: [], text: [], gradient: [], image: [] };
      const fill = fillAfter(seen, `${channel}:${part}`, moves);
      lists[channel].push(colourAnimationValue(entry, channel, phase, { ...options, fill }));
      noteMoved(`${channel}:${part}`, moves);
      colours.set(part, lists);
      rules.push(ruleOf(read, `${channel}:${phase}`, () => colourKeyframesRule(entry, channel, phase)));
    }
  }
  // Words draw one text effect at a time: the clip that has started, else the first, which holds its
  // first frame until it does. While the scene runs, one that takes over is counted from then.
  const moment = Number.isFinite(at) ? at : (Number.isFinite(elapsed) ? elapsed : 0);
  for (const [part, list] of texts) {
    if (list.length < 2) continue;
    let current = list[0];
    for (const item of list) if (item.start <= moment) current = item;
    if (current !== list[0] && !Number.isFinite(at)) current = { ...current, effect: { ...current.effect, delay: current.effect.delay - moment } };
    texts.set(part, [current]);
  }
  return { parts, colours, texts, patterns, partPatterns, moved, origins, rules: [...new Set(rules)].join('\n') };
}

/**
 * The keyframe player's output and a scene's for one control, together: CanvasControl draws both,
 * the scenes in the order they started (sceneRuntime.js), each over the ones before. Either may be
 * null; neither is changed.
 *
 * A LATER SCENE TAKES A PROPERTY OVER. Where the scene moves a property of an element, an earlier
 * scene's animation of nothing but properties the scene moves there is left out, not stacked under
 * it. A scene's clips hold their frames before they start and after they end (fill both), so the
 * later one decides those properties at every moment anyway; left in, the two would rely on the
 * engine putting the later animation of a list on top, and Chromium stopped doing that for two
 * held animations of a key's colour once a third key, sharing their keyframes, started its own:
 * a key lit by a note and darkened when it was let go lit up again when another note came.
 * Animations with nothing said of what they move (the control's own, from its keyframe player)
 * are kept as they were.
 */
export function mergeKeyframeOutputs(own, scene) {
  if (!scene) return own;
  if (!own) return { fired: [], key: '', ...scene };
  const covers = new Map();
  for (const [key, sets] of scene.moved ?? []) covers.set(key, new Set(sets.flatMap((set) => [...set])));
  const moved = new Map(own.moved ?? []);
  /** The earlier list at one element, less what the scene takes over; the scene's after it. */
  const join = (key, before = [], after = []) => {
    const over = covers.get(key);
    const sets = own.moved?.get(key);
    const keep = before.map((_, i) => !(over && sets?.[i]?.size && [...sets[i]].every((property) => over.has(property))));
    if (sets) moved.set(key, [...sets.filter((_, i) => keep[i]), ...(scene.moved?.get(key) ?? [])]);
    else if (scene.moved?.has(key)) moved.set(key, [...before.map(() => null), ...scene.moved.get(key)]);
    return [...before.filter((_, i) => keep[i]), ...after];
  };
  const parts = new Map(own.parts ?? []);
  for (const [part, list] of scene.parts ?? []) parts.set(part, join(`moves:${part}`, parts.get(part), list));
  const colours = new Map(own.colours ?? []);
  for (const [part, lists] of scene.colours ?? []) {
    const current = colours.get(part) ?? { paint: [], shape: [], stroke: [], text: [], gradient: [], image: [] };
    colours.set(part, Object.fromEntries(CHANNELS.map((channel) => [channel, (lists[channel] ?? []).length
      ? join(`${channel}:${part}`, current[channel] ?? [], lists[channel]) : (current[channel] ?? [])])));
  }
  const patternsAt = (byName, onto, part) => {
    const out = new Map(onto ?? []);
    for (const [name, list] of byName ?? []) out.set(name, join(`pattern:${part}:${name}`, out.get(name), list));
    return out;
  };
  const texts = new Map(own.texts ?? []);
  for (const [part, list] of scene.texts ?? []) texts.set(part, [...(texts.get(part) ?? []), ...list]);
  return {
    ...own,
    parts,
    colours,
    texts,
    // One origin an element: the later output's where it names one, else the earlier's.
    origins: new Map([...(own.origins ?? []), ...(scene.origins ?? [])]),
    patterns: patternsAt(scene.patterns, own.patterns, ''),
    partPatterns: new Map([...new Set([...(own.partPatterns?.keys() ?? []), ...(scene.partPatterns?.keys() ?? [])])]
      .map((part) => [part, patternsAt(scene.partPatterns?.get(part), own.partPatterns?.get(part), part)])),
    moved,
    rules: [own.rules, scene.rules].filter(Boolean).join('\n'),
  };
}
