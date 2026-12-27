/**
 * motionPreference.js — whether a panel's motion should hold still, in one place.
 *
 * Every renderer with motion of its own used to ask the system itself
 * (`matchMedia('(prefers-reduced-motion: reduce)')`), thirty-one copies of one line, and the answer
 * could not be anything but the system's. On Windows that answer is "reduce" whenever Animation
 * effects is off (Settings > Accessibility > Visual effects), a switch people turn off to be rid of
 * Windows' own window animations. In CONspire it then stilled every component's motion and every
 * Demo, with nothing in the app to say why: on 2026-12-14 a showcase panel was opened on such a
 * machine and drew plain controls.
 *
 * So the app may say otherwise. General settings has "Play Panel Motion Always", and with it on a
 * panel moves whatever the system asks. The exported player never sets it, so a plug-in still
 * follows the machine it runs on.
 *
 * Three readers, one answer:
 *   - `reducedMotionNow()` for a renderer. Read inside a `$derived` or an effect it is followed, so
 *     the setting and the system's switch both take hold without reopening anything.
 *   - `reducedMotion`, a store, for `$reducedMotion` in a component (stores/reducedMotion.js gives
 *     it out under its old name).
 *   - the class `ce-reduced-motion` on <html>, for CSS: a rule that used to sit in a
 *     `@media (prefers-reduced-motion: reduce)` block, which no setting can reach, hangs off it.
 */
import { writable } from 'svelte/store';
import { createSubscriber } from 'svelte/reactivity';

const QUERY = '(prefers-reduced-motion: reduce)';
const CLASS = 'ce-reduced-motion';

let system = false;
let always = false;
let notify = null;

const follow = createSubscriber((update) => {
  notify = update;
  return () => { notify = null; };
});

export const reducedMotion = writable(false);

/** What the answer is, from the two things it is worked out from. */
export function reducedMotionFrom(systemReduces, playAlways) {
  return systemReduces === true && playAlways !== true;
}

function publish() {
  const still = reducedMotionFrom(system, always);
  reducedMotion.set(still);
  if (typeof document !== 'undefined') document.documentElement?.classList?.toggle(CLASS, still);
  notify?.();
}

/** True where a panel's motion should hold still. Followed when read in a `$derived` or an effect. */
export function reducedMotionNow() {
  follow();
  return reducedMotionFrom(system, always);
}

/** The app's setting: play a panel's motion whatever the system asks. */
export function setPanelMotionAlways(value) {
  const next = value === true;
  if (next === always) return;
  always = next;
  publish();
}

export function panelMotionAlways() {
  return always;
}

/** What the system asks, on its own: for a page that says why nothing moves. */
export function systemReducesMotion() {
  follow();
  return system;
}

if (typeof window !== 'undefined' && typeof window.matchMedia === 'function') {
  try {
    const media = window.matchMedia(QUERY);
    system = media.matches === true;
    media.addEventListener?.('change', (event) => { system = event.matches === true; publish(); });
  } catch { /* no media queries here: nothing asks for stillness */ }
  publish();
}
