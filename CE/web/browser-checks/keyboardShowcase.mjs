/**
 * The Components showcase's Keyboard panels (CE/panels/Components/Keyboard/, scripts/componentPanels.js),
 * opened as File > Open opens them and played in Preview. Each keyboard wears one built-in preset
 * (utils/keyboardPresets.js), and this holds what its caption promises:
 *
 *   - Travel: the demo plays the keys down and up; a dip draws its lip and shadow, each action at its
 *     own speed (Heavy action slow, Feather quick); a hand plays them too, and a click on the
 *     keyboard's edge plays nothing (it played note 0 before).
 *   - Light: a held key glows; a key let go fades over its afterglow; the light guide's lamps light;
 *     a rainbow lights each note its own colour, and velocity colour lights softer notes paler.
 *   - Notes in: Echo lights the keys for notes arriving on MIDI in; the demo plays a phrase and chords.
 *   - Words: a note's name rises from its key, a chord's over the keys.
 *   - Together: the power-on sweep and the scale reveal reach the keys one after another; a ripple
 *     runs out from the key pressed.
 *   - None of it sends: the demo and the echo light keys only.
 *   - And none of it on the editor's canvas.
 *
 *   node browser-checks/keyboardShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';

const SHOTS = process.argv[2] ?? '';
const SENDS = new Set(['triggerRawMidiAction', 'setDeviceParameter', 'compileParameterMessage', 'paramChanged', 'sendBulkDump', 'requestBulkDump']);
const kit = await boot({ width: 2000, height: 1200 });
const { page } = kit;
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const PANELS = new URL('../../panels/Components/Keyboard/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does, scripts trusted; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Keyboard ${name}.conspire`, PANELS);
  const text = readFileSync(path, 'utf8');
  const ids = await page.evaluate(async ({ text, path }) => {
    const { deserializePanel } = await window.__ceImport('/src/CE_Application/stores/panelModel.js');
    const { addPanel } = await window.__ceImport('/src/CE_Application/stores/panels.js');
    const panel = deserializePanel(text, path, null);
    addPanel(panel);
    return Object.fromEntries(panel.controls.map((c) => [c._children.Core.name, c._children.Core.id]));
  }, { text, path: decodeURIComponent(path.pathname) });
  await kit.settle(600);
  const trust = page.getByRole('button', { name: 'Enable scripts for this session' });
  if (await trust.count()) { await trust.first().click(); await kit.settle(500); }
  return ids;
}
const inPreview = (id) => `.preview-surface [data-control-id="${id}"]`;

/** Every `every` ms for `ms`, what each keyboard shows: keys down, lights, lamps, glows, its keys' animations. */
const sample = (ids, ms, every = 30) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      if (!el) return;
      const keys = [...el.querySelectorAll('[data-key]')];
      const lights = [...el.querySelectorAll('.kb-light')];
      out[i].push({
        t: Math.round(performance.now() - t0),
        at: performance.now(),
        down: keys.filter((k) => k.classList.contains('down')).map((k) => Number(k.dataset.key)),
        fading: lights.filter((l) => !l.classList.contains('on')).map((l) => Number(getComputedStyle(l).opacity)).filter((o) => o > 0.02 && o < 0.98).length,
        litFills: [...new Set(lights.filter((l) => l.classList.contains('on')).map((l) => l.getAttribute('fill')))],
        leds: el.querySelectorAll('.kb-led-lit.on').length,
        glow: el.querySelectorAll('.kb-glow rect').length,
        lips: el.querySelectorAll('.kb-lip').length,
        moving: keys.filter((k) => getComputedStyle(k).animationName !== 'none' || getComputedStyle(k.querySelector('rect')).animationName !== 'none').length,
        delays: keys.map((k) => getComputedStyle(k.querySelector('rect')).animationDelay),
        keyNotes: keys.map((k) => Number(k.dataset.key)),
      });
    });
    // Asked for every frame (20 ms or less), on each frame the page draws: a busy page runs a short
    // timer late, and a flash drawn between two late samples was not seen (CI, 2026-12-17).
    if (performance.now() - t0 >= ms) resolve(out);
    else if (every <= 20) requestAnimationFrame(snap);
    else setTimeout(snap, every);
  };
  snap();
}), { sels: ids.map(inPreview), ms, every });
const words = () => page.evaluate(() => [...document.querySelectorAll('.key-word')].map((w) => w.textContent.trim()));
const box = (id) => page.evaluate((sel) => { const r = document.querySelector(sel).getBoundingClientRect(); return { x: r.x, y: r.y, w: r.width, h: r.height }; }, inPreview(id));

try {
  await kit.fresh();

  // --- Travel --------------------------------------------------------------------------------------
  let ids = await open('Travel');
  await kit.preview(true);
  const travel = await sample([ids.Dip, ids.HeavyAction, ids.Feather], 2600, 30);
  await shot('kb-travel');
  check('Travel: the demo plays the keys down and up, a dip drawing its front lip and the shadow behind', () => {
    for (const run of travel) {
      assert.ok(run.some((s) => s.down.length) && run.some((s) => !s.down.length), 'down and up');
      assert.ok(run[0].lips > 20, 'a lip on every key');
    }
  });
  const action = await page.evaluate((sels) => sels.map((sel) => {
    // A key at rest: its lip comes up over the release time (one held goes down over the press time).
    const lip = document.querySelector(`${sel} .kb-key:not(.down) .kb-lip`);
    const held = document.querySelector(`${sel} .kb-key.down .kb-lip`);
    return [getComputedStyle(lip).transitionDuration, held ? getComputedStyle(held).transitionDuration : ''];
  }), [inPreview(ids.HeavyAction), inPreview(ids.Feather)]);
  check('Travel: each action at its own speed: Heavy action comes up slowly, Feather at once', () => {
    assert.deepEqual(action.map(([up]) => Math.round(parseFloat(up) * 1000)), [260, 40], action.join(' '));
  });
  // A hand plays too; a click on the keyboard's edge plays nothing.
  const dip = await box(ids.Dip);
  await page.mouse.move(dip.x + dip.w * 0.92, dip.y + dip.h * 0.88);
  await page.mouse.down();
  const pressed = (await sample([ids.Dip], 120, 40))[0].at(-1).down;
  await page.mouse.up();
  // Pressed on the edge above the keys, and held there while it is read: before, this held note 0.
  await page.mouse.move(dip.x + dip.w / 2, dip.y + 2);
  await page.mouse.down();
  await page.waitForTimeout(80);
  const edge = await page.evaluate(async (id) => {
    const { panelPreviewSessions } = await window.__ceImport('/src/CE_Application/stores/interactionPreview.js');
    let held = null;
    panelPreviewSessions.subscribe((v) => { held = v?.[id]?.keyboardHeld ?? []; })();
    return held;
  }, ids.Dip);
  await page.mouse.up();
  check('Travel: a hand plays a key; a click on the keyboard\'s edge plays no note', () => {
    assert.ok(pressed.some((n) => n >= 69), `pressed ${pressed}`);
    assert.ok(!(edge ?? []).includes(-1) && !(edge ?? []).includes(0), `held after the edge: ${edge}`);
  });

  // --- Light ---------------------------------------------------------------------------------------
  // From here to Words no hand plays: only demos and an echo light keys, and nothing may go out.
  const handsOff = await kit.sent();
  ids = await open('Light');
  await kit.preview(true);
  const light = await sample([ids.HeldGlow, ids.Afterglow, ids.LightGuide, ids.Rainbow, ids.VelocityColour], 3200, 30);
  await shot('kb-light');
  check('Light: a held key glows; a key let go fades over its afterglow; the light guide\'s lamps light', () => {
    assert.ok(light[0].some((s) => s.glow > 0), 'a glow');
    assert.ok(light[1].some((s) => s.fading > 0), 'a key fading after it was let go');
    assert.ok(light[2].some((s) => s.leds > 0), 'a lamp lit');
  });
  check('Light: a rainbow lights each note its own colour; velocity lights softer notes paler', () => {
    const hues = new Set(light[3].flatMap((s) => s.litFills));
    assert.ok([...hues].every((f) => f.startsWith('hsl(')) && hues.size >= 3, [...hues].join(' '));
    const shades = new Set(light[4].flatMap((s) => s.litFills));
    assert.ok(shades.size >= 3, `${shades.size} shades: ${[...shades].join(' ')}`);
  });

  // --- Notes in ------------------------------------------------------------------------------------
  ids = await open('Notes in');
  await kit.preview(true);
  await page.evaluate(async () => {
    const { latestMidiInputMessage } = await window.__ceImport('/src/CE_Application/stores/deviceProfileStores.js');
    latestMidiInputMessage.set({ hex: '90 3C 64', messageType: 'midi', at: performance.now() });
  });
  const notes = await sample([ids.EchoMidiIn, ids.DemoPhrase, ids.DemoChords], 2400, 30);
  await page.evaluate(async () => {
    const { latestMidiInputMessage } = await window.__ceImport('/src/CE_Application/stores/deviceProfileStores.js');
    latestMidiInputMessage.set({ hex: '80 3C 00', messageType: 'midi', at: performance.now() });
  });
  await shot('kb-notes-in');
  check('Notes in: Echo lights C4 as it arrives on MIDI in; the demo plays a phrase and chords', () => {
    assert.ok(notes[0].some((s) => s.down.includes(60)), JSON.stringify(notes[0].at(-1).down));
    assert.ok(notes[1].some((s) => s.down.length === 1), 'a phrase, a note at a time');
    assert.ok(notes[2].some((s) => s.down.length === 3), 'chords, three at a time');
  });

  // --- Words ---------------------------------------------------------------------------------------
  ids = await open('Words');
  await kit.preview(true);
  const thrown = new Set();
  for (let k = 0; k < 40; k += 1) { for (const w of await words()) thrown.add(w); await page.waitForTimeout(90); }
  await shot('kb-words');
  check('Words: a note\'s name rises from its key, and a chord\'s over the keys', () => {
    assert.ok([...thrown].some((w) => /^[A-G][♯♭]?\d$/.test(w)), [...thrown].join(' '));
    assert.ok([...thrown].some((w) => /^[A-G][♯♭]?m?$/.test(w)), [...thrown].join(' '));
  });

  const quiet = (await kit.sent()).slice(handsOff.length).filter((name) => SENDS.has(name));
  check('the demos and the echo lit keys and sent nothing: no note, no parameter', () => assert.deepEqual(quiet, [], `sent: ${quiet.join(', ')}`));

  // --- Together ------------------------------------------------------------------------------------
  ids = await open('Together');
  const opening = sample([ids.PowerOnSweep, ids.ScaleReveal], 900, 40);
  await kit.preview(true);
  const together = (await opening).map((run) => run.filter((s) => s.keyNotes.length));
  await shot('kb-together');
  check('Together: the power-on sweep reaches every key, low to high; the scale reveal only the keys in the key', () => {
    const sweep = together[0].find((s) => s.moving > 20);
    assert.ok(sweep, 'the sweep plays on every key');
    const order = sweep.keyNotes.map((note, i) => [note, parseFloat(sweep.delays[i])]).sort((a, b) => a[0] - b[0]).map(([, d]) => d);
    assert.ok(order.every((d, i) => i === 0 || d >= order[i - 1]), `low to high: ${order.join(' ')}`);
    const reveal = together[1].find((s) => s.moving > 0);
    assert.ok(reveal && reveal.moving < reveal.keyNotes.length, `only the keys in A minor: ${reveal?.moving} of ${reveal?.keyNotes.length}`);
  });
  // This keyboard's Demo plays a phrase all the while, and each of its notes sets a ripple off from that
  // note: the key last gone down is what a ripple runs out from (KeyboardRenderer). On CI the press
  // landed on 60, aimed there, and the first ripple seen was the Demo's from 55, a busy runner having
  // taken the press late (2026-12-10). So the Demo is stopped and its last ripple let run out (26 ms a
  // key and 380 ms, about a second), and every ripple seen after the press runs out from the key the
  // press landed on, read as it lands.
  await kit.set(ids.Ripple, { 'Keyboard.demo': 'off' });
  await page.waitForTimeout(1500);
  const ripple = await box(ids.Ripple);
  await page.evaluate((sel) => {
    window.__cePressedKey = null;
    window.__cePressedAt = null;
    window.addEventListener('pointerdown', (e) => {
      const under = [...document.querySelectorAll(`${sel} [data-key]`)].filter((k) => {
        const r = k.getBoundingClientRect();
        return e.clientX >= r.left && e.clientX <= r.right && e.clientY >= r.top && e.clientY <= r.bottom;
      });
      window.__cePressedKey = under.length === 1 ? Number(under[0].dataset.key) : under.map((k) => Number(k.dataset.key));
      window.__cePressedAt = performance.now();
    }, { capture: true, once: true });
  }, inPreview(ids.Ripple));
  const rippling = sample([ids.Ripple], 700, 20);
  await page.mouse.click(ripple.x + ripple.w * 0.5, ripple.y + ripple.h * 0.85);
  const ripples = (await rippling)[0];
  const { pressedKey, pressedAt } = await page.evaluate(() => ({ pressedKey: window.__cePressedKey, pressedAt: window.__cePressedAt }));
  const origin = (s) => s.keyNotes.map((note, i) => [note, parseFloat(s.delays[i])]).reduce((a, b) => (b[1] < a[1] ? b : a))[0];
  const after = ripples.filter((s) => pressedAt != null && s.at >= pressedAt && s.moving > 20);
  check('Together: a ripple runs out from the key pressed', () => {
    assert.ok(after.length, 'it plays on every key');
    assert.ok(typeof pressedKey === 'number', `one key under the press: ${JSON.stringify(pressedKey)}`);
    assert.ok(after.every((s) => origin(s) === pressedKey), `from the key pressed, ${pressedKey}: ${[...new Set(after.map(origin))].join(' ')} first`);
  });

  // --- Not on the canvas ----------------------------------------------------------------------------
  await kit.preview(false);
  await page.waitForTimeout(300);
  const canvas = await page.evaluate(() => document.querySelectorAll('.canvas-surface .kb-key.down, .canvas-surface .kb-led-lit.on').length);
  check('In the editor\'s canvas the keyboards are drawn at rest: no demo plays', () => assert.equal(canvas, 0));

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('keyboardShowcase: all checks passed');
} finally {
  await kit.close();
}
