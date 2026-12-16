// A control page's screen layout (src/CE_Application/screen/screenLayout.js): the model the host
// keeps, the bytes it becomes, and what the keyboard's page (tools/ctrl49/Hostage_MultiKnob.lua)
// draws from them, run in Lua against a recording stand-in for the firmware. The C++ builds the
// same bytes (CE/src/ControlSurface/Ctrl49ScreenLayout.h); CE/tests/Ctrl49RackDisplayTests.cpp
// pins the same vector as "the bytes" below.
import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import { rackLabelPayload, rackStatePayload } from '../src/CE_Application/screen/ctrl49Payloads.js';
import {
  sanitizeLayout, layoutFromAssignments, layoutViews, appendLayoutLabels, appendLayoutValues,
  slotForControl, MAX_WIDGETS, MAX_LABEL_PAYLOAD,
} from '../src/CE_Application/screen/screenLayout.js';
import { mockSurfaceScreen } from '../src/CE_Application/stores/instrumentHost.js';

const source = fs.readFileSync(new URL('../../../tools/ctrl49/Hostage_MultiKnob.lua', import.meta.url), 'utf8');
const KNOBS = 0x0201, FRAME = 64;

async function page() {
  const { LuaFactory } = await import('wasmoon');
  const lua = await new LuaFactory().createEngine();
  let calls = [], dirty = 0, next = 1;
  const texts = new Map();
  lua.global.set('draw_rect', (x, y, w, h, c) => { calls.push({ kind: 'rect', x, y, w, h, c: c >>> 0 }); });
  lua.global.set('draw_image', (t, id, x, y, sx, sy, sw, sh, c) => { calls.push({ kind: 'image', id, x, y, sx, sy, sw, sh, c: c >>> 0 }); });
  lua.global.set('decode_image', () => {});
  lua.global.set('text_data', {
    new: () => { const h = next++; texts.set(h, {}); return h; },
    set: (h, p) => { Object.assign(texts.get(h), p); },
  });
  lua.global.set('draw_text', (h, x, y, w, hh) => { calls.push({ kind: 'text', text: String(texts.get(h).text), size: texts.get(h).font_size, x, y, w, h: hh }); });
  lua.global.set('set_hook_enabled', () => {});
  lua.global.set('lua_widget_make_dirty', () => { dirty++; });
  await lua.doString(source);
  await lua.doString(`
    function get_byte(a, i) local b = string.byte(a, i + 1); if b == nil then return 0 else return b end end
    function __invoke(name, t) local s = ""; for i = 1, #t do s = s .. string.char(t[i]) end; _G[name](s) end`);
  const invoke = lua.global.get('__invoke');
  invoke('init', []);
  invoke('set_mode', [1]);
  return {
    call: (name, bytes) => invoke(name, bytes),
    draw() { calls = []; invoke('draw', []); return calls; },
    asked: () => dirty,
    close: () => lua.global.close(),
  };
}
const said = (calls) => calls.filter((c) => c.kind === 'text').map((c) => c.text);
const ORANGE = 0xFFFF9408, ROW = 0xFF161B24;

const slot = (kind, index, label, value, valueText = '', extra = {}) =>
  ({ slotId: `${kind}${index}`, kind, index, layer: 0, assigned: true, resolved: true, shortLabel: label, displayName: label, value, valueText, ...extra });
const PAGE = {
  pageId: 'p1', name: 'AMYboard',
  slots: [slot('encoder', 0, 'VCF freq', 0.5, '2.4 kHz'), slot('encoder', 1, 'VCF reso', 0.25),
          { slotId: 'e2', kind: 'encoder', index: 2, layer: 0, assigned: false },
          slot('fader', 0, 'attack', 1, '', {}), slot('fader', 1, 'decay', 0, '', { resolved: false })],
};
const LAYOUT = { version: 1, widgets: [
  { kind: 'label', x: 8, y: 4, w: 464, h: 20 },
  { kind: 'dial', x: 16, y: 40, w: 80, h: 80, control: { kind: 'encoder', index: 0 } },
  { kind: 'dial', x: 104, y: 40, w: 80, h: 80, control: { kind: 'encoder', index: 2 } },
  { kind: 'bar', x: 400, y: 40, w: 28, h: 120, control: { kind: 'fader', index: 0 } },
  { kind: 'bar', x: 16, y: 144, w: 200, h: 28, control: { kind: 'fader', index: 1 } },
  { kind: 'value', x: 300, y: 180, w: 96, h: 60, control: { kind: 'encoder', index: 1 } },
  { kind: 'label', x: 16, y: 252, w: 120, h: 12, text: 'FILTER' },
] };

function payloads(layout, pageState, activeEncoder = 0) {
  const slots = pageState.slots.filter((s) => s.kind === 'encoder').map((s) => ({ label: s.shortLabel, position: Math.round((s.value ?? 0) * 127), assigned: s.assigned, resolved: s.resolved, valueText: s.valueText }));
  const labels = rackLabelPayload(pageState.name, slots);
  const values = rackStatePayload(activeEncoder, slots, { number: 1, count: 1 });
  const views = layoutViews(layout, pageState, { activeEncoder });
  appendLayoutValues(values, views, appendLayoutLabels(labels, views));
  return { labels, values, views };
}

test('a layout is kept on the grid, inside the screen, and no smaller than its kind can be drawn', () => {
  const kept = sanitizeLayout({ widgets: [
    { kind: 'dial', x: 13, y: 261, w: 10, h: 10, control: { kind: 'encoder', index: 3 } },
    { kind: 'bar', x: 470, y: -9, w: 30, h: 500, control: { kind: 'wheel', index: 0 } },
    { kind: 'label', x: 0, y: 0, w: 100, h: 14, text: 'x'.repeat(40), control: { kind: 'encoder', index: 0 } },
    { kind: 'sprite', x: 0, y: 0, w: 10, h: 10 }, null,
  ] });
  assert.deepEqual(kept.widgets[0], { kind: 'dial', x: 12, y: 192, w: 64, h: 80, control: { kind: 'encoder', index: 3 } });
  assert.deepEqual(kept.widgets[1], { kind: 'bar', x: 448, y: 0, w: 32, h: 272 }, 'a control it does not know is dropped');
  assert.deepEqual(kept.widgets[2], { kind: 'label', x: 0, y: 0, w: 100, h: 16, text: 'x'.repeat(16) }, 'a label has no control');
  assert.equal(kept.widgets.length, 3);
  assert.equal(sanitizeLayout({ widgets: [] }), null, 'no widgets is no layout');
  assert.equal(sanitizeLayout('layout'), null);
  assert.equal(sanitizeLayout({ widgets: Array.from({ length: 40 }, () => ({ kind: 'label', x: 0, y: 0, w: 40, h: 12 })) }).widgets.length, MAX_WIDGETS);
});

test('a widget shows the control it names: its label, position, text and state', () => {
  const views = layoutViews(LAYOUT, PAGE, { activeEncoder: 0 });
  assert.equal(views[0].label, 'AMYboard', 'a label with no text is the page\'s name');
  assert.deepEqual([views[1].label, views[1].position, views[1].valueText, views[1].flags], ['VCF freq', 64, '2.4 kHz', 3]);
  assert.equal(views[2].flags, 0, 'nothing assigned');
  assert.deepEqual([views[3].label, views[3].position, views[3].flags], ['atta', 127, 2]);
  assert.equal(views[4].flags, 6, 'assigned and unresolved');
  assert.equal(views[6].label, 'FILTER');
  assert.equal(slotForControl({ slots: [{ slotId: 's1' }, { slotId: 's2' }] }, { kind: 'encoder', index: 1 }).slotId, 's2',
    'a slot from before slots named their control is an encoder, in order');
  const layered = { ...PAGE, faderLayers: { count: 2, active: 1 }, slots: [...PAGE.slots, slot('fader', 0, 'B', 0.5, '', { layer: 1 })] };
  assert.equal(layoutViews(LAYOUT, layered)[3].label, 'B', 'a fader shows the layer its bank is on');
});

test('the bytes: what stays put after the labels, what moves after the values', () => {
  const { labels, values } = payloads({ widgets: [LAYOUT.widgets[1], LAYOUT.widgets[6]] }, PAGE);
  const plainLabels = rackLabelPayload(PAGE.name, PAGE.slots.filter((s) => s.kind === 'encoder').map((s) => ({ label: s.shortLabel, assigned: s.assigned, resolved: s.resolved })));
  assert.deepEqual(labels.slice(plainLabels.length), [
    76, 1, 2,
    1, 4, 10, 20, 20, 8, ...Buffer.from('VCF freq'),
    4, 4, 63, 30, 3, 6, ...Buffer.from('FILTER'),
  ]);
  const plainValues = rackStatePayload(0, [{ position: 64, assigned: true, valueText: '2.4 kHz' }, { position: 32, assigned: true }], { number: 1, count: 1 });
  assert.deepEqual(values.slice(plainValues.length), [2, 2, 3, 64, 7, ...Buffer.from('2.4 kHz'), 0, 0, 0]);
});

test('a layout too long for one frame sends the widgets that fit, and as many values', () => {
  const many = { widgets: Array.from({ length: MAX_WIDGETS }, (_, i) => ({ kind: 'label', x: 0, y: 0, w: 200, h: 12, text: `LABEL NUMBER ${i}xxxx` })) };
  const long = { ...PAGE, name: 'N'.repeat(90), slots: Array.from({ length: 8 }, (_, i) => slot('encoder', i, 'L'.repeat(60), 0)) };
  const { labels, values } = payloads(many, long);
  assert.ok(labels.length <= MAX_LABEL_PAYLOAD, `${labels.length} bytes`);
  const encoders = long.slots.map((s) => ({ label: s.shortLabel, position: 0, assigned: true, resolved: true, valueText: '' }));
  const count = labels[rackLabelPayload(long.name, encoders).length + 2];
  assert.ok(count > 0 && count < MAX_WIDGETS, `${count} widgets fit`);
  const before = rackStatePayload(0, encoders, { number: 1, count: 1 }).length;
  assert.deepEqual(values.slice(before, before + 2), [2, count], 'the values carry as many');
  assert.equal(values.length, before + 2 + count * 3);
});

test('the keyboard draws each widget where the layout put it', async () => {
  const p = await page();
  const { labels, values } = payloads(LAYOUT, PAGE);
  p.call('set_labels', labels);
  p.call('set_values', values);
  const calls = p.draw();
  const texts = calls.filter((c) => c.kind === 'text');
  const at = (text) => texts.find((c) => c.text === text);

  assert.deepEqual([at('AMYboard').x, at('AMYboard').y, at('AMYboard').size], [8, 4, 17], 'the title, in the heading size');
  assert.deepEqual([at('FILTER').x, at('FILTER').y, at('FILTER').size], [16, 252, 11]);

  const rings = calls.filter((c) => c.kind === 'image' && c.id === KNOBS);
  assert.deepEqual(rings.map((c) => [c.x, c.y, c.sy / FRAME]), [[24, 40, 64], [112, 40, 0]], 'a ring in the middle of its box, at its value; an empty one at none');
  assert.equal(rings[0].c, ORANGE, 'the knob turned last is lit');
  assert.ok(at('2.4 kHz') && at('VCF freq').y === 106, 'the value in the ring, the name under it');

  const upright = calls.filter((c) => c.kind === 'rect' && c.x === 406);
  assert.deepEqual(upright.map((c) => [c.y, c.w, c.h, c.c]), [[40, 16, 90, ROW], [40, 16, 90, ORANGE]], 'a full upright bar: its track, then its fill');
  assert.ok(at('atta').y === 145 && at('127'), 'its position when the plug-in gives no text, and its name');

  const flat = calls.filter((c) => c.kind === 'rect' && c.x === 16 && c.y === 158);
  assert.deepEqual(flat.map((c) => [c.w, c.h]), [[200, 14]], 'a flat bar at nothing: only its track');
  assert.ok(calls.some((c) => c.kind === 'image' && c.x === 203 && c.y === 144), 'an unresolved control is marked');

  assert.deepEqual([at('32').size, at('32').y, at('VCF reso').y], [40, 180, 224], 'a value as large as its box allows, its name under it');
  assert.ok(!said(calls).some((t) => t.startsWith('PAGE ')), 'the standard page is not drawn under it');
  assert.equal(p.asked(), 0, 'drawing never asks the keyboard to redraw');
  p.close();
});

test('values move without the layout being sent again, and another page ends it', async () => {
  const p = await page();
  const first = payloads(LAYOUT, PAGE);
  p.call('set_labels', first.labels);
  p.call('set_values', first.values);
  const turned = { ...PAGE, slots: PAGE.slots.map((s) => s.slotId === 'encoder0' ? { ...s, value: 1, valueText: '8 kHz' } : s) };
  p.call('set_values', payloads(LAYOUT, turned).values);
  assert.ok(said(p.draw()).includes('8 kHz'));

  const plain = PAGE.slots.filter((s) => s.kind === 'encoder').map((s) => ({ label: s.shortLabel, position: 0, assigned: s.assigned, resolved: s.resolved }));
  p.call('set_labels', rackLabelPayload('Other', plain));
  p.call('set_values', rackStatePayload(0, plain, { number: 2, count: 2 }));
  const texts = said(p.draw());
  assert.ok(texts.includes('PAGE 2 / 2') && !texts.includes('FILTER'), 'a page with no layout is the standard page');
  p.call('set_values', first.values);
  assert.ok(said(p.draw()).includes('PAGE 1 / 1'), 'values alone do not bring a layout back');
  p.close();
});

test('laying out what is assigned: a dial an encoder, an upright bar a fader, the title', () => {
  const made = layoutFromAssignments(PAGE);
  assert.deepEqual(made.widgets.map((w) => [w.kind, w.control?.kind, w.control?.index]),
    [['label', undefined, undefined], ['dial', 'encoder', 0], ['dial', 'encoder', 1], ['bar', 'fader', 0], ['bar', 'fader', 1]]);
  for (const a of made.widgets) for (const b of made.widgets)
    if (a !== b) assert.ok(a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y, 'nothing overlaps');
  assert.deepEqual(made, sanitizeLayout(made), 'it is already what the host keeps');
  const full = { name: 'Full', slots: [...Array.from({ length: 8 }, (_, i) => slot('encoder', i, `E${i}`, 0)),
                                        ...Array.from({ length: 9 }, (_, i) => slot('fader', i, `F${i}`, 0))] };
  const all = layoutFromAssignments(full);
  for (const a of all.widgets) for (const b of all.widgets)
    if (a !== b) assert.ok(a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y, `${JSON.stringify(a)} ${JSON.stringify(b)}`);
  assert.equal(all.widgets.filter((w) => w.kind === 'bar')[0].control.index, 8, 'the master fader first');
  assert.equal(layoutFromAssignments({ name: 'Empty', slots: [{ slotId: 's1', kind: 'encoder', index: 0, assigned: false }] }), null);
});

test('the preview draws a laid-out page from the same bytes', async () => {
  const state = { rack: { pages: [{ ...PAGE, screenLayout: LAYOUT }], parts: [] }, performance: {} };
  const scene = mockSurfaceScreen(state, { page: 0, active: 0, turned: { 'p1/encoder0': 1 } }, null);
  const p = await page();
  p.call('set_labels', scene.labels);
  p.call('set_values', scene.values);
  const calls = p.draw();
  assert.ok(said(calls).includes('FILTER'));
  assert.equal(calls.find((c) => c.kind === 'image' && c.id === KNOBS).sy / FRAME, 127, 'a knob turned in the preview shows turned');
  p.close();
});

test('a name is fitted to the room its widget has', async () => {
  const { fitWidgetLabel } = await import('../src/CE_Application/screen/screenLayout.js');
  assert.equal(fitWidgetLabel('VCF resonance', 80), 'VCF resonance', 'a name that fits is kept whole');
  assert.equal(fitWidgetLabel('ADSR attack', 44), 'attack', 'one too long loses its leading words first');
  assert.equal(fitWidgetLabel('LFO depth to osc A/B', 80), 'to osc A/B');
  assert.equal(fitWidgetLabel('Oscillator', 28), 'Osci', 'a single word is cut');
  assert.equal(fitWidgetLabel('  ', 80), '');
  assert.equal(fitWidgetLabel('A very long name for a very wide widget', 464).length, 16, 'sixteen letters at most');
});

test('editing: a widget is added where there is room, on the next control nobody shows', async () => {
  const { addWidget, nextFreeControl, freePlace, removeWidget, changeWidget, LAYOUT_TEMPLATES } =
    await import('../src/CE_Application/screen/screenLayout.js');
  const controls = [...Array.from({ length: 8 }, (_, index) => ({ kind: 'encoder', index })),
                    ...Array.from({ length: 9 }, (_, index) => ({ kind: 'fader', index })), { kind: 'keys', index: -1 }];
  const title = LAYOUT_TEMPLATES.find((t) => t.id === 'title').make();
  const one = addWidget(title, 'dial', { controls });
  assert.deepEqual(one.layout.widgets[1], { kind: 'dial', x: 8, y: 28, w: 80, h: 80, control: { kind: 'encoder', index: 0 } });
  assert.equal(one.index, 1);
  const two = addWidget(one.layout, 'dial', { controls });
  assert.deepEqual([two.layout.widgets[2].x, two.layout.widgets[2].control.index], [88, 1], 'beside the first, on the next encoder');
  const bar = addWidget(two.layout, 'bar', { controls });
  assert.deepEqual(bar.layout.widgets[3].control, { kind: 'fader', index: 0 }, 'a bar is a fader\'s face first');
  const dropped = addWidget(bar.layout, 'value', { controls, at: { x: 400, y: 200 } });
  assert.deepEqual([dropped.layout.widgets[4].x, dropped.layout.widgets[4].y], [352, 176], 'dropped, its centre is where the pointer was');
  assert.equal(addWidget(dropped.layout, 'label', { controls, text: 'FILTER' }).layout.widgets[5].control, undefined);
  assert.deepEqual(nextFreeControl(dropped.layout, controls, 'dial'), { kind: 'encoder', index: 3 });
  assert.equal(nextFreeControl(null, [], 'dial'), undefined);
  assert.deepEqual(freePlace(null, 80, 80), { x: 8, y: 28 });
  assert.equal(freePlace({ widgets: [{ kind: 'label', x: 0, y: 0, w: 480, h: 272 }] }, 80, 80), null, 'no place on a full screen');

  let full = title;
  for (let i = 0; i < 30 && full; i++) full = addWidget(full, 'label', {})?.layout ?? null;
  assert.equal(full, null, 'a full page takes no more');

  assert.equal(removeWidget(one.layout, 1).widgets.length, 1);
  assert.equal(removeWidget(removeWidget(one.layout, 1), 0), null, 'the last widget gone, the page has no layout');
  const asBar = changeWidget(one.layout, 1, { kind: 'bar' });
  assert.deepEqual([asBar.widgets[1].kind, asBar.widgets[1].w, asBar.widgets[1].control.index], ['bar', 80, 0], 'another look, the same control');
  const small = changeWidget({ widgets: [{ kind: 'bar', x: 0, y: 0, w: 8, h: 8, control: { kind: 'fader', index: 0 } }] }, 0, { kind: 'dial' });
  assert.deepEqual([small.widgets[0].w, small.widgets[0].h], [64, 80], 'a dial is never smaller than it can be drawn');
  assert.equal(changeWidget(one.layout, 1, { kind: 'label' }).widgets[1].control, undefined);
});

test('editing: moving and resizing keep to the grid, the screen and each other\'s edges', async () => {
  const { moveWidget, resizeWidget, widgetAt } = await import('../src/CE_Application/screen/screenLayout.js');
  const layout = { widgets: [
    { kind: 'dial', x: 40, y: 40, w: 80, h: 80, control: { kind: 'encoder', index: 0 } },
    { kind: 'dial', x: 200, y: 140, w: 80, h: 80, control: { kind: 'encoder', index: 1 } }] };
  const at = (result, i) => { const w = result.layout.widgets[i]; return [w.x, w.y, w.w, w.h]; };

  assert.deepEqual(at(moveWidget(layout, 1, 301, 187, { free: true }), 1), [300, 188, 80, 80], 'on the grid');
  assert.deepEqual(at(moveWidget(layout, 1, 900, -20, { free: true }), 1), [400, 0, 80, 80], 'inside the screen');
  const pulled = moveWidget(layout, 1, 204, 44);
  assert.deepEqual(at(pulled, 1), [200, 40, 80, 80], 'its top is pulled level with the other\'s');
  assert.deepEqual(pulled.guides, [{ axis: 'x', at: 240 }, { axis: 'y', at: 40 }], 'and the lines it took are told');
  assert.deepEqual(at(moveWidget(layout, 1, 204, 44, { free: true }), 1), [204, 44, 80, 80], 'not with Alt held');
  assert.deepEqual(at(moveWidget(layout, 1, 126, 180), 1), [120, 180, 80, 80], 'its left meets the other\'s right');

  assert.deepEqual(at(resizeWidget(layout, 0, 'se', 161, 201, { free: true }), 0), [40, 40, 120, 160]);
  assert.deepEqual(at(resizeWidget(layout, 0, 'nw', 20, 8, { free: true }), 0), [20, 8, 100, 112], 'the opposite corner stays');
  assert.deepEqual(at(resizeWidget(layout, 0, 'se', 0, 0, { free: true }), 0), [40, 40, 64, 80], 'never smaller than a dial');
  assert.deepEqual(at(resizeWidget(layout, 0, 'e', 900, 0, { free: true }), 0), [40, 40, 440, 80], 'a side moves one way only');
  assert.deepEqual(at(resizeWidget(layout, 0, 'se', 197, 143), 0), [40, 40, 160, 100], 'and its edges take the other\'s');

  assert.equal(widgetAt(layout, 50, 50), 0);
  assert.equal(widgetAt(layout, 279, 219), 1);
  assert.equal(widgetAt(layout, 300, 20), -1);
});

test('editing: every starting point is a layout the host keeps, with nothing overlapping', async () => {
  const { LAYOUT_TEMPLATES, sanitizeLayout: clean } = await import('../src/CE_Application/screen/screenLayout.js');
  for (const template of LAYOUT_TEMPLATES) {
    const made = template.make({ name: 'Empty', slots: [] });
    if (template.id === 'assigned') { assert.equal(made, null, 'nothing assigned, nothing to lay out'); continue; }
    assert.deepEqual(made, clean(made), template.id);
    for (const a of made.widgets) for (const b of made.widgets)
      if (a !== b) assert.ok(a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y, `${template.id}: ${JSON.stringify(a)} ${JSON.stringify(b)}`);
  }
});

function controlPageBytes(layout, page, options) {
  const encoders = (page.slots ?? []).filter((s) => (s.kind ?? 'encoder') === 'encoder').slice(0, 8)
    .map((s) => ({ label: s.shortLabel, position: Math.round((s.value ?? 0) * 127), assigned: s.assigned, resolved: s.resolved, valueText: s.valueText ?? '' }));
  const labels = rackLabelPayload(page.name, encoders);
  const values = rackStatePayload(0, encoders, { number: 1, count: 1 });
  const views = layoutViews(layout, page, options);
  appendLayoutValues(values, views, appendLayoutLabels(labels, views));
  return { labels, values };
}

// --- an envelope, a pad's tile, a meter and a divider ---------------------------------------
const MORE_PAGE = {
  pageId: 'p2', name: 'Shape',
  slots: [slot('fader', 0, 'ADSR attack', 0.25), slot('fader', 1, 'ADSR decay', 0.5), slot('fader', 2, 'ADSR sustain', 1),
          slot('pad', 0, 'Hold', 0, 'On', { latched: true }), slot('pad', 1, 'Mono', 0, 'Off')],
};
const MORE = { widgets: [
  { kind: 'envelope', x: 8, y: 32, w: 208, h: 100, text: 'Amp',
    controls: [{ kind: 'fader', index: 0 }, { kind: 'fader', index: 1 }, { kind: 'fader', index: 2 }, { kind: 'fader', index: 3 }] },
  { kind: 'pad', x: 240, y: 32, w: 56, h: 40, control: { kind: 'pad', index: 0 } },
  { kind: 'pad', x: 304, y: 32, w: 56, h: 40, control: { kind: 'pad', index: 1 } },
  { kind: 'meter', x: 400, y: 32, w: 20, h: 120, source: { kind: 'master' } },
  { kind: 'meter', x: 240, y: 100, w: 120, h: 28, source: { kind: 'part', index: 1 } },
  { kind: 'meter', x: 440, y: 32, w: 20, h: 120, source: { kind: 'part', index: 7 } },
  { kind: 'divider', x: 8, y: 160, w: 464, h: 4 },
] };
const PARTS = [{ partId: 'a', name: 'Bass' }, { partId: 'b', name: 'Lead synth' }];
const LEVELS = { levelOf: (source) => (source.kind === 'master' ? [100, 124] : [64, 32]), parts: PARTS };

test('the four other kinds are kept as what they are the face of', () => {
  const kept = sanitizeLayout({ widgets: [
    { kind: 'envelope', x: 0, y: 0, w: 10, h: 10, control: { kind: 'encoder', index: 0 }, controls: [{ kind: 'fader', index: 0 }, { kind: 'wheel', index: 0 }] },
    { kind: 'meter', x: 0, y: 0, w: 1, h: 1, source: { kind: 'part', index: 2 }, control: { kind: 'fader', index: 0 } },
    { kind: 'meter', x: 0, y: 0, w: 20, h: 20, source: { kind: 'moon' } },
    { kind: 'divider', x: 3, y: 3, w: 1, h: 1, control: { kind: 'fader', index: 0 }, text: 'x' },
    { kind: 'pad', x: 0, y: 0, w: 1, h: 1, control: { kind: 'pad', index: 3 } },
  ] });
  assert.deepEqual(kept.widgets[0], { kind: 'envelope', x: 0, y: 0, w: 64, h: 40, controls: [{ kind: 'fader', index: 0 }, null, null, null] },
    'an envelope has four stages and no control of its own');
  assert.deepEqual(kept.widgets[1], { kind: 'meter', x: 0, y: 0, w: 8, h: 8, source: { kind: 'part', index: 2 } });
  assert.deepEqual(kept.widgets[2].source, { kind: 'master' }, 'a meter of nothing known meters the master');
  assert.deepEqual(kept.widgets[3], { kind: 'divider', x: 4, y: 4, w: 4, h: 4, text: 'x' });
  assert.deepEqual(kept.widgets[4], { kind: 'pad', x: 0, y: 0, w: 24, h: 20, control: { kind: 'pad', index: 3 } });
});

test('what they show: four positions, a pad that is on, two levels', () => {
  const views = layoutViews(MORE, MORE_PAGE, LEVELS);
  assert.deepEqual([views[0].label, views[0].flags, [...views[0].valueText].map((c) => c.charCodeAt(0))], ['Amp', 2, [32, 64, 127, 0]],
    'an envelope is drawn once a stage is assigned; a stage with nothing on it is at nothing');
  assert.deepEqual([views[1].label, views[1].position, views[1].flags], ['Hold', 127, 2], 'a latched pad is on');
  assert.deepEqual([views[2].label, views[2].position], ['Mono', 0]);
  assert.deepEqual([views[3].label, views[3].position, views[3].valueText.charCodeAt(0), views[3].flags], ['Master', 100, 124, 2]);
  assert.deepEqual([views[4].label, views[4].position, views[4].valueText.charCodeAt(0)], ['Lead synth', 64, 32], 'a part by its place in the rack');
  assert.deepEqual([views[5].label, views[5].flags, views[5].position], ['', 0, 0], 'a part the rack does not have meters nothing');
  assert.deepEqual([views[6].label, views[6].flags], ['', 0]);
  assert.equal(layoutViews({ widgets: [{ ...MORE.widgets[1], control: { kind: 'pad', index: 1 } }] }, { ...MORE_PAGE,
    slots: [slot('pad', 1, 'Mono', 1)] })[0].position, 127, 'a held pad is on');
});

test('their bytes (the vector CE/tests/Ctrl49RackDisplayTests.cpp holds too)', () => {
  const views = layoutViews({ widgets: [MORE.widgets[0], MORE.widgets[1], MORE.widgets[3], MORE.widgets[6]] }, MORE_PAGE, LEVELS);
  const labels = [], values = [];
  appendLayoutValues(values, views, appendLayoutLabels(labels, views));
  assert.deepEqual(labels, [
    76, 1, 4,
    5, 2, 8, 52, 25, 3, ...Buffer.from('Amp'),
    6, 60, 8, 14, 10, 4, ...Buffer.from('Hold'),
    7, 100, 8, 5, 30, 6, ...Buffer.from('Master'),
    8, 2, 40, 116, 1, 0,
  ]);
  assert.deepEqual(values, [2, 4, 2, 0, 4, 32, 64, 127, 0, 2, 127, 2, ...Buffer.from('On'), 2, 100, 1, 124, 0, 0, 0]);
});

test('the keyboard draws them: the envelope\'s line, a lit tile, two levels, a line', async () => {
  const p = await page();
  const { labels, values } = controlPageBytes(MORE, MORE_PAGE, LEVELS);
  p.call('set_labels', labels);
  p.call('set_values', values);
  const calls = p.draw();
  const rects = calls.filter((c) => c.kind === 'rect');
  const texts = calls.filter((c) => c.kind === 'text');
  const READY = 0xFF2DD4BF, WARN = 0xFFFF4D6A, DIM = 0xFF6B7393;

  assert.ok(rects.some((c) => c.x === 8 && c.y === 32 && c.w === 208 && c.h === 100 && c.c === ROW), 'the envelope\'s box');
  const line = rects.filter((c) => c.c === ORANGE && c.x >= 12 && c.x < 216 && c.y >= 32 && c.y < 132 && c.w <= 3);
  assert.ok(line.length > 20, `its line, drawn in steps (${line.length})`);
  assert.equal(Math.min(...line.map((c) => c.y)), 32 + 100 - 5 - 78, 'up to the top of its reach, under its name');
  assert.ok(line.every((c) => c.x + c.w <= 216), 'and inside the box');
  assert.ok(texts.some((c) => c.text === 'Amp' && c.y === 34));

  assert.ok(rects.some((c) => c.x === 240 && c.y === 32 && c.w === 56 && c.h === 40 && c.c === ORANGE), 'a pad that is on is filled');
  assert.ok(rects.some((c) => c.x === 304 && c.y === 32 && c.w === 56 && c.h === 40 && c.c === ROW), 'one that is off is not');
  assert.ok(texts.some((c) => c.text === 'Hold') && texts.some((c) => c.text === 'Mono'));

  const master = rects.filter((c) => c.x >= 400 && c.x < 420 && c.y >= 32 && c.y < 152);
  assert.deepEqual(master.map((c) => [c.x, c.w, c.h, c.c]), [[402, 7, 120, ROW], [402, 7, 94, READY], [411, 7, 120, ROW], [411, 7, 117, WARN]],
    'left and right side by side, each its track and its level, the loud one in the warning colour');
  assert.ok(!texts.some((c) => c.text === 'Master' && c.x >= 400 && c.x < 420), 'too narrow for its name, it is drawn without one');
  const part = rects.filter((c) => c.x === 240 && c.y >= 100 && c.y < 128);
  assert.deepEqual(part.map((c) => [c.y, c.w, c.h, c.c]), [[114, 120, 6, ROW], [114, 60, 6, READY], [122, 120, 6, ROW], [122, 30, 6, READY]],
    'a flat meter: left over right, under its name');
  assert.ok(!rects.some((c) => c.x >= 440 && c.x < 460 && c.c === READY), 'a meter of a part that is not there shows no level');

  assert.ok(rects.some((c) => c.x === 8 && c.y === 161 && c.w === 464 && c.h === 2), 'the divider, through the middle of its box');
  assert.equal(p.asked(), 0);
  p.close();
});

test('editing: an envelope takes four faders in a row, a pad a pad, a meter the master', async () => {
  const { addWidget, changeWidget, LAYOUT_TEMPLATES } = await import('../src/CE_Application/screen/screenLayout.js');
  const controls = [...Array.from({ length: 8 }, (_, index) => ({ kind: 'encoder', index })),
                    ...Array.from({ length: 9 }, (_, index) => ({ kind: 'fader', index })),
                    ...Array.from({ length: 8 }, (_, index) => ({ kind: 'pad', index }))];
  const title = LAYOUT_TEMPLATES.find((t) => t.id === 'title').make();
  const one = addWidget(title, 'envelope', { controls });
  assert.deepEqual(one.layout.widgets[1].controls, [0, 1, 2, 3].map((index) => ({ kind: 'fader', index })));
  const two = addWidget(one.layout, 'envelope', { controls });
  assert.deepEqual(two.layout.widgets[2].controls, [4, 5, 6, 7].map((index) => ({ kind: 'fader', index })), 'the next four');
  const three = addWidget(two.layout, 'envelope', { controls });
  assert.deepEqual(three.layout.widgets[3].controls, [0, 1, 2, 3].map((index) => ({ kind: 'encoder', index })), 'then encoders');
  assert.deepEqual(addWidget(three.layout, 'bar', { controls }).layout.widgets[4].control, { kind: 'fader', index: 8 },
    'a bar does not take a fader an envelope shows');
  assert.deepEqual(addWidget(title, 'envelope', { controls: controls.slice(0, 3) }).layout.widgets[1].controls, [null, null, null, null]);
  assert.deepEqual(addWidget(title, 'pad', { controls }).layout.widgets[1].control, { kind: 'pad', index: 0 });
  assert.equal(addWidget(title, 'pad', { controls: controls.slice(0, 8) }).layout.widgets[1].control, undefined, 'a tile is no knob\'s face');
  assert.deepEqual(addWidget(title, 'meter', { controls }).layout.widgets[1].source, { kind: 'master' });
  assert.equal(addWidget(title, 'divider', { controls }).layout.widgets[1].control, undefined);
  const staged = changeWidget(one.layout, 1, { controls: [null, { kind: 'encoder', index: 5 }, null, null] });
  assert.deepEqual(staged.widgets[1].controls, [null, { kind: 'encoder', index: 5 }, null, null]);
  assert.deepEqual(changeWidget(addWidget(title, 'meter', {}).layout, 1, { source: { kind: 'part', index: 3 } }).widgets[1].source, { kind: 'part', index: 3 });
});

// --- the page strip: the switches above the pads, as tiles naming where each goes --------------
const STRIP_PAGES = [{ pageId: 'osc', name: 'Osc' }, { pageId: 'flt', name: 'Filter' }, { pageId: 'amp', name: 'Amp env' }];
const pageStep = (target, targetName = '') => [{ action: 'page', when: 'now', target, targetName }];
const STRIP_PAGE = {
  pageId: 'flt', name: 'Filter',
  slots: [slot('switch', 1, '', 0, '', { commandSteps: pageStep('osc') }),
          slot('switch', 2, '', 0, '', { commandSteps: pageStep('flt') }),
          slot('switch', 3, '', 0, '', { commandSteps: pageStep('gone', 'Old FX') }),
          slot('switch', 4, 'Hold', 0, '', { latched: true }),
          slot('switch', 5, '', 0, '', { commandSteps: [{ action: 'nextSong', when: 'now' }] })],
};
const STRIP = { widgets: [{ kind: 'strip', x: 8, y: 216, w: 464, h: 48, first: 1, count: 8 }] };

test('a page strip is a run of switches, kept with where it starts and how many', async () => {
  const { stripTiles } = await import('../src/CE_Application/screen/screenLayout.js');
  const kept = sanitizeLayout({ widgets: [{ kind: 'strip', x: 8, y: 216, w: 10, h: 2, first: 7, count: 5, control: { kind: 'fader', index: 0 } }] });
  assert.deepEqual(kept.widgets[0], { kind: 'strip', x: 8, y: 216, w: 64, h: 20, first: 7, count: 2 },
    'no smaller than it can be drawn, and no switch past the eighth');
  assert.deepEqual(stripTiles(STRIP.widgets[0]).map((t) => [t.x, t.w, t.index]),
    [[16, 52, 1], [72, 52, 2], [128, 52, 3], [184, 52, 4], [240, 52, 5], [296, 52, 6], [352, 52, 7], [408, 52, 8]],
    'tiles on the grid, a gap apart, what is left over shared out either side');
  assert.deepEqual(stripTiles({ ...STRIP.widgets[0], first: 5, count: 4 }).map((t) => t.index), [5, 6, 7, 8]);
});

test('each tile names where its switch goes, lit on the page that is showing', async () => {
  const views = layoutViews(STRIP, STRIP_PAGE, { pages: STRIP_PAGES });
  assert.equal(views.length, 8, 'one tile a switch');
  assert.ok(views.every((v) => v.kind === 'pad'), 'drawn as pad tiles, which the keyboard already knows');
  assert.deepEqual(views.map((v) => [v.label, v.flags, v.position]), [
    ['Osc', 2, 0], ['Filter', 2, 127], ['Old FX', 6, 0], ['Hold', 2, 127], ['song', 2, 0],
    ['', 0, 0], ['', 0, 0], ['', 0, 0],
  ], 'a page by its name; one deleted by the name it had, unresolved; a parameter as a pad; another action by its title, fitted to the tile');
  const { switchFace } = await import('../src/CE_Application/screen/screenLayout.js');
  assert.equal(switchFace(STRIP_PAGE.slots[4], STRIP_PAGE, STRIP_PAGES).name, 'Next song');
  const single = layoutViews({ widgets: [{ kind: 'pad', x: 8, y: 8, w: 56, h: 40, control: { kind: 'switch', index: 1 } }] },
    STRIP_PAGE, { pages: STRIP_PAGES });
  assert.deepEqual([single[0].label, single[0].flags], ['Osc', 2], 'a pad tile can face one switch');
});

test('a page strip\'s bytes (the vector CE/tests/Ctrl49RackDisplayTests.cpp holds too)', () => {
  const views = layoutViews({ widgets: [{ kind: 'strip', x: 8, y: 216, w: 232, h: 40, first: 1, count: 3 }] }, STRIP_PAGE, { pages: STRIP_PAGES });
  const labels = [], values = [];
  appendLayoutValues(values, views, appendLayoutLabels(labels, views));
  assert.deepEqual(labels, [
    76, 1, 3,
    6, 3, 54, 18, 10, 3, ...Buffer.from('Osc'),
    6, 22, 54, 18, 10, 6, ...Buffer.from('Filter'),
    6, 41, 54, 18, 10, 6, ...Buffer.from('Old FX'),
  ]);
  assert.deepEqual(values, [2, 3, 2, 0, 0, 2, 127, 0, 6, 0, 0]);
});

test('the template with a page strip is a layout the host keeps', async () => {
  const { LAYOUT_TEMPLATES } = await import('../src/CE_Application/screen/screenLayout.js');
  const template = LAYOUT_TEMPLATES.find((t) => t.id === 'four-and-strip');
  assert.ok(template, 'there is one');
  const layout = template.make();
  const strip = layout.widgets.find((w) => w.kind === 'strip');
  assert.deepEqual([strip.x, strip.y, strip.w, strip.h, strip.first, strip.count], [8, 216, 464, 48, 1, 8], 'along the foot, all eight');
  assert.deepEqual(sanitizeLayout(layout), layout);
});

test('editing: a widget added by a click goes where nothing is, smaller if it must, or not at all', async () => {
  const { addWidget, freePlace, LAYOUT_TEMPLATES } = await import('../src/CE_Application/screen/screenLayout.js');
  const overlapping = (layout) => layout.widgets.some((a, i) => layout.widgets.some((b, j) => j > i
    && a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h));
  const title = LAYOUT_TEMPLATES.find((t) => t.id === 'title').make();
  const strip = addWidget(title, 'strip', {});
  assert.deepEqual(strip.layout.widgets[strip.index], { kind: 'strip', x: 8, y: 224, w: 464, h: 40, first: 1, count: 8 }, 'a strip goes along the foot');

  const eight = LAYOUT_TEMPLATES.find((t) => t.id === 'eight').make();
  const low = addWidget(eight, 'strip', {});
  assert.deepEqual(low.layout.widgets[low.index], { kind: 'strip', x: 8, y: 244, w: 464, h: 20, first: 1, count: 8 },
    'under eight dials, the strip at its lowest, in the band they leave');
  assert.ok(!overlapping(low.layout));
  const full = { widgets: [{ kind: 'label', x: 0, y: 0, w: 480, h: 272 }] };
  assert.deepEqual(addWidget(full, 'strip', {}), { noRoom: true }, 'no room at all: refused, not put on top of something');
  assert.deepEqual(addWidget(full, 'dial', {}), { noRoom: true });
  const dropped = addWidget(full, 'pad', { at: { x: 240, y: 136 } });
  assert.equal(dropped.layout.widgets.length, 2, 'dropped where the user wants it, it goes there');

  // Fill a screen by clicks alone: whatever is added never lands on another.
  let layout = title;
  const kinds = ['dial', 'bar', 'value', 'pad', 'envelope', 'meter', 'label', 'divider', 'strip'];
  for (let i = 0; i < 60; i += 1) {
    const made = addWidget(layout, kinds[i % kinds.length], {});
    if (!made) break;
    if (made.noRoom) continue;
    layout = made.layout;
    assert.ok(!overlapping(layout), `nothing overlaps after adding a ${kinds[i % kinds.length]}`);
  }
  assert.ok(layout.widgets.length > 12, `and the screen still fills (${layout.widgets.length})`);
});

test('an envelope goes on the faders named attack, decay, sustain and release', async () => {
  const { addWidget, envelopeControlsByName, LAYOUT_TEMPLATES } = await import('../src/CE_Application/screen/screenLayout.js');
  const faders = Array.from({ length: 9 }, (_, index) => ({ kind: 'fader', index }));
  const encoders = Array.from({ length: 8 }, (_, index) => ({ kind: 'encoder', index }));
  const controls = [...encoders, ...faders];
  const named = (names) => (c) => names[`${c.kind}${c.index}`] ?? '';
  const F = (index) => ({ kind: 'fader', index });

  // Out of order, and after a fader that is something else.
  const shuffled = named({ fader0: 'Cutoff', fader1: 'Release', fader2: 'Attack', fader3: 'Sustain', fader4: 'Decay' });
  assert.deepEqual(envelopeControlsByName(null, controls, shuffled), [F(2), F(4), F(3), F(1)], 'each stage on the fader named for it');

  // The page from the wide test: a bar already shows Attack on F1, the rest are F2-F4.
  const tour = named({ fader0: 'Attack', fader1: 'Decay', fader2: 'Sustain', fader3: 'Release' });
  const withBar = { widgets: [{ kind: 'bar', x: 8, y: 28, w: 44, h: 120, control: F(0) }] };
  const added = addWidget(withBar, 'envelope', { controls, nameOf: tour });
  assert.deepEqual(added.layout.widgets[added.index].controls, [F(0), F(1), F(2), F(3)],
    'attack on the Attack fader, even though a bar shows it too, not on the next free fader');
  const unnamed = addWidget(withBar, 'envelope', { controls });
  assert.deepEqual(unnamed.layout.widgets[unnamed.index].controls, [F(1), F(2), F(3), F(4)], 'with no names, four free faders as before');

  // Short forms, and two envelopes on one page: the second added takes the other one.
  const two = named({ fader0: 'Amp Atk', fader1: 'Amp Dec', fader2: 'Amp Sus', fader3: 'Amp Rel',
                      fader4: 'Filter attack', fader5: 'Filter decay', fader6: 'Filter sustain', fader7: 'Filter release' });
  const first = addWidget(null, 'envelope', { controls, nameOf: two });
  assert.deepEqual(first.layout.widgets[first.index].controls, [F(0), F(1), F(2), F(3)], 'one envelope, not a stage from each');
  const barred = addWidget({ widgets: [{ kind: 'bar', x: 8, y: 28, w: 44, h: 120, control: F(0) }] }, 'envelope', { controls, nameOf: two });
  assert.deepEqual(barred.layout.widgets[barred.index].controls, [F(0), F(1), F(2), F(3)], 'a bar on Amp attack does not send it to Filter');
  const second = addWidget(first.layout, 'envelope', { controls, nameOf: two });
  assert.deepEqual(second.layout.widgets[second.index].controls, [F(4), F(5), F(6), F(7)], 'the next one is the envelope nothing shows yet');

  // A stage nothing is named for is left empty; encoders when no fader is named.
  assert.deepEqual(envelopeControlsByName(null, controls, named({ fader2: 'Attack', fader5: 'Release' })), [F(2), null, null, F(5)]);
  assert.deepEqual(envelopeControlsByName(null, controls, named({ encoder4: 'EG attack', encoder5: 'EG decay' })),
    [{ kind: 'encoder', index: 4 }, { kind: 'encoder', index: 5 }, null, null]);
  assert.equal(envelopeControlsByName(null, controls, named({ fader0: 'Cutoff', encoder0: 'Reso' })), null, 'no stage named: no opinion');
  assert.equal(envelopeControlsByName(null, controls, named({ fader0: 'Release velocity sens' })).filter(Boolean).length, 1);

  // The template looks too, on the page's own slots.
  const page = { pageId: 'p', name: 'Amp', slots: [
    ['Level', 0], ['Attack', 4], ['Decay', 5], ['Sustain', 6], ['Release', 7]].map(([name, index]) =>
    ({ slotId: `f${index}`, kind: 'fader', index, layer: 0, assigned: true, displayName: name, shortLabel: name })) };
  const template = LAYOUT_TEMPLATES.find((t) => t.id === 'four-and-envelope');
  assert.deepEqual(template.make(page).widgets.find((w) => w.kind === 'envelope').controls, [F(4), F(5), F(6), F(7)]);
  assert.deepEqual(template.make({ pageId: 'q', slots: [] }).widgets.find((w) => w.kind === 'envelope').controls, [F(0), F(1), F(2), F(3)],
    'and with nothing named, faders 1 to 4 as before');
});

test('editing: a dial made for a dropped parameter takes a control with nothing on it first', async () => {
  const { addWidget } = await import('../src/CE_Application/screen/screenLayout.js');
  // Encoder 1 is assigned but no widget shows it; encoder 2 has nothing. The editor passes the
  // empty ones first (controlsToFill), and that order is kept.
  const encoders = Array.from({ length: 8 }, (_, index) => ({ kind: 'encoder', index }));
  const preferred = [...encoders.filter((c) => c.index !== 0), encoders[0], { kind: 'fader', index: 8 }, { kind: 'fader', index: 0 }];
  const made = addWidget({ widgets: [] }, 'dial', { controls: preferred, at: { x: 100, y: 100 } });
  assert.deepEqual(made.layout.widgets[0].control, { kind: 'encoder', index: 1 }, 'not encoder 1 because it comes first by number');
  const bar = addWidget({ widgets: [] }, 'bar', { controls: preferred });
  assert.deepEqual(bar.layout.widgets[0].control, { kind: 'fader', index: 0 }, 'the master fader still after the eight');
});
