/**
 * reducedMotion.js — whether panel motion should hold still, as a store.
 *
 * It used to follow the operating system's "reduce motion" setting and nothing else. It now follows
 * utils/motionPreference.js, which is that setting unless the app's own "Play Panel Motion Always"
 * says otherwise, and which the renderers ask too, so a panel's transitions and its components'
 * motion always agree. The name is kept: everything that reads it means "hold still".
 */
export { reducedMotion as systemReducedMotion } from '../utils/motionPreference.js';