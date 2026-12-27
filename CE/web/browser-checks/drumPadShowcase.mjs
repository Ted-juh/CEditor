/**
 * The Components showcase's Drum Pads panels (CE/panels/Components/Drum Pads/, scripts/componentPanels.js),
 * opened as File > Open opens them and played in Preview. Each grid wears one built-in preset
 * (utils/drumPadPresets.js), and this holds what its caption promises, read from what the drawing says
 * (`data-drum-demo`: whether the Demo plays; per pad `data-drum-held`, `data-drum-heat`,
 * `data-drum-pressed`) and what it draws:
 *
 *   - Demo: each grid strikes a groove by itself; no note is sent while it does; a hand strikes a pad,
 *     its note is sent and the groove waits; two seconds on, it plays again; none of it on the editor's
 *     canvas.
 *   - Strike: a flash, a ring from where it was struck, a pad that sinks, light on the neighbours.
 *   - Light: as bright as it was struck, a glow after, heat that builds, a choked pad pinched out.
 *   - Roll: a roll's restrikes strobe, the Demo's and a hand's; a flam's ghost, the Demo's and a hand's.
 *   - Words: the names and the velocities thrown up, the header's last hit sliding in.
 *   - Attention: the whole grid moves; Look here when its script plays it.
 *   - Reduced motion: no Demo strikes a grid, and a held pad still shows how hard it was struck.
 *
 *   node browser-checks/drumPadShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { sampleFromMount } from './playFrames.mjs';
import { boot } from './behaviourKit.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2100, height: 1100 });
const { page } = kit;
await page.clock.install();
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const PANELS = new URL('../../panels/Components/Drum Pads/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };
const wait = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Drum Pads ${name}.conspire`, PANELS);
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
const onCanvas = (id) => `.panel-surface:not(.preview-surface) [data-control-id="${id}"]`;

/** Every `every` ms for `ms`, what each named grid draws. */
const sample = (ids, ms, every = 30, where = inPreview, minimum = 0) => page.evaluate(({ sels, ms, every, minimum }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      const svg = el?.querySelector('svg.drumpads');
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      const padOf = (node) => node.closest('g.drum-pad')?.dataset.pad ?? '';
      const opacity = (node) => Number(node.getAttribute('opacity') ?? 1);
      out[i].push({
        t: Math.round(performance.now() - t0),
        demo: svg.dataset.drumDemo === '1',
        held: all('g.drum-pad[data-drum-held="1"]').map((g) => g.dataset.pad),
        pressed: all('g.drum-pad[data-drum-pressed]').map((g) => g.dataset.pad),
        heat: Object.fromEntries(all('g.drum-pad[data-drum-heat]').map((g) => [g.dataset.pad, Number(g.dataset.drumHeat)])),
        flash: all('.drum-flash').map(padOf),
        ripples: all('.drum-ripple').map((c) => Number(c.getAttribute('r'))),
        splash: all('.drum-splash').map(padOf),
        velocity: all('.drum-velocity-light').map(opacity),
        glow: all('.drum-afterglow').map(padOf),
        snuff: all('.drum-snuff').map(padOf),
        strobe: all('.drum-roll-strobe').map(padOf),
        grace: all('.drum-grace').map(padOf),
        names: all('.drum-name-thrown').map((t) => t.textContent),
        numbers: all('.drum-velocity-thrown').map((t) => t.textContent),
        ticker: all('.drum-ticker, .drum-ticker-out').map((t) => t.textContent),
        head: svg.querySelector('.drum-head-last')?.textContent?.trim() ?? '',
        labels: Object.fromEntries(all('g.drum-pad').map((g) => [g.dataset.pad, g.querySelector('text')?.textContent ?? ''])),
        moving: el.getAnimations({ subtree: true }).filter((a) => a.playState === 'running').map((a) => a.animationName),
      });
    });
    // Asked for every frame (20 ms or less), on each frame the page draws: a busy page runs a short
    // timer late, and a flash drawn between two late samples was not seen (CI, 2026-12-17).
    // A busy editor can deliver fewer than six samples in 800 ms. Keep all
    // observations and bound the extra wait so a missing control still fails.
    const elapsed = performance.now() - t0;
    if (elapsed >= ms && (out.every(run => run.length >= minimum) || elapsed >= ms + 3000)) resolve(out);
    else if (every <= 20) requestAnimationFrame(snap);
    else setTimeout(snap, every);
  };
  snap();
}), { sels: ids.map(where), ms, every, minimum });

/** Where pad `col`,`row` of a four by four grid is (0,0 the top left; the GM kit's pad 1, the kick, is 0,3). */
async function padAt(id, col, row, { fx = 0.5, fy = 0.5 } = {}) {
  const b = await page.locator(inPreview(id)).first().boundingBox();
  const w = (b.width - 16 - 15) / 4;
  const h = (b.height - 38 - 15) / 4;
  return { x: b.x + 8 + col * (w + 5) + w * fx, y: b.y + 30 + row * (h + 5) + h * fy };
}
/** Strike a pad, holding it `hold` ms. */
async function strike(id, col, row, { hold = 60, fx, fy } = {}) {
  const at = await padAt(id, col, row, { fx, fy });
  await page.mouse.move(at.x, at.y);
  await page.mouse.down();
  await wait(hold);
  await page.mouse.up();
}
const noteOns = async () => (await kit.sent()).filter((m) => m.status === 0x90 && m.data2 > 0);
const union = (run, key) => new Set(run.flatMap((s) => s[key]));
const ONLY = String(process.env.DRUM_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Rock, ids.Breakbeat], 800, 60, onCanvas, 6);
    check('Nothing strikes a grid on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => !s.demo && !s.held.length), JSON.stringify(run.at(-1)));
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    const run = await sample([ids.Rock, ids.Breakbeat, ids.FourOnTheFloor], 3000, 25);
    await shot('drumpads-1-demo');
    const quiet = await noteOns();
    check('Demo: each grid strikes a groove by itself in Preview, the header naming what it strikes', () => {
      for (const r of run) {
        assert.ok(r.every((s) => s.demo), 'playing');
        assert.ok(union(r, 'held').size >= 4, `${[...union(r, 'held')].join(' ')} struck`);
        assert.ok(new Set(r.map((s) => s.head)).size >= 3, [...new Set(r.map((s) => s.head))].join(' | '));
      }
    });
    check('Demo: no note is sent while it does', () => assert.deepEqual(quiet, []));
    await strike(ids.Rock, 0, 3);
    await kit.settle(150);
    const after = await sample([ids.Rock], 1200, 60);
    const struck = await noteOns();
    check('Demo: a hand strikes the kick, its note is sent, and the groove waits', () => {
      assert.deepEqual(struck.map((m) => m.data1), [36]);
      assert.ok(after[0].every((s) => !s.demo), JSON.stringify(after[0].map((s) => s.demo)));
    });
    const back = await sample([ids.Rock], 1600, 60);
    check('Demo: two seconds after the last strike, it plays again', () => {
      assert.ok(back[0].some((s) => s.demo) && back[0].at(-1).demo);
    });
  }

  if (want('strike')) {
    ids = await open('Strike');
    await kit.preview(true);
    await kit.settle(400);
    const run = await sample([ids.Flash, ids.Ripple, ids.Press, ids.Splash], 2400, 20);
    await shot('drumpads-2-strike');
    check('Strike: a flash on the pad struck; a ring that spreads; the pad sinking; light on its neighbours', () => {
      assert.ok(run[0].some((s) => s.flash.length) && run[0].every((s) => s.flash.every((p) => p)), 'flashes');
      const radii = run[1].flatMap((s) => s.ripples);
      assert.ok(radii.length > 5 && Math.max(...radii) > Math.min(...radii) * 2, `rings ${radii.slice(0, 5).join(' ')}`);
      assert.ok(run[2].some((s) => s.pressed.length), 'sinks');
      const spilled = run[3].filter((s) => s.splash.some((p) => !s.held.includes(p)));
      assert.ok(spilled.length > 3, 'onto pads not struck');
    });
  }

  if (want('light')) {
    ids = await open('Light');
    const run = await sampleFromMount(kit, sample, [ids.VelocityLight, ids.Afterglow, ids.Heat, ids.ChokeSnuff], 3200);
    await shot('drumpads-3-light');
    check('Light: held pads as bright as they were struck; a glow after; heat that builds; a choked pad pinched out', () => {
      const shares = new Set(run[0].flatMap((s) => s.velocity.map((v) => v.toFixed(2))));
      assert.ok(shares.size >= 3, [...shares].join(' '));
      assert.ok(run[1].some((s) => s.glow.some((p) => !s.held.includes(p))), 'a glow on pads let go');
      const kick = run[2].map((s) => s.heat.p0 ?? 0);
      assert.ok(Math.max(...kick) > 0.5 && Math.max(...kick) > kick.find((v) => v > 0) + 0.2, `the kick warms: ${kick.filter((_, i) => i % 20 === 0).map((v) => v.toFixed(2)).join(' ')}`);
      assert.ok(Object.keys(run[2].at(-1).heat).length >= 3, 'others too');
      assert.ok(run[3].some((s) => s.snuff.includes('p10')), 'the open hat (pad 11) cut by the closed one');
    });
  }

  if (want('roll')) {
    ids = await open('Roll');
    await kit.wire();
    await kit.preview(true);
    await kit.settle(400);
    const run = await sample([ids.RollStrobe, ids.Flam], 4200, 15);
    check('Roll: the Demo\'s roll strobes; its flams draw a ghost before the hit', () => {
      assert.ok(run[0].filter((s) => s.strobe.length).length > 4, 'strobes');
      assert.ok(run[1].some((s) => s.grace.length), 'ghosts');
    });
    await kit.forgetSent();
    const rolling = sample([ids.RollStrobe], 1000, 15);
    await strike(ids.RollStrobe, 2, 2, { hold: 900 });
    const held = (await rolling)[0];
    const hats = (await noteOns()).filter((m) => m.data1 === 42);
    check('Roll: a hand holding the closed hat rolls it, each restrike sent and strobing', () => {
      assert.ok(hats.length >= 4, `${hats.length} hat notes`);
      assert.ok(held.filter((s) => s.strobe.includes('p6')).length > 3, 'strobes on the hat');
    });
    await kit.settle(2600);
    const flamming = sample([ids.Flam], 500, 10);
    await strike(ids.Flam, 1, 0, { fx: 0.08, fy: 0.92 });
    const flam = (await flamming)[0];
    await shot('drumpads-4-roll');
    check('Roll: a hand striking a pad\'s flam corner draws the ghost on that pad', () => {
      assert.ok(flam.some((s) => s.grace.includes('p13')), JSON.stringify(flam.filter((s) => s.grace.length).slice(0, 2)));
    });
  }

  if (want('words')) {
    ids = await open('Words');
    await kit.preview(true);
    await kit.settle(400);
    const run = await sample([ids.NameThrown, ids.VelocityThrown, ids.HeaderTicker], 3000, 20);
    await shot('drumpads-5-words');
    check('Words: the pads\' names and the velocities thrown up; the last hit sliding into the header', () => {
      const labels = new Set(Object.values(run[0][0].labels));
      const names = union(run[0], 'names');
      assert.ok(names.size >= 3 && [...names].every((n) => labels.has(n)), [...names].join(' '));
      const numbers = union(run[1], 'numbers');
      assert.ok(numbers.size >= 3 && [...numbers].every((n) => /^\d{1,3}$/.test(n) && Number(n) <= 127), [...numbers].join(' '));
      assert.ok(run[2].some((s) => s.ticker.length === 2), 'the new hit in, the last one out');
      assert.ok(new Set(run[2].flatMap((s) => s.ticker)).size >= 3);
    });
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole grid; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1).moving));
      assert.ok(attention.every((run) => run.every((s) => !s.demo && !s.held.length)), 'and nothing strikes them');
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Light');
    await kit.preview(true);
    const still = await sample([ids.VelocityLight, ids.Heat], 1500, 60);
    const at = await padAt(ids.VelocityLight, 1, 3, { fy: 0.9 });
    await page.mouse.move(at.x, at.y);
    await page.mouse.down();
    await kit.settle(150);
    const soft = await sample([ids.VelocityLight], 200, 50);
    await page.mouse.up();
    check('Reduced motion: no Demo strikes a grid, and a held pad still shows how hard it was struck', () => {
      for (const run of still) assert.ok(run.every((s) => !s.demo && !s.held.length && !s.flash.length));
      assert.ok(soft[0].every((s) => s.held.includes('p1') && s.velocity.length === 1 && s.velocity[0] < 0.6), JSON.stringify(soft[0][0]));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('drumPadShowcase: all checks passed');
} finally {
  await kit.close();
}
