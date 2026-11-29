// keyboardLayout.js — an on-screen piano keyboard.
//
// The backlog listed this as one of the two pieces of "substantial new work" left, on the grounds
// that it needs "white/black key layout + hit detection; a keyboard renderer". Two of those three
// already existed: `splitZoneLayout.js` grew `keyRect`, `whiteKeyCount`, `isBlackKey` and
// `noteAtPoint` for the Zone Splitter's keyboard strip, and geometry does not care what it is
// drawn for. Reusing it is not a shortcut — a second implementation would put two keyboards on one
// panel that disagree about where middle C is.
//
// So what is actually here is the part a splitter never needed: which keys are HELD, what a click
// emits, how a key is shaded when it is out of the panel's key, and the sustain and glissando
// behaviour that make an on-screen keyboard playable rather than a picture of one.
//
// PURE. The renderer draws what this returns and the preview surface sends what it says to send.

import {
  isBlackKey, keyRect, noteAtPoint, splitGeometry, whiteKeyCount,
} from './splitZoneLayout.js';
import { isInScale, normalizeContext } from './musicalContext.js';
import { SCALES as COMPONENT_SCALES } from './chordPadLayout.js';

const num = (value, fallback = 0) => (Number.isFinite(Number(value)) ? Number(value) : fallback);
const clampInt = (value, lo, hi) => Math.min(hi, Math.max(lo, Math.round(num(value, lo))));

/** Note names, for the C labels a keyboard needs to be readable at all. */
export const OCTAVE_LABEL_PC = 0;

export function keyboardConfig(control) {
  return control?._children?.Keyboard ?? {};
}

export function keyboardContext(control) {
  const config = keyboardConfig(control);
  // Panel-key broadcasts use the component vocabulary (pentatonicMaj/Min).
  return { root: config.key ?? 0, scale: COMPONENT_SCALES[config.scale] ?? config.scale ?? 'major' };
}

/**
 * The note range, clamped and ordered.
 *
 * A range that ends below where it starts is a typo, not an instruction, and rendering it produces
 * a keyboard of negative width that swallows the rest of the panel.
 */
export function keyboardRange(control) {
  const config = keyboardConfig(control);
  const low = clampInt(config.lowNote ?? 48, 0, 127);
  const high = clampInt(config.highNote ?? 72, 0, 127);
  return low <= high ? { lowNote: low, highNote: high } : { lowNote: high, highNote: low };
}

/** Geometry, borrowed wholesale from the splitter's keyboard strip — there is only one piano. */
export function keyboardGeometry(width, height, control) {
  const config = keyboardConfig(control);
  const pad = num(config.padding, 6);
  // No zone bands: this is a keyboard, not a splitter. The keys get the whole box, but for a light
  // guide's strip of lamps above them, which takes the splitter's header row.
  return splitGeometry(num(width, 0), num(height, 0), pad, keyboardLook(control).guideH, 0);
}

// --- Its keys as parts (the Keyboard showcase, phase 2) ------------------------------------------
// What an animation can play on, key by key: every key; the keys sounding (played, echoed or the
// demo's); the keys in the panel's key. Not `key`, which is a button's (buttonDeviceParts.js): a
// button's preset must not find one here.
export const KEYBOARD_PARTS = Object.freeze(['pianoKey', 'heldKey', 'scaleKey']);
export const KEYBOARD_PART_LABELS = Object.freeze({ pianoKey: 'Every key', heldKey: 'Keys held', scaleKey: 'Keys in the key' });
/** The parts a control has as a keyboard: its keys, or none. */
export function keyboardPartNames(control) {
  return String(control?._children?.Core?.controlType ?? '') === 'Keyboard' ? [...KEYBOARD_PARTS] : [];
}

// --- How a key moves and lights (the Keyboard showcase, phase 2) ----------------------------------
// docs/design/component-presets.md, The Keyboard. All of it is drawing: what a key sends is
// keyboardPress's, untouched by any of this.

export const KEY_TRAVEL = Object.freeze(['flat', 'dip']);
export const KEY_COLOUR_BY = Object.freeze(['held', 'velocity', 'pitch']);

/**
 * How the keyboard draws a key going down and lighting, its settings read and held to range:
 *   travel       flat (the held colour, at once, as ever) or dip (the key goes down: its front lip
 *                closes up and a shadow falls from the keys behind)
 *   pressMs      how long a key takes to go down; releaseMs, to come back up
 *   spring       how far past rest a key comes back up, 0 to 1 (a spring in the action)
 *   glow         a glow of the held colour round a held key, 0 to 1
 *   colourBy     the held colour (held), paler the softer it was played (velocity), or each note
 *                its own colour (pitch)
 *   afterglowMs  how long a key's light takes to fade once it is let go; 0, at once
 *   lightGuide   a lamp above each key, lit while it sounds, as on a light-up keyboard
 */
export function keyboardLook(control) {
  const config = keyboardConfig(control);
  const pick = (value, list, fallback) => (list.includes(String(value)) ? String(value) : fallback);
  const clamp = (value, lo, hi, fallback) => Math.min(hi, Math.max(lo, num(value, fallback)));
  const lightGuide = config.lightGuide === true;
  return {
    travel: pick(config.keyTravel, KEY_TRAVEL, 'flat'),
    pressMs: clamp(config.pressMs, 0, 400, 40),
    releaseMs: clamp(config.releaseMs, 0, 1200, 90),
    spring: clamp(config.spring, 0, 1, 0),
    glow: clamp(config.keyGlow, 0, 1, 0),
    colourBy: pick(config.colourBy, KEY_COLOUR_BY, 'held'),
    afterglowMs: clamp(config.afterglowMs, 0, 3000, 0),
    lightGuide,
    guideH: lightGuide ? 9 : 0,
  };
}

/** Each pitch class its own hue, C red round the wheel to B, for the Rainbow light. */
export function pitchHue(note) {
  return Math.round((((Math.round(num(note, 0)) % 12) + 12) % 12) * 30);
}

/**
 * The colour a lit key takes, as CSS: the held colour; or that colour paler the softer the note was
 * played (velocity 127 is the held colour itself, 1 a quarter of the way from the key's own); or a
 * hue of its own by pitch, as bright as the held colour reads.
 */
export function keyLightCss(look, { note, velocity = 127, held, key }) {
  const rgb = (hex) => {
    const h = String(hex ?? '').replace(/^#/, '').slice(-6);
    return /^[0-9a-fA-F]{6}$/.test(h) ? [0, 2, 4].map((i) => parseInt(h.slice(i, i + 2), 16)) : [91, 155, 213];
  };
  if (look.colourBy === 'pitch') return `hsl(${pitchHue(note)}, 78%, 56%)`;
  if (look.colourBy === 'velocity') {
    const t = 0.25 + 0.75 * Math.min(1, Math.max(0, num(velocity, 127) / 127));
    const [a, b] = [rgb(key), rgb(held)];
    return `rgb(${a.map((c, i) => Math.round(c + (b[i] - c) * t)).join(',')})`;
  }
  const [r, g, b] = rgb(held);
  return `rgb(${r},${g},${b})`;
}

/** Every key in the range, with its rectangle and its state. Whites first, so blacks draw on top. */
export function keyboardKeys(control, width, height, { held = [], context = null } = {}) {
  const { lowNote, highNote } = keyboardRange(control);
  const geom = keyboardGeometry(width, height, control);
  const heldSet = held instanceof Set ? held : new Set(held ?? []);
  const key = context ? normalizeContext(context) : null;
  // Only `refuse` makes a key inert. Under `off` and `quantize` an out-of-key key still sounds
  // something, so shading it is information; marking it dead would be a lie about what a press does.
  const refusing = String(keyboardConfig(control).scaleLock ?? 'off') === 'refuse';

  const keys = [];
  for (let note = lowNote; note <= highNote; note += 1) {
    keys.push({
      note,
      black: isBlackKey(note),
      rect: keyRect(geom, note, lowNote, highNote),
      held: heldSet.has(note),
      // Out-of-key shading is the whole reason the keyboard reads the panel's musical context. A
      // scale-locked keyboard that simply refused the note would leave the player wondering whether
      // the click registered; shading says "that one is not in the key" before they press it.
      inKey: key ? isInScale(note, key) : true,
      // Pressing this key sends nothing. The shading above says "not in the key"; this says "and
      // this one will not sound", which is the difference between information and a dead key. A
      // player finding that out by silence assumes the panel is broken.
      refused: refusing && key ? !isInScale(note, key) : false,
      label: note % 12 === OCTAVE_LABEL_PC ? `C${Math.floor(note / 12) - 1}` : '',
    });
  }
  // Blacks last: they overlap the whites, and painter's order is the only thing that decides which
  // one you see.
  return [...keys.filter((k) => !k.black), ...keys.filter((k) => k.black)];
}

/**
 * The note under a point, or null.
 *
 * The splitter's hit test answers -1 off the keys (in the padding, or a light guide's strip above
 * them), and -1 is a number: the preview took it for a key and played note 0 for a click on the
 * keyboard's edge. Off the keys is null, as this always said.
 */
export function keyboardNoteAt(control, width, height, px, py) {
  const { lowNote, highNote } = keyboardRange(control);
  const note = noteAtPoint(keyboardGeometry(width, height, control), px, py, lowNote, highNote);
  return note >= 0 ? note : null;
}

/**
 * What pressing a key actually sends.
 *
 * Returns `null` for a key the scale lock rejects rather than a silently transposed note: moving
 * somebody's finger to the nearest in-key note without telling them is the kind of help that reads
 * as a bug. `quantize` is the opt-in for the other behaviour.
 */
export function keyboardPress(control, note, { context = null, velocity = null } = {}) {
  const config = keyboardConfig(control);
  const key = context ? normalizeContext(context) : null;
  const scaleLock = String(config.scaleLock ?? 'off');

  let sounded = clampInt(note, 0, 127);
  if (key && scaleLock !== 'off' && !isInScale(sounded, key)) {
    if (scaleLock === 'refuse') return null;
    if (scaleLock === 'quantize') {
      // Nearest in-key note. Ties go down, the same way `quantizeToScale` decides them, so the
      // keyboard and the arpeggiator cannot disagree about which way a borderline note goes.
      for (let distance = 1; distance <= 6; distance += 1) {
        if (isInScale(sounded - distance, key)) { sounded -= distance; break; }
        if (isInScale(sounded + distance, key)) { sounded += distance; break; }
      }
    }
  }

  return {
    note: clampInt(sounded + num(config.transpose, 0) + num(config.octave, 0) * 12, 0, 127),
    velocity: clampInt(velocity ?? config.velocity ?? 100, 1, 127),
    channel: clampInt(config.channel ?? 1, 1, 16),
  };
}

/**
 * Held notes after a press, honouring latch and sustain.
 *
 * `latch` makes a key stay down until it is pressed again, which is what makes a keyboard usable
 * with one mouse pointer — you cannot hold a chord otherwise, and a chord is most of the point.
 */
export function keyboardHold(held, note, { latch = false, down = true } = {}) {
  const next = new Set(held ?? []);
  if (latch) {
    if (next.has(note)) next.delete(note);
    else next.add(note);
    return next;
  }
  if (down) next.add(note);
  else next.delete(note);
  return next;
}

/**
 * A glissando: dragging across the keys.
 *
 * Returns what to release and what to press, rather than a new set, because the caller has to emit
 * note-offs before note-ons or a fast drag leaves notes hanging. Getting that order wrong is how an
 * on-screen keyboard ends up with six stuck notes after one swipe.
 */
export function keyboardGlide(held, note, { legato = true } = {}) {
  const current = new Set(held ?? []);
  if (note === null || note === undefined) return { release: [...current], press: [], held: new Set() };
  if (current.has(note) && current.size === 1) return { release: [], press: [], held: current };

  const release = legato ? [...current].filter((n) => n !== note) : [...current];
  const press = current.has(note) && legato ? [] : [note];
  return { release, press, held: new Set([note]) };
}

/** How wide the keyboard wants to be — a key narrower than about 9px cannot be hit reliably. */
export function keyboardMinWidth(control, { minWhiteKey = 9 } = {}) {
  const { lowNote, highNote } = keyboardRange(control);
  const config = keyboardConfig(control);
  return whiteKeyCount(lowNote, highNote) * minWhiteKey + num(config.padding, 6) * 2;
}

/**
 * The keyboard's bindable ports.
 *
 * `note` and `velocity` rather than one value: a keyboard emits a pair, and a binding that could
 * only reach the note would leave velocity unmappable — which on a synth is half the expression.
 */
export function keyboardPorts(control, parameterTypes = null) {
  const types = parameterTypes ?? {};
  const numeric = [types.INTEGER ?? 'integer', types.FLOAT ?? 'float'].filter(Boolean);
  return [
    { id: 'note', label: 'Note', accepts: numeric, defaultBindingMode: 'continuous' },
    { id: 'velocity', label: 'Velocity', accepts: numeric, defaultBindingMode: 'continuous' },
  ];
}
