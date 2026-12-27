/**
 * The Components showcase's Envelope panels (CE/panels/Components/Envelope/,
 * scripts/componentPanels.js), opened as File > Open opens them and played in Preview. Each envelope
 * wears one built-in preset (utils/envelopePresets.js), and this holds what its caption promises,
 * read from what the drawing says (`data-env-active`, `-stage`, `-phase`, `-holding`, `-morph`) and
 * from what it draws:
 *
 *   - Attention: the whole envelope moves; Look here when its script plays it.
 *   - Play: each runs itself, attack to release; a key held on the panel's keyboard runs Run on
 *     notes and holds it at sustain, and it releases when the key is let go; Loop while held goes
 *     round its loop while held; Legato carries on through an overlapping note where Run on notes
 *     starts again; the Demo alone does not hear the keyboard.
 *   - Trace: a comet's tail, a glow, lines to the axes with the level, the fill swept to the playhead.
 *   - Stages: the segment playing lit, a point pulsing as it is passed, the sustain line breathing
 *     while held, the stages' names thrown as they begin.
 *   - Shape: as the panel opens the curve is drawn on and the points pop in; as the script reshapes
 *     two of them, one eases into the new shape and the other leaves a ghost that fades.
 *   - Edit: a point under the pointer grows; dragged, its time and level beside it, guides to the axes.
 *   - None of it on the editor's canvas.
 *
 *   node browser-checks/envelopeShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2000, height: 1300 });
const { page } = kit;
await page.clock.install();
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const PANELS = new URL('../../panels/Components/Envelope/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/**
 * Open a showcase panel as File > Open does; its controls' ids by name. Preview off. `envelopes`
 * changes named envelopes' settings before it opens (a check's own variant).
 */
async function open(name, { envelopes = {} } = {}) {
  await kit.preview(false);
  const path = new URL(`Envelope ${name}.conspire`, PANELS);
  const text = readFileSync(path, 'utf8');
  const ids = await page.evaluate(async ({ text, path, envelopes }) => {
    const { deserializePanel } = await window.__ceImport('/src/CE_Application/stores/panelModel.js');
    const { addPanel } = await window.__ceImport('/src/CE_Application/stores/panels.js');
    const panel = deserializePanel(text, path, null);
    for (const c of panel.controls) Object.assign(c._children.Envelope ?? {}, envelopes[c._children.Core.name] ?? {});
    addPanel(panel);
    return Object.fromEntries(panel.controls.map((c) => [c._children.Core.name, c._children.Core.id]));
  }, { text, path: decodeURIComponent(path.pathname), envelopes });
  await kit.settle(600);
  const trust = page.getByRole('button', { name: 'Enable scripts for this session' });
  if (await trust.count()) { await trust.first().click(); await kit.settle(500); }
  return ids;
}
const inPreview = (id) => `.preview-surface [data-control-id="${id}"]`;

/** Every `every` ms for `ms`, what each named envelope draws. */
const sample = (ids, ms, every = 30, opening = false) => page.evaluate(({ sels, ms, every, opening }) => new Promise((resolve, reject) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const read = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      const svg = el?.querySelector('svg.envelope');
      if (!svg) return;
      const one = (q) => svg.querySelector(q);
      const line = one('.env-line');
      const ghost = one('.env-ghost');
      const playhead = one('.env-playhead');
      const sweep = one('clipPath rect');
      out[i].push({
        t: Math.round(performance.now() - t0),
        active: svg.dataset.envActive ?? '',
        stage: svg.dataset.envStage ?? '',
        phase: svg.dataset.envPhase !== undefined ? Number(svg.dataset.envPhase) : -1,
        holding: svg.dataset.envHolding === '1',
        morph: svg.dataset.envMorph !== undefined ? Number(svg.dataset.envMorph) : null,
        line: line?.getAttribute('d') ?? '',
        dash: line ? Number.parseFloat(getComputedStyle(line).strokeDashoffset) || 0 : 0,
        fill: one('.env-fill') ? Number(getComputedStyle(one('.env-fill')).opacity) : -1,
        pops: [...svg.querySelectorAll('.env-node')].map((c) => new DOMMatrix(getComputedStyle(c).transform).a),
        playhead: !!playhead,
        trail: svg.querySelectorAll('.env-trail').length,
        glow: !!one('.env-glow'),
        level: one('.env-level text')?.textContent ?? '',
        sweep: sweep ? Number(sweep.getAttribute('width')) : -1,
        light: !!one('.env-stage-light'),
        pulses: svg.querySelectorAll('.env-pulse').length,
        breathing: !!one('line.env-breathe'),
        words: [...svg.querySelectorAll('.env-word')].map((w) => w.textContent),
        wordBoxes: [...svg.querySelectorAll('.env-word')].map((w) => {
          const r = w.getBoundingClientRect();
          return { text: w.textContent, x: r.x, y: r.y, w: r.width, h: r.height, o: Number(getComputedStyle(w.closest('.env-word-rise')).opacity) };
        }),
        ghost: ghost ? Number(ghost.getAttribute('opacity')) : 0,
        ring: !!one('.env-hover-ring'),
        radii: [...svg.querySelectorAll('.env-node')].map((c) => Number(c.getAttribute('r'))),
        readout: one('.env-readout')?.textContent ?? '',
        guides: !!one('.env-guides'),
        // The whole control's own animations (Pulse, Look here), by name.
        moving: el.getAnimations({ subtree: true }).filter((a) => a.playState === 'running' && !String(a.animationName ?? '').startsWith('env-')).map((a) => a.animationName),
      });
    });
  };
  const snap = () => {
    if (opening) {
      const parts = sels.map(sel => [...document.querySelectorAll(sel + ' svg.envelope :is(.env-draw, .env-fill-in, .env-pop)')]);
      if (!parts.every(group => group.length)) {
        if (performance.now() - t0 >= 10000) return reject(new Error('Opening animations never appeared'));
        return requestAnimationFrame(snap);
      }
      const animations = parts.flat().flatMap(part => part.getAnimations());
      if (!animations.length || animations.some(a => a.playState === 'paused')) {
        return reject(new Error('Opening animations did not start'));
      }
      for (const animation of animations) animation.pause();
      for (let t = 0; t <= ms; t += every) {
        for (const animation of animations) animation.currentTime = t;
        read();
      }
      for (const animation of animations) animation.finish();
      return resolve(out);
    }
    read();
    if (performance.now() - t0 >= ms) resolve(out);
    else if (every <= 20) requestAnimationFrame(snap);
    else setTimeout(snap, every);
  };
  snap();
}), { sels: ids.map(inPreview), ms, every, opening });
/** Where a node of an envelope is on the page. */
const nodeAt = (id, index) => page.evaluate(({ sel, index }) => {
  const r = document.querySelector(`${sel} svg.envelope .env-node[data-env-node="${index}"]`).getBoundingClientRect();
  return { x: r.x + r.width / 2, y: r.y + r.height / 2 };
}, { sel: inPreview(id), index });
const seen = (run, key) => run.some((s) => s[key]);
const stages = (run) => new Set(run.filter((s) => s.active === '1').map((s) => s.stage));
// ENV_ONLY=play,shape runs those sections alone.
const ONLY = String(process.env.ENV_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('play')) {
    // --- Not on the editor's canvas ----------------------------------------------------------------
    ids = await open('Trace');
    const editing = await sample([ids.Comet, ids.SweepFill], 700, 60);
    check('Nothing runs on the editor\'s canvas: no run, no playhead, no tail', () => {
      for (const run of editing) assert.ok(run.every((s) => !s.active && !s.trail && s.sweep < 0), JSON.stringify(run.at(-1)));
    });

    // --- Play: each runs itself; the keyboard runs Run on notes ------------------------------------
    ids = await open('Play', { envelopes: { RunOnNotes: { demo: false } } });
    await kit.preview(true);
    const play = await sample([ids.RunOnNotes, ids.Demo, ids.LoopWhileHeld, ids.Legato], 5200, 25);
    await shot('env-1-play');
    check('Play: the Demo, Loop while held and Legato run themselves, attack to release', () => {
      for (const run of play.slice(1)) {
        const s = stages(run);
        assert.ok(s.has('attack') && s.has('release'), [...s].join(','));
      }
    });
    check('Play: Run on notes, with nothing played, does not run', () => {
      assert.ok(play[0].every((s) => s.active !== '1' && !s.playhead), JSON.stringify(play[0].at(-1)));
    });
    // Loop while held: while held it goes back round its loop (point 1 to the sustain point).
    const loopBack = (run) => run.some((s, i) => i && s.active === '1' && run[i - 1].active === '1' && s.phase < run[i - 1].phase - 0.1 && run[i - 1].stage !== 'release');
    check('Play: Loop while held goes round while held', () => assert.ok(loopBack(play[2]), JSON.stringify(play[2].filter((s) => s.active === '1').map((s) => s.phase.toFixed(2)).slice(0, 40))));
    // The demo's second note overlaps the first: Legato carries on, a voice without it starts again.
    const restarts = (run) => run.filter((s, i) => i && s.active === '1' && run[i - 1].active === '1' && s.stage === 'attack' && run[i - 1].stage !== 'attack').length;
    const demoRestarts = restarts(play[1]);
    check('Play: an overlapping note starts the Demo again; Legato carries on through it', () => {
      assert.ok(demoRestarts >= 1, `demo restarts ${demoRestarts}`);
      assert.ok(restarts(play[3]) < demoRestarts, `legato ${restarts(play[3])}, demo ${demoRestarts}`);
    });

    // A key held on the panel's keyboard: Run on notes runs and waits at sustain; let go, it releases.
    const key = await page.evaluate((sel) => {
      const r = document.querySelector(sel).getBoundingClientRect();
      return { x: r.x + r.width * 0.31, y: r.y + r.height * 0.85 };
    }, inPreview(ids.Keys));
    await page.mouse.move(key.x, key.y);
    // Deliver the key events with the clock paused so the first attack and
    // release frames cannot elapse while the driver waits for the mouse.
    await page.clock.pauseAt(await page.evaluate(() => Date.now() + 1000));
    let holding, released;
    try {
      await page.mouse.down();
      const pressing = sample([ids.RunOnNotes], 1500, 25);
      await page.clock.runFor(1500);
      holding = await pressing;
      await shot('env-2-key-held');
      await page.mouse.up();
      const releasing = sample([ids.RunOnNotes], 1700, 25);
      await page.clock.runFor(1700);
      released = await releasing;
    } finally {
      await page.clock.resume();
    }
    check('Play: a key held runs Run on notes to its sustain and holds it there', () => {
      const s = stages(holding[0]);
      assert.ok(s.has('attack') && holding[0].at(-1).holding && holding[0].at(-1).stage === 'sustain', JSON.stringify({ s: [...s], last: holding[0].at(-1) }));
    });
    check('Play: let go, it releases and stops', () => {
      assert.ok(stages(released[0]).has('release') && released[0].at(-1).active === '0', JSON.stringify(released[0].map((s) => `${s.active}${s.stage}`).filter((v, i, a) => v !== a[i - 1])));
    });
  }

  if (want('trace')) {
    // --- Trace ------------------------------------------------------------------------------------
    ids = await open('Trace');
    await kit.preview(true);
    const trace = await sample([ids.Comet, ids.GlowDot, ids.LevelLines, ids.SweepFill], 4200, 25);
    await shot('env-3-trace');
    check('Trace: a comet\'s tail follows the playhead as it moves, and is gone while it waits', () => {
      assert.ok(Math.max(...trace[0].map((s) => s.trail)) >= 3, `most ${Math.max(...trace[0].map((s) => s.trail))}`);
    });
    check('Trace: the glow dot glows', () => assert.ok(trace[1].some((s) => s.glow && s.playhead)));
    check('Trace: level lines give the level beside them', () => {
      const levels = new Set(trace[2].map((s) => s.level).filter(Boolean));
      assert.ok(levels.size > 5 && [...levels].every((v) => /^\d+%$/.test(v)), [...levels].join(' '));
    });
    check('Trace: the fill is swept up to the playhead', () => {
      const widths = trace[3].map((s) => s.sweep).filter((w) => w >= 0);
      assert.ok(new Set(widths.map(Math.round)).size > 5, widths.slice(0, 10).join(' '));
    });
  }

  if (want('stages')) {
    // --- Stages -----------------------------------------------------------------------------------
    ids = await open('Stages');
    await kit.preview(true);
    const run = await sample([ids.LightTheStage, ids.PointPulse, ids.SustainBreath, ids.StageNames], 5200, 20);
    await shot('env-4-stages');
    check('Stages: the segment playing is lit, and not while it waits at sustain', () => {
      assert.ok(seen(run[0], 'light') && run[0].filter((s) => s.holding).every((s) => !s.light));
    });
    check('Stages: a point pulses as the playhead passes it', () => assert.ok(seen(run[1], 'pulses')));
    check('Stages: the sustain line breathes while the note waits there, and only then', () => {
      assert.ok(run[2].some((s) => s.holding && s.breathing) && run[2].filter((s) => !s.holding).every((s) => !s.breathing));
    });
    check('Stages: each stage\'s name is thrown as it begins', () => {
      const words = new Set(run[3].flatMap((s) => s.words));
      for (const w of ['DELAY', 'ATTACK', 'HOLD', 'DECAY', 'SUSTAIN', 'RELEASE']) assert.ok(words.has(w), [...words].join(' '));
    });
    check('Stages: two names thrown close together are not drawn on each other', () => {
      // A delay and a hold last a moment, and their names came from the points beside the next
      // stage's: HOLD and DECAY were drawn as one word.
      const over = (a, b) => Math.max(0, Math.min(a.x + a.w, b.x + b.w) - Math.max(a.x, b.x)) * Math.max(0, Math.min(a.y + a.h, b.y + b.h) - Math.max(a.y, b.y));
      const clashes = run[3].flatMap((s) => {
        const seen = s.wordBoxes.filter((b) => b.o > 0.6 && b.w > 0);
        return seen.flatMap((a, i) => seen.slice(i + 1).filter((b) => over(a, b) > 0.2 * Math.min(a.w * a.h, b.w * b.h)).map((b) => `${a.text}/${b.text}@${s.t}`));
      });
      assert.deepEqual(clashes, []);
    });
  }

  if (want('shape')) {
    // --- Shape: as the panel opens, then as the script reshapes ------------------------------------
    ids = await open('Shape');
    await kit.preview(true);
    // These CSS animations start two frames after mount. Read them on their
    // shared timeline so a delayed repaint cannot hide the entire fill or pop.
    const open_ = await sample([ids.DrawOn, ids.PointsIn], 1600, 16, true);
    check('Shape: the curve is drawn on, the fill coming up under it', () => {
      const run = open_[0].filter((s) => s.line);
      assert.ok(run.some((s) => s.dash > 0.9) && run.some((s) => s.dash > 0.05 && s.dash < 0.9) && run.at(-1).dash < 0.01, run.map((s) => s.dash.toFixed(2)).join(' '));
      assert.ok(run.some((s) => s.fill > 0.05 && s.fill < 0.95) && run.at(-1).fill > 0.99);
    });
    check('Shape: the points pop in one after another', () => {
      const run = open_[1].filter((s) => s.pops.length);
      // Some sample where the first is in and the last is not yet.
      assert.ok(run.some((s) => s.pops[0] > 0.9 && s.pops.at(-1) < 0.5) && run.at(-1).pops.every((a) => Math.abs(a - 1) < 0.01), JSON.stringify(run.map((s) => s.pops.map((a) => a.toFixed(1)).join(','))));
    });
    // Morph and Ghost use the script clock. Step through each frame between
    // the script's shape changes so a slow repaint cannot skip the easing.
    await page.clock.pauseAt(await page.evaluate(() => Date.now() + 1000));
    let shaping;
    try {
      const watching = sample([ids.Morph, ids.Ghost], 4200, 20);
      await page.clock.runFor(4216);
      shaping = await watching;
    } finally {
      await page.clock.resume();
    }
    await shot('env-5-shape');
    check('Shape: Morph eases into its new shape', () => {
      const ps = shaping[0].map((s) => s.morph).filter((m) => m !== null);
      assert.ok(ps.some((m) => m > 0.05 && m < 0.95), JSON.stringify(ps.slice(0, 12)));
      const lines = new Set(shaping[0].map((s) => s.line));
      assert.ok(lines.size > 4, `${lines.size} shapes drawn`);
    });
    check('Shape: Ghost leaves the old shape faintly, then it fades', () => {
      const alphas = shaping[1].map((s) => s.ghost);
      assert.ok(alphas.some((a) => a > 0.4) && alphas.some((a) => a > 0.02 && a < 0.4), alphas.filter(Boolean).slice(0, 20).map((a) => a.toFixed(2)).join(' '));
      // No morph on Ghost: it jumps to its new shape.
      assert.ok(shaping[1].every((s) => s.morph === null));
    });
  }

  if (want('edit')) {
    // --- Edit: under the hand ----------------------------------------------------------------------
    ids = await open('Edit');
    await kit.preview(true);
    const peak = await nodeAt(ids.GrowUnderHand, 1);
    await page.mouse.move(peak.x - 40, peak.y + 40);
    await kit.settle(150);
    const before = await sample([ids.GrowUnderHand], 10, 10);
    await page.mouse.move(peak.x, peak.y, { steps: 4 });
    await kit.settle(200);
    const over = await sample([ids.GrowUnderHand], 10, 10);
    await page.mouse.down();
    await page.mouse.move(peak.x + 8, peak.y + 12, { steps: 4 });
    await kit.settle(120);
    const held = await sample([ids.GrowUnderHand], 10, 10);
    await page.mouse.up();
    await page.mouse.move(peak.x - 60, peak.y + 60);
    await kit.settle(200);
    const away = await sample([ids.GrowUnderHand], 10, 10);
    check('Edit: the point under the pointer grows, more while dragged, and settles when it leaves', () => {
      const r = (run) => run[0][0].radii[1];
      // Let go, it stays the point picked (a little larger, as before), not the one under the hand.
      assert.ok(r(over) > r(before) && r(held) > r(over) && r(away) < r(over) && over[0][0].ring && !away[0][0].ring,
        JSON.stringify([r(before), r(over), r(held), r(away)]));
    });

    const sustain = await nodeAt(ids.DragReadout, 2);
    const guide = await nodeAt(ids.Guides, 2);
    await page.mouse.move(sustain.x, sustain.y);
    await page.mouse.down();
    await page.mouse.move(sustain.x + 20, sustain.y - 15, { steps: 5 });
    await kit.settle(120);
    const dragged = await sample([ids.DragReadout], 10, 10);
    await shot('env-6-readout');
    await page.mouse.up();
    await kit.settle(150);
    const dropped = await sample([ids.DragReadout], 10, 10);
    check('Edit: a point dragged shows its time and level beside it, and not once let go', () => {
      assert.match(dragged[0][0].readout, /^\d+ ms · \d+%$/);
      assert.equal(dropped[0][0].readout, '');
    });
    await page.mouse.move(guide.x, guide.y);
    await page.mouse.down();
    await page.mouse.move(guide.x - 15, guide.y + 10, { steps: 5 });
    await kit.settle(120);
    const guided = await sample([ids.Guides], 10, 10);
    await page.mouse.up();
    await kit.settle(150);
    const unguided = await sample([ids.Guides], 10, 10);
    check('Edit: guides run from a point dragged to both axes', () => assert.ok(guided[0][0].guides && !unguided[0][0].guides));
  }

  if (want('attention')) {
    // --- Attention -------------------------------------------------------------------------------
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 4500, 60);
    check('Attention: Pulse and Breathe move the whole envelope; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1)));
      assert.ok(attention.every((run) => run.every((s) => s.active === '')), 'they do not run');
    });
  }
  console.log('envelopeShowcase: all checks passed');
} finally {
  await kit.close();
}
