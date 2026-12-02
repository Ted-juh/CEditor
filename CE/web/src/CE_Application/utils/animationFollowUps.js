/**
 * animationFollowUps.js — what an animation does when it is set off again while it still plays, and
 * what it does when the state that holds it ends. Two questions the Animation tab asks of each
 * animation they apply to, each answered by one setting on the animation:
 *
 *   again    'restart'  Start over: back to the first frame (what a one-shot always did)
 *            'finish'   Let it finish: a trigger that comes while it plays is ignored (what a value
 *                       change always did, so a knob turned by MIDI does not restart every frame)
 *            'carry'    Carry on from here: starts again from the pose it has reached, so nothing jumps
 *            'queue'    Finish, then once more: plays to its end, then once more if it was set off
 *                       meanwhile, however many times that was
 *
 *   release  'stop'     Stop at once: the control is its own self again that frame (what a loop
 *                       while in a state, and a sequence held in one, always did)
 *            'round'    Finish the round: a loop completes the cycle it is in (back and forth, the
 *                       pair), a sequence plays to its end, then stops
 *            'glide'    Glide back: from wherever it is to the control at rest, over `releaseMs`
 *            'reverse'  Play backwards: a sequence runs back from where it is to its start
 *
 * Unset, each is what the runtime did before it was asked (`again` by the trigger: a value change
 * lets the run finish, anything else starts over; `release` stop), so no panel and no exported
 * plug-in moves differently for having been saved before these existed. Proposed with their options
 * to the owner on 2026-12-02 and built in three steps (docs/design/animation-follow-ups.md).
 *
 * Read by the two players: utils/keyframeAnimation.js (keyframes, text effects, a value's motion and
 * words thrown, played by CSS and the canvas) and utils/keyframePlayer.js (sequences, played by
 * anime.js); a panel's scene answers `again` itself (utils/sceneRuntime.js, sceneFormat.js
 * SCENE_AGAIN). A setting that does not apply to an animation is not offered for it (`againChoices`,
 * `releaseChoices`) and is read as its default.
 */

export const AGAIN_CHOICES = Object.freeze(['restart', 'finish', 'carry', 'queue']);
export const RELEASE_CHOICES = Object.freeze(['stop', 'round', 'glide', 'reverse']);

export const AGAIN_LABELS = Object.freeze({
  restart: 'Start over',
  finish: 'Let it finish',
  carry: 'Carry on from here',
  queue: 'Finish, then once more',
});
export const AGAIN_TITLES = Object.freeze({
  restart: 'Back to the first frame each time it is set off',
  finish: 'Set off while it plays, it ignores it',
  carry: 'Starts again from the pose it has reached, so nothing jumps',
  queue: 'Plays to its end, then once more if it was set off meanwhile',
});
export const RELEASE_LABELS = Object.freeze({
  stop: 'Stop at once',
  round: 'Finish the round',
  glide: 'Glide back',
  reverse: 'Play backwards',
});
export const RELEASE_TITLES = Object.freeze({
  stop: 'The control is its resting self the moment the state ends',
  round: 'Completes the cycle it is in, then stops',
  glide: 'Eases from wherever it is back to rest',
  reverse: 'Runs back from where it is to its start',
});

/** How long a glide back takes when the animation does not say, and the range it may say. */
export const GLIDE_DEFAULT_MS = 150;
export const GLIDE_LIMITS = Object.freeze([20, 2000]);
/** The curve a glide back eases on: out, so it leaves at once and settles. */
export const GLIDE_EASING = 'outQuad';

const triggerType = (animation) => String(animation?.trigger?.type ?? 'stateChange');

/** What a trigger that comes while it plays does when the animation does not say. */
export function defaultAgain(type) {
  return type === 'valueChange' ? 'finish' : 'restart';
}

/** The animation's `again`, or its trigger's default. */
export function readAgain(animation) {
  const stored = String(animation?.again ?? '');
  return AGAIN_CHOICES.includes(stored) ? stored : defaultAgain(triggerType(animation));
}

/** The animation's `release`, or stop. */
export function readRelease(animation) {
  const stored = String(animation?.release ?? '');
  return RELEASE_CHOICES.includes(stored) ? stored : 'stop';
}

/** How long its glide back takes, in ms. */
export function readReleaseMs(animation, { timeScale = 1 } = {}) {
  const raw = Number(animation?.releaseMs);
  const ms = Number.isFinite(raw) ? Math.min(GLIDE_LIMITS[1], Math.max(GLIDE_LIMITS[0], raw)) : GLIDE_DEFAULT_MS;
  return ms * (Number(timeScale) > 0 ? Number(timeScale) : 1);
}

/**
 * The four, as an entry the keyframe player plays carries them: `againSet` says the animation chose,
 * which a play request (a gesture, a script) follows; unchosen, a request starts it over as it always
 * did (utils/keyframeAnimation.js).
 */
export function followUpsOf(animation, { timeScale = 1 } = {}) {
  return {
    again: readAgain(animation),
    againSet: AGAIN_CHOICES.includes(String(animation?.again ?? '')),
    release: readRelease(animation),
    releaseMs: readReleaseMs(animation, { timeScale }),
  };
}

// The triggers with no "again": all the time, a hold, which plays while held, and words changing,
// which a text effect plays on as they change rather than as a run the player starts.
const NO_AGAIN_TRIGGERS = ['always', 'hold', 'textChange'];
// What has no one pose to carry on from: words in pieces, a value's drawn place, words thrown.
const NO_POSE_KINDS = ['text', 'value', 'emit'];
const isAny = (list) => !Array.isArray(list) || !list.length || list.includes('*');

/**
 * The answers the tab offers to "If it's set off again while still playing", for one animation as
 * the tab reads it (animationModel.js describeAnimation): a keyframe animation, a text effect, a
 * value's motion or words thrown that play once each time (not a loop while in a state, not all the
 * time, not a hold), and a sequence a state starts that does not loop. Carry on from here only where
 * there is one pose to carry on from. Empty where the question does not arise.
 */
export function againChoices(row) {
  const kind = String(row?.kind ?? 'transition');
  const type = String(row?.triggerType ?? row?.trigger?.type ?? 'stateChange');
  if (kind === 'keyframes' || NO_POSE_KINDS.includes(kind)) {
    if (NO_AGAIN_TRIGGERS.includes(type)) return [];
    if (type === 'stateChange' && row?.iterations === 'infinite' && kind !== 'emit') return [];
    // Staggered over a choice group's options, each option is somewhere else in it: no one pose.
    const staggered = Number(row?.animation?.optionStagger) > 0;
    return AGAIN_CHOICES.filter((choice) => choice !== 'carry' || (kind === 'keyframes' && !staggered));
  }
  if (kind === 'sequence') {
    if (type !== 'stateChange' || row?.loop === true) return [];
    return [...AGAIN_CHOICES];
  }
  return [];
}

/**
 * The answers the tab offers to "When its state ends": a keyframe animation, a text effect or a
 * value's motion that loops while in a state, and a sequence a named state starts (one on any change
 * plays through, and has no state to end). Empty where the question does not arise.
 */
export function releaseChoices(row) {
  const kind = String(row?.kind ?? 'transition');
  const type = String(row?.triggerType ?? row?.trigger?.type ?? 'stateChange');
  if (type !== 'stateChange') return [];
  if (kind === 'keyframes') {
    if (row?.iterations !== 'infinite') return [];
    const staggered = Number(row?.animation?.optionStagger) > 0;
    return ['stop', 'round', ...(staggered ? [] : ['glide'])];
  }
  // A text effect or a value's motion that loops while in a state finishes its round; neither has a
  // pose to glide from.
  if (kind === 'text' || kind === 'value') return row?.iterations === 'infinite' ? ['stop', 'round'] : [];
  if (kind === 'sequence') {
    if (isAny(row?.to ?? row?.trigger?.to)) return [];
    return [...RELEASE_CHOICES];
  }
  return [];
}

/** A choice's words, as the tab shows it: a sequence that does not loop plays to its end. */
export function releaseLabel(choice, row = null) {
  if (choice === 'round' && row?.kind === 'sequence' && row?.loop !== true) return 'Play to the end';
  return RELEASE_LABELS[choice] ?? choice;
}
