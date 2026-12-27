/**
 * The Components showcase's Phrase panels (CE/panels/Components/Phrase/, scripts/componentPanels.js), opened
 * as File > Open opens them and played in Preview. Each phrase wears one built-in preset
 * (utils/phrasePresets.js), and this holds what its caption promises, read from what the drawing says
 * (`data-ph-demo`, `data-ph-held`, `data-ph-step`, `data-ph-notes`) and what it draws:
 *
 *   - Demo: a melody painted cell by cell by a hand of its own, and the pattern moved up and down the
 *     scale, on stopped phrases walking heads of their own; nothing played while they move; a hand
 *     painting the grid takes over, and two seconds after it lets go the Demo draws again; none of it on
 *     the editor's canvas.
 *   - Play: the playing column lit, each note flashing as it plays, the columns just played behind the
 *     head, each note's name thrown up.
 *   - Shape: the melody's contour, the sounding rows' labels lit, the bar lines flashing, velocities.
 *   - Attention: the whole grid moves; Look here when its script plays it.
 *   - Reduced motion: no Demo, no flash, no trail; the contour and the velocities are there.
 *
 *   node browser-checks/phraseShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';
import { installPageClock, sampleDemo } from './playFrames.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2100, height: 1100 });
const { page } = kit;
await installPageClock(page);
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
const PANELS = new URL('../../panels/Components/Phrase/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Phrase ${name}.conspire`, PANELS);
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

/** Every `every` ms for `ms`, what each named map draws. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      const svg = el?.querySelector('svg.phrase');
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      const num = (n, a) => Number(n.getAttribute(a));
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        demo: svg.dataset.phDemo, held: svg.dataset.phHeld === '1', step: Number(svg.dataset.phStep), notes: Number(svg.dataset.phNotes), shift: Number(svg.dataset.phShift),
        column: all('.phm-column').length, flash: all('.phm-flash').length, trail: all('.phm-trail').length,
        thrown: all('.phm-thrown').map((t) => t.textContent.trim()),
        contour: svg.querySelector('.phm-contour')?.getAttribute('points') ?? '',
        rows: all('.phm-row').length, bar: all('.phm-bar').length,
        velocity: all('.phm-velocity').map((r) => Math.round(num(r, 'height'))),
        hand: all('.phm-hand').length,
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
}), { sels: ids.map(where), ms, every });

/** Press on a phrase's grid in Preview (the centre of a cell near its middle: not the gap between two, which is nothing), and let go (or not). */
async function drag(id, { release = true } = {}) {
  const [x, y] = await page.evaluate((sel) => {
    const cells = [...document.querySelectorAll(`${sel} svg.phrase > rect[rx="2"]`)];
    const r = cells[Math.floor(cells.length / 2) + 3].getBoundingClientRect();
    return [r.x + r.width / 2, r.y + r.height / 2];
  }, inPreview(id));
  await page.mouse.move(x, y);
  await page.mouse.down();
  await wait(60);
  if (release) await page.mouse.up();
}
const distinct = (run, key) => new Set(run.map((s) => JSON.stringify(s[key]))).size;
const ONLY = String(process.env.PHRASE_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Compose, ids.Transpose], 800, 60, onCanvas);
    check('No Demo draws on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => s.demo === '' && s.step === -1 && !s.hand));
    });
    await kit.wire();
    const run = await sampleDemo(kit, sample, [ids.Compose, ids.Transpose], 7000);
    await shot('phrase-1-demo');
    const sent = await kit.sent();
    check('Demo: a melody painted cell by cell by a hand of its own, then played; heads of their own on stopped phrases', () => {
      const counts = run[0].map((s) => s.notes);
      assert.ok(run[0].every((s) => s.demo === 'compose') && run[0].some((s) => s.hand) && run[0].some((s) => !s.hand), 'painted by a hand');
      assert.ok(counts.some((c, i) => i > 0 && c > counts[i - 1]) && Math.max(...counts) >= 10, `painted a note at a time: ${[...new Set(counts)].join(' ')}`);
      assert.ok(run.every((r) => new Set(r.map((s) => s.step)).size > 8), 'a head walking');
    });
    check('Demo: the pattern moved up and down the scale', () => {
      assert.ok(run[1].every((s) => s.demo === 'transpose'));
      const shifts = [...new Set(run[1].map((s) => s.shift))];
      assert.ok(shifts.length >= 3 && shifts.includes(0) && Math.max(...shifts) >= 2, `moved a degree at a time: ${shifts.join(' ')}`);
    });
    check('Demo: nothing is played while it draws', () => assert.deepEqual(sent, []));
    await drag(ids.Compose, { release: false });
    const holding = await sample([ids.Compose], 300, 50);
    await kit.armHand();
    await page.mouse.up();
    const back = await sample([ids.Compose], 2800, 80);
    const handAt = await kit.lastHand();
    check('Demo: a hand painting the grid takes over, and two seconds after it lets go the Demo draws again', () => {
      assert.ok(holding[0].every((s) => s.held && s.demo === ''), JSON.stringify(holding[0][0]));
      assert.ok(back[0].filter((s) => s.at - handAt < 1500).every((s) => s.demo === '') && back[0].at(-1).demo === 'compose');
    });
  }

  if (want('play')) {
    ids = await open('Play');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.ColumnGlow, ids.NoteFlash, ids.Trail, ids.NoteThrown], 4000, 25);
    await shot('phrase-2-play');
    check('Play: the playing column lit and outlined as the head walks', () => assert.ok(run[0].every((s) => s.column === 1) && new Set(run[0].map((s) => s.step)).size > 10));
    check('Play: each note flashing as it plays, and not between', () => assert.ok(run[1].some((s) => s.flash) && run[1].some((s) => !s.flash)));
    check('Play: the columns just played lit behind the head', () => assert.ok(run[2].every((s) => s.trail === 3)));
    check('Play: each note\'s name thrown up as it plays', () => {
      const names = new Set(run[3].flatMap((s) => s.thrown));
      assert.ok(names.size >= 2 && [...names].every((n) => /^[A-G][#♯b♭]?-?\d$/.test(n)), [...names].join(' '));
    });
  }

  if (want('shape')) {
    ids = await open('Shape');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Contour, ids.RowLight, ids.BarFlash, ids.Velocity], 4000, 25);
    await shot('phrase-3-shape');
    check('Shape: a line through the melody', () => assert.ok(run[0].every((s) => s.contour.split(' ').length >= 5)));
    check('Shape: the sounding rows\' labels lit, and not on a rest', () => assert.ok(run[1].some((s) => s.rows) && run[1].some((s) => !s.rows)));
    check('Shape: the bar line flashing as the head crosses it, and not between', () => assert.ok(run[2].some((s) => s.bar) && run[2].some((s) => !s.bar)));
    check('Shape: each note\'s velocity in its cell', () => assert.ok(run[3].every((s) => s.velocity.length >= 7 && new Set(s.velocity).size >= 2)));
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole grid; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1).moving));
      assert.ok(attention.every((run) => run.every((s) => s.demo === '')));
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Play');
    await kit.preview(true);
    const play = await sample([ids.NoteFlash, ids.Trail], 1500, 40);
    ids = await open('Shape');
    await kit.preview(true);
    const shape = await sample([ids.Contour, ids.Velocity], 1000, 60);
    ids = await open('Demo');
    await kit.preview(true);
    const demo = await sample([ids.Compose], 1000, 60);
    check('Reduced motion: no Demo, no flash, no trail; the contour and the velocities are there', () => {
      assert.ok(play[0].every((s) => !s.flash) && play[1].every((s) => !s.trail) && demo[0].every((s) => s.demo === ''));
      assert.ok(shape[0].every((s) => s.contour) && shape[1].every((s) => s.velocity.length >= 7));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('phraseShowcase: all checks passed');
} finally {
  await kit.close();
}
