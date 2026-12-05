// menuTheme.js — what a control set makes of the panel's menus.
//
// Every menu a panel shows is one renderer (editor/ScriptMenu.svelte): a script's ce.ui.menu, a
// control's own menu, the panel's, a Menu Bar's. It used to be the same dark sheet under every
// control set, so a cream Tolex panel dropped a near-black menu from a cream bar. A set now colours
// it from the roles it already has, the way it colours a field: nothing new for a set to define,
// and nothing for an author to keep in step.
//
//   bg      the set's field colour, laid over the panel's and made opaque: a menu floats over
//           controls, and a translucent field (a glass set's) would let them show through its rows
//   text    the ink that reads better on that; a field too middling for either is moved until it reads
//   accent  the set's accent, unless the menu names its own (a menu's Accent wins: the author's)
//   radius, font   the Menu Bar family's, which the set's direction already decided
//
// Graphite, and a set that says nothing about a Menu Bar, give null: the menu keeps its own look,
// as every control does on Graphite. Pure.

import { resolveToken } from '../models/controlSets.js';

const rgba = (value) => {
  const s = String(value ?? '').replace(/^#/, '').trim();
  if (!/^([0-9a-f]{6}|[0-9a-f]{8})$/i.test(s)) return null;
  const hex = s.slice(-6);
  return {
    r: parseInt(hex.slice(0, 2), 16), g: parseInt(hex.slice(2, 4), 16), b: parseInt(hex.slice(4, 6), 16),
    a: s.length === 8 ? parseInt(s.slice(0, 2), 16) / 255 : 1,
  };
};
const hex = ({ r, g, b }) => `#${[r, g, b].map((c) => Math.round(Math.min(255, Math.max(0, c))).toString(16).padStart(2, '0')).join('').toUpperCase()}`;
const over = (front, back) => ({
  r: front.r * front.a + back.r * (1 - front.a), g: front.g * front.a + back.g * (1 - front.a),
  b: front.b * front.a + back.b * (1 - front.a), a: 1,
});
const mix = (a, b, t) => ({ r: a.r + (b.r - a.r) * t, g: a.g + (b.g - a.g) * t, b: a.b + (b.b - a.b) * t, a: 1 });
const channel = (c) => { const v = c / 255; return v <= 0.03928 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4; };
const luminance = (c) => 0.2126 * channel(c.r) + 0.7152 * channel(c.g) + 0.0722 * channel(c.b);
/** The contrast of two colours as WCAG counts it, 1 to 21. */
const contrast = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

const REDS = [{ r: 255, g: 138, b: 128, a: 1 }, { r: 179, g: 38, b: 30, a: 1 }, { r: 255, g: 205, b: 200, a: 1 }, { r: 110, g: 14, b: 10, a: 1 }];

/** The menu's colours, corner and font under a control set, as CSS values; null to keep its own. */
export function menuThemeForSet(set) {
  const family = set?.families?.MenuBar?.component;
  if (!set || set.id === 'graphite' || !family) return null;
  const role = (name) => rgba(resolveToken(name, set));
  const panel = rgba(set.panel?.colour) ?? { r: 32, g: 32, b: 32, a: 1 };
  const field = role('control.field');
  if (!field) return null;
  // The ink that reads better on the field. A field of middling brightness (a glass set's violet)
  // reads well under neither, so the sheet is moved away from its ink until the text does: a menu
  // is for reading before it is for matching.
  const DARK = { r: 32, g: 32, b: 32, a: 1 }, LIGHT = { r: 242, g: 242, b: 242, a: 1 };
  let bg = over(field, { ...panel, a: 1 });
  const light = contrast(DARK, bg) >= contrast(LIGHT, bg);
  const text = light ? DARK : LIGHT;
  const away = light ? { r: 255, g: 255, b: 255, a: 1 } : { r: 0, g: 0, b: 0, a: 1 };
  for (let n = 0; n < 24 && contrast(text, bg) < 7; n += 1) bg = mix(bg, away, 0.1);
  const accent = role('accent');
  const radius = Number(family['Background.Corners.radius']);
  const font = String(family['MenuBar.fontFamily'] ?? '').trim().replace(/['"\;{}]/g, '');
  return {
    light,
    bg: hex(bg),
    text: hex(text),
    dim: hex(mix(text, bg, 0.36)),
    off: hex(mix(text, bg, 0.6)),
    border: hex(mix(bg, text, 0.28)),
    rule: hex(mix(bg, text, 0.16)),
    // The first red that reads on the sheet, so that a warning stays red: a light sheet needs a
    // darker one than a dark sheet does. Only where none reads is it the one that reads best.
    danger: hex(REDS.find((red) => contrast(red, bg) >= 4.5) ?? REDS.reduce((best, red) => (contrast(red, bg) > contrast(best, bg) ? red : best))),
    accent: accent ? hex({ ...accent, a: 1 }) : '',
    radius: Number.isFinite(radius) ? Math.min(12, Math.max(0, radius)) : 6,
    font,
  };
}
