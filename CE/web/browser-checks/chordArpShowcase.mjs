/**
 * The Components showcase's Chord Pad and Arp panels (CE/panels/Components/Chord Pad and Arp/,
 * scripts/componentPanels.js), opened as File > Open opens them and played in Preview. Each control
 * wears one built-in preset (utils/chordArpPresets.js), and this holds what its caption promises, read
 * from what the drawing says (`data-chord-held`, `data-chord-demo`, `data-chord-needle`; `data-arp-head`,
 * `data-arp-demo`) and what it draws:
 *
 *   - Demo: the Chord Pads play a progression by themselves and the Arp walks, and no note is sent
 *     while they do; a hand takes a chord, its notes are sent and the progression waits, then plays
 *     again; none of it on the editor's canvas.
 *   - Chord: a bloom as a chord is taken; its keys lit one by one; the needle turning; lines to its keys.
 *   - Walk: the head gliding, a comet behind it, a pop, the note lit for its gate.
 *   - Words: the chords' names and numerals thrown up, and the Arp's notes.
 *   - Attention: both controls move; Look here when its script plays it.
 *   - Reduced motion: nothing plays by itself.
 *
 *   node browser-checks/chordArpShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2100, height: 1100 });
const { page } = kit;
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const PANELS = new URL('../../panels/Components/Chord Pad and Arp/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Chord Pad and Arp ${name}.conspire`, PANELS);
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

/** Every `every` ms for `ms`, what each named control draws: a Chord Pad's or an Arp's. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      const pad = el?.querySelector('svg.chordpad');
      const arp = el?.querySelector('svg.arp');
      const svg = pad ?? arp;
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      out[i].push({
        t: Math.round(performance.now() - t0),
        held: pad?.dataset.chordHeld ?? '', chordDemo: pad?.dataset.chordDemo === '1',
        needle: pad ? Number(pad.querySelector('[data-chord-needle]')?.dataset.chordNeedle ?? NaN) : NaN,
        bloom: all('.chord-bloom').length, flashes: all('.chord-key-flash').length, lines: all('.chord-voice-line').length,
        chordWords: all('.chord-thrown').map((t) => t.textContent), romanWords: all('.chord-roman-thrown').map((t) => t.textContent),
        head: arp ? Number(arp.dataset.arpHead) : NaN, arpDemo: arp?.dataset.arpDemo === '1',
        glideX: Number(svg.querySelector('.arp-glide')?.getAttribute('x') ?? NaN),
        comet: all('.arp-comet').length, popped: all('[data-arp-pop]').length, gate: all('.arp-gate').length,
        noteWords: all('.arp-note-thrown').map((t) => t.textContent),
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
const distinct = (run, key) => new Set(run.map((s) => s[key]).filter((v) => v !== '' && !Number.isNaN(v))).size;
const noteOns = async () => (await kit.sent()).filter((m) => m.status === 0x90 && m.data2 > 0);
/** Click the pad of a chord, by the name drawn on it, holding it `hold` ms. */
async function takeChord(id, name, hold = 600) {
  // The pad's own label, the last text of that name: while the chord is held the header names it
  // too, and the header comes first.
  const box = await page.locator(`${inPreview(id)} svg.chordpad text`).filter({ hasText: new RegExp(`^${name}$`) }).last().boundingBox();
  await page.mouse.move(box.x + box.width / 2, box.y + box.height / 2);
  await page.mouse.down();
  await page.waitForTimeout(hold);
  await page.mouse.up();
}
const ONLY = String(process.env.CHORDARP_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Progression, ids.Walk], 800, 60, onCanvas);
    check('Nothing plays by itself on the editor\'s canvas', () => {
      assert.ok(editing[0].every((s) => !s.chordDemo && s.held === ''));
      assert.ok(editing[1].every((s) => !s.arpDemo) && distinct(editing[1], 'head') <= 1);
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    const run = await sample([ids.Progression, ids.ProgressionGrid, ids.Walk], 8200, 50);
    await shot('chordarp-1-demo');
    const quiet = await noteOns();
    check('Demo: the Chord Pads play a progression by themselves, on the wheel and on the grid; the Arp walks', () => {
      for (const r of run.slice(0, 2)) assert.ok(r.some((s) => s.chordDemo) && distinct(r, 'held') >= 3, [...new Set(r.map((s) => s.held))].join(' '));
      assert.ok(run[2].every((s) => s.arpDemo) && distinct(run[2], 'head') >= 6, `${distinct(run[2], 'head')} steps`);
    });
    check('Demo: no note is sent while they do', () => assert.deepEqual(quiet, []));
    await takeChord(ids.Progression, 'F', 700);
    const struck = await noteOns();
    const waiting = await sample([ids.Progression], 1200, 60);
    check('Demo: a hand takes a chord, its notes are sent, and the progression waits', () => {
      assert.deepEqual(struck.map((m) => m.data1 % 12).sort((a, b) => a - b), [0, 5, 9], 'F, A and C');
      assert.ok(waiting[0].every((s) => !s.chordDemo && s.held === ''), JSON.stringify(waiting[0].slice(0, 2)));
    });
    const back = await sample([ids.Progression], 2000, 60);
    check('Demo: two seconds after the hand lets go, it plays again', () => assert.ok(back[0].at(-1).chordDemo));
  }

  if (want('chord')) {
    ids = await open('Chord');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Bloom, ids.StrumLight, ids.Needle, ids.VoiceLines], 8200, 25);
    await shot('chordarp-2-chord');
    check('Chord: a bloom as each chord is taken; its keys flash on one by one; the needle turns; lines to its keys', () => {
      assert.ok(run[0].some((s) => s.bloom) && run[0].some((s) => !s.bloom), 'blooms come and go');
      // The strip is two octaves, so a key flashes in both: the first key alone is 2 flashes, then
      // the next joins (4), then the third (6) as the first fades.
      const counts = new Set(run[1].map((s) => s.flashes));
      assert.ok(counts.has(2) && (counts.has(4) || counts.has(6)), `the keys come in turn: ${[...counts].sort().join(' ')} flashing at once`);
      assert.ok(distinct(run[2], 'needle') >= 3, [...new Set(run[2].map((s) => s.needle))].join(' '));
      assert.ok(run[3].some((s) => s.lines === 3), 'a line to each of a triad\'s three keys');
    });
  }

  if (want('walk')) {
    ids = await open('Walk');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Glide, ids.Comet, ids.StepPop, ids.GateLight], 2500, 15);
    await shot('chordarp-3-walk');
    check('Walk: the head glides; the steps behind it fade; each step pops; the note is lit for its gate', () => {
      const xs = run[0].map((s) => s.glideX).filter((x) => !Number.isNaN(x));
      assert.ok(xs.some((x) => Math.abs(x - Math.round(x)) > 0.01) && new Set(xs.map(Math.round)).size > 6, 'the ring slides');
      assert.ok(run[1].some((s) => s.comet >= 2), `${Math.max(...run[1].map((s) => s.comet))} behind`);
      assert.ok(run[2].some((s) => s.popped) && run[2].some((s) => !s.popped));
      assert.ok(run[3].some((s) => s.gate) && run[3].some((s) => !s.gate), 'the gate lights and lets go');
    });
  }

  if (want('words')) {
    ids = await open('Words');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.ChordThrown, ids.RomanThrown, ids.NoteThrown], 8200, 30);
    await shot('chordarp-4-words');
    check('Words: the chords\' names and numerals thrown up; the Arp\'s notes', () => {
      const names = new Set(run[0].flatMap((s) => s.chordWords));
      assert.deepEqual([...names].sort(), ['Am', 'C', 'F', 'G'].filter((n) => names.has(n)).sort());
      assert.ok(names.size >= 3, [...names].join(' '));
      const romans = new Set(run[1].flatMap((s) => s.romanWords));
      assert.ok(romans.size >= 3 && [...romans].every((r) => ['I', 'V', 'vi', 'IV'].includes(r)), [...romans].join(' '));
      const notes = new Set(run[2].flatMap((s) => s.noteWords));
      assert.ok(notes.size >= 3 && [...notes].every((n) => /^[A-G][♯♭]?\d$/.test(n)), [...notes].join(' '));
    });
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.PulsePad, ids.PulseArp, ids.BreathePad, ids.LookHereArp], 5200, 100);
    check('Attention: Pulse and Breathe move both controls; Look here when its script plays it; nothing plays', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1).moving));
      assert.ok(attention.every((run) => run.every((s) => !s.chordDemo && !s.arpDemo && s.held === '')));
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Demo');
    await kit.preview(true);
    const still = await sample([ids.Progression, ids.Walk], 1500, 60);
    check('Reduced motion: nothing plays by itself', () => {
      assert.ok(still[0].every((s) => !s.chordDemo && s.held === ''));
      assert.ok(still[1].every((s) => !s.arpDemo) && distinct(still[1], 'head') <= 1);
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('chordArpShowcase: all checks passed');
} finally {
  await kit.close();
}
