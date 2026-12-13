// The HoSTage keyboard page's knob pages (tools/ctrl49/Hostage_MultiKnob.lua), run in Lua against
// a recording stand-in for the firmware: what each knob says (the plug-in's value, else its
// position), a knob with nothing on it, the symbols drawn for the host's ASCII marks, the bottom
// strip, and that drawing never asks the keyboard to redraw, which freezes a CTRL49. And the splash
// the page plays in while the keyboard loads.
import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import { inflateSync } from 'node:zlib';
import {
  rackLabelPayload, rackStatePayload, performanceLabelPayload, performanceStatePayload, browseSlotViews, browseStatePayload,
  metersPayload, livePayload, layersPayload,
} from '../src/CE_Application/screen/ctrl49Payloads.js';

const source = fs.readFileSync(new URL('../../../tools/ctrl49/Hostage_MultiKnob.lua', import.meta.url), 'utf8');
const SYMBOL_ROW = 80;          // make_symbols.py: the symbols sit under the 80 px logo
const LOGO_DECODED = 0x0211, KNOBS_DECODED = 0x0201, FRAME = 64;

async function page() {
  const { LuaFactory } = await import('wasmoon');
  const lua = await new LuaFactory().createEngine();
  let calls = [], dirty = 0;
  const texts = new Map();
  let next = 1;
  lua.global.set('draw_rect', (x, y, w, h, c) => { calls.push({ kind: 'rect', x, y, w, h, c }); });
  lua.global.set('draw_image', (t, id, x, y, sx, sy, sw, sh, c) => { calls.push({ kind: 'image', id, x, y, sx, sy, sw, sh, c }); });
  lua.global.set('decode_image', () => {});
  lua.global.set('text_data', {
    new: () => { const h = next++; texts.set(h, {}); return h; },
    set: (h, p) => { Object.assign(texts.get(h), p); },
  });
  lua.global.set('draw_text', (h, x, y, w, hh) => { calls.push({ kind: 'text', text: String(texts.get(h).text), color: texts.get(h).color >>> 0, size: texts.get(h).font_size, x, y }); });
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
const frameOf = (calls, slot) => {        // the knob filmstrip's frame drawn for a slot, 0-based
  const knobs = calls.filter((c) => c.kind === 'image' && c.id === KNOBS_DECODED);
  return knobs[slot].sy / FRAME;
};
const symbols = (calls) => calls.filter((c) => c.kind === 'image' && c.id === LOGO_DECODED && c.sy >= SYMBOL_ROW);

const slot = (label, position, valueText, extra = {}) => ({ label, position, valueText, assigned: true, resolved: true, ...extra });
const SLOTS = [slot('Cutoff', 88, '2.40 kHz'), slot('Resonance', 34, '27 %'), slot('Type', 0, '', { resolved: false }),
  { label: '', position: 0, assigned: false }, slot('Mix', 100, '')];

test('a control page shows each value as the plug-in writes it, and the page it is', async () => {
  const p = await page();
  p.call('set_labels', rackLabelPayload('Diva Filter', SLOTS));
  p.call('set_values', rackStatePayload(0, SLOTS, { number: 2, count: 5 }));
  const texts = said(p.draw());
  assert.ok(texts.includes('2.40 kHz') && texts.includes('27 %'), 'the plug-in\'s own values');
  assert.ok(texts.includes('100'), 'a slot the plug-in gave no text shows its position');
  assert.ok(texts.includes('Cutoff   2.40 kHz') && texts.includes('PAGE 2 / 5'), 'the bottom strip: the knob, and the page');
  assert.ok(!texts.includes('!Type') && texts.includes('Type'), 'the "!" mark is not written out');
  assert.equal(symbols(p.draw()).length, 1, 'it is drawn as one warning symbol');
  p.close();
});

test('a knob with nothing on it is a faint ring, with no number', async () => {
  const p = await page();
  p.call('set_labels', rackLabelPayload('Page', SLOTS));
  p.call('set_values', rackStatePayload(0, SLOTS, { number: 1, count: 1 }));
  const calls = p.draw();
  const texts = said(calls);
  assert.equal(texts.filter((t) => t === '0').length, 1, 'only the unconnected Type shows 0; the empty slots 4, 6-8 show nothing');
  const empty = calls.filter((c) => c.kind === 'image' && c.id === KNOBS_DECODED && c.c === 0xFF1A202A);
  assert.equal(empty.length, 4, 'four empty rings, in the faint colour');
  p.close();
});

test('without the extension, the page reads the plain nine bytes as before', async () => {
  const p = await page();
  p.call('set_labels', rackLabelPayload('Page', SLOTS));
  p.call('set_values', rackStatePayload(0, SLOTS));
  const texts = said(p.draw());
  assert.ok(texts.includes('88') && !texts.includes('2.40 kHz'), 'positions, as an older host sends');
  assert.ok(!texts.some((t) => t.startsWith('PAGE ')), 'and no bottom strip');
  p.close();
});

test('the browser draws no numbers on its rings, the cursor full, and the current sound in the strip', async () => {
  const p = await page();
  const rows = [{ name: 'Wool Pad' }, { name: 'Glass Choir' }, { name: 'Lost Lead', available: false }];
  const views = browseSlotViews(rows, 1, 12);
  p.call('set_labels', rackLabelPayload('SOUNDS - 2/40', views));
  p.call('set_values', browseStatePayload(1, views, 'Glass Choir - DIVA'));
  const calls = p.draw();
  const texts = said(calls);
  assert.ok(!texts.includes('127') && !texts.includes('0'), 'no 127 under the cursor, no 0 under the others');
  assert.ok(texts.includes('Glass Choir - DIVA'), 'the strip: the sound under the cursor');
  assert.ok(texts.includes('Lost Lead') && !texts.includes('!Lost Lead'), 'one that cannot load loses its "!"');
  assert.equal(symbols(calls).length, 1, 'and shows the warning symbol instead');
  assert.equal(frameOf(calls, 1), 127, 'the cursor row is a full ring');
  // scrolling moves the full ring at once: the cursor is where you scrolled to, not on its way
  p.call('set_values', browseStatePayload(2, browseSlotViews(rows, 2, 12), 'Lost Lead - DIVA'));
  const next = p.draw();
  assert.equal(frameOf(next, 2), 127, 'the new cursor row is full on the first draw');
  assert.equal(frameOf(next, 1), 0, 'and the old one empty');
  assert.ok(!said(next).some((t) => t.startsWith('PAGE ')), 'the browser has no page number');
  p.close();
});

test('the performance page draws play and the clip states as symbols', async () => {
  const p = await page();
  const transport = { playing: true, bar: 3, beat: 2, tempo: 122, beatsPerBar: 4 };
  const clips = [{ name: 'Bass A', active: true, phase: 0.4 }, { name: 'Bass B', pending: true }, { name: 'Keys' }];
  p.call('set_labels', performanceLabelPayload(transport, clips));
  p.call('set_values', performanceStatePayload(0, clips, transport));
  const calls = p.draw();
  const texts = said(calls);
  assert.ok(texts.includes('3.2 122') && !texts.some((t) => t.startsWith('>') || t.startsWith('*')), 'no ASCII marks left');
  assert.ok(texts.includes('Bass A') && texts.includes('Bass B'), 'the clip names without them');
  const drawn = symbols(calls).map((c) => c.sx);
  assert.deepEqual(drawn.sort((a, b) => a - b), [0, 28, 42], 'play (x 0), a running clip (28), a waiting one (42)');
  p.close();
});

// On the CTRL49 (2026-10-07) a knob page that called lua_widget_make_dirty at the end of its draw
// froze the keyboard on the HoSTage logo: it answered nothing more until it was switched off and
// on. The rings eased through that call; now they are drawn at their value.
test('drawing never asks the keyboard to redraw, and a ring that jumps is drawn where it is', async () => {
  const p = await page();
  const at = (v) => [slot('A', v, '')];
  p.call('set_labels', rackLabelPayload('Page', at(0)));
  p.call('set_values', rackStatePayload(0, at(0), { number: 1, count: 1 }));
  p.draw();
  p.call('set_values', rackStatePayload(0, at(120), { number: 1, count: 1 }));
  assert.equal(frameOf(p.draw(), 0), 120, 'a jump is drawn at once');
  for (let i = 0; i < 6; i++) assert.equal(frameOf(p.draw(), 0), 120, 'and stays there, redraw after redraw');
  p.call('set_values', rackStatePayload(0, at(5), { number: 1, count: 1 }));
  assert.equal(frameOf(p.draw(), 0), 5, 'as does a small turn');

  // Every page the host can put up, drawn a few times: not one asks.
  const transport = { playing: true, bar: 1, beat: 1, tempo: 120, beatsPerBar: 4 };
  p.call('set_labels', performanceLabelPayload(transport, [{ name: 'Clip', active: true }]));
  p.call('set_values', performanceStatePayload(0, [{ name: 'Clip', active: true }], transport));
  for (let i = 0; i < 3; i++) p.draw();
  const views = browseSlotViews([{ name: 'Wool Pad' }], 0, 12);
  p.call('set_values', browseStatePayload(0, views, 'Wool Pad'));
  for (let i = 0; i < 3; i++) p.draw();
  p.call('set_meters', metersPayload({ parts: [{ name: 'Bass', left: 0.5, right: 0.5, volume: 1 }], touched: 0,
                                       masterLeft: 0.5, masterRight: 0.5, masterVolume: 1 }));
  for (let i = 0; i < 3; i++) p.draw();
  p.call('set_live', livePayload({ part: 'Pluck', steps: [], arpOn: false, zones: [] }));
  for (let i = 0; i < 3; i++) p.draw();
  assert.equal(p.asked(), 0, 'lua_widget_make_dirty was never called');
  p.close();
});

// The owner at the keyboard (2026-10-08): the band in the part's row is too far from the keys to
// see at a glance which keys E2 / E3 are selecting. So the picked part's range is drawn again
// right on top of the keys, and the white keys outside it are greyed.
test('LAYERS draws the picked part\'s range on top of the keys, and greys the keys outside it', async () => {
  const p = await page();
  const ORANGE = 0xFFFF9408, TEAL = 0xFF2DD4BF, KEY = 0xFFC9CEE0, GREYED = 0xFF3D4250;
  const parts = [{ name: 'Pad', keyLow: 36, keyHigh: 51, velocityLow: 1, velocityHigh: 127, transpose: 0 },
                 { name: 'Lead', keyLow: 60, keyHigh: 84, velocityLow: 1, velocityHigh: 127, transpose: 0 }];
  const drawn = (focused) => {
    p.call('set_layers', layersPayload({ parts, focused, held: [] }));
    const rects = p.draw().filter((c) => c.kind === 'rect');
    return { band: rects.filter((c) => c.y === 191 && c.h === 4), whites: rects.filter((c) => c.y === 196 && c.h === 48) };
  };

  let { band, whites } = drawn(0);
  assert.deepEqual(band.map((c) => [c.x, c.w, c.c]), [[8, 149, ORANGE]],
    'one band, in the part\'s colour, from C2 at the left edge to Eb3, touching the keys');
  assert.equal(whites.length, 29, 'the 29 white keys of 49');
  assert.deepEqual(whites.map((c) => c.c), [...Array(9).fill(KEY), ...Array(20).fill(GREYED)],
    'the nine white keys from C2 to D3 as they were, the twenty above the range greyed');

  ({ band, whites } = drawn(1));          // E1 picks the other part: the band and the greying follow
  assert.deepEqual(band.map((c) => c.c), [TEAL]);
  assert.equal(band[0].x + band[0].w, 8 + 29 * 16 - 1, 'its band runs to the right edge of the top C');
  assert.deepEqual(whites.map((c) => c.c), [...Array(14).fill(GREYED), ...Array(15).fill(KEY)],
    'C2 to B3 greyed, C4 to C6 as they were');

  // A part below the keys altogether: a stub at the left end, and every key greyed.
  p.call('set_layers', layersPayload({ parts: [{ ...parts[0], keyLow: 0, keyHigh: 35 }], focused: 0, held: [] }));
  const off = p.draw().filter((c) => c.kind === 'rect');
  assert.deepEqual(off.filter((c) => c.y === 191 && c.h === 4).map((c) => [c.x, c.w]), [[8, 2]]);
  assert.ok(off.filter((c) => c.y === 196 && c.h === 48).every((c) => c.c === GREYED), 'none of these keys plays it');
  p.close();
});

test('DESK fits eight channel strips and Main, holds peaks and clip lamps across redraws', async () => {
  const p = await page();
  const view = left => metersPayload({bank:'Parts',parts:Array.from({length:8},(_,i) => ({
    name:'Part '+(i+1),id:'part-'+i,left:i===0?left:0,volume:1,muted:i===3})),masterVolume:1});
  p.call('set_meters',view(1.2));
  const texts = said(p.draw());
  for (const name of ['DESK','Parts','Part 8','MAIN','0.0']) assert.ok(texts.includes(name),name);
  const clip = () => p.draw().some(c=>c.kind==='rect' && c.x===36 && c.y===60 && c.w===12);
  const hold = () => p.draw().find(c=>c.kind==='rect' && c.x===37 && c.h===1 && c.w===10)?.y;
  const high = hold();
  assert.ok(high !== undefined && clip());
  p.call('set_meters',view(0.1));
  for(let i=0;i<20;i++) p.draw();
  assert.equal(hold(),high);
  assert.ok(clip());
  for(let i=0;i<34;i++) p.call('set_meters',view(0.1));
  assert.ok(hold()>high && !clip());
  p.close();
});

test('DESK status letters and legend use the four physical button colours', async () => {
  const p = await page();
  for (const skin of [0, 4]) {
    p.call('set_skin',[skin]);
    p.call('set_meters',metersPayload({bank:'Parts',parts:[
      {name:'Part 1',kind:0,enabled:true,muted:true,listen:true,solo:true},
      {name:'Part 2',kind:0,enabled:false}]}));
    const calls=p.draw();
    const letters=calls.filter(c=>c.kind==='text' && c.y===221);
    assert.deepEqual(letters.map(c=>c.text),['M','L','S','O','M','L','S','O']);
    assert.deepEqual(letters.slice(4).map(c=>c.color),Array(4).fill(0xffafb4bc));
    const chips=calls.filter(c=>c.kind==='rect' && c.y===252 && c.w===7);
    assert.deepEqual(chips.map(c=>c.c>>>0),letters.slice(0,4).map(c=>c.color));
    for(const label of ['Button Mode:','Mute','Listen','Solo','On/Off','Shift + dial: Feedback Finder'])
      assert.ok(said(calls).includes(label),label);
  }
  p.close();
});

test('Neon Glass stereo meters follow the audio independently of the fader caps', async () => {
  const p = await page();
  p.call('set_skin', [4]);
  const render = (left, right, volume) => {
    p.call('set_meters', metersPayload({ bank: 'Parts', parts: [{ name: 'TyrellN6', left, right, volume }], masterVolume: 1 }));
    return p.draw().filter(c => c.kind === 'image' && c.id === 0x0241);
  };
  const caps = calls => calls.filter(c => c.sw === 34 && c.sh === 40);
  const levels = calls => calls.filter(c => c.sw === 3).map(c => c.sh);
  const left = render(0.8, 0.1, 1);
  const right = render(0.1, 0.8, 1);
  assert.deepEqual(caps(left), caps(right));
  assert.deepEqual(caps(left).map(c => c.x), [5, 421], 'Main stays on its dedicated ninth strip');
  for (const [gain, pixels] of [[0, 0], [0.5, 34], [1, 67], [1.5, 101], [2, 134]]) {
    const handles = caps(render(0, 0, gain));
    assert.equal(handles[0].y, 196 - 17 - pixels);
    assert.equal(handles[1].y, 196 - 17 - 67);
  }
  assert.ok(levels(left)[0] > levels(left)[1]);
  assert.deepEqual(levels(right), levels(left).reverse());
  const silent = render(0, 0, 0.1);
  assert.deepEqual(levels(silent), []);
  assert.ok(caps(silent)[0].y > caps(left)[0].y);
  p.close();
});

test('LIVE draws the lane with its playhead, the zones, the held keys and the arp\'s notes', async () => {
  const p = await page();
  const steps = Array.from({ length: 16 }, (_, i) => ({ velocity: i % 4 === 3 ? 0 : 100, octave: i === 2 ? 1 : 0,
                                                       ratchet: i === 4 ? 3 : 1, chance: i === 5 ? 60 : 100 }));
  p.call('set_live', livePayload({
    part: 'Pluck', arpOn: true, mode: 0, stepsPerBeat: 4, gate: 50, lane: true, steps, cursor: 2, playing: 4, tempo: 112,
    zones: [{ name: 'Bass', keyLow: 36, keyHigh: 54 }, { name: 'Pluck', keyLow: 55, keyHigh: 84 }],
    focused: 1, held: [40, 60, 64], arpNotes: [64],
  }));
  const calls = p.draw();
  const texts = said(calls);
  assert.ok(texts[0] === 'LIVE' && texts.some((t) => t.includes('ARP UP 1/16') && t.includes('112 BPM')), 'the title says the arp');
  assert.ok(texts.includes('+1') && texts.includes('60%'), 'an octave and a chance that are not the plain ones');
  assert.ok(texts.includes('3 / 16') && texts.includes('+1') && texts.includes('UP') && texts.includes('50%'),
    'the cells: the step picked, its octave, the mode and the gate');
  assert.ok(texts.includes('BLUE B1-B8: STEPS 1-8     DRUM PADS: RACK ASSIGNMENTS'),
    'with a lane drawn, which steps the pads are and how the lane is made shorter');
  const ORANGE = 0xFFFF9408, TEAL = 0xFF2DD4BF;
  const rects = calls.filter((c) => c.kind === 'rect');
  assert.ok(rects.some((c) => c.c === TEAL && c.h === 48), 'held keys in the colour of their part, the arp\'s in the part shown');
  assert.ok(rects.some((c) => c.c === ORANGE && c.h === 48), 'the bass key held lights in the bass part\'s colour');
  const dots = rects.filter((c) => c.w === 3 && c.h === 3);
  assert.equal(dots.length, 12 + 2, 'a ratchet dot per hit on the twelve steps that play, three on step five; none on a rest');
  p.call('set_live', livePayload({ part: 'Pluck', steps, arpOn: false, zones: [] }));
  assert.ok(said(p.draw()).some((t) => t.includes('ARP OFF')), 'with the arp off the title says so');
  p.close();
});

// The owner at the keyboard (2026-10-08): a pad only rests a step, so there was no way to play
// four steps round and round. Shift + pad ends the lane; the page then has to show a lane shorter
// than sixteen as one, say which eight steps the pads are, and let the cursor stand past the end.
test('LIVE draws a lane shorter than sixteen: the places past its end empty, the pads\' half marked', async () => {
  const p = await page();
  const steps = Array.from({ length: 4 }, () => ({ velocity: 100, octave: 0, ratchet: 1, chance: 100 }));
  const drawn = (cursor) => {
    p.call('set_live', livePayload({ part: 'Pluck', arpOn: true, mode: 0, stepsPerBeat: 4, gate: 50, lane: true, steps,
                                     cursor, playing: 1, tempo: 120, zones: [{ name: 'Pluck', keyLow: 0, keyHigh: 127 }], focused: 0 }));
    const calls = p.draw();
    return { texts: said(calls), rects: calls.filter((c) => c.kind === 'rect') };
  };

  let { texts, rects } = drawn(2);
  assert.ok(texts.includes('3 / 4'), 'the step picked, of the four there are');
  assert.equal(rects.filter((c) => c.w === 3 && c.h === 3).length, 4, 'a ratchet dot for each of the four steps and no more');
  assert.equal(rects.filter((c) => c.y === 90 && c.h === 2 && c.w === 5).length, 12, 'the twelve places past the end, a short mark each');
  assert.deepEqual(rects.filter((c) => c.y === 30 && c.w === 2 && c.h === 90).map((c) => c.x), [8 + 4 * 29 - 2],
    'and a bar after the fourth step: where the lane ends and goes round');
  assert.deepEqual(rects.filter((c) => c.y === 121 && c.h === 2).map((c) => [c.x, c.w]), [[8, 230]],
    'a line under the first eight: the steps the pads are');
  assert.ok(texts.includes('BLUE B1-B8: STEPS 1-8     DRUM PADS: RACK ASSIGNMENTS'));
  assert.ok(texts.includes('100') && texts.includes('x1'), 'the cells of a step that is there');

  ({ texts, rects } = drawn(10));         // E1 has walked past the end, into the second half
  assert.ok(texts.includes('11 / 4'), 'the cursor stands past the end, and the page says where');
  assert.ok(!texts.includes('x1') && texts.filter((t) => t === '-').length === 4,
    'there is no step there: its four cells are dashes');
  assert.deepEqual(rects.filter((c) => c.y === 121 && c.h === 2).map((c) => [c.x, c.w]), [[8 + 8 * 29, 230]],
    'and the line is under the second eight');
  assert.ok(texts.includes('BLUE B1-B8: STEPS 9-16     DRUM PADS: RACK ASSIGNMENTS'));
  assert.ok(rects.some((c) => c.x === 8 + 10 * 29 && c.y === 30 && c.w === 27 && c.h === 90), 'the cursor\'s place is still lit');
  p.close();
});

test('all live skins retain real control values and switching back restores Classic', async () => {
  const names = JSON.parse(fs.readFileSync(new URL('../../../tools/ctrl49/live_skin_names.json', import.meta.url)));
  const p = await page();
  try {
    p.call('set_labels', rackLabelPayload('Filter', SLOTS));
    p.call('set_values', rackStatePayload(0, SLOTS, { number: 2, count: 5 }));
    for (let id = 1; id < names.length; id++) {
      p.call('set_skin', [id]);
      const calls = p.draw();
      assert.ok(said(calls).includes('Cutoff   2.40 kHz'), names[id]);
      assert.ok(said(calls).includes('PAGE 2 / 5'), names[id]);
      if (names[id] === 'Neon Glass') {
        assert.ok(calls.some(c => c.id === 0x0241 && c.sw === 480 && c.sh === 272));
        const knobs = calls.filter(c => c.id === 0x0241 && c.sw === 80);
        assert.equal(knobs.length, 8);
        assert.deepEqual(knobs.map(k => k.y), [40,40,40,40,154,154,154,154]);
        const frame = Math.round(88 * 23 / 127);
        assert.equal(knobs[0].sx, frame % 6 * 80);
        assert.equal(knobs[0].sy, 272 + Math.floor(frame / 6) * 80);
        p.call('set_values', rackStatePayload(4, SLOTS, { number: 2, count: 5 }));
        assert.ok(said(p.draw()).includes('Mix   100'));
        p.call('set_values', rackStatePayload(0, SLOTS, { number: 2, count: 5 }));
        continue;
      }
      const knob = calls.find(c => c.id === 0x0221);
      assert.equal(knob.sy, (id - 1) * 44);
      assert.equal(knob.sx, Math.round(88 * 15 / 127) * 44);
    }
    p.call('set_skin', [0]);
    assert.equal(frameOf(p.draw(), 0), 88);
    assert.equal(p.asked(), 0);
  } finally {
    p.close();
  }
});

test('every theme separates the LIVE edit cursor, transport playhead and melody rest', async () => {
  const p = await page();
  const names = JSON.parse(fs.readFileSync(new URL('../../../tools/ctrl49/live_skin_names.json', import.meta.url)));
  const steps = Array.from({ length: 12 }, () => ({ velocity: 1, ratchet: 2, chance: 75, tie: true }));
  for (let id = 1; id < names.length; id++) {
    p.call('set_skin', [id]);
    p.call('set_live', livePayload({ steps, arpOn: true, mode: 7, cursor: 8, playing: 2, melody: [12,-1,19], semitoneRows: true }));
    const calls = p.draw();
    const texts = said(calls);
    assert.ok(texts.includes('9 / 12') && texts.includes('REST') && texts.includes('+7') && texts.includes('x2'), names[id]);
    assert.ok(calls.some(c => c.x === 8 + 29 * 8 && c.y === 30 && c.w === 27 && c.h === 1), 'selected step');
    assert.ok(calls.some(c => c.x === 10 + 29 * 2 && c.y === 116 && c.h === 3), 'playing step');
    assert.ok(texts.includes('BLUE B1-B8: STEPS 9-16     DRUM PADS: RACK ASSIGNMENTS'));
    p.call('set_meters', metersPayload({ parts: [{ name: 'Bass', volume: 1 }], masterVolume: 1 }));
    assert.equal(p.draw().filter(c => c.sw === 34 && c.sh === 40).length, 2);
  }
  p.close();
});

test('ADSR requires four resolved bindings and survives a page rename; a regular page resets the layout', async () => {
  const p = await page();
  const bindings = ['A','D','S','R'].map((name,i) => slot(name, i * 40, name + ' value'));
  p.call('set_labels', rackLabelPayload('Amp 2', bindings));
  p.call('set_values', rackStatePayload(0, bindings, { number: 2, count: 2, envelopeLayout: true }));
  assert.ok(said(p.draw()).includes('RELEASE') && said(p.draw()).includes('R value'));
  p.call('set_labels', rackLabelPayload('Amp 2', bindings.slice(0,3)));
  assert.ok(said(p.draw()).some(t => t.includes('Assign Attack')));
  p.call('set_values', rackStatePayload(0, bindings, { number: 1, count: 2 }));
  assert.ok(!said(p.draw()).includes('RELEASE'));
  p.close();
});

test('rack screen draws separate rows and presets for two instances of the same instrument', async () => {
  const p = await page();
  try {
    const strings = ['RACK', '2 / 2', '01  TyrellN6', 'Lifeform Lead', '02  TyrellN6', 'Bass'];
    p.call('set_rack', [1, 2, ...strings.flatMap(s => [s.length, ...Buffer.from(s)])]);
    const texts = said(p.draw());
    for (const value of strings) assert.ok(texts.includes(value));
  } finally { p.close(); }
});

test('preset screen identifies the part and distinguishes loaded from highlighted', async () => {
  const p = await page();
  try {
    const strings = ['PRESETS  02  TyrellN6', '2 / 2', '80s Polypad', 'Loaded', 'Lifeform Lead', '', 'Categories > Keys > Synth'];
    p.call('set_skin', [4]);
    p.call('set_presets', [1, 2, ...strings.flatMap(s => [s.length, ...Buffer.from(s)])]);
    const texts = said(p.draw());
    for (const value of strings.filter(Boolean)) assert.ok(texts.includes(value));
    assert.ok(texts.some(s => s.includes('BROWSE: MENU')));
  } finally { p.close(); }
});

test('Practice draws the next notes, loop range and last run on the controller', async () => {
  const p = await page();
  try {
    const labels = ['70%', '6', '12', '1', '85%', 'Bar 7   Test song', 'C4 E4', '92% right'];
    p.call('set_practice', rackLabelPayload('PRACTICE / WAIT', labels.map(label => ({label,assigned:true,resolved:true}))));
    const text = p.draw().filter(call=>call.kind==='text').map(call=>call.text);
    for (const label of ['C4','E4','70%','92% right','COUNT-IN']) assert.ok(text.includes(label),label);
  } finally { p.close(); }
});

test('Line check shows the physical connection, clip status and main output confirmation',async()=>{
  const p=await page();
  try {
    const labels=['1/4','Input','Vocal mic','Clip','0 dBFS','CLIPPED','Press IDENT again for MAIN','2 passed'];
    p.call('set_linecheck',rackLabelPayload('LINE CHECK',labels.map(label=>({label,assigned:true,resolved:true}))));
    const text=p.draw().filter(c=>c.kind==='text').map(c=>c.text);
    for (const label of labels) assert.ok(text.includes(label),label);
  } finally {p.close();}
});

test('Chain NOTES draws the selected pitch, the sounding key and all eight editing controls',async()=>{
  const p=await page();
  try {
    const labels=['Step|2','Note|124','Scroll|104','Follow|key','Swing|0%','Feel|straight','Length|16','Scale lock|Off'];
    const header=rackLabelPayload('SEQ NOTES',labels.map(label=>({label,assigned:true,resolved:true})));
    const rows=Array.from({length:16},()=>[124,100,100,10,1,0]).flat();
    p.call('set_chain',[...header,1,104,2,...rows,...Array.from({length:24},(_,i)=>+(i===20))]);
    const drawn=p.draw();
    for(const word of ['SEQ NOTES','124','Scale lock']) assert.ok(drawn.some(d=>d.text===word),word);
    assert.ok(drawn.some(d=>d.kind==='rect' && d.x===4 && d.y===49 && d.h===4),'sounding side keyboard key');
  } finally {p.close();}
});

// --- The splash plays in --------------------------------------------------------------------------
// While the keyboard loads, the session sends set_intro with a frame number 20 times a second
// (Ctrl49Session, playIntro). The emblem fades in, then the solid ST in the middle of the wordmark,
// then HO and AGE either side of it, then the caption and the bar.

const ORANGE = 0xFFFF9408, BACKGROUND = 0xFF07090D;
const span = (name) => {
  const m = source.match(new RegExp(`^local INTRO_${name}\\s*=\\s*\\{\\s*(\\d+),\\s*(\\d+)\\s*\\}`, 'm'));
  return [Number(m[1]), Number(m[2])];
};
const middle = ([from, to]) => Math.floor((from + to) / 2);
const logoParts = (calls) => calls.filter((c) => c.kind === 'image' && c.id === LOGO_DECODED && c.sy < SYMBOL_ROW);
const fading = (calls) => logoParts(calls).filter((c) => c.c !== ORANGE);
const red = (colour) => (colour >>> 16) & 0xff;
const crop = (c) => [c.sx, c.sy, c.sw, c.sh];

async function splash() {
  const p = await page();
  p.call('set_mode', [0]);
  return { ...p, frame: (n) => { p.call('set_intro', [n >> 8, n & 0xff]); return p.draw(); } };
}

// The intro's three parts, as the page draws them: each one's crops are the ones still fading
// half way through its step.
async function partsAsDrawn() {
  const p = await splash();
  try {
    return { emblem: fading(p.frame(middle(span('EMBLEM')))).map(crop), st: fading(p.frame(middle(span('ST')))).map(crop),
             sides: fading(p.frame(middle(span('SIDES')))).map(crop) };
  } finally { p.close(); }
}

test('the splash plays in: the emblem, then ST in the middle, then HO and AGE, then the caption', async () => {
  const p = await splash();
  try {
    const first = p.frame(0);
    assert.equal(logoParts(first).length, 0, 'frame 0 is the background and nothing on it');
    assert.deepEqual(said(first), [], 'and no caption yet');

    const emblem = p.frame(middle(span('EMBLEM')));
    assert.ok(fading(emblem).length > 0 && fading(emblem).length === logoParts(emblem).length, 'the emblem fades in on its own');
    assert.ok(logoParts(emblem).every((c) => c.sx + c.sw <= 130), 'and it is the emblem, left of the wordmark');

    const st = p.frame(middle(span('ST')));
    assert.ok(logoParts(st).filter((c) => c.c === ORANGE).every((c) => c.sx + c.sw <= 130), 'the emblem is in');
    assert.ok(fading(st).length > 0 && fading(st).every((c) => c.sx >= 232 && c.sx + c.sw <= 313), 'then ST, the middle of the wordmark');

    const sides = p.frame(middle(span('SIDES')));
    assert.ok(fading(sides).some((c) => c.sx + c.sw <= 232) && fading(sides).some((c) => c.sx >= 304),
      'then HO and AGE, either side of it, together');
    assert.ok(fading(sides).every((c) => c.sx + c.sw <= 232 || c.sx >= 304), 'and only those');
    assert.deepEqual(said(sides), [], 'the caption waits for the letters');

    const done = p.frame(span('CAPTION')[1]);
    assert.ok(logoParts(done).length > 0 && logoParts(done).every((c) => c.c === ORANGE), 'at the end the whole logo is orange');
    assert.deepEqual(said(done), ['CTRL49 CONTROL SURFACE']);
    assert.equal(p.asked(), 0, 'the intro never asks the keyboard to redraw itself: the host clocks every frame');
  } finally { p.close(); }
});

test('a fade walks the tint from the background to the colour, a little further each frame', async () => {
  const p = await splash();
  try {
    const [from, to] = span('EMBLEM');
    let last = red(BACKGROUND);
    for (let f = from + 1; f < to; f++) {
      const colours = [...new Set(logoParts(p.frame(f)).map((c) => c.c))];
      assert.equal(colours.length, 1, `frame ${f}: the emblem is one colour`);
      assert.ok(red(colours[0]) > last && red(colours[0]) < red(ORANGE), `frame ${f}: brighter than the frame before, not yet orange`);
      assert.equal(colours[0] >>> 24, 0xff, `frame ${f}: an opaque colour, the only kind seen to tint on the keyboard`);
      last = red(colours[0]);
    }
  } finally { p.close(); }
});

test('a host that does not play the intro gets the whole splash at once', async () => {
  const p = await page();
  const played = await splash();
  try {
    p.call('set_mode', [0]);
    const still = p.draw();
    const end = played.frame(span('CAPTION')[1]);
    assert.deepEqual(logoParts(still).map(crop), logoParts(end).map(crop));
    assert.ok(logoParts(still).every((c) => c.c === ORANGE));
    assert.deepEqual(said(still), said(end));
  } finally { p.close(); played.close(); }
});

// hostage_logo.png's grey levels (an 8-bit palette PNG, as make_symbols.py writes it).
function logoGrey() {
  const png = fs.readFileSync(new URL('../../../tools/ctrl49/hostage_logo.png', import.meta.url));
  let width = 0, height = 0, palette = null;
  const idat = [];
  for (let at = 8; at < png.length;) {
    const length = png.readUInt32BE(at), type = png.toString('latin1', at + 4, at + 8);
    const data = png.subarray(at + 8, at + 8 + length);
    if (type === 'IHDR') {
      width = data.readUInt32BE(0); height = data.readUInt32BE(4);
      assert.deepEqual([data[8], data[9], data[12]], [8, 3, 0], 'an 8-bit palette PNG, not interlaced');
    }
    if (type === 'PLTE') palette = data;
    if (type === 'IDAT') idat.push(data);
    at += 12 + length;
  }
  const raw = inflateSync(Buffer.concat(idat));
  const index = new Uint8Array(width * height);
  for (let y = 0; y < height; y++) {
    const filter = raw[y * (width + 1)];
    for (let x = 0; x < width; x++) {
      const a = x > 0 ? index[y * width + x - 1] : 0, b = y > 0 ? index[(y - 1) * width + x] : 0;
      const c = x > 0 && y > 0 ? index[(y - 1) * width + x - 1] : 0;
      let p = 0;
      if (filter === 1) p = a;
      else if (filter === 2) p = b;
      else if (filter === 3) p = (a + b) >> 1;
      else if (filter === 4) {
        const pa = Math.abs(b - c), pb = Math.abs(a - c), pc = Math.abs(a + b - 2 * c);
        p = pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
      }
      index[y * width + x] = (raw[y * (width + 1) + 1 + x] + p) & 0xff;
    }
  }
  return { width, grey: (x, y) => palette[index[y * width + x] * 3] };
}

test("the intro's crops fit the logo: every lit pixel in one part, and no letter cut in two", async () => {
  const parts = await partsAsDrawn();
  const { width, grey } = logoGrey();
  const owner = new Map();
  for (const [name, crops] of Object.entries(parts))
    for (const [sx, sy, sw, sh] of crops)
      for (let x = sx; x < sx + sw; x++)
        for (let y = sy; y < sy + sh; y++) {
          assert.ok(!owner.has(y * width + x), `(${x}, ${y}) is in two crops`);
          owner.set(y * width + x, name);
        }

  const lit = (x, y) => x >= 0 && x < width && y >= 0 && y < SYMBOL_ROW && grey(x, y) > 0;
  const seen = new Set();
  let pixels = 0;
  for (let y = 0; y < SYMBOL_ROW; y++)
    for (let x = 0; x < width; x++) {
      if (!lit(x, y) || seen.has(y * width + x)) continue;
      // One stroke of the logo (8-connected): all of it must belong to the same part.
      const names = new Set(), stack = [[x, y]];
      seen.add(y * width + x);
      while (stack.length) {
        const [px, py] = stack.pop();
        pixels++;
        assert.ok(owner.has(py * width + px), `(${px}, ${py}) is lit and in no crop: it would never be drawn`);
        names.add(owner.get(py * width + px));
        for (let dx = -1; dx <= 1; dx++)
          for (let dy = -1; dy <= 1; dy++)
            if (lit(px + dx, py + dy) && !seen.has((py + dy) * width + px + dx)) {
              seen.add((py + dy) * width + px + dx);
              stack.push([px + dx, py + dy]);
            }
      }
      assert.equal(names.size, 1, `the stroke at (${x}, ${y}) is split between ${[...names].join(' and ')}`);
    }
  assert.ok(pixels > 7000, `the whole logo was looked at (${pixels} lit pixels)`);
});
