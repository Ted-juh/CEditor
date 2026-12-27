/**
 * The Components showcase's Harmoniser panels (CE/panels/Components/Harmoniser/, scripts/componentPanels.js),
 * opened as File > Open opens them and played in Preview. Each harmoniser wears one built-in preset
 * (utils/harmoniserPresets.js), and this holds what its caption promises, read from what the drawing says
 * (`data-hm-demo`, `data-hm-held`, `data-hm-played`) and what it draws:
 *
 *   - Demo: a tune played by a hand of its own and harmonised, and the scale walked up and down; nothing
 *     sent while they play; a key pressed takes over, and two seconds after it is let go the Demo plays
 *     again; none of it on the editor's canvas.
 *   - Chord: the added notes blooming, arcs from the played key, the chord's name thrown, the intervals.
 *   - Keys: the sounding keys glowing, a chord let go fading, the note names.
 *   - Attention: the whole keyboard moves; Look here when its script plays it.
 *   - Reduced motion: no Demo, no bloom; arcs, intervals and names are there for a key played.
 *
 *   node browser-checks/harmoniserShowcase.mjs [screenshot-dir]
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
const PANELS = new URL('../../panels/Components/Harmoniser/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Harmoniser ${name}.conspire`, PANELS);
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
      const svg = el?.querySelector('svg.harmoniser');
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      const num = (n, a) => Number(n.getAttribute(a));
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        demo: svg.dataset.hmDemo, held: svg.dataset.hmHeld === '1', played: svg.dataset.hmPlayed,
        bloom: all('.hmm-bloom').length, arcs: all('.hmm-arc').length,
        thrown: all('.hmm-thrown').map((t) => t.textContent.trim()), intervals: all('.hmm-interval').map((t) => t.textContent.trim()),
        glow: all('.hmm-glow').length, release: all('.hmm-release').length, names: all('.hmm-name').map((t) => t.textContent.trim()),
        hand: all('.hmm-hand').length,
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

/** Press a white key near the middle of a harmoniser in Preview, and let go (or not). */
async function drag(id, { release = true } = {}) {
  const [x, y] = await page.evaluate((sel) => {
    const keys = [...document.querySelectorAll(`${sel} svg.harmoniser > rect[rx="2"]`)];
    const r = keys[Math.floor(keys.length / 2)].getBoundingClientRect();
    return [r.x + r.width / 2, r.y + r.height * 0.85];
  }, inPreview(id));
  await page.mouse.move(x, y);
  await page.mouse.down();
  await wait(60);
  if (release) await page.mouse.up();
}
const distinct = (run, key) => new Set(run.map((s) => JSON.stringify(s[key]))).size;
const ONLY = String(process.env.HARMONISER_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Melody, ids.Scale], 800, 60, onCanvas);
    check('No Demo plays on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => s.demo === '' && s.played === ''));
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    const run = await sample([ids.Melody, ids.Scale], 7000, 40);
    await shot('harmoniser-1-demo');
    const sent = await kit.sent();
    check('Demo: a tune played by a hand of its own, a breath between its notes', () => {
      assert.ok(run[0].every((s) => s.demo === 'melody') && new Set(run[0].map((s) => s.played).filter(Boolean)).size >= 4);
      assert.ok(run[0].some((s) => s.hand) && run[0].some((s) => s.played === ''), 'a hand, and breaths');
    });
    check('Demo: the scale walked up a degree at a time', () => {
      const notes = run[1].map((s) => Number(s.played)).filter((n, k, a) => k === 0 || n !== a[k - 1]);
      assert.ok(run[1].every((s) => s.demo === 'scale') && notes.length >= 6 && notes.slice(0, 6).every((n, k) => k === 0 || n > notes[k - 1]), notes.join(' '));
    });
    check('Demo: nothing is sent while it plays', () => assert.deepEqual(sent, []));
    await drag(ids.Melody, { release: false });
    const holding = await sample([ids.Melody], 300, 50);
    await kit.armHand();
    await page.mouse.up();
    const back = await sample([ids.Melody], 2800, 80);
    const handAt = await kit.lastHand();
    check('Demo: a key pressed takes over, and two seconds after it is let go the Demo plays again', () => {
      assert.ok(holding[0].every((s) => s.held && s.demo === ''), JSON.stringify(holding[0][0]));
      assert.ok(back[0].filter((s) => s.at - handAt < 1500).every((s) => s.demo === '') && back[0].at(-1).demo === 'melody');
    });
  }

  if (want('chord')) {
    ids = await open('Chord');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Bloom, ids.Arcs, ids.NameThrown, ids.Intervals], 5000, 20);
    await shot('harmoniser-2-chord');
    check('Chord: the added notes blooming in as each chord comes, and not between', () => assert.ok(run[0].some((s) => s.bloom) && run[0].some((s) => !s.bloom)));
    check('Chord: arcs from the played key to each added one', () => assert.ok(run[1].some((s) => s.arcs >= 2) && run[1].every((s) => !s.played || s.arcs >= 1)));
    check('Chord: the chord\'s name thrown up as it changes', () => assert.ok(run[2].some((s) => s.thrown.length) && new Set(run[2].flatMap((s) => s.thrown)).size >= 2));
    check('Chord: each added key marked with its interval', () => {
      const names = new Set(run[3].flatMap((s) => s.intervals));
      assert.ok(names.size >= 2 && [...names].every((n) => /^-?[b#]?\d+$/.test(n)), [...names].join(' '));
    });
  }

  if (want('keys')) {
    ids = await open('Keys');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Glow, ids.Release, ids.NoteNames], 5000, 20);
    await shot('harmoniser-3-keys');
    check('Keys: the sounding keys glowing', () => assert.ok(run[0].some((s) => s.glow >= 3) && run[0].every((s) => !s.played || s.glow >= 2)));
    check('Keys: a chord let go fading, and gone', () => assert.ok(run[1].some((s) => s.release) && run[1].some((s) => !s.release)));
    check('Keys: each sounding key\'s name', () => {
      const names = new Set(run[2].flatMap((s) => s.names));
      assert.ok(names.size >= 4 && [...names].every((n) => /^[A-G][#♯b♭]?$/.test(n)), [...names].join(' '));
    });
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole keyboard; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1).moving));
      assert.ok(attention.every((run) => run.every((s) => s.demo === '')));
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Chord');
    await kit.preview(true);
    const quiet = await sample([ids.Bloom, ids.Arcs], 1200, 60);
    await drag(ids.Arcs, { release: false });
    const pressed = await sample([ids.Arcs, ids.Intervals], 300, 60);
    await page.mouse.up();
    check('Reduced motion: no Demo, no bloom; a key played shows its arcs', () => {
      assert.ok(quiet.every((r) => r.every((s) => s.demo === '' && !s.bloom)));
      assert.ok(pressed[0].every((s) => s.arcs >= 1), JSON.stringify(pressed[0][0]));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('harmoniserShowcase: all checks passed');
} finally {
  await kit.close();
}
