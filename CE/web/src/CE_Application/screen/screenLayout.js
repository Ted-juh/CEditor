// A control page's screen layout: where its dials, bars, values and labels sit on the CTRL49's
// 480 x 272 screen. A page without one is drawn the standard way, eight knobs in two rows.
//
// A widget is the face of one hardware control of the page (encoder 3, fader 2): it shows whatever
// is assigned there, so assigning stays what it was and the layout only says where things are
// drawn. A label has no control; one with no text of its own shows the page's name.
//
//   layout  { version: 1, widgets: [ { kind, x, y, w, h, control?: { kind, index }, text? } ] }
//
// The bytes (mirrors CE/src/ControlSurface/Ctrl49ScreenLayout.h; test/ctrl49ScreenLayout.test.js
// pins both, and runs tools/ctrl49/Hostage_MultiKnob.lua on them):
//
//   set_labels, after its eight labels:   [76][1][count]  count x [kind][x/4][y/4][w/4][h/4][len][label]
//   set_values, after its eight texts:    [2][count]      count x [flags][position][len][text]
//
// What stays put travels with the labels, which are sent when they change; what moves travels
// with the values. Kinds are 1 dial, 2 bar, 3 value, 4 label. Flags: 1 the control turned last,
// 2 assigned, 4 assigned and unresolved.

const encoder = new TextEncoder();

export const SCREEN_WIDTH = 480;
export const SCREEN_HEIGHT = 272;
/** Positions and sizes are whole multiples of this, so each fits one byte. */
export const SCREEN_UNIT = 4;
export const MAX_WIDGETS = 24;
export const MAX_WIDGET_LABEL = 16;
export const MAX_WIDGET_TEXT = 12;
export const LAYOUT_MARK = 76;      // 'L', then the version
export const LAYOUT_VERSION = 1;
export const LAYOUT_VALUES_MARK = 2;
/** The most a set_labels payload may be with a layout in it: under the frame's 819 raw bytes. */
export const MAX_LABEL_PAYLOAD = 800;

export const WIDGET_KINDS = ['dial', 'bar', 'value', 'label'];
/** The least a widget can be: a dial's ring and its name; the others, enough to see. */
export const WIDGET_MINIMUM = { dial: [64, 80], bar: [8, 8], value: [24, 16], label: [8, 12] };
export const CONTROL_KINDS = ['encoder', 'fader', 'pad', 'button'];

const snap = (value) => Math.round((Number.isFinite(Number(value)) ? Number(value) : 0) / SCREEN_UNIT) * SCREEN_UNIT;
const clamp = (value, low, high) => Math.max(low, Math.min(high, value));

function sanitizeWidget(raw) {
  if (!raw || typeof raw !== 'object' || !WIDGET_KINDS.includes(raw.kind)) return null;
  const [minW, minH] = WIDGET_MINIMUM[raw.kind];
  const w = clamp(snap(raw.w), minW, SCREEN_WIDTH);
  const h = clamp(snap(raw.h), minH, SCREEN_HEIGHT);
  const widget = { kind: raw.kind, x: clamp(snap(raw.x), 0, SCREEN_WIDTH - w), y: clamp(snap(raw.y), 0, SCREEN_HEIGHT - h), w, h };
  const control = raw.control;
  if (raw.kind !== 'label' && control && CONTROL_KINDS.includes(control.kind) && Number.isInteger(control.index)
      && control.index >= 0 && control.index < 128)
    widget.control = { kind: control.kind, index: control.index };
  const text = typeof raw.text === 'string' ? raw.text.slice(0, MAX_WIDGET_LABEL) : '';
  if (text) widget.text = text;
  return widget;
}

/** The layout as the host keeps it: snapped to the grid, inside the screen, at most MAX_WIDGETS,
    each at least its kind's minimum. Null for anything that is not a layout, or has no widgets. */
export function sanitizeLayout(layout) {
  if (!layout || typeof layout !== 'object' || !Array.isArray(layout.widgets)) return null;
  const widgets = layout.widgets.map(sanitizeWidget).filter(Boolean).slice(0, MAX_WIDGETS);
  return widgets.length ? { version: LAYOUT_VERSION, widgets } : null;
}

/** The layer a control of this kind plays on the page: faders and pads have layers, and a
    widget shows the one in use. */
function activeLayer(page, kind, index) {
  if (kind === 'fader') return page?.faderLayers?.active ?? 0;
  if (kind === 'pad') return page?.padLayers?.find?.((row) => row.index === index)?.active ?? 0;
  return 0;
}

/** The page's slot behind a widget's control, or undefined. */
export function slotForControl(page, control) {
  if (!control) return undefined;
  const layer = activeLayer(page, control.kind, control.index);
  // A slot that names no control is from before slots could: an encoder, at its place among
  // them (surfaceControlSlot in the host store has the same rule).
  let legacyEncoders = 0;
  for (const slot of page?.slots ?? []) {
    const kind = slot?.kind ?? 'encoder';
    const index = Number.isInteger(slot?.index) && slot.index >= 0 ? slot.index : (kind === 'encoder' ? legacyEncoders++ : -1);
    if (kind === control.kind && index === control.index && (slot?.layer ?? 0) === layer) return slot;
  }
  return undefined;
}

/** A layout for what is assigned on a page: the title, a dial for every assigned encoder, an
    upright bar for every assigned fader, to the right. Null when nothing is assigned. */
export function layoutFromAssignments(page) {
  const assigned = (kind) => (page?.slots ?? [])
    .filter((slot) => slot.kind === kind && slot.assigned && Number.isInteger(slot.index)
      && (slot.layer ?? 0) === activeLayer(page, kind, slot.index))
    .sort((a, b) => a.index - b.index);
  const dials = assigned('encoder');
  // The master fader's index is 8; it reads best first, as it sits on the keyboard.
  const bars = assigned('fader').sort((a, b) => (a.index === 8 ? -1 : a.index) - (b.index === 8 ? -1 : b.index));
  if (!dials.length && !bars.length) return null;

  const widgets = [{ kind: 'label', x: 8, y: 4, w: 464, h: 20 }];
  const barWidth = bars.length > 4 ? 28 : 44;
  const barsLeft = SCREEN_WIDTH - 8 - bars.length * barWidth;
  const room = (bars.length ? barsLeft - 8 : SCREEN_WIDTH) - 8;
  const columns = clamp(Math.floor(room / 80), 1, 4);
  const rows = Math.ceil(dials.length / columns);
  const rowPitch = rows > 2 ? 80 : 116;     // three rows start under the title and end at 264
  const columnPitch = snap(room / columns);
  dials.slice(0, columns * 3).forEach((slot, i) => widgets.push({
    kind: 'dial', x: 8 + (i % columns) * columnPitch + snap((columnPitch - 80) / 2), y: (rows > 2 ? 24 : 32) + Math.floor(i / columns) * rowPitch,
    w: 80, h: 80, control: { kind: 'encoder', index: slot.index },
  }));
  bars.forEach((slot, i) => widgets.push({
    kind: 'bar', x: barsLeft + i * barWidth, y: 36, w: barWidth, h: 224, control: { kind: 'fader', index: slot.index },
  }));
  return sanitizeLayout({ widgets });
}

/** A control's name in the room its widget has: about six pixels a letter, sixteen at most. A
    name too long loses its leading words first ("ADSR attack" on a narrow bar is "attack": the
    group a parameter is in says least), and is then cut. */
export function fitWidgetLabel(name, width) {
  const room = clamp(Math.floor(width / 6), 1, MAX_WIDGET_LABEL);
  const words = String(name ?? '').trim().split(/\s+/).filter(Boolean);
  while (words.length > 1 && words.join(' ').length > room) words.shift();
  return words.join(' ').slice(0, room);
}

/** What each widget shows now: its place, and its control's label, position and text.
    `positionOf(slot)` gives a slot's 0..1 position (the preview's turned knobs override the
    state's); `activeEncoder` is the encoder turned last, 0-based. */
export function layoutViews(layout, page, { activeEncoder = -1, positionOf = (slot) => slot?.value ?? 0 } = {}) {
  return (sanitizeLayout(layout)?.widgets ?? []).map((widget) => {
    if (widget.kind === 'label')
      return { ...widget, label: widget.text || page?.name || '', flags: 0, position: 0, valueText: '' };
    const slot = slotForControl(page, widget.control);
    const assigned = slot?.assigned === true;
    const resolved = slot?.resolved !== false;
    const active = widget.control?.kind === 'encoder' && widget.control.index === activeEncoder;
    return {
      ...widget,
      label: widget.text || (assigned ? fitWidgetLabel(slot.displayName || slot.shortLabel || '', widget.w) : ''),
      flags: (active ? 1 : 0) | (assigned ? 2 : 0) | (assigned && !resolved ? 4 : 0),
      position: assigned ? clamp(Math.round(positionOf(slot) * 127), 0, 127) : 0,
      valueText: assigned ? (slot.valueText ?? '') : '',
    };
  });
}

function appendString(out, text, cap) {
  const bytes = encoder.encode(String(text ?? ''));
  const length = Math.min(cap, bytes.length);
  out.push(length);
  for (let i = 0; i < length; i++) out.push(bytes[i] < 0x80 ? bytes[i] : 0x3f);
}

const KIND_BYTE = { dial: 1, bar: 2, value: 3, label: 4 };

/** How many of the views a set_labels payload of this length has room for. */
export function layoutWidgetsThatFit(labelPayloadLength, views) {
  let length = labelPayloadLength + 3, count = 0;
  for (const view of views.slice(0, MAX_WIDGETS)) {
    const next = 6 + Math.min(MAX_WIDGET_LABEL, encoder.encode(String(view.label ?? '')).length);
    if (length + next > MAX_LABEL_PAYLOAD) break;
    length += next;
    count++;
  }
  return count;
}

/** appendLayoutLabels: the layout's fixed half, added to a set_labels payload in place. Returns
    how many widgets went in, which the values must then match. */
export function appendLayoutLabels(out, views) {
  const count = layoutWidgetsThatFit(out.length, views);
  out.push(LAYOUT_MARK, LAYOUT_VERSION, count);
  for (const view of views.slice(0, count)) {
    out.push(KIND_BYTE[view.kind], view.x / SCREEN_UNIT, view.y / SCREEN_UNIT, view.w / SCREEN_UNIT, view.h / SCREEN_UNIT);
    appendString(out, view.label, MAX_WIDGET_LABEL);
  }
  return count;
}

/** appendLayoutValues: the layout's moving half, added to a control page's set_values in place. */
export function appendLayoutValues(out, views, count = views.length) {
  const shown = views.slice(0, Math.min(count, MAX_WIDGETS));
  out.push(LAYOUT_VALUES_MARK, shown.length);
  for (const view of shown) {
    out.push(view.flags & 7, clamp(Math.trunc(view.position) || 0, 0, 127));
    appendString(out, view.valueText, MAX_WIDGET_TEXT);
  }
}
