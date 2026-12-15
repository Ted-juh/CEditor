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
