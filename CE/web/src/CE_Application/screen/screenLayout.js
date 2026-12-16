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
// with the values. Kinds are 1 dial, 2 bar, 3 value, 4 label, 5 envelope, 6 pad, 7 meter,
// 8 divider. Flags: 1 the control turned last, 2 assigned, 4 assigned and unresolved.
//
// Three kinds are the face of something other than one control, and say so in a field of their
// own:
//
//   envelope  controls: [attack, decay, sustain, release], each { kind, index } or null. Its
//             text bytes are the four positions.
//   meter     source: { kind: 'master' } or { kind: 'part', index } (the rack's nth part). Its
//             position is the left level and its text's one byte the right.
//   divider   nothing: a line.
//
// A pad is the face of one control like a dial; its position is 127 while the pad is on.
//
// One kind never travels as itself. A page strip is the switches above the pads, S1-S8 (or a
// run of them: `first`, `count`), each drawn as a pad's tile with what a short press of it does:
// the name of the page it goes to, lit on that page. It is sent as that many pad tiles side by
// side across its box, so a page program that knows pads draws it, and each tile counts as a
// widget of its own against MAX_WIDGETS and the payload.

import commandDefinitions from '../../../../shared/performanceCommands.json' with { type: 'json' };

const encoder = new TextEncoder();
const COMMAND_TITLES = new Map(commandDefinitions.map((def) => [def.id, def.title]));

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

export const WIDGET_KINDS = ['dial', 'bar', 'value', 'label', 'envelope', 'pad', 'meter', 'divider', 'strip'];
/** The kinds that are the face of one control. */
export const CONTROL_WIDGETS = ['dial', 'bar', 'value', 'pad'];
export const ENVELOPE_STAGES = ['Attack', 'Decay', 'Sustain', 'Release'];
/** A meter's part is the rack's nth, and a rack is not longer than this. */
export const MAX_METER_PART = 64;
/** The least a widget can be: a dial's ring and its name; the others, enough to see. */
export const WIDGET_MINIMUM = { dial: [64, 80], bar: [8, 8], value: [24, 16], label: [8, 12],
                                envelope: [64, 40], pad: [24, 20], meter: [8, 8], divider: [4, 4], strip: [64, 20] };
export const CONTROL_KINDS = ['encoder', 'fader', 'pad', 'button', 'switch'];
/** The switches above the pads, numbered as the pads are. */
export const SWITCH_COUNT = 8;
/** The room between two tiles of a page strip. */
export const STRIP_GAP = 4;

const snap = (value) => Math.round((Number.isFinite(Number(value)) ? Number(value) : 0) / SCREEN_UNIT) * SCREEN_UNIT;
const clamp = (value, low, high) => Math.max(low, Math.min(high, value));

function sanitizeControl(control) {
  return control && CONTROL_KINDS.includes(control.kind) && Number.isInteger(control.index)
    && control.index >= 0 && control.index < 128 ? { kind: control.kind, index: control.index } : null;
}

function sanitizeWidget(raw) {
  if (!raw || typeof raw !== 'object' || !WIDGET_KINDS.includes(raw.kind)) return null;
  const [minW, minH] = WIDGET_MINIMUM[raw.kind];
  const w = clamp(snap(raw.w), minW, SCREEN_WIDTH);
  const h = clamp(snap(raw.h), minH, SCREEN_HEIGHT);
  const widget = { kind: raw.kind, x: clamp(snap(raw.x), 0, SCREEN_WIDTH - w), y: clamp(snap(raw.y), 0, SCREEN_HEIGHT - h), w, h };
  const control = sanitizeControl(raw.control);
  if (CONTROL_WIDGETS.includes(raw.kind) && control) widget.control = control;
  if (raw.kind === 'envelope') {
    const stages = Array.isArray(raw.controls) ? raw.controls : [];
    widget.controls = ENVELOPE_STAGES.map((_, i) => sanitizeControl(stages[i]));
  }
  if (raw.kind === 'strip') {
    const first = Number.isInteger(raw.first) ? clamp(raw.first, 1, SWITCH_COUNT) : 1;
    widget.first = first;
    widget.count = Number.isInteger(raw.count) ? clamp(raw.count, 1, SWITCH_COUNT - first + 1) : SWITCH_COUNT - first + 1;
  }
  if (raw.kind === 'meter') {
    const part = raw.source?.kind === 'part' && Number.isInteger(raw.source.index) && raw.source.index >= 0
      && raw.source.index < MAX_METER_PART;
    widget.source = part ? { kind: 'part', index: raw.source.index } : { kind: 'master' };
  }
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

/** What a meter calls the rack's nth part: what it plays, as the desk does. */
export function meterPartName(part, index) {
  if (!part) return '';
  return part.name || part.pluginName || part.panelProfileName || part.midiOutputName || `Part ${index + 1}`;
}

/** The tiles a page strip is drawn as: `count` boxes side by side across it, on the grid, the
    room left over shared out at both ends. Each is { x, y, w, h, index }, the switch's 1..8. */
export function stripTiles(widget) {
  const count = clamp(widget.count ?? SWITCH_COUNT, 1, SWITCH_COUNT);
  const w = Math.max(SCREEN_UNIT, Math.floor(((widget.w + STRIP_GAP) / count - STRIP_GAP) / SCREEN_UNIT) * SCREEN_UNIT);
  const offset = Math.floor((widget.w - (count * w + (count - 1) * STRIP_GAP)) / 2 / SCREEN_UNIT) * SCREEN_UNIT;
  return Array.from({ length: count }, (_, i) => ({
    x: widget.x + Math.max(0, offset) + i * (w + STRIP_GAP), y: widget.y, w, h: widget.h, index: (widget.first ?? 1) + i,
  }));
}

/** What a switch does on a short press, as its tile says it: { name, assigned, resolved, on }.
    The first step of its sequence names it: a page by the page's name (on while that page is
    the one showing), any other step by its title. A parameter on it is named and lit as a pad's.
    `pages` are the rack's, to name the page a switch goes to. */
export function switchFace(slot, page, pages = [], positionOf = (s) => s?.value ?? 0) {
  const steps = Array.isArray(slot?.commandSteps) ? slot.commandSteps : [];
  if (steps.length) {
    const first = steps[0] ?? {};
    if (first.action === 'page') {
      const target = pages.find((p) => p.pageId === first.target);
      return { name: target?.name || first.targetName || 'Page', assigned: true, resolved: !!target,
               on: !!target && target.pageId === page?.pageId };
    }
    return { name: COMMAND_TITLES.get(first.action) || 'Sequence', assigned: true, resolved: true, on: false };
  }
  if (slot?.assigned === true)
    return { name: slot.displayName || slot.shortLabel || '', assigned: true, resolved: slot.resolved !== false,
             on: slot.latched === true || positionOf(slot) >= 0.5 };
  return { name: '', assigned: false, resolved: true, on: false };
}

/** What each widget shows now: its place, and its control's label, position and text.
    `positionOf(slot)` gives a slot's 0..1 position (the preview's turned knobs override the
    state's); `activeEncoder` is the encoder turned last, 0-based. A page strip is one view a
    tile. */
export function layoutViews(layout, page, { activeEncoder = -1, positionOf = (slot) => slot?.value ?? 0,
                                            levelOf = () => [0, 0], parts = [], pages = [] } = {}) {
  const position = (slot) => clamp(Math.round(positionOf(slot) * 127), 0, 127);
  const tileOf = (box, face, text = '') => ({ kind: 'pad', x: box.x, y: box.y, w: box.w, h: box.h,
    label: text || fitWidgetLabel(face.name, box.w),
    flags: (face.assigned ? 2 : 0) | (face.assigned && !face.resolved ? 4 : 0),
    position: face.on ? 127 : 0, valueText: '' });
  return (sanitizeLayout(layout)?.widgets ?? []).flatMap((widget) => {
    if (widget.kind === 'strip')
      return stripTiles(widget).map((tile) =>
        tileOf(tile, switchFace(slotForControl(page, { kind: 'switch', index: tile.index }), page, pages, positionOf)));
    if (widget.kind === 'pad' && widget.control?.kind === 'switch')
      return [tileOf(widget, switchFace(slotForControl(page, widget.control), page, pages, positionOf), widget.text)];
    const still = { ...widget, label: widget.text ?? '', flags: 0, position: 0, valueText: '' };
    if (widget.kind === 'label') return { ...still, label: widget.text || page?.name || '' };
    if (widget.kind === 'divider') return { ...still, label: '' };
    if (widget.kind === 'envelope') {
      // Its four stages, each the slot behind its control: drawn once any of them is assigned.
      const slots = widget.controls.map((control) => slotForControl(page, control));
      const assigned = slots.filter((slot) => slot?.assigned === true);
      return { ...still,
        flags: (assigned.length ? 2 : 0) | (assigned.some((slot) => slot.resolved === false) ? 4 : 0),
        valueText: String.fromCharCode(...slots.map((slot) => (slot?.assigned ? position(slot) : 0))) };
    }
    if (widget.kind === 'meter') {
      const part = widget.source.kind === 'part' ? parts[widget.source.index] : null;
      const there = widget.source.kind === 'master' || !!part;
      const [left, right] = there ? levelOf(widget.source, part) : [0, 0];
      return { ...still,
        label: widget.text || fitWidgetLabel(widget.source.kind === 'master' ? 'Master' : meterPartName(part, widget.source.index), Math.max(widget.w, 36)),
        flags: there ? 2 : 0, position: clamp(Math.round(left), 0, 127),
        valueText: String.fromCharCode(clamp(Math.round(right), 0, 127)) };
    }
    const slot = slotForControl(page, widget.control);
    const assigned = slot?.assigned === true;
    const resolved = slot?.resolved !== false;
    const active = widget.control?.kind === 'encoder' && widget.control.index === activeEncoder;
    // A pad is on while it is latched, or held.
    const at = !assigned ? 0 : widget.kind === 'pad' ? (slot.latched === true || positionOf(slot) >= 0.5 ? 127 : 0) : position(slot);
    return {
      ...still,
      label: widget.text || (assigned ? fitWidgetLabel(slot.displayName || slot.shortLabel || '', widget.w) : ''),
      flags: (active ? 1 : 0) | (assigned ? 2 : 0) | (assigned && !resolved ? 4 : 0),
      position: at,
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

const KIND_BYTE = { dial: 1, bar: 2, value: 3, label: 4, envelope: 5, pad: 6, meter: 7, divider: 8 };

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

// --- editing a layout (the Controller's Screen tab) ----------------------------------------
//
// Everything here takes a layout and returns a new one, sanitized: the editor draws what these
// return and sends it to the host when the pointer lets go.

/** How big a new widget of each kind is. */
export const WIDGET_DEFAULT_SIZE = { dial: [80, 80], bar: [44, 160], value: [96, 48], label: [160, 20],
                                     envelope: [176, 96], pad: [56, 40], meter: [36, 120], divider: [160, 4],
                                     strip: [464, 40] };
/** How near an edge or a centre has to be to another widget's before it snaps to it. */
export const GUIDE_REACH = 6;

const widgetsOf = (layout) => sanitizeLayout(layout)?.widgets ?? [];
const overlaps = (a, b) => a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;

/** The first control no widget shows yet, of the kinds a widget of this kind is usually the
    face of (a bar a fader, a dial or a value an encoder), else of any kind. `controls` is what
    the keyboard has: [{ kind, index }]. Undefined when every control is on the screen. */
export function nextFreeControl(layout, controls, widgetKind) {
  return freeControls(layout, controls, widgetKind)[0];
}

/** Every control no widget shows yet, the kinds a widget of this kind is usually the face of
    first: a bar a fader, a pad a pad, a dial or a value an encoder. */
function freeControls(layout, controls, widgetKind) {
  const shown = new Set(widgetsOf(layout).flatMap((w) => [w.control, ...(w.controls ?? [])])
    .filter(Boolean).map((c) => `${c.kind}/${c.index}`));
  const free = (controls ?? []).filter((c) => CONTROL_KINDS.includes(c.kind) && c.index >= 0 && !shown.has(`${c.kind}/${c.index}`));
  const preferred = widgetKind === 'pad' ? ['pad', 'button', 'switch'] : widgetKind === 'bar' || widgetKind === 'envelope' ? ['fader', 'encoder'] : ['encoder', 'fader'];
  // In the order given: the caller puts first what it would rather fill (the editor, a control
  // nothing is assigned to, so a dial made for a dropped parameter does not take one that has a
  // parameter already). The master fader's index is 8 and it comes after the eight.
  const of = (kind) => free.filter((c) => c.kind === kind).sort((a, b) => (a.index >= 8) - (b.index >= 8));
  const rest = free.filter((c) => !preferred.includes(c.kind));
  return [...preferred.flatMap(of), ...(widgetKind === 'pad' ? [] : rest)].map((c) => ({ kind: c.kind, index: c.index }));
}

// An envelope's stages by name: the word, or its usual short form standing alone ("Amp Env Atk").
const STAGE_WORDS = [/attack|\b(atk|att)\b/i, /decay|\b(dec|dcy)\b/i, /sustain|\b(sus|sust)\b/i, /release|\b(rel|rls)\b/i];

/** The controls an envelope's four stages go on, by what is assigned to them: a fader named
    attack, decay, sustain or release (or its short form) before an encoder, and from one
    envelope when a page has several ("Amp attack" with "Amp decay", not "Filter decay"), the one
    no other envelope shows yet first (a bar on one of its faders does not count). A stage nothing is named for is left empty rather than given a
    control that is something else. Null when no fader or encoder is named for any stage.
    `nameOf(control)` is the name of what is assigned to a control, '' for nothing. */
export function envelopeControlsByName(layout, controls, nameOf) {
  if (typeof nameOf !== 'function') return null;
  const shown = new Set(widgetsOf(layout).filter((w) => w.kind === 'envelope').flatMap((w) => w.controls ?? [])
    .filter(Boolean).map((c) => `${c.kind}/${c.index}`));
  for (const kind of ['fader', 'encoder']) {
    const named = (controls ?? []).filter((c) => c.kind === kind && c.index >= 0 && c.index < 8)
      .map((c) => ({ control: { kind: c.kind, index: c.index }, name: String(nameOf(c) ?? '') }))
      .filter((c) => c.name.trim());
    // Each candidate's stage, and what is left of its name without the stage word: its envelope.
    const matches = named.flatMap((c) => STAGE_WORDS.map((word, stage) => (word.test(c.name)
      ? { ...c, stage, envelope: c.name.replace(word, ' ').replace(/[\s_\-/:.]+/g, ' ').trim().toLowerCase(),
          free: !shown.has(`${c.control.kind}/${c.control.index}`) } : null)).filter(Boolean));
    if (!matches.length) continue;
    // The envelope with the most stages named, then the one most of whose stages are free.
    const envelopes = [...new Set(matches.map((m) => m.envelope))].map((envelope) => {
      const mine = matches.filter((m) => m.envelope === envelope);
      return { envelope, stages: new Set(mine.map((m) => m.stage)).size, free: mine.filter((m) => m.free).length,
               first: Math.min(...mine.map((m) => m.control.index)) };
    }).sort((a, b) => b.stages - a.stages || b.free - a.free || a.first - b.first);
    const chosen = envelopes[0].envelope;
    const used = new Set();
    return [0, 1, 2, 3].map((stage) => {
      const pick = matches.filter((m) => m.stage === stage && !used.has(`${m.control.index}`))
        .sort((a, b) => (b.envelope === chosen) - (a.envelope === chosen) || b.free - a.free || a.control.index - b.control.index)[0];
      if (!pick) return null;
      used.add(`${pick.control.index}`);
      return pick.control;
    });
  }
  return null;
}

/** Where a new widget of this size goes when nobody said: the first place, reading across and
    then down from under the title, where it covers nothing. With no room, the top left. */
export function freePlace(layout, w, h) {
  const widgets = widgetsOf(layout);
  for (let y = 28; y + h <= SCREEN_HEIGHT; y += 8)
    for (let x = 8; x + w <= SCREEN_WIDTH - 4; x += 8)
      if (!widgets.some((other) => overlaps({ x, y, w, h }, other))) return { x, y };
  return null;
}

/** The layout with a widget added, and its place in the list: `at` is its centre when it was
    dropped somewhere, and it takes `control` or the next free one. Null when the page is full.
    Not dropped, it goes where nothing else is, at its usual size or else its smallest (a page
    strip across the foot first); `{ noRoom: true }` when there is no such place, rather than
    on top of something. */
export function addWidget(layout, kind, { at, control, controls, text, nameOf } = {}) {
  const widgets = widgetsOf(layout);
  if (!WIDGET_KINDS.includes(kind) || widgets.length >= MAX_WIDGETS) return null;
  let [w, h] = WIDGET_DEFAULT_SIZE[kind];
  let place = null;
  if (at) place = { x: at.x - w / 2, y: at.y - h / 2 };
  else {
    const foot = { x: 8, y: SCREEN_HEIGHT - 8 - h };
    const free = (box) => !widgets.some((other) => overlaps({ ...box, w, h }, other));
    place = kind === 'strip' && free(foot) ? foot : freePlace(layout, w, h);
    if (!place) {
      // Its smallest, where its usual size does not fit; a strip still as wide as the screen.
      [w, h] = kind === 'strip' ? [w, WIDGET_MINIMUM.strip[1]] : WIDGET_MINIMUM[kind];
      const lowFoot = { x: 8, y: SCREEN_HEIGHT - 8 - h };
      place = kind === 'strip' && free(lowFoot) ? lowFoot : freePlace(layout, w, h);
    }
    if (!place) return { noRoom: true };
  }
  const widget = { kind, ...place, w, h };
  if (CONTROL_WIDGETS.includes(kind)) widget.control = control ?? nextFreeControl(layout, controls, kind);
  if (kind === 'envelope') {
    // The controls named for its stages; else four of a kind in a row: faders where four are
    // free, else encoders, else none yet.
    const free = freeControls(layout, controls, kind);
    const four = ['fader', 'encoder'].map((k) => free.filter((c) => c.kind === k && c.index < 8)).find((list) => list.length >= 4);
    widget.controls = envelopeControlsByName(layout, controls, nameOf) ?? (four ? four.slice(0, 4) : [null, null, null, null]);
  }
  if (kind === 'meter') widget.source = { kind: 'master' };
  if (kind === 'strip') {
    // Across the foot of the screen unless it was dropped somewhere: where the switches are
    // read from, under everything else.
    Object.assign(widget, { first: 1, count: SWITCH_COUNT });
  }
  if (text) widget.text = text;
  const next = sanitizeLayout({ widgets: [...widgets, widget] });
  return { layout: next, index: next.widgets.length - 1 };
}

export function removeWidget(layout, index) {
  return sanitizeLayout({ widgets: widgetsOf(layout).filter((_, i) => i !== index) });
}

/** One widget changed: its kind (the size grows to the new kind's minimum), its control or its
    text. */
export function changeWidget(layout, index, fields) {
  return sanitizeLayout({ widgets: widgetsOf(layout).map((widget, i) => {
    if (i !== index) return widget;
    const next = { ...widget, ...fields };
    if (fields.text === '') delete next.text;
    return next;
  }) });
}

/** Lines the moving edges may snap to: every other widget's edges and centres, and the screen's
    middle. Returns the nearest within reach for each of `candidates` (positions of the moving
    rectangle's own edges and centre), as { shift, at } or null. */
function nearestGuide(candidates, lines) {
  let best = null;
  for (const from of candidates)
    for (const at of lines) {
      const shift = at - from;
      if (Math.abs(shift) <= GUIDE_REACH && (!best || Math.abs(shift) < Math.abs(best.shift))) best = { shift, at };
    }
  return best;
}

function guideLines(widgets, skip) {
  const xs = [SCREEN_WIDTH / 2], ys = [SCREEN_HEIGHT / 2];
  widgets.forEach((other, i) => {
    if (i === skip) return;
    xs.push(other.x, other.x + other.w / 2, other.x + other.w);
    ys.push(other.y, other.y + other.h / 2, other.y + other.h);
  });
  return { xs, ys };
}

/** A widget moved so its top left is at (x, y): on the grid, inside the screen, and pulled onto
    another widget's edge or centre when it comes within reach. `guides` are the lines it took,
    [{ axis: 'x' | 'y', at }], for the editor to draw. `free` (Alt held) skips the pull. */
export function moveWidget(layout, index, x, y, { free = false } = {}) {
  const widgets = widgetsOf(layout);
  const widget = widgets[index];
  if (!widget) return { layout: sanitizeLayout(layout), guides: [] };
  const guides = [];
  if (!free) {
    const { xs, ys } = guideLines(widgets, index);
    const gx = nearestGuide([x, x + widget.w / 2, x + widget.w], xs);
    const gy = nearestGuide([y, y + widget.h / 2, y + widget.h], ys);
    // Only a line on the grid: a centre between grid lines would be rounded away again.
    if (gx && (x + gx.shift) % SCREEN_UNIT === 0) { x += gx.shift; guides.push({ axis: 'x', at: gx.at }); }
    if (gy && (y + gy.shift) % SCREEN_UNIT === 0) { y += gy.shift; guides.push({ axis: 'y', at: gy.at }); }
  }
  const next = sanitizeLayout({ widgets: widgets.map((w, i) => (i === index ? { ...w, x, y } : w)) });
  return { layout: next, guides };
}

/** A widget resized by one of its corners or sides (`handle`: some of n, s, e, w, as 'se' or
    'n'), that side now at the given screen point. The opposite side stays where it is, and the
    widget is never smaller than its kind can be drawn. */
export function resizeWidget(layout, index, handle, x, y, { free = false } = {}) {
  const widgets = widgetsOf(layout);
  const widget = widgets[index];
  if (!widget) return { layout: sanitizeLayout(layout), guides: [] };
  const [minW, minH] = WIDGET_MINIMUM[widget.kind];
  const guides = [];
  if (!free) {
    const { xs, ys } = guideLines(widgets, index);
    const gx = /[ew]/.test(handle) ? nearestGuide([x], xs) : null;
    const gy = /[ns]/.test(handle) ? nearestGuide([y], ys) : null;
    if (gx && gx.at % SCREEN_UNIT === 0) { x = gx.at; guides.push({ axis: 'x', at: gx.at }); }
    if (gy && gy.at % SCREEN_UNIT === 0) { y = gy.at; guides.push({ axis: 'y', at: gy.at }); }
  }
  let left = widget.x, top = widget.y, right = widget.x + widget.w, bottom = widget.y + widget.h;
  if (handle.includes('e')) right = clamp(snap(x), left + minW, SCREEN_WIDTH);
  if (handle.includes('w')) left = clamp(snap(x), 0, right - minW);
  if (handle.includes('s')) bottom = clamp(snap(y), top + minH, SCREEN_HEIGHT);
  if (handle.includes('n')) top = clamp(snap(y), 0, bottom - minH);
  const next = sanitizeLayout({ widgets: widgets.map((w, i) => (i === index ? { ...w, x: left, y: top, w: right - left, h: bottom - top } : w)) });
  return { layout: next, guides };
}

/** The widget under a screen point, the last drawn first; -1 for none. */
export function widgetAt(layout, x, y) {
  const widgets = widgetsOf(layout);
  for (let i = widgets.length - 1; i >= 0; i--) {
    const w = widgets[i];
    if (x >= w.x && x < w.x + w.w && y >= w.y && y < w.y + w.h) return i;
  }
  return -1;
}

const TITLE = { kind: 'label', x: 8, y: 4, w: 464, h: 20 };
const encoderDial = (index, x, y) => ({ kind: 'dial', x, y, w: 80, h: 80, control: { kind: 'encoder', index } });

/** What is assigned to a control on a page, by name; '' for nothing. */
function assignedName(page, control) {
  const slot = slotForControl(page, control);
  return slot?.assigned ? slot.displayName || slot.shortLabel || '' : '';
}

/** Starting points: a whole layout to begin from, whatever is assigned. Each `make(page)` gives
    a layout, or null when it has nothing to show ("What is assigned" on an empty page). */
export const LAYOUT_TEMPLATES = [
  { id: 'assigned', name: 'What is assigned', hint: 'A dial for each encoder in use, a bar for each fader in use',
    make: (page) => layoutFromAssignments(page) },
  { id: 'eight', name: 'Eight dials', hint: 'The eight encoders, in two rows',
    make: () => sanitizeLayout({ widgets: [TITLE,
      ...Array.from({ length: 8 }, (_, i) => encoderDial(i, 28 + (i % 4) * 116, 36 + Math.floor(i / 4) * 116))] }) },
  { id: 'four-and-bars', name: 'Four dials, four bars', hint: 'Encoders 1 to 4, and faders 1 to 4 upright beside them',
    make: () => sanitizeLayout({ widgets: [TITLE,
      ...Array.from({ length: 4 }, (_, i) => encoderDial(i, 28 + (i % 2) * 116, 36 + Math.floor(i / 2) * 116)),
      ...Array.from({ length: 4 }, (_, i) => ({ kind: 'bar', x: 288 + i * 46, y: 36, w: 44, h: 224, control: { kind: 'fader', index: i } }))] }) },
  { id: 'four-and-envelope', name: 'Four dials, an envelope',
    hint: 'Encoders 1 to 4, and as one envelope the faders named attack, decay, sustain and release (faders 1 to 4 when none is)',
    make: (page) => sanitizeLayout({ widgets: [TITLE,
      ...Array.from({ length: 4 }, (_, i) => encoderDial(i, 28 + (i % 2) * 116, 36 + Math.floor(i / 2) * 116)),
      { kind: 'envelope', x: 268, y: 36, w: 204, h: 196, text: 'Envelope',
        controls: envelopeControlsByName(null, Array.from({ length: 8 }, (_, index) => ({ kind: 'fader', index })),
          (c) => assignedName(page, c))
          ?? Array.from({ length: 4 }, (_, index) => ({ kind: 'fader', index })) }] }) },
  { id: 'big-value', name: 'One big value', hint: 'Encoder 1 as a large number, encoders 2 to 5 as dials under it',
    make: () => sanitizeLayout({ widgets: [TITLE,
      { kind: 'value', x: 8, y: 36, w: 464, h: 96, control: { kind: 'encoder', index: 0 } },
      ...Array.from({ length: 4 }, (_, i) => encoderDial(i + 1, 28 + i * 116, 160))] }) },
  { id: 'four-and-strip', name: 'Four dials, a page strip', hint: 'Encoders 1 to 4, and the switches S1 to S8 along the foot, each with the page it goes to',
    make: () => sanitizeLayout({ widgets: [TITLE,
      ...Array.from({ length: 4 }, (_, i) => encoderDial(i, 28 + i * 116, 48)),
      { kind: 'strip', x: 8, y: 216, w: 464, h: 48, first: 1, count: SWITCH_COUNT }] }) },
  { id: 'title', name: 'Only the title', hint: 'An empty screen to fill by hand',
    make: () => sanitizeLayout({ widgets: [TITLE] }) },
];
