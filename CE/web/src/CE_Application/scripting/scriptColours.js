// scriptColours.js — what a script may write where the panel reads a colour, and what it may draw
// with. docs/design/script-editor-value-editors.md, "Two readers", is the background.
//
// TWO READERS, AND THEY READ DIFFERENTLY. The panel reads a colour property with
// canvasControlStyles.parseHexColor: 6 hex digits are RRGGBB, 8 are AARRGGBB (JUCE's order, the
// panel's own stored form), one leading "#" is dropped, and anything else paints white. The script
// draw overlay hands its string to SVG, which reads CSS: "#" with 3, 4, 6 or 8 digits (the 8 being
// RRGGBBAA, the same bytes in the other order), rgb(), hsl() and the named colours.
//
// So a script writing "#000" or "red" into a property got white, and a script drawing in
// "FF5B9BD5", the very value get() returns for a colour property, got nothing at all. Each reader
// now refuses what it cannot read, saying what to write instead, and the overlay is handed the
// panel's own forms already turned into CSS. A property also takes the CSS forms that have one
// reading ("#RGB", the names, rgb() and hsl()) and stores them written out in the panel's form, by
// the owner's decision; what has two readings, or none, is still refused (panelColour).
//
// The ce.math colour helpers read a colour exactly as a property would store it (storedColour): the
// panel's forms as written, CSS's short forms written out. They exist in the exported plug-in's Lua,
// JavaScript and Python preludes too, so COLOUR_FORMS, hexHint, unitProblem, realNumber and the
// reading of CSS's forms (cssChannels, panelFormOf, longForm, cssHint) are written out again there,
// word for word, and CSS_NAMED_COLOURS is generated into each by tools/scripts/gen-script-modules.mjs.
// scriptPreludeAgreement.test.js holds them to it. Drawing colours are panel-view only.
//
// The property rule (panelColour, colourFieldAt, mapColourWrites) holds with the plug-in's window
// shut as well, where a set() from any engine reaches the C++ panel model instead of this file.
// CE/core/scripting/src/ScriptColours.h is the same rule in C++, in the same words, and reads its tables
// from ScriptColours.generated.h, which tools/scripts/gen-colour-fields.mjs writes from the exports
// below (COLOUR_FORMS, COLOUR_FIELDS, PANEL_COLOUR_FIELDS, EFFECT_TYPES, MADE_CHILDREN,
// CSS_NAMED_COLOURS) and the section templates, so which properties are colours is said once.
// CE/web/test/fixtures/colourPropertyCases.json is read by both sides' tests: a case that answers
// differently in one fails there.
//
// The panel document's own colours (set("panel.bgColour", …)) are read by the same rule, from the
// document a new panel starts as (models/panelDefaults.js), as a control's are from the section
// templates: see PANEL_COLOUR_FIELDS. A gradient's stops, the panel's and every control's, are read
// by it too and stored in a stop's own form, RRGGBB with no alpha: see GRADIENT and stopColour.

import { SECTION_DEFAULTS } from '../models/sectionDefaults.js';
import { panelDefaults } from '../models/panelDefaults.js';
import { isColourKey, isTokenReference, tokenNameOf } from '../models/controlSets.js';
import { CSS_NAMED_COLOURS, cssChannels } from '../utils/cssColours.js';

/* ----------------------------------------------------------------------- the panel's forms */

const PANEL_HEX = /^#?(?:[0-9a-f]{6}|[0-9a-f]{8})$/i;

/** Does the panel read this as a colour? 6 or 8 hex digits, with or without one leading "#". */
export function isPanelColour(value) {
  return typeof value === 'string' && PANEL_HEX.test(value);
}

/**
 * The forms a colour may be written in, in the words every refusal uses, here and in the preludes:
 * the panel's own, and CSS's short forms, which a property writes out and ce.math reads (longForm).
 */
export const COLOUR_FORMS = 'A colour is 6 hex digits (RRGGBB) or 8 (AARRGGBB), with or without "#", '
  + 'or "#RGB", a CSS colour name, rgb() or hsl()';

/** A number as a message prints it. The preludes print the numbers a script writes the same way. */
export const shownNumber = (n) => String(n);

const hexDigits = (n, width) => n.toString(16).toUpperCase().padStart(width, '0');

/**
 * The colour a mistaken value most likely meant, as a sentence for the end of a refusal, or ''.
 *
 * Only the two guesses that need no table, so that every prelude's ce.math can make them too: CSS's
 * three- and four-digit shorthand written out in full, and a number written as text. Four digits
 * are RGBA in CSS, so the alpha moves to the front, where the panel keeps it. A number at or under
 * FFFFFF is RRGGBB; above it, the panel's AARRGGBB.
 */
export function hexHint(value) {
  if (typeof value === 'number') {
    if (!Number.isInteger(value) || value < 0 || value > 0xFFFFFFFF) return '';
    const text = value <= 0xFFFFFF ? `#${hexDigits(value, 6)}` : hexDigits(value, 8);
    return ` As text, ${shownNumber(value)} is "${text}".`;
  }
  if (typeof value !== 'string') return '';
  const m = /^(#?)([0-9a-f]{3,4})$/i.exec(value);
  if (!m) return '';
  const d = m[2].toUpperCase();
  const two = (i) => d[i] + d[i];
  return d.length === 3
    ? ` Write "${m[1]}${two(0)}${two(1)}${two(2)}".`
    : ` Write "${two(3)}${two(0)}${two(1)}${two(2)}".`;
}

/* ------------------------------------------------------------------- numbers on 0..1 scales */

const DECIMAL_TEXT = /^\s*[+-]?(?:[0-9]+\.?[0-9]*|\.[0-9]+)(?:[eE][+-]?[0-9]+)?\s*$/;

/**
 * A finite number, or text that is one written in decimal ("0.5", " 40 "), or undefined.
 * Text is read because the runtimes always took it here (JavaScript's Number, Lua's tonumber); a
 * stricter grammar than either, so "0x10", "" and "inf" are refused alike in every engine.
 */
export function realNumber(value) {
  if (typeof value === 'number') return Number.isFinite(value) ? value : undefined;
  if (typeof value !== 'string' || !DECIMAL_TEXT.test(value)) return undefined;
  const n = Number(value);
  return Number.isFinite(n) ? n : undefined;
}

/** " If you meant 50 out of 100, write 0.5." when dividing by 100 lands inside 0..1, else ''. */
export function percentHint(n) {
  const scaled = n / 100;
  if (!(scaled >= 0 && scaled <= 1)) return '';
  return ` If you meant ${shownNumber(n)} out of 100, write ${shownNumber(Number(scaled.toFixed(4)))}.`;
}

/**
 * Why `value` is not a number on a 0..1 scale, or null when it is. `what` names the scale ("the
 * amount", "the opacity"). A number outside it is not clamped: 50 written for 0.5 used to come out
 * fully solid, and that is the silent failure this replaces.
 */
export function unitProblem(what, value) {
  const n = realNumber(value);
  if (n !== undefined && n >= 0 && n <= 1) return null;
  // A number that is not finite (0 / 0) prints differently in every language, so it is not printed.
  let shown;
  if (value === undefined || value === null) shown = 'none was given';
  else if (typeof value === 'string') shown = `"${value}" is not`;
  else if (typeof value === 'number' && Number.isFinite(value)) shown = `${shownNumber(value)} is not`;
  else shown = 'the value given is not';
  return { why: `${what} is a number from 0 to 1, and ${shown}`, hint: n === undefined ? '' : percentHint(n) };
}

/** " If you meant 50%, write 0.5." for percent text, which only the panel-view verbs read this way. */
export function percentTextHint(value) {
  if (typeof value !== 'string') return '';
  const m = /^\s*([0-9]+\.?[0-9]*|\.[0-9]+)\s*%\s*$/.exec(value);
  if (!m) return '';
  const scaled = Number(m[1]) / 100;
  return scaled >= 0 && scaled <= 1
    ? ` If you meant ${value.trim()}, write ${shownNumber(Number(scaled.toFixed(4)))}.`
    : '';
}

/* -------------------------------------------------------------------------------- CSS's forms */
// The named colours and the reading of CSS's forms live in utils/cssColours.js, which a gradient's
// stops read too; they are re-exported here, where the preludes and the generator look for them.
export { CSS_NAMED_COLOURS };

/** The same colour in the panel's form: #RRGGBB when solid, AARRGGBB when it is not. */
function panelFormOf({ r, g, b, a }) {
  const rgb = `${hexDigits(r, 2)}${hexDigits(g, 2)}${hexDigits(b, 2)}`;
  return a >= 1 ? `#${rgb}` : `${hexDigits(Math.round(a * 255), 2)}${rgb}`;
}

/**
 * A colour a script wrote to a property in one of CSS's shorter forms, written out in the panel's:
 * "#RGB" as "#RRGGBB", a name in any case as its "#RRGGBB", and rgb(), rgba(), hsl() and hsla() as
 * "#RRGGBB", or as AARRGGBB when their alpha is below 1. "transparent" is "00000000". '' otherwise.
 *
 * Left out is what has more than one reading, so that storing it would be a guess: "#" with four
 * digits is RGBA to CSS and would be ARGB in the panel's order, and a number could be RRGGBB or
 * AARRGGBB. Three digits with no "#" are not CSS, and as text are as likely a number ("255").
 * currentColor has no colour of its own here, and text with space around it is refused as the panel
 * refuses " 5B9BD5". "#" with six or eight digits never gets here: the panel reads those as written.
 */
function longForm(value) {
  if (typeof value !== 'string' || value !== value.trim()) return '';
  if (value.startsWith('#') && !/^#[0-9a-f]{3}$/i.test(value)) return '';
  const channels = cssChannels(value);
  return channels ? panelFormOf(channels) : '';
}

/**
 * What a colour property would store for `value`: the panel's own form exactly as written, CSS's
 * short form written out (longForm), or '' when it is neither. The ce.math colour readers read
 * through this, so "red" is "#FF0000" there and rgba(255, 0, 0, 0.5) is "80FF0000", read as that
 * AARRGGBB is, with its alpha set aside.
 */
export function storedColour(value) {
  return isPanelColour(value) ? value : longForm(value);
}

/**
 * A colour written with its alpha in a stated place, as ce.math.fromARGB and fromRGBA read it:
 * one "#" or none, then 8 hex digits (AARRGGBB, or RRGGBBAA), 4 (ARGB or RGBA, each digit doubled)
 * or 6 or 3 (no alpha). It is answered in the form every reader reads one way, the panel's
 * (panelFormOf: "#RRGGBB" when solid, AARRGGBB when not), so the colour means the same in a
 * property, in ce.math and in a drawing. "#" with 8 digits is AARRGGBB to the first two and
 * RRGGBBAA to the third (record example 1); these two say which was meant. '' for anything else.
 */
export function orderedColour(value, order) {
  if (typeof value !== 'string') return '';
  const m = /^#?([0-9a-f]{3}|[0-9a-f]{4}|[0-9a-f]{6}|[0-9a-f]{8})$/i.exec(value);
  if (!m) return '';
  const d = (m[1].length <= 4 ? m[1].replace(/./g, (c) => c + c) : m[1]).toUpperCase();
  const alphaFirst = order === 'argb';
  const aa = d.length === 8 ? (alphaFirst ? d.slice(0, 2) : d.slice(6)) : 'FF';
  const rgb = d.length === 8 ? (alphaFirst ? d.slice(2) : d.slice(0, 6)) : d;
  return aa === 'FF' ? `#${rgb}` : `${aa}${rgb}`;
}

/* ------------------------------------------------------- colours built from numbers */
// ce.math.rgbToHex, hslToHex and hsl, here so that the Values tab, which reads a colour built from
// numbers written out and writes a picked colour back as numbers (builtColours.js), builds it with
// the runtime's own arithmetic. The exported plug-in's preludes have their own copy of each.

const colourClampByte = (v) => (v < 0 ? 0 : v > 255 ? 255 : Math.round(v));

/** ce.math.rgbToHex: "#RRGGBB" from parts 0 to 255, each held in that range and rounded. */
export function colourFromRgb(r, g, b) {
  const c = (v) => colourClampByte(Number(v) || 0).toString(16).padStart(2, '0');
  return `#${c(r)}${c(g)}${c(b)}`.toUpperCase();
}

/** ce.math.hslToHex: "#RRGGBB" from hue 0-360, saturation and lightness 0-100. */
export function colourFromHsl(hue, sat, light) {
  // A hue goes round: -120 is 240 and 480 is 120. JavaScript's % keeps the sign, so a negative hue
  // gave the wrong colour here while Lua and Python, whose % does not, gave the right one. The
  // saturation and the lightness are held at 0 and 100 both ways: -10 gave a teal grey.
  const raw = Number(hue) || 0;
  const h = raw - 360 * Math.floor(raw / 360);
  const s = Math.min(100, Math.max(0, Number(sat) || 0)) / 100;
  const l = Math.min(100, Math.max(0, Number(light) || 0)) / 100;
  const k = (n) => (n + h / 30) % 12;
  const a = s * Math.min(l, 1 - l);
  const f = (n) => l - a * Math.max(-1, Math.min(k(n) - 3, 9 - k(n), 1));
  return colourFromRgb(Math.round(f(0) * 255), Math.round(f(8) * 255), Math.round(f(4) * 255));
}

/** ce.math.hsl's answer for [r, g, b] 0-255: { h 0-360, s 0-100, l 0-100 }, not rounded; a grey
 *  has hue 0 and saturation 0. */
export function hslOfChannels(rgb) {
  const r = rgb[0] / 255, g = rgb[1] / 255, b = rgb[2] / 255;
  const max = Math.max(r, g, b), min = Math.min(r, g, b);
  let h = 0, sat = 0;
  const l = (max + min) / 2;
  if (max !== min) {
    const d = max - min;
    sat = l > 0.5 ? d / (2 - max - min) : d / (max + min);
    if (max === r) h = ((g - b) / d + (g < b ? 6 : 0)) * 60;
    else if (max === g) h = ((b - r) / d + 2) * 60;
    else h = ((r - g) / d + 4) * 60;
  }
  return { h, s: sat * 100, l: l * 100 };
}

/** What ce.math.fromARGB's and fromRGBA's refusals say can be written. */
export const ORDERED_FORMS = Object.freeze({
  argb: 'Write 8 hex digits with the alpha first, such as "80123456" or "#80123456", or 4, such as "#8123". With 6 or 3 there is no alpha.',
  rgba: 'Write 8 hex digits with the alpha last, such as "12345680" or "#12345680", or 4, such as "#1238". With 6 or 3 there is no alpha.',
});

/**
 * For a refusal: what a CSS colour with space around it is in the panel's form, or ''. Text that is
 * the panel's own form once the space is gone is that text: "#5B9BD580 " is AARRGGBB here, as it
 * is without the space, and not CSS's RRGGBBAA.
 */
function cssHint(value) {
  if (typeof value !== 'string' || isPanelColour(value)) return '';
  const trimmed = value.trim();
  if (trimmed !== value && isPanelColour(trimmed)) return ` Write "${trimmed}".`;
  const channels = cssChannels(value);
  return channels ? ` Write "${panelFormOf(channels)}".` : '';
}

/**
 * The sentence that ends a colour refusal, after COLOUR_FORMS: the full form of hex shorthand that
 * is refused ("#abcd", "abc") or of a number (hexHint), else what CSS text with space around it
 * means (cssHint), or ''. A property and ce.math end their refusals with it, so the two say the
 * same of one value.
 */
export function colourHint(value) {
  return hexHint(value) || cssHint(value);
}

/* ------------------------------------------------------------------------ drawing colours */

/** What every ce.draw colour refusal says can be written. */
export const DRAW_COLOUR_FORMS = 'A drawing colour is the panel\'s RRGGBB or AARRGGBB, as get() '
  + 'returns it, or a CSS colour such as "#5B9BD5", "rgb(91, 155, 213)" or "steelblue".';

/**
 * A ce.draw colour, as the overlay should paint it: `{ css }` (a string SVG reads, a gradient
 * object, or null for no paint), or `{ why, hint }` when it is not a colour.
 *
 * The panel's own forms are the ones SVG cannot read, so they are turned into CSS here: bare
 * RRGGBB gains its "#", and bare AARRGGBB becomes rgba() with its alpha, since "#" with eight
 * digits means RRGGBBAA to CSS. What CSS reads already is kept exactly as written, including "#"
 * with eight digits, which keeps CSS's meaning in a drawing. Empty and "none" stop painting, as
 * they always did.
 */
export function drawColour(value) {
  if (value === undefined || value === null) return { css: null };
  if (typeof value === 'object') {
    return value.gradient ? { css: value } : { why: 'the value given is neither a colour nor a gradient from ce.draw.gradient()', hint: '' };
  }
  if (typeof value === 'number') return { why: `${shownNumber(value)} is a number, not a colour`, hint: hexHint(value) };
  if (typeof value !== 'string') return { why: 'the value given is not a colour', hint: '' };
  const s = value.trim();
  if (s === '' || s.toLowerCase() === 'none') return { css: null };
  if (/^[0-9a-f]{6}$/i.test(s)) return { css: `#${s}` };
  if (/^[0-9a-f]{8}$/i.test(s)) {
    const byte = (i) => parseInt(s.slice(i, i + 2), 16);
    const alpha = byte(0);
    return { css: alpha === 255 ? `#${s.slice(2)}` : `rgba(${byte(2)}, ${byte(4)}, ${byte(6)}, ${Number((alpha / 255).toFixed(3))})` };
  }
  if (cssChannels(s)) return { css: s };
  return { why: `"${value}" is not a colour`, hint: hexHint(s) };
}

/* ------------------------------------------------------------------- colour properties */

/**
 * What writing `value` to a colour property stores: `{ colour }`, or `{ why, advice }` when the
 * panel cannot read it, for the caller to set in its own sentence: `set("…"): <why>, so nothing was
 * set. <advice>`. set(), ce.panel.patch, ce.panel.create and clone's props, the component verbs and
 * both image tints ask here, so they all agree.
 *
 * What the panel reads is stored exactly as written. CSS's shorter forms are stored written out
 * (longForm), so get() afterwards answers "#FF0000" for "red". Nothing is said when that happens:
 * the owner chose to accept them, each has one reading, and a note on every such write would fill
 * the console of a script that recolours a control on every tick.
 *
 * `field` is what colourFieldAt found: `empty` when the property's own default is "" (no colour of
 * its own, like a Font's underlineColour, which then draws in the text's colour), and `tokens` when
 * the renderer resolves a control-set reference such as "{accent}" in it. `resolvesToken(name)`
 * says whether the panel's control set (or the base set behind it) defines that name.
 *
 * `stop` marks a gradient stop's colour, which is read by the same rule and stored in the stop's
 * own form (stopColour): "red" is "FF0000" there, and a colour with an alpha below FF is refused.
 */
export function panelColour(value, field = {}, resolvesToken = () => false) {
  if (value === '' && field.empty) return { colour: value };
  const reference = typeof value === 'string' && isTokenReference(value);
  if (reference && field.tokens && resolvesToken(tokenNameOf(value))) return { colour: value };
  const colour = isPanelColour(value) ? value : longForm(value);
  if (colour) return field.stop ? stopColour(value, colour) : { colour };

  let why;
  if (value === undefined || value === null) why = 'no colour was given';
  else if (typeof value === 'string') why = `"${value}" is not a colour the panel can read`;
  else if (typeof value === 'number') why = `${shownNumber(value)} is not a colour the panel can read`;
  else why = 'the value given is not a colour';
  let hint = colourHint(value);
  if (reference) {
    hint = field.tokens
      ? ` The panel's control set has no colour called "${tokenNameOf(value)}".`
      : ' A control-set colour is not read in this property.';
  }
  if (field.stop) {
    return { why, advice: `${COLOUR_FORMS}, and a gradient stop takes no alpha.${stopHint(hint)}` };
  }
  return { why, advice: `${COLOUR_FORMS}${field.empty ? ', or "" for none' : ''}.${hint}` };
}

/**
 * A refusal's hint as a gradient stop takes it. The hint for "#0008" is the AARRGGBB it reads as,
 * "88000000", which a stop would refuse in turn for its alpha; a stop is told the colour without
 * it, in the words its own alpha refusal uses. Any other hint is the one every colour gets.
 */
function stopHint(hint) {
  const m = /^ Write "([0-9A-F]{2})([0-9A-F]{6})"\.$/.exec(hint);
  return m && m[1] !== 'FF' ? ` Write "${m[2]}", the colour without its alpha.` : hint;
}

/**
 * `colour`, read by panelColour from what a script wrote (`value`), in a gradient stop's own form:
 * RRGGBB, upper case, with no "#", which is what the gradient editors store (utils/stopColourEdit.js
 * normalizeStopColour) and what most readers of a stop take (outlineBorder's stopsColourAt,
 * partsToSvg, the part bake). A stop has no alpha of its own: the gradient's opacity is its layer's.
 * So eight digits are stored as their colour when the alpha is FF, and refused otherwise, as are
 * rgba() and hsla() with an alpha below 1 and "transparent". `value` is text here: nothing else is
 * a colour.
 */
function stopColour(value, colour) {
  const hex = colour.replace(/^#/, '').toUpperCase();
  if (hex.length === 6 || hex.startsWith('FF')) return { colour: hex.slice(-6) };
  return {
    why: `"${value}" has an alpha, and a gradient stop has none: its opacity is the gradient layer's`,
    advice: `Write "${hex.slice(2)}", the colour without its alpha.`,
  };
}

// WHICH PROPERTIES ARE COLOURS, read from the section templates (models/sectionDefaults.js): a
// field whose default is a colour (6 or 8 hex digits, or a control-set reference) is a colour field.
// The templates are the panel's own description of every section's shape, the one set()'s fresh-key
// warning reads, and they say what a name cannot: Icon.tint and Fill.imageTint are colours, and
// Pixel.imageColour, a true/false switch despite its name, is not.
//
// The one thing a default cannot say is the type of a field whose default is "", which means "no
// colour of its own" (Font.underlineColour draws in the text's colour). For those few the name
// decides, by the renderer's own rule (controlSets.isColourKey), and "" stays writable in them.
//
// Keyed by section type, then by the path below the nearest typed node, with list positions as "*"
// so a Meter's fourth zone is typed by the template's first: "Border" -> "top.colour",
// "Meter" -> "zones.*.colour". Lower case, because paths are matched case-insensitively.

// Fill's optional effect targets materialise from the Effects template under their own names
// (controlTreeUtils.getDefaultChildTemplate), so they share its fields.
export const EFFECT_TYPES = new Set(['SolidEffects', 'GradientEffects', 'ImageEffects', 'OverlayEffects']);

// The children set() makes that no template lists, by the section they are made under and the name
// (lower case) they are written as, with the type each is made as: Background's and Border's
// `effects`, and Fill's optional effect targets, each from the Effects template
// (controlTreeUtils.getDefaultChildTemplate). templateChild reads it; so does the C++ walk.
export const MADE_CHILDREN = Object.freeze({
  Background: Object.freeze({ effects: 'Effects' }),
  Border: Object.freeze({ effects: 'Effects' }),
  Fill: Object.freeze(Object.fromEntries([...EFFECT_TYPES].map((name) => [name.toLowerCase(), name]))),
});

// The items of a list a template starts empty, which no first item is there to type: the Drum Pads'
// per-pad overrides, sparse and index-aligned with the grid, each of which may set a `colour` that
// is "" for the section accent (utils/drumPadLayout.js resolveDrumPads, read by the renderer as 6 or
// 8 hex digits). By section type and list name, with an item's colour fields at their defaults, read
// below as a template's first item is read, so `pads.*.colour` is a colour field for set() and for
// ce.components.drumpads.colour alike. The C++ reads it in the table COLOUR_FIELDS is written into.
export const LIST_ITEMS = Object.freeze({
  DrumPads: Object.freeze({ pads: Object.freeze({ colour: '' }) }),
});

// A GRADIENT, as the gradient editors make one and every reader takes it ({ type, angle, centerX,
// …, stops: [{ color, position }, …] }), reduced to the one colour in it: a stop's. The section
// templates give a control's gradient as null (Fill's, Border's and each side's, Corners' and each
// corner's), so there is no first stop to type the rest by, as there is no first pad in LIST_ITEMS'
// lists; a template key called `gradient` whose default is null is read as this. (Meter's
// `gradient` is a true/false switch, and is not.) The panel's own gradient, bgGradient, is a whole
// one in its template and is read as it stands.
export const GRADIENT = Object.freeze({ stops: Object.freeze([Object.freeze({ color: 'FFFFFF', position: 0 })]) });

// A GRADIENT STOP'S COLOUR is told by where it is: `color` in an item of a list called `stops`. That
// is a gradient's own shape, wherever the gradient is (bgGradient on the panel, a Fill's, a Border
// side's), and no other list in the templates or the panel document is called `stops`, so no list
// of gradients is kept beside the templates to fall out of step with them. It is marked `stop` in
// both tables as they are built, and the C++ reads the mark from the generated rows rather than
// telling it again. panelColour reads a stop by the same rule as any colour and stores it in the
// stop's own form (stopColour). No reader of a stop resolves a control-set reference, so `tokens`
// is false in every one.
const isStopPath = (rel, key) => key === 'color' && rel.length >= 2
  && rel[rel.length - 1] === '*' && String(rel[rel.length - 2]).toLowerCase() === 'stops';

/**
 * Is a template's `key: value`, at `rel` below its section (or the panel), a colour field?
 * `{ empty, stop }` when it is (`empty`: its default is "", no colour of its own; `stop`: a gradient
 * stop's colour), or null. The one rule the section templates and the panel's are read by.
 */
function colourDefault(key, value, rel) {
  if (typeof value !== 'string') return null;
  const stop = isStopPath(rel, key);
  if (isPanelColour(value) || isTokenReference(value)) return { empty: false, stop };
  if (value === '' && !stop && isColourKey(key)) return { empty: true, stop };
  return null;
}

/** A colour field as both tables hold it: `stop` is there only on a stop, so every other reads
 *  { empty, tokens } as it always did. */
const fieldOf = (empty, tokens, stop) => (stop ? { empty, tokens: false, stop: true } : { empty, tokens });

export const COLOUR_FIELDS = (() => {
  const fields = new Map();
  const add = (type, path, key, { empty, stop }) => {
    if (!fields.has(type)) fields.set(type, new Map());
    const id = path.join('.').toLowerCase();
    const was = fields.get(type).get(id);
    fields.get(type).set(id, fieldOf(empty || was?.empty === true, isColourKey(key), stop));
  };
  const visit = (node, type, rel) => {
    if (Array.isArray(node)) { for (const item of node) visit(item, type, [...rel, '*']); return; }
    if (!node || typeof node !== 'object') return;
    const typed = typeof node._type === 'string';
    const t = typed ? node._type : type;
    const r = typed ? [] : rel;
    for (const [key, value] of Object.entries(node)) {
      if (key === '_type') continue;
      if (key === '_children') {
        for (const [name, child] of Object.entries(value ?? {})) visit(child, t, [...r, name]);
      } else if (typeof value === 'string') {
        if (!t) continue;
        const field = colourDefault(key, value, r);
        if (field) add(t, [...r, key], key, field);
      } else if (value && typeof value === 'object') {
        visit(value, t, [...r, key]);
      } else if (value === null && key === 'gradient') {
        visit(GRADIENT, t, [...r, key]);
      }
    }
  };
  visit(SECTION_DEFAULTS, '', []);
  for (const [type, lists] of Object.entries(LIST_ITEMS)) {
    for (const [name, item] of Object.entries(lists)) visit(item, type, [name, '*']);
  }
  for (const type of EFFECT_TYPES) if (fields.has('Effects')) fields.set(type, fields.get('Effects'));
  return fields;
})();

// THE PANEL'S OWN COLOURS, read from the document a new panel starts as (models/panelDefaults.js)
// by the rule above: a key whose default is one of the panel's forms or a control-set reference, or
// "" under a colour's name. Today that is bgColour, bgImageTint, bgTextureTint, gridColour,
// gridSubColour and each of bgGradient's stops' `color`, which is marked `stop` and stored in the
// stop's own form, as a control's gradient's is; a key added to the template with a colour default
// is one without anything written here. The parts createPanel fills in from the user's settings are
// given as nothing, so nothing is read from them: a control set's own token colours are the set's,
// not the panel's.
//
// Keyed by the path below the panel, lower case, a list position as "*": "bggradient.stops.*.color".
// The panel document is flat, with no sections and no `_type`, so the path alone says it.
//
// `tokens` is false for every one of them: no reader of the panel's colours resolves a control-set
// reference against the panel's set. The solid background, both tints and the gradient's stops do
// not resolve one at all, and the grid's colours only through hexToRgba's fallback to the base set,
// so "{brand}" from the panel's own set would paint nothing there. A reference is refused, with the
// words it is refused in for a control's Icon.tint.
export const PANEL_COLOUR_FIELDS = (() => {
  const fields = new Map();
  const visit = (node, rel) => {
    if (Array.isArray(node)) { for (const item of node) visit(item, [...rel, '*']); return; }
    if (!node || typeof node !== 'object') return;
    for (const [key, value] of Object.entries(node)) {
      const field = colourDefault(key, value, rel);
      if (field) {
        const id = [...rel, key].join('.').toLowerCase();
        fields.set(id, fieldOf(field.empty || fields.get(id)?.empty === true, false, field.stop));
      } else if (value && typeof value === 'object') {
        visit(value, [...rel, key]);
      }
    }
  };
  visit(panelDefaults({ id: 0, panelGuid: '', gridSize: 0, snapToGrid: false, controlSet: {}, controlSets: [] }), []);
  return fields;
})();

/**
 * Is `path`, below the panel document ("bgColour", "bgGradient.stops.0.color"), one of the panel's
 * colours? `{ empty, tokens }` as colourFieldAt answers, or null. Keys are matched without regard to
 * case, as set() matches them, and a list position is "*".
 */
export function panelColourFieldAt(path) {
  const segments = String(path ?? '').split('.').filter((s) => s !== '');
  if (!segments.length) return null;
  const key = segments.map((s) => (/^\d+$/.test(s) ? '*' : s)).join('.').toLowerCase();
  return PANEL_COLOUR_FIELDS.get(key) ?? null;
}

/** An own key of `object`, matched without regard to case, as script paths are. */
function keyed(object, segment) {
  if (!object || typeof object !== 'object') return undefined;
  if (Object.prototype.hasOwnProperty.call(object, segment)) return object[segment];
  const lower = segment.toLowerCase();
  const key = Object.keys(object).find((k) => k.toLowerCase() === lower);
  return key === undefined ? undefined : object[key];
}

/**
 * The template a missing child would be made from: what set() materialises on the way down.
 * Exported for gen-colour-fields.mjs, which checks the template tree it writes for the C++ walk.
 */
export function templateChild(type, segment, atRoot) {
  if (atRoot) return keyed(SECTION_DEFAULTS, segment);
  const section = SECTION_DEFAULTS[type] ?? (EFFECT_TYPES.has(type) ? SECTION_DEFAULTS.Effects : undefined);
  const child = keyed(section?._children, segment);
  if (child !== undefined) return child;
  const made = Object.hasOwn(MADE_CHILDREN, type) ? MADE_CHILDREN[type] : undefined;
  const lower = segment.toLowerCase();
  return made && Object.hasOwn(made, lower) ? { _type: made[lower] } : undefined;
}

/**
 * Is `path` on `root` (a control, or one of its parts) a colour property? Returns
 * `{ empty, tokens }` (see panelColour) or null.
 *
 * It walks the document where the document has the node and the section templates where it does
 * not, the way set() walks, so a section a control has not materialised yet is still typed. A
 * state's patch map keys are paths relative to the control or the part, and go through here too.
 */
export function colourFieldAt(root, path) {
  const segments = String(path ?? '').split('.').filter((s) => s !== '' && s !== '_children');
  if (segments.length < 2) return null;
  let node = root;
  let type = '';
  let rel = [];
  for (let i = 0; i < segments.length - 1; i += 1) {
    const segment = segments[i];
    const index = /^\d+$/.test(segment);
    let next;
    if (Array.isArray(node)) next = index ? node[Number(segment)] : undefined;
    else next = keyed(node?._children, segment) ?? keyed(node, segment);
    const template = (typeof next?._type === 'string' || rel.length) ? undefined
      : templateChild(type, segment, i === 0);
    const childType = typeof next?._type === 'string' ? next._type
      : (typeof template?._type === 'string' ? template._type : '');
    if (childType) { type = childType; rel = []; } else rel = [...rel, index ? '*' : segment];
    node = next ?? template;
  }
  const last = segments[segments.length - 1];
  const key = [...rel, /^\d+$/.test(last) ? '*' : last].join('.').toLowerCase();
  return COLOUR_FIELDS.get(type)?.get(key) ?? null;
}

/**
 * `value` as it is to be written at `path` on `root`, with every colour property the write would
 * set passed through `colour(path, value, field)`, which returns what to store there: the path
 * itself, or, when `value` is a whole section or list, each colour field inside it.
 *
 * Only what changes is copied, so a write with nothing to write out hands back the very value it
 * was given, and a script's own table is never changed under it.
 */
export function mapColourWrites(root, path, value, colour, depth = 0) {
  return mapWrites((at) => colourFieldAt(root, at), path, value, colour, depth);
}

/**
 * The same for a write to the panel document: `path` is below the panel ("bgColour", or
 * "bgGradient" written whole with its stops), and its colours are the panel's (panelColourFieldAt).
 */
export function mapPanelColourWrites(path, value, colour) {
  return mapWrites(panelColourFieldAt, path, value, colour, 0);
}

/** mapColourWrites over any table of colour fields: `fieldAt(path)` says what is at a path. */
function mapWrites(fieldAt, path, value, colour, depth) {
  const field = fieldAt(path);
  if (field) return colour(path, value, field);
  // A typed array holds numbers only, and walking one written whole would visit every byte.
  if (!value || typeof value !== 'object' || ArrayBuffer.isView(value) || depth > 12) return value;
  let copy = null;
  for (const [key, child] of Object.entries(value)) {
    if (key === '_type') continue;
    const stored = mapWrites(fieldAt, key === '_children' ? path : `${path}.${key}`, child, colour, depth + 1);
    if (stored === child) continue;
    copy ??= Array.isArray(value) ? [...value] : { ...value };
    copy[key] = stored;
  }
  return copy ?? value;
}
