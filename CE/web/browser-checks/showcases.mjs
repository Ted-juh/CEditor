/**
 * The showcase panels in the editor (CE/panels/Film Festival, Song Book, Mechanisms, Gallery and
 * Animated Synths; written by scripts/export-showcases.mjs). Each is opened as File > Open opens a
 * .conspire and played in Preview, and each kind of clock they show is held to what it does there:
 *
 *   - a film, a song, a mechanism and a gallery panel open and their opening scenes run, no error
 *   - Every Breath You Take: the pointer across the panel moves the eyes' scene
 *   - Blue Monday: the sequencer's bar plays while the transport runs, and not before
 *   - Gear Train: a drag on the Drive knob turns the gears' scene
 *   - Domino Run: its script waits behind the trust banner, and the marker that needs it says so;
 *     once enabled, the dominoes' marker plays the ball and the ball's the bell. The banner is a
 *     card over the canvas that folds to a chip and back, an Edit on Panel card stacks under it,
 *     and enabling the scripts moves nothing
 *   - the editor: a click that selects a control, which wraps the context bar to more rows, moves
 *     neither the panel nor the rail, at 100% and zoomed in past the canvas
 *   - Clockwork: once its script is enabled, each hand's scene is held at the time of day
 *   - JU-06A: a key lights while its note is held and goes back when it is let go, and stays back
 *     when another note comes
 *   - Subsequent 37: a note sends the pulse down the path; the note lamp is lit only while held
 *   - minilogue xd: once its script is enabled, the screen names a touched control and its choice,
 *     the scope shows that wave, and a program change rolls its number in
 *   - YC61: its rotors turn at the speeds it is set to and FAST ramps them up, and the organ wave a
 *     script draws on its screen shows (a control drawn on leaves the still ground)
 *
 *   node browser-checks/showcases.mjs
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';

const PANELS = join(import.meta.dirname, '../../panels');
const kit = await boot({ width: 1600, height: 1000 });
const { page } = kit;
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };

/** Open a showcase file as File > Open does, in Preview; its controls by name. */
async function open(folder, file) {
  await kit.preview(false);
  const text = readFileSync(join(PANELS, folder, `${file}.conspire`), 'utf8');
  const ids = await page.evaluate(async ({ text, path }) => {
    const { deserializePanel } = await window.__ceImport('/src/CE_Application/stores/panelModel.js');
    const { addPanel } = await window.__ceImport('/src/CE_Application/stores/panels.js');
    const { scriptTrace } = await window.__ceImport('/src/CE_Application/stores/scriptConsole.js');
    scriptTrace.set([]);
    const panel = deserializePanel(text, path, null);
    addPanel(panel);
    return Object.fromEntries(panel.controls.map((c) => [c._children.Core.name, c._children.Core.id]));
  }, { text, path: join(PANELS, folder, `${file}.conspire`) });
  await kit.settle(500);
  await kit.preview(true);
  await kit.settle(1200);
  return ids;
}
/** The animations on a control's box: name, delay in seconds, state. */
const anims = (id) => page.evaluate((id) => {
  const el = document.querySelector(`.panel-surface .canvas-control[data-control-id="${id}"]`);
  return el ? el.getAnimations().map((a) => ({ name: a.animationName, delay: a.effect?.getTiming?.().delay ?? 0, state: a.playState, time: a.currentTime })) : null;
}, id);
/** What the script console holds of a kind: 'error' unless told. */
const consoleSays = (kind = 'error') => page.evaluate(async (kind) => {
  const { scriptTrace } = await window.__ceImport('/src/CE_Application/stores/scriptConsole.js');
  let trace; scriptTrace.subscribe((v) => { trace = v; })();
  return (trace ?? []).filter((t) => t.kind === kind).map((t) => String(t.message ?? ''));
}, kind);
const errorsInConsole = () => consoleSays('error');
const surfaceRect = () => page.evaluate(() => {
  const r = document.querySelector('.panel-surface.preview-surface')?.getBoundingClientRect();
  return r ? { x: r.x, y: r.y, scale: r.width / 720 } : null;
});
const transport = (run) => page.evaluate(async (run) => {
  const { setTransportBpm, startTransport, stopTransport } = await window.__ceImport('/src/CE_Application/stores/transport.js');
  if (run) { setTransportBpm(120); startTransport(); } else stopTransport();
}, run);

try {
  // One of each collection opens and plays.
  for (const [folder, file, name] of [['Film Festival', 'The Shining', 'LeftDoor'], ['Song Book', 'Paint It Black', 'Pad1'], ['Mechanisms', 'Music Box', 'Key'], ['Gallery', 'Op Art', 'RingsMoving']]) {
    const before = kit.failures.length;
    const ids = await open(folder, file);
    const moving = await anims(ids[name]);
    const errors = await errorsInConsole();
    check(`${folder}: ${file} opens and its opening scene plays in Preview`, () => {
      assert.deepEqual(kit.failures.slice(before), []);
      assert.deepEqual(errors, []);
      assert.ok(moving?.some((a) => a.state === 'running'), `${name}: ${JSON.stringify(moving)}`);
    });
  }

  // The pointer across the panel moves the eyes.
  {
    const ids = await open('Song Book', 'Every Breath You Take');
    const at = await surfaceRect();
    await page.mouse.move(at.x + 40 * at.scale, at.y + 200 * at.scale, { steps: 4 });
    await kit.settle(500);
    const left = (await anims(ids.Iris1))?.[0]?.delay;
    await page.mouse.move(at.x + 680 * at.scale, at.y + 200 * at.scale, { steps: 8 });
    await kit.settle(700);
    const right = (await anims(ids.Iris1))?.[0]?.delay;
    check('Every Breath You Take: the eyes follow the pointer across the panel', () => {
      assert.ok(Number.isFinite(left) && Number.isFinite(right), `${left} ${right}`);
      assert.ok(-right > -left + 400, `the pointer to the right is further into the scene: ${left} -> ${right} ms`);
    });
    await page.mouse.move(5, 5);
  }

  // The sequencer plays with the transport.
  {
    const ids = await open('Song Book', 'Blue Monday');
    const lamp = ids.Lamp1_1;
    const still = await anims(lamp);
    await transport(true);
    await kit.settle(2600);
    const playing = await anims(lamp);
    await transport(false);
    check('Blue Monday: the bar plays while the transport runs, and not before', () => {
      assert.ok(!still?.length, `nothing on the first kick before Play: ${JSON.stringify(still)}`);
      assert.ok(playing?.length, `the first kick's lamp is played: ${JSON.stringify(playing)}`);
    });
  }

  // A hand on the Drive knob turns the train.
  {
    const ids = await open('Mechanisms', 'Gear Train');
    const before = (await anims(ids.Gear1))?.[0]?.delay;
    const at = await surfaceRect();
    const [x, y] = [at.x + 88 * at.scale, at.y + 342 * at.scale];
    await page.mouse.move(x, y);
    await page.mouse.down();
    await page.mouse.move(x, y - 40 * at.scale, { steps: 8 });
    await page.mouse.up();
    await kit.settle(700);
    const after = (await anims(ids.Gear1))?.[0]?.delay;
    check('Gear Train: dragging the Drive knob turns the gears\' scene', () => {
      assert.ok(Number.isFinite(before) && Number.isFinite(after), `${before} ${after}`);
      assert.ok(-after > -before + 50, `turned up, further into the scene: ${before} -> ${after} ms`);
    });
  }

  // The domino run's script waits for the trust banner, and then chains the scenes.
  {
    const ids = await open('Mechanisms', 'Domino Run');
    await kit.settle(2200);
    const banner = await page.locator('.script-trust').count();
    const waiting = await consoleSays('warn');
    const waitingErrors = await errorsInConsole();
    // The banner is a card over the canvas, not a row of the window. As a row it made the canvas
    // shorter, and enabling the scripts took it away: the canvas grew, centred the panel again and
    // moved it 26 pixels under the pointer that had pressed Enable.
    const place = () => page.evaluate(() => {
      const box = (el) => { const r = el?.getBoundingClientRect(); return r ? { x: r.x, y: r.y, w: r.width, h: r.height } : null; };
      return { panel: box(document.querySelector('.panel-surface')), canvas: box(document.querySelector('.canvas-area')),
        card: box(document.querySelector('.canvas-area aside.script-trust.card')),
        edit: box(document.querySelector('.canvas-area aside.set-edit.card')),
        row: document.querySelector('.trust-area')?.offsetHeight ?? null };
    });
    const paused = await place();
    await page.getByRole('button', { name: 'Hide the paused-scripts notice' }).click();
    await kit.settle(200);
    const folded = { chip: await page.getByRole('button', { name: 'Scripts paused' }).count(),
      enable: await page.getByRole('button', { name: 'Enable scripts for this session' }).count() };
    await page.getByRole('button', { name: 'Scripts paused' }).click();
    await kit.settle(200);
    // Edit on Panel was the same kind of row, and is the same kind of card: under this one.
    await page.evaluate(async () => {
      const { placeFamilyControlForEditing } = await window.__ceImport('/src/CE_Application/stores/setFromControl.js');
      placeFamilyControlForEditing('tolex', 'Knob');
    });
    await kit.settle(600);
    const both = await place();
    await page.getByRole('button', { name: 'Hide the Edit on Panel notice' }).click();
    await kit.settle(200);
    const editFolded = { chip: await page.getByRole('button', { name: 'Editing Knob' }).count(),
      apply: await page.getByRole('button', { name: 'Apply to Set' }).count() };
    await page.getByRole('button', { name: 'Editing Knob' }).click();
    await kit.settle(200);
    await page.getByRole('button', { name: 'Cancel', exact: true }).click();
    await kit.settle(600);
    const cancelled = await place();
    // What the ball and the bell play, seen on every frame from before the scripts are enabled: read
    // once 4 s later, a busy page had not yet started the roll, or had finished it ([] on 4x CPU
    // throttling). Kept until both have played or ten seconds have gone.
    const playing = page.evaluate(({ ball, ding }) => new Promise((resolve) => {
      const seen = { ball: [], ding: [] };
      const t0 = performance.now();
      const read = (id) => {
        const el = document.querySelector(`.panel-surface .canvas-control[data-control-id="${id}"]`);
        return el ? el.getAnimations().map((a) => ({ name: a.animationName, delay: a.effect?.getTiming?.().delay ?? 0, state: a.playState, time: a.currentTime })) : [];
      };
      const frame = () => {
        for (const [key, id] of [['ball', ball], ['ding', ding]]) {
          for (const a of read(id)) if (!seen[key].some((b) => b.name === a.name && b.state === a.state)) seen[key].push(a);
        }
        const done = seen.ball.some((a) => a.state === 'running' || a.time > 0) && seen.ding.length;
        if (done || performance.now() - t0 > 10000) resolve(seen); else requestAnimationFrame(frame);
      };
      frame();
    }), { ball: ids.Ball, ding: ids.Ding });
    await page.getByRole('button', { name: 'Enable scripts for this session' }).click();
    await kit.settle(2600);
    const enabled = await place();
    const inside = (box, canvas) => !!box && box.x >= canvas.x && box.y >= canvas.y && box.x + box.w <= canvas.x + canvas.w
      && box.y + box.h <= canvas.y + canvas.h;
    check('Domino Run: the trust banner is a card over the canvas, and enabling the scripts moves nothing', () => {
      assert.equal(paused.row, 0, 'the window\'s row stays empty while the canvas shows the card');
      assert.ok(inside(paused.card, paused.canvas), `inside the canvas: ${JSON.stringify(paused)}`);
      assert.deepEqual(folded, { chip: 1, enable: 0 }, 'the × folds it to a chip, scripts still paused');
      assert.equal(enabled.card, null, 'gone once enabled');
      for (const key of ['x', 'y', 'w', 'h']) {
        assert.ok(Math.abs(enabled.panel[key] - cancelled.panel[key]) < 0.5, `the panel stays put: ${JSON.stringify(cancelled.panel)} -> ${JSON.stringify(enabled.panel)}`);
        assert.ok(Math.abs(enabled.canvas[key] - cancelled.canvas[key]) < 0.5, `so does the canvas: ${JSON.stringify(cancelled.canvas)} -> ${JSON.stringify(enabled.canvas)}`);
      }
    });
    check('Domino Run: Edit on Panel is a card under the trust banner, folds to a chip, and goes with Cancel', () => {
      assert.equal(both.row, 0, 'the window\'s row stays empty');
      assert.ok(inside(both.card, both.canvas) && inside(both.edit, both.canvas), `both inside the canvas: ${JSON.stringify(both)}`);
      assert.ok(both.edit.y >= both.card.y + both.card.h, `one under the other: ${JSON.stringify(both)}`);
      assert.deepEqual(editFolded, { chip: 1, apply: 0 });
      assert.equal(cancelled.edit, null, 'Cancel ends it');
      assert.ok(cancelled.card, 'and the scripts are still paused');
    });
    const { ball, ding } = await playing;
    const errors = await errorsInConsole();
    check('Domino Run: its script waits behind the trust banner, and the marker that needs it says so', () => {
      assert.equal(banner, 1);
      assert.deepEqual(waiting.filter((m) => /scripts are paused/.test(m) && m.includes('"roll"')).length, 1, `said once: ${JSON.stringify(waiting)}`);
      assert.deepEqual(waitingErrors, [], 'no error: not "no script defines" for a script that is only waiting');
    });
    check('Domino Run: once enabled, the dominoes\' marker plays the ball, and the ball\'s the bell', () => {
      assert.ok(ball?.some((a) => a.state === 'running' || a.time > 0), `the ball rolls: ${JSON.stringify(ball)}`);
      assert.ok(ding?.length, `the bell rings: ${JSON.stringify(ding)}`);
      assert.deepEqual(errors, []);
    });
  }

  // Selecting a control moves nothing either. The context bar over the canvas wraps to more rows
  // with a control selected: in a 1366 window a toggle's Text facet takes four (33 -> 113 pixels).
  // Each pixel came off the canvas, so the click that selected a control moved the panel under the
  // pointer, by half the growth for a panel with room round it and all of it for one that filled
  // the canvas, and the rail's buttons with it. The canvas gives the growth back out of the space
  // above the panel, or scrolls by it when the panel overflows (editor/canvasStage.js).
  {
    await page.setViewportSize({ width: 1366, height: 768 });
    await kit.preview(false);
    const toggle = await page.evaluate(async () => {
      const { createPanel } = await window.__ceImport('/src/CE_Application/stores/panelModel.js');
      const { createControl } = await window.__ceImport('/src/CE_Application/models/componentTypes.js');
      const { addPanel } = await window.__ceImport('/src/CE_Application/stores/panels.js');
      const control = createControl('ToggleButton', { Core: { id: 'steady-toggle', name: 'Steady toggle', zIndex: 0 },
        Transform: { x: 60, y: 60, width: 120, height: 40 } });
      addPanel({ ...createPanel('Steady'), width: 600, height: 400, controls: [control] });
      return 'steady-toggle';
    });
    await kit.settle(800);
    const toggleName = 'Steady toggle';
    const zoomWas = await page.evaluate(async () => {
      const { editorZoom } = await window.__ceImport('/src/CE_Application/stores/panels.js');
      let value; editorZoom.subscribe((v) => { value = v; })();
      return value;
    });
    const where = () => page.evaluate(() => ({
      bar: document.querySelector('.context-bar-area').offsetHeight,
      panel: document.querySelector('.panel-surface').getBoundingClientRect().top,
      rail: document.querySelector('.icon-panel-area button').getBoundingClientRect().top,
      scroll: document.querySelector('.canvas-viewport').scrollTop,
    }));
    const steady = async (zoom) => {
      await page.evaluate(async (zoom) => {
        const { editorZoom, clearSelection } = await window.__ceImport('/src/CE_Application/stores/panels.js');
        clearSelection();
        editorZoom.set(zoom);
      }, zoom);
      await kit.settle(600);
      const seen = [await where()];
      const at = await kit.box(toggle);
      await page.mouse.click(at.x + Math.min(30, at.w / 2), at.y + Math.min(15, at.h / 2));
      await kit.settle(300);
      await page.locator('.facet-tab[aria-label="Text"]').click();
      await kit.settle(200);
      seen.push({ ...(await where()), selected: await page.locator('.context-bar .name-field').inputValue() });
      await page.locator('.facet-tab[aria-label="Fill"]').click();
      await kit.settle(200);
      seen.push(await where());
      await page.evaluate(async () => (await window.__ceImport('/src/CE_Application/stores/panels.js')).clearSelection());
      await kit.settle(300);
      seen.push(await where());
      return seen;
    };
    const roomy = await steady(100);
    const overflowing = await steady(300);
    await page.evaluate(async (zoom) => (await window.__ceImport('/src/CE_Application/stores/panels.js')).editorZoom.set(zoom), zoomWas);
    await page.setViewportSize({ width: 1600, height: 1000 });
    await kit.settle(300);
    for (const [label, seen] of [['with room round it', roomy], ['overflowing the canvas', overflowing]]) {
      check(`The editor: a click that selects a control leaves a panel ${label} where it was, and the rail`, () => {
        assert.equal(seen[1].selected, toggleName, `the click selected the toggle: ${JSON.stringify(seen)}`);
        assert.ok(seen[1].bar >= seen[0].bar + 50, `the bar grew by rows: ${JSON.stringify(seen)}`);
        for (const s of seen) {
          assert.ok(Math.abs(s.panel - seen[0].panel) < 0.5, `the panel stays put: ${JSON.stringify(seen)}`);
          assert.ok(Math.abs(s.rail - seen[0].rail) < 0.5, `so do the rail's buttons: ${JSON.stringify(seen)}`);
        }
        assert.equal(seen.at(-1).scroll, seen[0].scroll, 'and the canvas is scrolled where it was');
      });
    }
    check('The editor: a panel overflowing the canvas is held by scrolling, one with room by the space above it', () => {
      assert.ok(overflowing[1].scroll > overflowing[0].scroll, `scrolled: ${JSON.stringify(overflowing)}`);
      assert.equal(roomy[1].scroll, roomy[0].scroll, `not scrolled: ${JSON.stringify(roomy)}`);
    });
  }

  // The clock's script holds each hand at the time.
  {
    const ids = await open('Mechanisms', 'Clockwork');
    if (await page.locator('.script-trust').count()) await page.getByRole('button', { name: 'Enable scripts for this session' }).click();
    await kit.settle(1600);
    const seconds = await page.evaluate(() => new Date().getSeconds());
    const hand = (await anims(ids.SecondHand))?.[0];
    const minute = (await anims(ids.MinuteHand))?.[0];
    check('Clockwork: once its script is enabled, each hand\'s scene is held at the time of day', () => {
      assert.equal(hand?.state, 'paused', JSON.stringify(hand));
      const at = (-hand.delay / 1000) * 60;
      assert.ok(Math.abs(at - seconds) <= 2 || Math.abs(at - seconds) >= 58, `the second hand at ${at.toFixed(1)} s, the clock at ${seconds} s`);
      assert.equal(minute?.state, 'paused', JSON.stringify(minute));
    });
  }
  // The Animated Synths: MIDI in, a hand on a bound knob and the minilogue's screen script.
  const midiIn = (hex) => page.evaluate(async (hex) => {
    const { latestMidiInputMessage } = await window.__ceImport('/src/CE_Application/stores/deviceProfileStores.js');
    latestMidiInputMessage.set({ hex, messageType: 'midi', at: performance.now() });
  }, hex);
  const paint = (id) => page.evaluate((id) => getComputedStyle(document.querySelector(`.panel-surface .canvas-control[data-control-id="${id}"] .control-content`)).backgroundColor, id);
  const words = (id) => page.evaluate((id) => document.querySelector(`.panel-surface .canvas-control[data-control-id="${id}"]`)?.innerText.trim(), id);
  {
    const ids = await open('Animated Synths', 'Roland JU-06A');
    const rest = await paint(ids.KeyC4);
    for (const note of ['39', '3C', '40']) await midiIn(`90 ${note} 64`);
    await kit.settle(300);
    const held = await paint(ids.KeyC4);
    for (const note of ['39', '3C', '40']) await midiIn(`80 ${note} 40`);
    await kit.settle(800);
    const letGo = await paint(ids.KeyC4);
    await midiIn('90 43 64');
    await kit.settle(300);
    const afterAnother = await paint(ids.KeyC4);
    const g4 = await paint(ids.KeyG4);
    await midiIn('80 43 40');
    check('JU-06A: a key lights while its note is held and goes back when it is let go', () => {
      assert.notEqual(held, rest, `lit: ${held}`);
      assert.equal(letGo, rest, `back to rest: ${letGo}`);
    });
    check('JU-06A: a key let go stays dark when another note comes (its two scenes, not the engine, decide)', () => {
      assert.equal(afterAnother, rest, `C4 after G4 was struck: ${afterAnother}`);
      assert.equal(g4, held, `G4 lit as C4 was: ${g4}`);
    });
  }
  {
    const ids = await open('Animated Synths', 'Moog Subsequent 37');
    const still = await anims(ids.Pulse1);
    const dark = await paint(ids.Gate);
    // Wait for the lamp to light and then finish fading back to its original colour.
    const waitForLamp = (lit) => page.waitForFunction(({ id, dark, lit }) => {
      const lamp = document.querySelector(`.panel-surface .canvas-control[data-control-id="${id}"] .control-content`);
      return lamp && (getComputedStyle(lamp).backgroundColor !== dark) === lit;
    }, { id: ids.Gate, dark, lit });
    await midiIn('90 30 64');
    await waitForLamp(true);
    const sent = await anims(ids.Pulse1);
    const lamp = await paint(ids.Gate);
    await midiIn('80 30 40');
    await waitForLamp(false);
    const out = await paint(ids.Gate);
    check('Subsequent 37: a note sends the pulse down the path, and the note lamp is lit only while it is held', () => {
      assert.ok(!still?.length, `nothing before a note: ${JSON.stringify(still)}`);
      assert.ok(sent?.some((a) => a.state === 'running'), `the pulse runs: ${JSON.stringify(sent)}`);
      assert.equal(out, dark);
      assert.notEqual(lamp, out, `${lamp} then ${out}`);
    });
  }
  {
    const ids = await open('Animated Synths', 'Korg minilogue xd');
    const banner = await page.locator('.script-trust').count();
    await page.getByRole('button', { name: 'Enable scripts for this session' }).click();
    await kit.settle(800);
    // As a hand turns it: VCO 1's WAVE half way, its middle choice.
    await page.evaluate(async (id) => {
      const { updatePanelPreviewSession } = await window.__ceImport('/src/CE_Application/stores/interactionPreview.js');
      updatePanelPreviewSession(id, { valueOverrideEnabled: true, valueOverride: 0.5 });
    }, ids.Vco1Wave);
    // Waited for, not paused for: the panel's script writes the screen and fades the scope in, and on
    // CI, three checks at once, 900 ms found the value's line still empty. Whatever it shows by 8 s is
    // what is checked.
    const scopeOf = () => page.evaluate((list) => list.map((id) => Number(getComputedStyle(document.querySelector(`.panel-surface .canvas-control[data-control-id="${id}"]`)).opacity)), [ids.ScopeSQR, ids.ScopeTRI, ids.ScopeSAW]);
    let named = [];
    let scope = [];
    for (const until = Date.now() + 8000; ;) {
      named = [await words(ids.ScreenName), await words(ids.ScreenValue)];
      scope = await scopeOf();
      if ((named[0] === 'VCO1 WAVE' && named[1] === 'TRI' && scope[1] > 0.9 && scope[0] < 0.1 && scope[2] < 0.1) || Date.now() > until) break;
      await page.waitForTimeout(100);
    }
    await midiIn('C0 29');
    let program = '';
    for (const until = Date.now() + 8000; ;) {
      program = await words(ids.ScreenProgram);
      if (program === 'PROGRAM 042' || Date.now() > until) break;
      await page.waitForTimeout(100);
    }
    const errors = await errorsInConsole();
    check('minilogue xd: once enabled, the screen names the touched control and its choice, and the scope shows that wave', () => {
      assert.equal(banner, 1);
      assert.deepEqual(named, ['VCO1 WAVE', 'TRI']);
      assert.ok(scope[1] > 0.9 && scope[0] < 0.1 && scope[2] < 0.1, `the triangle alone: ${scope}`);
    });
    check('minilogue xd: a program change rolls its number in', () => {
      assert.equal(program, 'PROGRAM 042');
      assert.deepEqual(errors, []);
    });
  }
  {
    const ids = await open('Animated Synths', 'Yamaha YC61');
    await page.getByRole('button', { name: 'Enable scripts for this session' }).click();
    await kit.settle(1500);
    const slow = await words(ids.HornRpm);
    const wave = await page.evaluate((id) => document.querySelectorAll(`.panel-surface .canvas-control[data-control-id="${id}"] polyline`).length, ids.Wave);
    // FAST, as a press on the speed switch writes it (the panel is wider than this window, so the
    // switch can be under the dock).
    await page.evaluate(async (id) => {
      const { updatePanelPreviewSession } = await window.__ceImport('/src/CE_Application/stores/interactionPreview.js');
      updatePanelPreviewSession(id, { valueOverrideEnabled: true, valueOverride: 'fast' });
    }, ids.SlowFast);
    await kit.settle(4000);
    const ramped = parseInt(await words(ids.HornRpm), 10);
    const errors = await errorsInConsole();
    check('YC61: the rotary speaker turns at the speeds the YC61 is set to, and FAST ramps the horn up to its own', () => {
      assert.equal(slow, '45 rpm', `slow, the horn's default: ${slow}`);
      assert.ok(ramped > 380 && ramped <= 414, `fast, ramping to its 413.8 rpm: ${ramped}`);
      assert.deepEqual(errors, []);
    });
    check('YC61: the organ wave is drawn on its screen, which leaves the still ground for it', () => {
      assert.ok(wave >= 2, `the sum and its parts are drawn: ${wave} lines`);
    });
  }
  if (kit.failures.length) throw new Error(`page errors: ${kit.failures.join('; ')}`);
  console.log('showcases: all checks passed');
} finally {
  await kit.close();
}
