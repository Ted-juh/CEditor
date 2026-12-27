/**
 * The Components showcase's Touch strip panels (CE/panels/Components/Touch strip/, scripts/componentPanels.js),
 * opened as File > Open opens them and played in Preview. Each strip wears one built-in preset
 * (utils/stripPresets.js), and this holds what its caption promises, read from what the drawing says
 * (`data-wheel-value`, `data-wheel-held`, `data-wheel-finger` on the strip's body) and what it draws:
 *
 *   - Demo: a finger landing at one place after another, and sliding along; nothing sent while it does; a
 *     real finger takes over, and a while after it lifts the Demo touches again; none of it on the canvas.
 *   - Touch: rings where a finger lands, its trail as it slides, a glow under it.
 *   - Light: the strip lit by how far it is from rest, a rail beside it, a ladder of LEDs.
 *   - Readout: the value as MIDI says it, the value thrown up as a finger lifts.
 *   - Attention: the whole strip moves; Look here when its script plays it.
 *   - Reduced motion: no Demo, no rings; the rail and the LEDs are there.
 *
 *   node browser-checks/stripShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2100, height: 1100 });
const { page } = kit;
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
const PANELS = new URL('../../panels/Components/Touch strip/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** The Labels attached to the open panel's controls: control id -> { what it shows: the Label's id }. */
let attached = {};

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Touch strip ${name}.conspire`, PANELS);
  const text = readFileSync(path, 'utf8');
  const opened = await page.evaluate(async ({ text, path }) => {
    const { deserializePanel } = await window.__ceImport('/src/CE_Application/stores/panelModel.js');
    const { addPanel } = await window.__ceImport('/src/CE_Application/stores/panels.js');
    const panel = deserializePanel(text, path, null);
    addPanel(panel);
    const shown = {};
    for (const c of panel.controls) {
      const t = c._children.Text;
      if (t?.shows && t?.showsControl) (shown[t.showsControl] ??= {})[t.shows] = c._children.Core.id;
    }
    return { ids: Object.fromEntries(panel.controls.map((c) => [c._children.Core.name, c._children.Core.id])), shown };
  }, { text, path: decodeURIComponent(path.pathname) });
  attached = opened.shown;
  const ids = opened.ids;
  await kit.settle(600);
  const trust = page.getByRole('button', { name: 'Enable scripts for this session' });
  if (await trust.count()) { await trust.first().click(); await kit.settle(500); }
  return ids;
}
const inPreview = (id) => `.preview-surface [data-control-id="${id}"]`;
const onCanvas = (id) => `.panel-surface:not(.preview-surface) [data-control-id="${id}"]`;

/** Every `every` ms for `ms`, what each named map draws. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, labels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      const svg = el?.querySelector('svg.ribbon');
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      const num = (n, a) => Number(n.getAttribute(a));
      const body = svg.querySelector('.wheel-body');
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        value: body?.dataset.wheelValue ?? '', held: body?.dataset.wheelHeld === '1', finger: body?.dataset.wheelFinger === '1',
        rings: all('.wheel-touch-ring').length, trail: all('.wheel-trail').length, glow: all('.wheel-touch-glow').length, hand: all('.wheel-finger').length,
        bend: svg.querySelector('.wheel-bend-light')?.getAttribute('opacity') ?? '', rail: Math.round(num(svg.querySelector('.wheel-rail') ?? svg, 'width')),
        leds: all('.wheel-led[data-lit="1"]').length, readout: (labels[i]?.value ? document.querySelector(labels[i].value)?.textContent.trim() : '') ?? '',
        thrown: all('.wheel-thrown').map((t) => t.textContent.trim()),
        moving: el.getAnimations({ subtree: true }).filter((a) => a.playState === 'running').map((a) => a.animationName),
      });
    });
    // Asked for every frame (20 ms or less), on each frame the page draws: a busy page runs a short
    // timer late, and a flash drawn between two late samples was not seen (CI, 2026-12-17).
    if (performance.now() - t0 >= ms) resolve(out);
    else if (every <= 20) requestAnimationFrame(snap);
    else setTimeout(snap, every);
  };
  snap();
}), { sels: ids.map(where), labels: ids.map((id) => Object.fromEntries(Object.entries(attached[id] ?? {}).map(([what, labelId]) => [what, where(labelId)]))), ms, every });

/** Press on a strip in Preview, slide a little, and lift (or not). */
async function drag(id, { release = true } = {}) {
  const b = await page.locator(`${inPreview(id)} svg.ribbon`).first().boundingBox();
  const x = b.x + b.width * 0.4;
  const y = b.y + b.height / 2;
  await page.mouse.move(x, y);
  await page.mouse.down();
  for (let i = 1; i <= 5; i += 1) { await page.mouse.move(x + i * 6, y); await wait(30); }
  if (release) await page.mouse.up();
}
const distinct = (run, key) => new Set(run.map((s) => JSON.stringify(s[key]))).size;
const ONLY = String(process.env.STRIP_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Tap, ids.Sweep], 800, 60, onCanvas);
    check('No Demo touches a strip on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => !s.finger && !s.hand) && distinct(run, 'value') === 1);
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    const run = await sample([ids.Tap, ids.Sweep], 7000, 30);
    await shot('strip-1-demo');
    const sent = await kit.sent();
    check('Demo: a finger landing at one place after another, lifting between', () => {
      const places = [...new Set(run[0].filter((s) => s.finger).map((s) => s.value))];
      assert.ok(places.length >= 5 && run[0].some((s) => s.hand) && run[0].some((s) => !s.finger), places.join(' '));
    });
    check('Demo: a finger sliding all the way along and back', () => {
      const values = run[1].map((s) => Number(s.value));
      assert.ok(run[1].every((s) => s.finger) && Math.max(...values) > 0.95 && Math.min(...values) < 0.05);
    });
    check('Demo: nothing is sent while it touches', () => assert.deepEqual(sent, []));
    await drag(ids.Tap, { release: false });
    const holding = await sample([ids.Tap], 300, 50);
    await kit.armHand();
    await page.mouse.up();
    const back = await sample([ids.Tap], 3600, 80);
    const handAt = await kit.lastHand();
    check('Demo: a real finger takes over, and a while after it lifts the Demo touches again', () => {
      assert.ok(holding[0].every((s) => s.held && !s.hand), JSON.stringify(holding[0][0]));
      assert.ok(back[0].filter((s) => s.at - handAt < 1300).every((s) => !s.hand) && back[0].some((s) => s.hand));
    });
  }

  if (want('touch')) {
    ids = await open('Touch');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.TouchRings, ids.Trail, ids.Glow], 5000, 20);
    await shot('strip-2-touch');
    const between = (r, key) => r.some((s) => s[key]) && r.some((s) => !s[key]);
    check('Touch: rings where a finger lands, and gone', () => assert.ok(between(run[0], 'rings')));
    check('Touch: the finger\'s trail as it slides', () => assert.ok(run[1].some((s) => s.trail >= 4)));
    check('Touch: a glow under the finger while it touches, not when it lifts', () => assert.ok(run[2].every((s) => (s.glow === 1) === s.finger) && between(run[2], 'glow')));
  }

  if (want('light')) {
    ids = await open('Light');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.BendLight, ids.FillRail, ids.LedLadder], 4000, 30);
    await shot('strip-3-light');
    check('Light: the strip lit the further it is from rest', () => assert.ok(distinct(run[0], 'bend') > 10));
    check('Light: a rail beside it, filled to the value', () => assert.ok(distinct(run[1], 'rail') > 10));
    check('Light: a ladder of LEDs lit to the value', () => assert.ok(new Set(run[2].map((s) => s.leds)).size >= 4));
  }

  if (want('readout')) {
    ids = await open('Readout');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.MidiValue, ids.ValuesThrown], 6000, 25);
    await shot('strip-4-readout');
    check('Readout: the value as MIDI says it, 0 to 127', () => {
      const values = run[0].map((s) => Number(s.readout));
      assert.ok(values.every((v) => Number.isInteger(v) && v >= 0 && v <= 127) && Math.max(...values) >= 120 && Math.min(...values) <= 8, run[0].slice(0, 5).map((s) => s.readout).join(' '));
    });
    check('Readout: the value thrown up as the finger lifts', () => assert.ok(run[1].some((s) => s.thrown.length) && run[1].some((s) => !s.thrown.length)));
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole strip; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1).moving));
      assert.ok(attention.every((run) => run.every((s) => !s.hand)));
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Touch');
    await kit.preview(true);
    const touch = await sample([ids.TouchRings], 1500, 60);
    ids = await open('Light');
    await kit.preview(true);
    const light = await sample([ids.FillRail, ids.LedLadder], 1000, 60);
    check('Reduced motion: no Demo, no rings; the rail and the LEDs are there', () => {
      assert.ok(touch[0].every((s) => !s.finger && !s.rings) && distinct(touch[0], 'value') === 1);
      assert.ok(light[0].every((s) => s.rail >= 0) && light[1].every((s) => s.leds >= 0) && light[0].length > 5);
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('stripShowcase: all checks passed');
} finally {
  await kit.close();
}
