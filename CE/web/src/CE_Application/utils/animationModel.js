/**
 * animationModel.js — the working parts of the Animation tab, with no Svelte in them.
 *
 * This file answers the questions the editor never asked:
 *
 *   - Will this target actually do anything? (`targetStatus`)
 *   - Do two animations fight over the same property for the same change? (`findClashes`)
 *   - Are the trigger's states ones this control has? (`unknownTriggerStates`)
 *   - What does animating this cost the browser? (`targetCost`)
 *
 * The rule for the first is the runtime's own table (`PART_PATH_BUCKETS` and friends in
 * utils/interactionRuntime.js), read rather than copied. It used to be a copy, and the copy said
 * Fill colour and Text colour animate nothing, which was true: the runtime had no colour bucket.
 * It has one now, and the two choices the properties panel has always offered work.
 * `animationModel.test.js` still runs the real runtime over every offered property and checks the
 * answer, so the tab cannot drift from what plays.
 */
import {
  EASING_BEZIERS,
  EASING_NAMES,
  PART_PATH_BUCKETS,
  ROOT_PATH_BUCKETS,
  BUCKET_HINTS,
  ROOT_BUCKETS,
  targetBuckets,
  readTrigger,
  treeValueAtPath,
  resolveInteractiveControl,
} from './interactionRuntime.js';
import { OVERSHOOTING_EASINGS, CUSTOM_EASING, SPRING_EASING, SPRING_DEFAULTS, CUSTOM_DEFAULT, readEasing, easeAt, cleanBezier } from './easing.js';
import { TEXT_TRIGGER_TYPES, newTextEffectShape } from './textEffects.js';
import { readAgain, readRelease, readReleaseMs } from './animationFollowUps.js';
import { patternEntries, patternLabel } from './patternLayers.js';
import { cleanValueFrames, VALUE_TARGET } from './sceneFormat.js';
import { controlDrawsValue } from './valueDrawn.js';
import { sliderWordsRefusal, isSliderFamily } from './anatomyWords.js';
import { SECTION_DEFAULTS } from '../models/sectionDefaults.js';
import { BUTTON_DEVICE_TYPES } from '../models/buttonDeviceParts.js';
import { METER_DEVICE_TYPES } from '../models/meterDeviceParts.js';
import {
  KEYFRAME_TRIGGER_TYPES,
  FRAME_PROPERTIES,
  FRAME_COLOURS,
  FRAME_DEFAULTS,
  PULSE_FRAMES,
  cleanFrames,
  keyframePart,
  defaultIterations,
} from './keyframeAnimation.js';

export { EASING_BEZIERS, EASING_NAMES, OVERSHOOTING_EASINGS, CUSTOM_EASING, SPRING_EASING, SPRING_DEFAULTS, CUSTOM_DEFAULT };
export { KEYFRAME_TRIGGER_TYPES, FRAME_PROPERTIES, FRAME_COLOURS, FRAME_DEFAULTS };

/** The four easings the properties panel's dropdown offers. AnimationsEditor.svelte is pinned to it. */
export const PANEL_EASING_OPTIONS = ['linear', 'outQuad', 'inOutQuad', 'outCubic'];

/**
 * The animation kinds the runtime plays. A transition eases a property from one style to the next
 * when something changes. A keyframe animation runs a shape of its own — a pulse, a blink — while
 * its trigger holds, or once each time it fires (utils/keyframeAnimation.js). A sequence is tracks
 * along a time axis: every target has its own keyframes of { time, value, easing }, the values are
 * driven rather than the element, and a value trigger scrubs it instead of firing it
 * (utils/keyframeModel.js, played by utils/keyframePlayer.js).
 *
 * The last two were built apart, both under the name `keyframes`, and met in a merge. They are
 * different things and both stay: `keyframes` is CSS playing a shape on one part, `sequence` is
 * anime.js posing document values — which is what reaches a value channel or a filmstrip frame.
 */
// `text`: real text, whole or a piece at a time (utils/textEffects.js), step 2 of the Animation
// Designer, 2026-11-24.
export const ANIMATION_KINDS = ['transition', 'keyframes', 'sequence', 'text'];

/**
 * `value`: what a knob's or a slider's value draws — its arc, its pointer — moved for a moment, then
 * handed back to the value (utils/valueDrawn.js; step 6 of the Animation Designer). Offered only on a
 * control that draws a value, so it is not in the list every control gets.
 */
export const VALUE_KIND = 'value';
/**
 * `emit`: words thrown out from a knob's or a slider's pointer as its value steps — the value, or
 * how far it moved (utils/keyframeAnimation.js EMIT). Drawn by the slider renderer, so offered on
 * the knob and slider family. The Components showcase's Knob, phase 2, 2026-11-26. And from a
 * button's key: words of its own, or a count (CanvasControl draws them); the Button, 2026-11-27.
 */
export const EMIT_KIND = 'emit';
/**
 * Whether a control throws words from its box rather than from a pointer: a button of any kind, from
 * its key, or a meter (the Meter, phase 2: "OVER" as it clips). Neither has a pointer to throw from.
 */
export const throwsFromKey = (control) => {
  const type = String(control?._children?.Core?.controlType ?? '');
  return BUTTON_DEVICE_TYPES.has(type) || METER_DEVICE_TYPES.has(type) || type === 'Keyboard';
};
/** Whether a control is a keyboard, which throws the names of the notes played (the Keyboard showcase). */
export const throwsNotes = (control) => String(control?._children?.Core?.controlType ?? '') === 'Keyboard';
/** Whether a control is a meter, whose words thrown wait for it to clip unless told otherwise. */
const isMeter = (control) => METER_DEVICE_TYPES.has(String(control?._children?.Core?.controlType ?? ''));
/**
 * The kinds an animation on this control may be: a knob, a slider, a Macro or a meter has the value
 * kind too; a slider, a button and a meter throw words.
 */
export function animationKindsFor(control) {
  const value = controlDrawsValue(control) ? [VALUE_KIND] : [];
  const emit = throwsFromKey(control) || (value.length && isSliderFamily(control)) ? [EMIT_KIND] : [];
  return [...ANIMATION_KINDS, ...value, ...emit];
}
/** A new value animation's frames: the ring sweep — nothing, round to full, back to the value. */
export const VALUE_SWEEP_FRAMES = Object.freeze([{ at: 0, value: 0 }, { at: 0.55, value: 1 }, { at: 1 }]);

/** The kind whose targets are tracks. */
export const SEQUENCE_KIND = 'sequence';

export const TRIGGER_TYPES = ['stateChange', 'valueChange'];

/** Which value changes a value trigger answers: any, only the person's own, or only from outside. */
export const VALUE_ORIGINS = ['any', 'user', 'external'];

/** The paths the runtime animates on a part, and the bucket each fills. The runtime's own table. */
export const PART_PATHS = PART_PATH_BUCKETS;

/** The same for a target on the control itself rather than one of its parts. */
export const ROOT_PATHS = ROOT_PATH_BUCKETS;

/** The `properties` hints a target can carry, by the bucket they name. */
export const PROPERTY_HINTS = Object.keys(BUCKET_HINTS);

/** Root targets have no size bucket, so a size hint at the root does nothing. */
export const ROOT_PROPERTY_HINTS = Object.keys(BUCKET_HINTS).filter((hint) => ROOT_BUCKETS.includes(BUCKET_HINTS[hint]));

/**
 * What this tab offers in its "Change" dropdown.
 *
 * The first seven are the properties panel's own list, as it has written them since before the
 * runtime had a colour bucket — Fill colour and Text colour carry the CSS names `background-color`
 * and `color`, which now name it. Width, Height and Border colour are this tab's additions.
 */
export const OFFERED_PROPERTIES = [
  { path: 'Layout.scale', properties: ['transform'], label: 'Scale' },
  { path: 'Layout.rotation', properties: ['transform'], label: 'Rotation' },
  { path: 'Layout.x', properties: ['transform'], label: 'X position' },
  { path: 'Layout.y', properties: ['transform'], label: 'Y position' },
  { path: 'Layout.width', properties: ['size'], label: 'Width' },
  { path: 'Layout.height', properties: ['size'], label: 'Height' },
  { path: 'opacity', properties: ['opacity'], label: 'Opacity' },
  { path: 'Background.Fill.colour', properties: ['background-color'], label: 'Fill colour' },
  { path: 'Text.Fill.colour', properties: ['color'], label: 'Text colour' },
  { path: 'Background.Border.colour', properties: ['colour'], label: 'Border colour' },
  // A fill's gradient glides on the colour timing (utils/gradientPaint.js). Not a sequence's: a
  // sequence moves a number or a colour along a track, and a gradient is neither.
  { path: 'Background.Fill.gradient', properties: ['colour'], label: 'Gradient', sequence: false },
  { path: 'visible', properties: ['visibility'], label: 'Show / hide (fade)' },
];

/** The same for a target on the control itself — no position or size, which the panel owns. */
export const OFFERED_ROOT_PROPERTIES = [
  { path: 'Transform.scale', properties: ['transform'], label: 'Scale' },
  { path: 'Transform.rotation', properties: ['transform'], label: 'Rotation' },
  { path: 'Transform.opacity', properties: ['opacity'], label: 'Opacity' },
  { path: 'Background.Fill.colour', properties: ['colour'], label: 'Fill colour' },
  { path: 'Text.Fill.colour', properties: ['colour'], label: 'Text colour' },
  { path: 'Background.Border.colour', properties: ['colour'], label: 'Border colour' },
  { path: 'Background.Fill.gradient', properties: ['colour'], label: 'Gradient', sequence: false },
];

/**
 * What a working colour target cannot do. CSS fades one solid colour into another, and since the
 * Paint engine (utils/gradientPaint.js, 2026-11-24) a gradient into the same gradient turned, moved
 * or recoloured; an image or a material still swaps at the end of the duration, and so does a
 * gradient that changes type or has more stops than are registered. Said on the row rather than
 * discovered.
 */
export const COLOUR_NOTE = 'A solid colour fades, and a gradient glides: its angle, centre and stops, if it keeps its type and has at most twelve stops. An image or a material switches at the end instead.';

/** The status of a target that works, with what it should know about the bucket it fills. */
function working(buckets, part) {
  const status = { works: true, animates: buckets[0], buckets, part };
  if (buckets.includes('colour')) status.note = COLOUR_NOTE;
  return status;
}

/**
 * Does this target animate anything, and if not, why not?
 *
 * `partNames` is the list of parts the control has. A target on a part that does not exist is not
 * an error to the runtime — it happily builds a transition for a part nobody will ever draw — so
 * that is reported separately from a path the runtime does not accept.
 */
export function targetStatus(target, partNames = []) {
  const path = String(target?.path ?? '').trim();
  if (!path) {
    return { works: false, reason: 'no path', detail: 'This target has no path, so the runtime skips it.' };
  }
  const landing = targetBuckets(target);
  if (path.startsWith('Parts.')) {
    const [, partName, ...rest] = path.split('.');
    const tail = rest.join('.');
    if (!partName || !landing) {
      return { works: false, reason: 'no part', detail: 'The path says Parts. but does not name one.' };
    }
    if (!landing.buckets.length) {
      return {
        works: false,
        reason: 'dead path',
        detail: `The runtime does not animate "${tail}". It only animates ${Object.keys(PART_PATHS).join(', ')}.`,
      };
    }
    if (partNames.length && !partNames.includes(partName)) {
      return {
        works: false,
        reason: 'missing part',
        animates: landing.buckets[0],
        part: partName,
        detail: `This control has no part called "${partName}", so the animation is built for something that is not there.`,
      };
    }
    return working(landing.buckets, partName);
  }

  if (!landing?.buckets.length) {
    const sizeHint = (target?.properties ?? []).includes('size');
    return {
      works: false,
      reason: sizeHint ? 'no size at root' : 'dead path',
      detail: sizeHint
        ? 'Size is only animated on a part, not on the control itself.'
        : `The runtime does not animate "${path}" on the control itself. It only animates ${Object.keys(ROOT_PATHS).join(', ')}.`,
    };
  }
  return working(landing.buckets, '');
}

/**
 * What animating a target costs, cheapest first.
 *
 * Transform and opacity are composited: the browser moves pixels it already painted. Colour has
 * to repaint the element every frame. Width and height re-run layout for the element and
 * everything that depends on it, every frame — on a panel of two hundred controls that is the
 * difference between smooth and not.
 */
export function targetCost(target) {
  const buckets = targetBuckets(target)?.buckets ?? [];
  if (buckets.includes('size')) {
    return { level: 'layout', label: 'layout', detail: 'Width and height re-run layout every frame. Scale looks similar and costs far less.' };
  }
  if (buckets.includes('colour')) {
    return { level: 'paint', label: 'paint', detail: 'A colour change repaints the element every frame. Cheap for one control, noticeable for many at once.' };
  }
  if (buckets.length) {
    return { level: 'composite', label: 'cheap', detail: 'Moved by the compositor without repainting.' };
  }
  return { level: 'none', label: '', detail: '' };
}

/** One animation, read into the shape the tab draws. */
export function describeAnimation(name, animation) {
  const trigger = readTrigger(animation);
  const kind = String(animation?.kind ?? 'transition');
  return {
    name: String(name ?? ''),
    enabled: animation?.enabled !== false,
    kind: String(animation?.kind ?? 'transition'),
    duration: Number.isFinite(Number(animation?.duration)) ? Number(animation.duration) : 120,
    delay: Number.isFinite(Number(animation?.delay)) ? Number(animation.delay) : 0,
    easing: String(animation?.easing ?? 'outQuad'),
    // The curve as the runtime reads it — a custom bezier's points, a spring's feel.
    curve: readEasing(animation ?? {}),
    triggerType: String(animation?.trigger?.type ?? 'stateChange'),
    // As written, so the tab shows a misspelt state as it was typed; `trigger` is the runtime's
    // reading of the same thing (lower-cased, defaults filled in) and is what the checks use.
    from: Array.isArray(animation?.trigger?.from) ? animation.trigger.from.map(String) : [],
    to: Array.isArray(animation?.trigger?.to) ? animation.trigger.to.map(String) : [],
    source: String(animation?.trigger?.source ?? 'value.normalized'),
    reverse: trigger.reverse,
    origin: trigger.origin,
    trigger,
    targets: Array.isArray(animation?.targets) ? animation.targets : [],
    // Sequences only: play round again at the end, and keep the last frame while the state stays.
    loop: animation?.loop === true,
    hold: animation?.hold !== false,
    // Keyframe animations only: where they play, how often, which way, and their frames.
    part: keyframePart(animation),
    iterations: animation?.iterations === 'infinite' || animation?.iterations === Infinity
      ? 'infinite'
      : (Number(animation?.iterations) >= 1 ? Math.min(1000, Math.round(Number(animation.iterations))) : defaultIterations(trigger.type)),
    direction: animation?.direction === 'alternate' ? 'alternate' : 'normal',
    frames: kind === 'keyframes' ? cleanFrames(animation?.frames) : [],
    // Value animations only: where the value is drawn, frame by frame (sceneFormat.js).
    valueFrames: kind === VALUE_KIND ? (cleanValueFrames(animation?.frames) ?? []) : [],
    // Set off again while it plays, and its state ending, as the players read them
    // (utils/animationFollowUps.js): the setting, or what it is when unset.
    again: readAgain(animation),
    release: readRelease(animation),
    releaseMs: readReleaseMs(animation),
    animation,
  };
}

export function readAnimations(control) {
  const section = control?._children?.Animations;
  return Object.entries(section?._children ?? {})
    .filter(([, animation]) => animation && typeof animation === 'object')
    .map(([name, animation]) => describeAnimation(name, animation));
}

/** The section's own on/off switch, which turns every animation off at once. */
export function animationsEnabled(control) {
  return control?._children?.Animations?.enabled !== false;
}

/**
 * A keyframe animation's target only says WHERE it plays — the frames say what moves — so the one
 * thing that can be wrong with it is a part that is not there.
 */
/**
 * A text effect plays on the control's own words ('Text') or a part's. On a knob or a slider, only
 * where it draws words or marks of its own: its scale's numbers, its ticks, its handle labels
 * (utils/anatomyWords.js).
 */
function textTargetStatus(target, partNames, control = null) {
  const path = String(target?.path ?? '').trim();
  const part = path.startsWith('Parts.') ? (path.split('.')[1] || '') : '';
  if (part && partNames.length && !partNames.includes(part)) {
    return { works: false, reason: 'missing part', part, detail: `This control has no part called "${part}", so the words it plays on are not there.` };
  }
  const refusal = control ? sliderWordsRefusal(control, part) : '';
  if (refusal) return { works: false, reason: 'no words', part, detail: refusal };
  return { works: true, animates: 'text', buckets: [], part };
}

/** A value animation plays on what the value draws, and nowhere else. */
function valueTargetStatus(target) {
  if (String(target?.path ?? '') === VALUE_TARGET) return { works: true, animates: 'value', buckets: [], part: '' };
  return { works: false, reason: 'not the value', part: '', detail: 'A value animation moves what the value draws; it plays nowhere else.' };
}

function keyframeTargetStatus(target, partNames) {
  const part = keyframePart({ targets: [target] });
  if (part && partNames.length && !partNames.includes(part)) {
    return { works: false, reason: 'missing part', part, detail: `This control has no part called "${part}", so the animation plays on nothing.` };
  }
  return { works: true, animates: 'keyframes', buckets: [], part };
}

// --- Sequence tracks ---------------------------------------------------------
// A sequence drives values, so it reaches two things no CSS can: a value channel, which bindings
// and generators then follow, and a filmstrip part's frame.

/** The buckets only a sequence can drive. The transition catalog has nothing for them. */
export const SEQUENCE_ONLY_BUCKETS = ['channel', 'frame'];
const CHANNEL_PATH = /^ValueChannels\.([^.]+)$/;
const FRAME_TAIL = 'Image.frameIndex';

/** 'channel' or 'frame' when the path is one only a sequence drives, else ''. */
function sequenceOnlyBucket(path) {
  const text = String(path ?? '').trim();
  if (CHANNEL_PATH.test(text)) return 'channel';
  if (text.startsWith('Parts.') && text.split('.').slice(2).join('.') === FRAME_TAIL) return 'frame';
  return '';
}

/**
 * A sequence track's status. A channel or a frame works here and nowhere else; every other path
 * is a track over what a transition would ease, so the transition's own answer stands.
 */
export function sequenceTargetStatus(target, partNames = [], { triggerType = 'stateChange' } = {}) {
  const path = String(target?.path ?? '').trim();
  const channel = CHANNEL_PATH.exec(path);
  if (channel) {
    if (triggerType === 'valueChange' && channel[1] === 'mainValue') {
      return { works: false, reason: 'feedback', animates: 'channel', detail: 'A sequence that follows the value cannot also drive it; it would chase itself.' };
    }
    return { works: true, animates: 'channel', buckets: ['channel'], part: '', channel: channel[1] };
  }
  if (path === 'Background.Fill.gradient' || path.endsWith('.Background.Fill.gradient')) {
    return { works: false, reason: 'not a track', animates: 'colour', detail: 'A sequence moves a number or a colour along a track, and a gradient is neither. A transition glides it between states; a keyframe animation turns or shifts it.' };
  }
  if (sequenceOnlyBucket(path) === 'frame') {
    const partName = path.split('.')[1];
    if (partNames.length && !partNames.includes(partName)) {
      return { works: false, reason: 'missing part', animates: 'frame', part: partName, detail: `This control has no part called "${partName}", so the animation is built for something that is not there.` };
    }
    return { works: true, animates: 'frame', buckets: ['frame'], part: partName };
  }
  return targetStatus(target, partNames);
}

/** A channel or frame target on an animation that is not a sequence: said plainly, not "dead path". */
function sequenceOnlyStatus(target, kind) {
  const bucket = sequenceOnlyBucket(target?.path);
  if (!bucket) return null;
  const what = bucket === 'channel' ? 'A value channel' : 'A filmstrip frame';
  return { works: false, reason: 'sequence only', animates: bucket, detail: `${what} is driven by a sequence, not by a ${kind}: there is no CSS for a ${bucket === 'channel' ? 'value' : 'frame'}.` };
}

/**
 * The Part picker's entry for a change on the control rather than on one of its parts. A control
 * with no parts of its own — a custom component not yet designed, one whose parts a generator
 * makes — has nothing else to pick, and the runtime animates the control itself all the same
 * (ROOT_PATH_BUCKETS). Not a part name: a part cannot be called this, the '@' is not a name
 * character.
 */
export const CONTROL_ITSELF = '@control';

/** The parts a resolved control has, generator-made ones included. Empty when it cannot resolve. */
export function resolvedPartsOf(control) {
  if (!control?._children?.Parts) return {};
  try {
    return resolveInteractiveControl(control, {})?.control?._children?.Parts?._children ?? {};
  } catch {
    return control._children.Parts._children ?? {};
  }
}

/**
 * Everything the "Change" dropdown can offer for THIS control: the fixed part properties — or, with
 * `onControl`, the ones the control itself has (`scope: 'root'`, a whole path) — and, for a
 * sequence, one entry per value channel and one per filmstrip part. The channels come from
 * the document; the filmstrip parts come from resolving the control, because a generator makes
 * them and the document never holds them. Each extra entry carries its whole path
 * (`scope: 'control'`), so the Part picker does not apply to it.
 */
export function offeredTargetsFor(control, kind = SEQUENCE_KIND, { onControl = false } = {}) {
  const offered = (onControl ? OFFERED_ROOT_PROPERTIES : OFFERED_PROPERTIES)
    .filter((entry) => kind !== SEQUENCE_KIND || entry.sequence !== false);
  const out = offered.map((entry) => ({ ...entry, scope: onControl ? 'root' : 'part' }));
  // Each pattern on the control's background (utils/patternLayers.js): its tint is the colour it is
  // painted in, on the colour timing like a fill. Named by the pattern, so only where there is one.
  if (onControl) {
    for (const [name] of patternEntries(control?._children?.Background)) {
      out.push({ path: `Background.Patterns.${name}.tint`, properties: ['colour'], label: `${patternLabel(name)} tint`, scope: 'root', pattern: name });
    }
  }
  if (kind !== SEQUENCE_KIND) return out;
  const channels = control?._children?.ValueChannels?._children ?? {};
  for (const [name, channel] of Object.entries(channels)) {
    const type = String(channel?.type ?? 'float').toLowerCase();
    if (['enum', 'text', 'note', 'array'].includes(type)) continue;
    out.push({ path: `ValueChannels.${name}`, properties: ['channel'], label: `Channel: ${channel?.label || name}`, scope: 'control', channel: name });
  }
  for (const [name, part] of Object.entries(resolvedPartsOf(control))) {
    if (String(part?._children?.Image?.mode ?? '') === 'filmstrip') {
      out.push({ path: `Parts.${name}.${FRAME_TAIL}`, properties: ['frame'], label: `Frame: ${name}`, scope: 'control', part: name });
    }
  }
  return out;
}

/** The value a path has on the control as authored — where a seeded sequence track starts. */
export function baseValueAt(control, path) {
  const text = String(path ?? '');
  const channel = CHANNEL_PATH.exec(text);
  if (channel) {
    const node = control?._children?.ValueChannels?._children?.[channel[1]];
    const value = Number(node?.currentValue ?? node?.defaultValue ?? node?.min ?? 0);
    return Number.isFinite(value) ? value : 0;
  }
  let value = treeValueAtPath(control, text);
  if (value === undefined && text.startsWith('Parts.')) {
    // A generator-made part (a filmstrip's frame) exists only once the control is resolved.
    const [, partName, ...rest] = text.split('.');
    value = treeValueAtPath(resolvedPartsOf(control)?.[partName], rest.join('.'));
  }
  return value === undefined || value === null || typeof value === 'object' ? undefined : value;
}

/**
 * The part names a target is checked against. A sequence also reaches the parts a generator
 * makes (a filmstrip's frame lives on one), which the document never holds; everything that
 * counts dead targets has to ask with the same list the track rows do.
 */
export function partNamesKnownTo(control, { sequence = false } = {}) {
  const own = Object.keys(control?._children?.Parts?._children ?? {});
  return sequence ? [...new Set([...own, ...Object.keys(resolvedPartsOf(control))])] : own;
}

/** How many targets across a control's animations do nothing. */
export function deadTargetTotal(control, rows) {
  const own = partNamesKnownTo(control);
  let all = null;
  return (rows ?? []).reduce((sum, row) => {
    const names = row?.kind === SEQUENCE_KIND ? (all ??= partNamesKnownTo(control, { sequence: true })) : own;
    return sum + deadTargetCount(row, names, { control });
  }, 0);
}

/**
 * The value a first keyframe takes when the control has nothing stored at the path: the one that
 * changes nothing. Zero is that for a rotation or a position and the opposite of it for a scale or
 * an opacity, where it made the part vanish.
 */
export function neutralValueAt(path) {
  const leaf = String(path ?? '').split('.').pop();
  return leaf === 'scale' || leaf === 'opacity' || leaf === 'visible' ? 1 : 0;
}

/** Whether a sequence already has a track on this path. Two would both pose it, and the later won. */
export function trackIndexOf(targets, path) {
  const wanted = String(path ?? '').trim();
  return wanted ? (Array.isArray(targets) ? targets : []).findIndex((target) => String(target?.path ?? '').trim() === wanted) : -1;
}

/**
 * The scripts that play an animation by name: `ce.anim.play("Control", "name")` in any of the
 * languages (a dot or a colon before play, either quote). A rename cannot follow the name into a
 * script safely, so the tab says which scripts still use the old one. `scripts` is the panel's
 * list; every string in a script is searched, whatever field holds its source.
 */
export function scriptsPlayingAnimation(scripts, animationName) {
  const name = String(animationName ?? '');
  if (!name) return [];
  const call = new RegExp(`anim\\s*[.:]\\s*play\\s*\\(\\s*(["'])[^"'\\n]*\\1\\s*,\\s*(["'])${name.replace(/[^A-Za-z0-9_]/g, '\\$&')}\\2`);
  const mentions = (value, depth = 0) => {
    if (typeof value === 'string') return call.test(value);
    if (!value || typeof value !== 'object' || depth > 6) return false;
    return Object.values(value).some((entry) => mentions(entry, depth + 1));
  };
  return (Array.isArray(scripts) ? scripts : [])
    .filter((script) => mentions(script))
    .map((script, index) => String(script?.name || script?.title || script?.id || `script ${index + 1}`));
}

/** Each target with its status attached, ready to list. `control`, where given, lets a knob say where it draws words. */
export function describeTargets(row, partNames = [], { control = null } = {}) {
  const keyframes = row?.kind === 'keyframes';
  const sequence = row?.kind === SEQUENCE_KIND;
  const words = row?.kind === 'text';
  const drawn = row?.kind === VALUE_KIND;
  const context = { triggerType: String(row?.triggerType ?? row?.trigger?.type ?? 'stateChange') };
  const statusOf = (target) => {
    if (drawn) return valueTargetStatus(target);
    if (keyframes) return keyframeTargetStatus(target, partNames);
    if (words) return textTargetStatus(target, partNames, control);
    if (sequence) return sequenceTargetStatus(target, partNames, context);
    return sequenceOnlyStatus(target, String(row?.kind ?? 'transition')) ?? targetStatus(target, partNames);
  };
  return (row?.targets ?? []).map((target, index) => ({
    index,
    target,
    path: String(target?.path ?? ''),
    properties: Array.isArray(target?.properties) ? target.properties : [],
    status: statusOf(target),
  }));
}

/** How many of an animation's targets do nothing. */
export function deadTargetCount(row, partNames = [], options = {}) {
  return describeTargets(row, partNames, options).filter((entry) => !entry.status.works).length;
}

// --- Triggers ---------------------------------------------------------------
// A stateChange trigger names states by the keys of the control's States section, lower-cased
// ("Pressed" is "pressed"). "*" is any state and "default" is none at all. The runtime compares
// names and nothing else, so a typo is not an error anywhere — it is an animation that never
// plays. These are the tab's way of saying so.

export const ANY_STATE = '*';
export const DEFAULT_STATE = 'default';

/** The state names this control can be in, as triggers spell them. */
export function controlStateNames(control) {
  const states = control?._children?.States?._children ?? {};
  return [...new Set(Object.keys(states).map((key) => String(key).trim().toLowerCase()).filter(Boolean))];
}

/** What the From and To chips offer: any, none, then every state the control has. */
export function triggerStateChoices(stateNames = []) {
  return [ANY_STATE, DEFAULT_STATE, ...stateNames.filter((name) => name !== ANY_STATE && name !== DEFAULT_STATE)];
}

/**
 * The state names in a trigger that this control does not have, as they were written.
 * Only a state trigger names states; a value trigger has nothing to check.
 */
export function unknownTriggerStates(row, stateNames = []) {
  if ((row?.triggerType ?? row?.trigger?.type) !== 'stateChange') return [];
  const known = new Set([ANY_STATE, DEFAULT_STATE, ...stateNames]);
  const seen = new Set();
  const out = [];
  // A looping keyframe animation plays WHILE a To state holds and never reads From (the tab hides
  // its chips), so a name there is not a trigger that fails to match — and had no chip to remove.
  const fromRead = !(row?.kind === 'keyframes' && row?.iterations === 'infinite');
  for (const written of [...(fromRead ? (row?.from ?? []) : []), ...(row?.to ?? [])]) {
    const name = String(written ?? '').trim();
    const key = name.toLowerCase();
    if (!key || known.has(key) || seen.has(key)) continue;
    seen.add(key);
    out.push(name);
  }
  return out;
}

/**
 * Toggle one chip in a From or To list, keeping the list meaningful: "*" means any, so choosing it
 * clears the named states, and choosing a named state clears "*". An empty list reads as "*" too,
 * which is why removing the last chip leaves "*" rather than nothing.
 */
export function toggleTriggerState(list, name) {
  const current = (Array.isArray(list) ? list : []).map((value) => String(value).trim().toLowerCase()).filter(Boolean);
  const key = String(name ?? '').trim().toLowerCase();
  if (!key) return current.length ? current : [ANY_STATE];
  if (key === ANY_STATE) return [ANY_STATE];
  const named = current.filter((value) => value !== ANY_STATE);
  const next = named.includes(key) ? named.filter((value) => value !== key) : [...named, key];
  return next.length ? next : [ANY_STATE];
}

// --- Clashes ----------------------------------------------------------------
// When two animations claim one property of one part for the same change, the runtime gives it to
// the one later in the list (utils/transitionSelection.js, rule 6) and the earlier one never plays
// there. That is a rule, not a bug, and it is invisible: nothing on screen says the earlier
// animation lost. So the tab says it.
//
// Only a TIE is a clash. "From * to pressed" and "from * to any state" both answer a press, but the
// named one outranks the "*" one by rule 1, whatever the order — that is a fallback someone built
// on purpose, not two animations fighting. Likewise a state trigger and a value trigger answer
// different changes and rank differently when one frame is both.

const isAnyList = (list) => !list.length || list.includes(ANY_STATE);

/**
 * Whether two From lists can both match one frame. Named states can be active together — hover
 * and focused, say — so two lists of different named states can. Only "default", which is no state
 * at all, rules the others out.
 */
function fromListsMeet(a, b) {
  if (isAnyList(a) || isAnyList(b)) return true;
  if (a.some((state) => b.includes(state))) return true;
  const named = (list) => list.some((state) => state !== DEFAULT_STATE);
  return named(a) && named(b);
}

/** Why two triggers tie for the same change, or '' when they never do. Both are readTrigger() shapes. */
export function triggersTie(a, b) {
  if (!a || !b || a.type !== b.type) return '';
  if (a.type === 'valueChange') {
    if (a.source !== b.source) return '';
    if (a.origin !== 'any' && b.origin !== 'any' && a.origin !== b.origin) return '';
    return `both answer a change of ${a.source}`;
  }
  if (a.type !== 'stateChange') return '';
  // A leaving animation answers a state being left, an entering one a state being entered: they
  // never claim the same change by the same rule. Two leaving ones tie on a state they both leave.
  if ((a.leaving === true) !== (b.leaving === true)) return '';
  if (a.leaving === true) {
    if (isAnyList(a.from) || isAnyList(b.from)) return isAnyList(a.from) && isAnyList(b.from) ? 'both answer leaving any state' : '';
    const left = a.from.filter((state) => b.from.includes(state));
    return left.length ? `both answer leaving ${left.join(', ')}` : '';
  }
  const aAny = isAnyList(a.to);
  if (aAny !== isAnyList(b.to)) return '';
  if (!fromListsMeet(a.from, b.from)) return '';
  if (aAny) return 'both answer any state change';
  const shared = a.to.filter((state) => b.to.includes(state));
  return shared.length ? `both answer ${shared.join(', ')}` : '';
}

/** Where an animation's working targets land, as "part|bucket" keys ('' is the control itself). */
function landings(row, partNames) {
  const out = new Map();
  for (const target of row?.targets ?? []) {
    const status = targetStatus(target, partNames);
    if (!status.works) continue;
    for (const bucket of status.buckets ?? [status.animates]) {
      out.set(`${status.part}|${bucket}`, { part: status.part, bucket });
    }
  }
  return out;
}

/**
 * Every pair of enabled transitions that tie for the same property of the same part.
 *
 * Returns `[{ winner, loser, places: [{ part, bucket }], why }]`, `winner` being the later of the
 * two — the one that plays. Keyframe animations and sequences do not take part: they do not use
 * transitions.
 */
export function findClashes(rows, partNames = []) {
  const live = (rows ?? []).filter((row) => row?.enabled !== false && !['keyframes', SEQUENCE_KIND, 'text'].includes(row?.kind ?? 'transition'));
  const placed = live.map((row) => ({ row, at: landings(row, partNames), trigger: row.trigger ?? readTrigger(row.animation) }));
  const clashes = [];
  for (let i = 0; i < placed.length; i += 1) {
    for (let j = i + 1; j < placed.length; j += 1) {
      const why = triggersTie(placed[i].trigger, placed[j].trigger);
      if (!why) continue;
      const places = [...placed[i].at.keys()].filter((key) => placed[j].at.has(key)).map((key) => placed[i].at.get(key));
      if (!places.length) continue;
      clashes.push({ winner: placed[j].row.name, loser: placed[i].row.name, places, why });
    }
  }
  return clashes;
}

/** "the control" or the part's name, and the bucket — how a clash names where it happens. */
export function describePlace({ part, bucket }) {
  return `${part || 'the control'} ${bucket}`;
}

/** One animation's clashes, each said from its own side. */
export function clashesFor(name, clashes) {
  return (clashes ?? []).flatMap((clash) => {
    if (clash.loser === name) {
      return [{ role: 'loses', other: clash.winner, places: clash.places, why: clash.why,
        text: `Never plays on ${clash.places.map(describePlace).join(', ')}: ${clash.winner} is later in the list and ${clash.why}.` }];
    }
    if (clash.winner === name) {
      return [{ role: 'wins', other: clash.loser, places: clash.places, why: clash.why,
        text: `Overrides ${clash.loser} on ${clash.places.map(describePlace).join(', ')}: ${clash.why}.` }];
    }
    return [];
  });
}

// --- Keyframe animations -----------------------------------------------------
// The second kind. These are the edits the tab makes to one; utils/keyframeAnimation.js is how it
// plays.

/** What a keyframe animation's trigger can be, as the tab labels it. */
export const KEYFRAME_TRIGGER_LABELS = {
  always: 'All the time',
  stateChange: 'In a state',
  valueChange: 'When the value changes',
  valueStep: 'On each step of the value',
  beat: 'On the beat',
  script: 'When a script plays it',
  event: 'On a click or gesture',
  hold: 'While held to confirm',
  optionsChange: 'When its options change',
  clip: 'When it clips',
  level: 'When it crosses a level',
  noteOn: 'When a key goes down',
  noteOff: 'When a key is let go',
  chord: 'When a chord is held',
};

/** Where a keyframe animation plays, as a targets list: a part, or the control itself. */
export function keyframeTargets(partName) {
  return [{ path: partName ? `Parts.${partName}` : 'Transform' }];
}

/** A text effect's own fields, kept when switching kind and back. */
const TEXT_FIELDS = ['effect', 'way', 'split', 'order', 'stagger', 'direction', 'scatter', 'scale', 'colour'];
const pick = (source, keys) => Object.fromEntries(keys.filter((key) => source?.[key] !== undefined).map((key) => [key, source[key]]));

/**
 * What switching an animation's kind writes, as one patch.
 *
 * To keyframes: the frames it had (switching back and forth loses nothing) or a gentle pulse; a
 * trigger a keyframe animation answers (a state or value trigger carries over, anything else becomes
 * "all the time"); and, if its duration is a quick transition's, a pulse's 600ms instead — a 120ms
 * loop is a flicker, not a pulse. To a transition: a trigger a transition answers, the frames kept.
 */
export function kindPatch(row, kind, control = null) {
  const animation = row?.animation ?? {};
  const trigger = animation.trigger ?? {};
  if (kind === 'text') {
    // A text effect: a typewriter on the control's own words, keeping a trigger a text effect
    // answers (anything a keyframe animation answers, and a change of words), else "from a script".
    const shape = newTextEffectShape(animation.name ?? row?.name ?? '', animation.effect ?? 'typewriter', animation.way ?? 'in');
    const type = TEXT_TRIGGER_TYPES.includes(trigger.type) ? trigger.type : 'script';
    const patch = { ...shape, ...pick(animation, TEXT_FIELDS), kind: 'text', trigger: { ...trigger, type } };
    delete patch._type;
    delete patch.name;
    delete patch.enabled;
    const keepTarget = (animation.targets ?? []).find((target) => /^(Text$|Parts\.)/.test(String(target?.path ?? '')));
    patch.targets = [{ path: keepTarget ? (String(keepTarget.path).startsWith('Parts.') ? `Parts.${String(keepTarget.path).split('.')[1]}` : 'Text') : 'Text' }];
    return patch;
  }
  if (kind === SEQUENCE_KIND) {
    // A length for the axis (a transition's 120 ms is a blink, not a sequence: under 200 ms it
    // becomes a second), hold on, and for every target with no track yet one keyframe at 0
    // holding the value the control has as authored — so switching kind changes nothing on screen
    // until a second keyframe is added. Tracks already there are kept, so a switch back finds them.
    const type = TRIGGER_TYPES.includes(trigger.type) ? trigger.type : 'stateChange';
    const patch = {
      kind: SEQUENCE_KIND,
      hold: typeof animation.hold === 'boolean' ? animation.hold : true,
      loop: typeof animation.loop === 'boolean' ? animation.loop : false,
      trigger: type === trigger.type ? { ...trigger } : { type: 'stateChange', from: ['*'], to: ['hover'], reverse: true },
      targets: (Array.isArray(animation.targets) ? animation.targets : []).map((target) => {
        if (Array.isArray(target?.keyframes) && target.keyframes.length) return target;
        const base = control ? baseValueAt(control, target?.path) : undefined;
        return { ...target, keyframes: base === undefined ? [] : [{ time: 0, value: base, easing: 'outQuad' }] };
      }),
    };
    if (!(Number(animation.duration) >= 200)) patch.duration = 1000;
    return patch;
  }
  if (kind === VALUE_KIND) {
    // What the value draws: the frames it had as a value animation, or the ring sweep; a trigger a
    // keyframe animation answers, except "all the time", which would never let the value be seen —
    // that, and anything else, becomes "entering Hover".
    const frames = animation.kind === VALUE_KIND ? cleanValueFrames(animation.frames) : null;
    const type = KEYFRAME_TRIGGER_TYPES.includes(trigger.type) && trigger.type !== 'always' ? trigger.type : null;
    const patch = {
      kind: VALUE_KIND,
      frames: frames ?? VALUE_SWEEP_FRAMES.map((frame) => ({ ...frame })),
      trigger: type ? { ...trigger, type } : { type: 'stateChange', from: ['*'], to: ['hover'] },
      targets: [{ path: VALUE_TARGET }],
      iterations: 1,
    };
    if (!(Number(animation.duration) >= 200)) patch.duration = 1200;
    if (!animation.easing || animation.kind !== VALUE_KIND) patch.easing = 'inOutCubic';
    return patch;
  }
  if (kind === EMIT_KIND) {
    // Words thrown from the pointer: the value, from its tip, along it, on each step — or on a
    // trigger a keyframe animation answers, except "all the time", which would throw nothing.
    const type = KEYFRAME_TRIGGER_TYPES.includes(trigger.type) && trigger.type !== 'always' ? trigger.type : null;
    // A button has no value to throw: words of its own ("+1" until it is given others), or a count.
    const key = throwsFromKey(control);
    const shows = key ? (['words', 'count'].includes(animation.shows) ? animation.shows : 'words')
      : (['value', 'delta', 'words', 'count'].includes(animation.shows) ? animation.shows : 'value');
    const patch = {
      kind: EMIT_KIND,
      shows,
      ...(shows === 'words' && !String(animation.words ?? '').trim() ? { words: '+1' } : {}),
      from: ['tip', 'centre'].includes(animation.from) ? animation.from : 'tip',
      direction: ['pointer', 'up'].includes(animation.direction) ? animation.direction : 'pointer',
      travel: Number(animation.travel) > 0 ? Number(animation.travel) : 36,
      size: Number(animation.size) > 0 ? Number(animation.size) : 12,
      trigger: type ? { ...trigger, type } : (isMeter(control) ? { type: 'clip' } : key ? { type: 'event', event: 'click' } : { type: 'valueStep' }),
      targets: [],
      iterations: 1,
    };
    if (key && !['tip', 'centre'].includes(animation.from)) patch.from = 'centre';
    if (key) patch.direction = 'up';
    if (!(Number(animation.duration) >= 200)) patch.duration = 700;
    return patch;
  }
  if (kind === 'keyframes') {
    // A value animation's frames are not shapes: switching from one starts from a pulse.
    const frames = animation.kind === VALUE_KIND ? [] : cleanFrames(animation.frames);
    const type = KEYFRAME_TRIGGER_TYPES.includes(trigger.type) ? trigger.type : 'always';
    const patch = {
      kind: 'keyframes',
      frames: frames.length ? frames : PULSE_FRAMES.map((frame) => ({ ...frame })),
      trigger: { ...trigger, type },
    };
    if (!(Number(animation.duration) >= 200)) patch.duration = 600;
    return patch;
  }
  const type = TRIGGER_TYPES.includes(trigger.type) ? trigger.type : 'stateChange';
  return {
    kind: 'transition',
    trigger: type === trigger.type ? { ...trigger } : { type: 'stateChange', from: ['*'], to: ['hover'], reverse: true },
  };
}

/** A new frame, placed where there is room: halfway into the widest gap. */
export function addFrame(frames) {
  const list = cleanFrames(frames);
  if (!list.length) return [{ at: 0, ...FRAME_DEFAULTS }];
  const stops = [0, ...list.map((frame) => frame.at), 1];
  let best = { gap: -1, at: 1 };
  for (let i = 1; i < stops.length; i += 1) {
    const gap = stops[i] - stops[i - 1];
    if (gap > best.gap) best = { gap, at: (stops[i] + stops[i - 1]) / 2 };
  }
  const at = Math.round(best.at * 1000) / 1000;
  // The new frame starts as the frame before it, so adding one never jumps anything.
  const before = [...list].reverse().find((frame) => frame.at <= at) ?? list[0];
  return cleanFrames([...list, { ...before, at }]);
}

export function removeFrame(frames, index) {
  const list = cleanFrames(frames);
  if (index < 0 || index >= list.length) return list;
  list.splice(index, 1);
  return list;
}

/**
 * One value in one frame. `at` is a percentage in the tab and a fraction here; an empty value
 * removes the property from the frame, which lets it ease through from the frames either side.
 * A colour (`fill`, `text`) is kept as written and checked by cleanFrames, so text that is not a
 * colour leaves the frame without one rather than with a broken one.
 */
export function setFrameValue(frames, index, key, value) {
  const list = cleanFrames(frames);
  if (!list[index]) return list;
  const next = { ...list[index] };
  if (key === 'at') next.at = Number(value) / 100;
  else if (value === '' || value === null || value === undefined) delete next[key];
  else if (FRAME_COLOURS.includes(key)) next[key] = String(value);
  else next[key] = Number(value);
  list[index] = next;
  return cleanFrames(list);
}

// --- Editing the target list ------------------------------------------------
// All three return a new array. The editor writes the whole list back in one go, which is what the
// properties panel does too.

export function addTarget(targets, target) {
  return [...(Array.isArray(targets) ? targets : []), target];
}

export function removeTarget(targets, index) {
  const list = Array.isArray(targets) ? [...targets] : [];
  if (index < 0 || index >= list.length) return list;
  list.splice(index, 1);
  return list;
}

export function moveTarget(targets, from, to) {
  const list = Array.isArray(targets) ? [...targets] : [];
  if (!list.length) return list;
  const a = Math.max(0, Math.min(list.length - 1, Math.round(from)));
  const b = Math.max(0, Math.min(list.length - 1, Math.round(to)));
  if (a === b) return list;
  const [moved] = list.splice(a, 1);
  list.splice(b, 0, moved);
  return list;
}

/** A target built the way the properties panel builds one, so both write the same shape. */
export function buildTarget(partName, offered) {
  if (!offered) return null;
  return {
    // A channel, a filmstrip frame, or a property of the control itself carries its whole path;
    // the Part picker does not apply.
    path: partName && partName !== CONTROL_ITSELF && offered.scope !== 'control' && offered.scope !== 'root'
      ? `Parts.${partName}.${offered.path}`
      : offered.path,
    properties: [...offered.properties],
  };
}

// --- The timeline -----------------------------------------------------------
// Every animation of one control on one axis of milliseconds, measured from the moment its trigger
// fires. Animations that answer the same change start together, so the bars say what the separate
// Delay and Duration boxes could not: what runs after what, and what overlaps.

/** A gesture's id as a trigger summary says it (stateMotion.js MOTION_EVENTS). */
const EVENT_WORDS = {
  click: 'click', doubleClick: 'double-click', longPress: 'long press', flick: 'flick', wheelUp: 'wheel up', wheelDown: 'wheel down',
};

/** "entering pressed", "on the beat" — an animation's trigger in a few words. */
export function triggerSummary(row) {
  const t = row?.trigger ?? {};
  if (row?.kind === 'text' && t.type === 'textChange') {
    const to = (t.to ?? []).filter((state) => state !== '*');
    return to.length ? `when the ${to.join(' or ')} arrives` : 'when its words change';
  }
  if (t.type === 'valueStep') return t.steps ? `on each of ${t.steps} steps` : 'on each step';
  if (row?.kind === 'keyframes' || row?.kind === 'text' || row?.kind === VALUE_KIND || row?.kind === EMIT_KIND) {
    if (t.type === 'always') return 'all the time';
    if (t.type === 'beat') return t.every === 1 ? 'on the beat' : `every ${t.every} beats`;
    if (t.type === 'script') return 'from a script';
    if (t.type === 'event') return `on ${EVENT_WORDS[t.event] ?? 'a gesture'}`;
    if (t.type === 'hold') return 'while held to confirm';
  }
  if (t.type === 'valueChange') return `when ${t.source} changes`;
  if (t.leaving === true) return `leaving ${!t.from?.length || t.from.includes('*') ? 'any state' : t.from.join(', ')}`;
  const to = !t.to?.length || t.to.includes('*') ? 'any state' : t.to.join(', ');
  return (row?.kind === 'keyframes' || row?.kind === VALUE_KIND) && row?.iterations === 'infinite' ? `while ${to}` : `entering ${to}`;
}

/** The smallest of 1, 2 or 5 times a power of ten that is at least `ms`. */
function niceSpan(ms) {
  const power = 10 ** Math.floor(Math.log10(Math.max(1, ms)));
  for (const step of [1, 2, 5, 10]) if (step * power >= ms) return step * power;
  return 10 * power;
}

/**
 * The timeline: one item per animation, in document order, and the axis they share. A keyframe
 * animation that repeats carries its cycle count, and a loop is drawn to the end of the axis. The
 * axis reaches past the longest finite animation, and shows a loop's first two cycles.
 */
export function timelineOf(rows) {
  const items = (rows ?? []).map((row) => {
    const iterations = row.kind === 'keyframes'
      ? (row.iterations === 'infinite' ? Infinity : Math.max(1, Number(row.iterations) || 1))
      : 1;
    return {
      name: row.name,
      enabled: row.enabled,
      kind: row.kind,
      delay: row.delay,
      duration: row.duration,
      iterations,
      end: row.delay + row.duration * (Number.isFinite(iterations) ? iterations : 1),
      when: triggerSummary(row),
    };
  });
  const reach = Math.max(100, ...items.map((item) => (Number.isFinite(item.iterations) ? item.end : item.delay + item.duration * 2)));
  const span = niceSpan(reach * 1.1);
  const step = span / 4;
  return { items, span, ticks: [0, 1, 2, 3, 4].map((i) => i * step) };
}

const TIMELINE_STEP = 10;
const snap = (ms) => Math.round(ms / TIMELINE_STEP) * TIMELINE_STEP;

/**
 * Where a drag on the timeline leaves an animation. Dragging the bar moves its start (the delay);
 * dragging its right edge changes how long one cycle runs (the duration). Both snap to 10ms, the
 * step the Delay and Duration boxes use; a delay cannot go below zero and a cycle below one step.
 */
export function retime(item, mode, deltaMs) {
  const delta = Number(deltaMs) || 0;
  if (mode === 'move') return { delay: Math.max(0, snap(item.delay + delta)), duration: item.duration };
  if (mode === 'resize') return { delay: item.delay, duration: Math.max(TIMELINE_STEP, snap(item.duration + delta)) };
  return { delay: item.delay, duration: item.duration };
}

/**
 * What the Debug button sends to the Console tab's debug pane: the animation node as it is stored,
 * under the control and name it lives at — what the properties panel's "Debug animation" sent.
 */
export function animationDebugPayload(controlId, row) {
  return {
    title: 'Animation Debug',
    source: `${controlId ?? ''}:${row?.name ?? ''}`,
    text: JSON.stringify(row?.animation ?? null, null, 2),
  };
}

// --- Drawing the easing curve -----------------------------------------------

/**
 * Points along an easing curve, for drawing it.
 *
 * `easing` is a name ("outBack") or an Animation node, which is how a custom bezier or a spring
 * draws its own shape rather than a named one's. The numbers come from utils/easing.js — the
 * curves the runtime hands to CSS and the value glide evaluates — so the picture is the real
 * thing rather than an impression of it. A name the runtime does not know draws CSS `ease`,
 * because that is what plays.
 */
export function easingPoints(easing, steps = 24) {
  const count = Math.max(2, Math.round(steps));
  const description = readEasing(easing && typeof easing === 'object' ? easing : { easing: String(easing ?? '') });
  const out = [];
  for (let i = 0; i <= count; i += 1) {
    const t = i / count;
    out.push({ x: t, y: easeAt(description, t) });
  }
  return out;
}

/**
 * Every easing the tab offers: the named curves, then one you draw and one that bounces. ce.anim
 * moves along both: curve = "spring" with the same damping and frequency, and a drawn curve passed
 * as the four numbers this tab stores in `bezier` (panelRuntime.js, drawnCurve).
 */
export const EASING_CHOICES = [...EASING_NAMES, CUSTOM_EASING, SPRING_EASING];

/** The limits the spring editor keeps to: below them it never settles, above them it buzzes. */
export const SPRING_LIMITS = Object.freeze({ damping: [1, 30], frequency: [2, 40] });

/** A spring's feel, clamped to what the editor offers. */
export function cleanSpring(spring) {
  const pick = (key) => {
    const [lo, hi] = SPRING_LIMITS[key];
    const value = Number(spring?.[key]);
    return Number.isFinite(value) ? Math.min(hi, Math.max(lo, Math.round(value * 10) / 10)) : SPRING_DEFAULTS[key];
  };
  return { damping: pick('damping'), frequency: pick('frequency') };
}

/**
 * What choosing an easing writes, as one patch for the animation node.
 *
 * Choosing "custom" starts from the curve the animation already had — outCubic, say — so the
 * handles begin where the motion was rather than somewhere arbitrary. Choosing "spring" keeps a
 * feel already set. The extra fields of the other two kinds are left in place, so switching back
 * and forth loses nothing.
 */
export function easingPatch(row, choice) {
  const name = String(choice ?? '');
  if (name === CUSTOM_EASING) {
    const own = cleanBezier(row?.animation?.bezier);
    const current = readEasing(row?.animation ?? { easing: row?.easing });
    const from = current.kind === 'bezier' ? current.points : current.kind === 'linear' ? [0, 0, 1, 1] : CUSTOM_DEFAULT;
    return { easing: CUSTOM_EASING, bezier: [...(own ?? from)] };
  }
  if (name === SPRING_EASING) {
    return { easing: SPRING_EASING, spring: cleanSpring(row?.animation?.spring ?? SPRING_DEFAULTS) };
  }
  return { easing: name };
}

/** The y range the bezier editor draws and lets a handle reach — room to overshoot both ways. */
export const BEZIER_VIEW = Object.freeze({ yMin: -0.5, yMax: 1.5 });

/**
 * A control point moved to (x, y): the new four numbers, with x kept in [0, 1] (CSS refuses
 * anything else) and y inside the editor's view, rounded to three places so the stored numbers
 * read like the named curves' rather than like a mouse position.
 */
export function moveBezierHandle(points, handle, x, y) {
  const base = cleanBezier(points) ?? [...CUSTOM_DEFAULT];
  const round = (value) => Math.round(value * 1000) / 1000;
  const nx = round(Math.min(1, Math.max(0, Number(x) || 0)));
  const ny = round(Math.min(BEZIER_VIEW.yMax, Math.max(BEZIER_VIEW.yMin, Number(y) || 0)));
  const next = [...base];
  if (handle === 2) { next[2] = nx; next[3] = ny; } else { next[0] = nx; next[1] = ny; }
  return next;
}

/** The easing names the runtime knows but the properties panel never offers. */
export function unofferedEasings(offered = PANEL_EASING_OPTIONS) {
  return EASING_NAMES.filter((name) => !offered.includes(name));
}

// --- Making and unmaking an animation ---------------------------------------
// Until now this tab edited the animations a control already had, and creating one stayed in the
// properties panel. That is a gap the moment the panel's rows come out, so the shape lives here —
// one definition of what a new animation is, rather than the panel's and the tab's drifting apart.

/** What the properties panel's "Add" makes, so both surfaces make the same thing. */
export function newAnimationShape(name) {
  return {
    _type: 'Animation',
    name: String(name ?? ''),
    enabled: true,
    kind: 'transition',
    // `reverse` is what every control did before triggers were read — a hover lift settles back
    // when the pointer leaves — so a new animation says so out loud rather than by omission.
    trigger: { type: 'stateChange', from: ['*'], to: ['hover'], reverse: true },
    targets: [],
    duration: 120,
    delay: 0,
    easing: 'outQuad',
  };
}

/**
 * The patch that writes animations onto a control: one key per animation where it has an Animations
 * section, else the whole section. A Label has none to begin with, and a write to
 * `Animations.<name>` there landed nowhere — the tree writer does not make a section up — so the
 * Animation tab's New did nothing on one, and a text effect could not be put on the Label whose
 * words it plays on. Found building the text swap, 2026-11-24.
 */
export function animationsPatch(control, nodes) {
  if (control?._children?.Animations) {
    return Object.fromEntries(Object.entries(nodes).map(([name, node]) => [`Animations.${name}`, node]));
  }
  const section = deepCloneSection(SECTION_DEFAULTS.Animations);
  section._children = { ...nodes };
  return { Animations: section };
}

const deepCloneSection = (value) => JSON.parse(JSON.stringify(value ?? { _type: 'Animations', enabled: true, _children: {} }));

/** Animation names are object keys, so they have to be usable as a path segment. */
export function cleanAnimationName(wanted) {
  return String(wanted ?? '').trim().replace(/[^A-Za-z0-9_]+/g, '');
}

// The Animations section's own keys: its switch, and the presets whose settings the control follows
// (utils/presetSettings.js), which sit beside the animations rather than among them. `__proto__` is
// not a key an object can hold: writing it set the children's prototype and made nothing, so Add
// cleared its box and did nothing.
const RESERVED_ANIMATION_NAMES = new Set(['enabled', 'presetSettings', '__proto__']);

/**
 * A name of digits only. JavaScript lists such keys before every other, whatever order they were
 * written in, so an animation called "7" jumped to the top of the list — and the list's order is
 * who wins a clash.
 */
const isDigitsOnly = (name) => /^\d+$/.test(name);

/**
 * A name not already taken, or '' when there is nothing usable in what was typed.
 *
 * The panel's Add silently does nothing on a duplicate — `if (… || animations?._children?.[name])
 * return;` — which looks like a broken button. This suffixes instead.
 */
export function uniqueAnimationName(existingNames, wanted) {
  let base = cleanAnimationName(wanted);
  if (!base) return '';
  if (isDigitsOnly(base)) base = `anim${base}`;
  const taken = new Set((existingNames ?? []).map(String));
  if (!taken.has(base) && !RESERVED_ANIMATION_NAMES.has(base)) return base;
  for (let n = 2; ; n += 1) {
    const candidate = `${base}${n}`;
    if (!taken.has(candidate) && !RESERVED_ANIMATION_NAMES.has(candidate)) return candidate;
  }
}

/** Why a rename cannot go through, or '' when it can. */
export function renameBlockedBecause(existingNames, from, to) {
  const clean = cleanAnimationName(to);
  if (!clean) return 'A name needs letters, digits or underscores.';
  if (clean === from) return '';
  if (isDigitsOnly(clean)) return 'A name needs a letter or an underscore, not digits alone.';
  if (RESERVED_ANIMATION_NAMES.has(clean)) return `${clean} is reserved by the Animations section.`;
  if ((existingNames ?? []).map(String).includes(clean)) return `There is already an animation called ${clean}.`;
  return '';
}

// --- Order, and copies ------------------------------------------------------------------------
// The order of an Animations section's children is the order of the list, and the list's order is
// who wins a clash: the later one. So order is something an author has to be able to set, and a
// copy has to land where it is expected. All of these return a new children object and leave the
// one they were given alone; the tab writes it back as one edit.

/**
 * The children with one animation moved to `toIndex` among them. The same object comes back when
 * nothing moves, so a caller can tell there is nothing to write.
 */
export function moveAnimation(children, name, toIndex) {
  const entries = Object.entries(children ?? {});
  const from = entries.findIndex(([key]) => key === name);
  if (from < 0) return children;
  const to = Math.max(0, Math.min(entries.length - 1, Math.round(Number(toIndex) || 0)));
  if (to === from) return children;
  const [moved] = entries.splice(from, 1);
  entries.splice(to, 0, moved);
  const next = Object.fromEntries(entries);
  // An object lists keys that are whole numbers first, in number order, wherever they were put.
  // New names of digits alone are refused, but an older panel can hold one, and such a name cannot
  // be moved or moved past: the object comes back in the old order. Say nothing moved, so the
  // caller can tell the author why, instead of writing the same order back as an edit.
  return Object.keys(next).every((key, index) => key === entries[index][0]) ? next : children;
}

/** Can this name be given a place in the list? Not if it is digits alone: see moveAnimation. */
export function orderIsFixedFor(children) {
  return Object.keys(children ?? {}).filter((key) => isDigitsOnly(key));
}

/** An animation node copied whole, under another name. Shares nothing with the one it came from. */
export function cloneAnimation(animation, name) {
  return { ...JSON.parse(JSON.stringify(animation ?? {})), name: String(name ?? '') };
}

/**
 * A copy of one animation, placed right after it — so it is the copy that plays where the two
 * clash, and the two sit together in the list. Returns `{ children, name }`; `name` is '' and the
 * children unchanged when there is no such animation.
 */
export function duplicateAnimation(children, name) {
  const entries = Object.entries(children ?? {});
  const at = entries.findIndex(([key]) => key === name);
  if (at < 0 || !entries[at][1] || typeof entries[at][1] !== 'object') return { children, name: '' };
  const copyName = uniqueAnimationName(entries.map(([key]) => key), `${name}Copy`);
  entries.splice(at + 1, 0, [copyName, cloneAnimation(entries[at][1], copyName)]);
  return { children: Object.fromEntries(entries), name: copyName };
}

/**
 * The patch that puts a copy of an animation on a control, under a name it does not already use
 * (the animation's own name where that is free). Returns `{ patch, name }`, or
 * `{ patch: null, reason }` when the control cannot take one.
 *
 * `unlessSame`: when the control already holds this very animation under this name, add nothing
 * (`reason: 'already has it'`). Copying to a selection is something done twice without meaning
 * two copies, and it used to leave `fade`, `fade2`, `fade3` behind.
 */
export function pasteAnimationPatch(control, animation, { unlessSame = false } = {}) {
  if (!animation || typeof animation !== 'object') return { patch: null, reason: 'nothing to paste' };
  if (!control?._children?.Animations) return { patch: null, reason: 'no Animations section' };
  const held = control._children.Animations._children ?? {};
  if (unlessSame && animation.name && held[animation.name]
    && JSON.stringify(held[animation.name]) === JSON.stringify(animation)) return { patch: null, reason: 'already has it' };
  const existing = Object.keys(held);
  const name = uniqueAnimationName(existing, animation.name || 'animation') || uniqueAnimationName(existing, 'animation');
  return { patch: { [`Animations.${name}`]: cloneAnimation(animation, name) }, name };
}

/**
 * Every label this tab can edit.
 *
 * The properties panel builds its search box from the rows it draws, and its Animations rows are
 * gone (phase 5): the search finds these instead, through utils/dockFieldIndex.js, and a match
 * offers to open this tab. A field added to the tab and not here is a field the search cannot find.
 */
export function allAnimationFieldLabels() {
  return [
    'Animation', 'Kind', 'Duration', 'Delay', 'Easing', 'Custom curve', 'Spring', 'Damping', 'Bounce',
    'Trigger', 'From', 'To', 'Leaving', 'Origin', 'Source', 'Targets', 'Change',
    'Frames', 'Repeat', 'Times', 'Direction', 'Plays on', 'Every',
    'Tracks', 'Length', 'Loop', 'Hold',
    'Presets', 'Stage', 'Play', 'Slow motion',
    'Duplicate', 'Copy', 'Paste', 'Copy to selected controls', 'Reorder',
  ];
}
