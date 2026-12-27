/**
 * The Components showcase's Note Ribbon panels (CE/panels/Components/Note Ribbon/, scripts/componentPanels.js),
 * opened as File > Open opens them and played in Preview. Each strip wears one built-in preset
 * (utils/noteRibbonPresets.js), and this holds what its caption promises, read from what the drawing says
 * (`data-nr-demo`, `data-nr-note`) and what it draws:
 *
 *   - Demo: each strip plays by a finger of its own; no note is sent while it does; a hand plays a zone,
 *     its note is sent and the Demo waits; two seconds on, it plays again; none of it on the canvas.
 *   - Touch: the zone under the finger lit; a trail; a ring where it lands; the bubble growing.
 *   - Notes: the names thrown up; the scale's degrees, the one played lit; the interval; the afterglow.
 *   - Glide: the bubble with the note and its cents on a gliding strip; the pull to the zone's centre.
 *   - Attention: the whole strip moves; Look here when its script plays it.
 *   - Reduced motion: no finger plays by itself, and the degrees still show.
 *
 *   node browser-checks/noteRibbonShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';
import { attentionRun } from './playFrames.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2100, height: 1100 });
const { page } = kit;
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const PANELS = new URL('../../panels/Components/Note Ribbon/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Note Ribbon ${name}.conspire`, PANELS);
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

/** Every `every` ms for `ms`, what each named strip draws. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      const svg = el?.querySelector('svg.ribbon');
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      out[i].push({
        t: Math.round(performance.now() - t0),
        demo: svg.dataset.nrDemo === '1', note: svg.dataset.nrNote ?? '',
        glows: all('.nr-zone-glow').length, trail: all('.nr-trail').length, ripples: all('.nr-ripple').map((c) => Number(c.getAttribute('r'))),
        lift: svg.querySelector('.nr-bubble')?.dataset.nrLift ?? '',
        names: all('.nr-note-thrown').map((t) => t.textContent),
        degrees: all('.nr-degree').map((t) => t.textContent), litDegree: all('.nr-degree').filter((t) => /700/.test(t.getAttribute('style') ?? '')).map((t) => t.textContent),
        interval: svg.querySelector('.nr-interval')?.textContent ?? '',
        bubble: svg.querySelector('.nr-pitch-bubble text')?.textContent ?? '',
        pull: all('.nr-pull').length,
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
const noteOns = async () => (await kit.sent()).filter((m) => m.status === 0x90 && m.data2 > 0);
/** Put a finger on a strip at `t` along it, for `hold` ms. */
async function play(id, t, hold = 300) {
  const b = await page.locator(inPreview(id)).first().boundingBox();
  const x = b.x + 8 + t * (b.width - 16);
  const y = b.y + 30 + (b.height - 38) * 0.6;
  await page.mouse.move(x, y);
  await page.mouse.down();
  await page.waitForTimeout(hold);
  await page.mouse.up();
}
const ONLY = String(process.env.NR_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Melody, ids.Glide], 800, 60, onCanvas);
    check('No finger plays by itself on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => !s.demo && s.note === ''));
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    const run = await sample([ids.Melody, ids.Glide, ids.Arpeggio], 5000, 30);
    await shot('noteribbon-1-demo');
    const quiet = await noteOns();
    check('Demo: each strip plays by a finger of its own', () => {
      for (const r of run) assert.ok(r.some((s) => s.demo) && new Set(r.map((s) => s.note).filter(Boolean)).size >= 4, [...new Set(r.map((s) => s.note))].join(' '));
    });
    check('Demo: no note is sent while they do', () => assert.deepEqual(quiet, []));
    await play(ids.Melody, 0.02, 400);
    const struck = await noteOns();
    const waiting = await sample([ids.Melody], 1100, 60);
    check('Demo: a hand plays the lowest zone, its note is sent, and the Demo waits', () => {
      assert.deepEqual(struck.map((m) => m.data1), [48], 'C3');
      assert.ok(waiting[0].every((s) => !s.demo && s.note === ''), JSON.stringify(waiting[0].slice(0, 2)));
    });
    const back = await sample([ids.Melody], 2000, 60);
    check('Demo: two seconds after the hand lets go, it plays again', () => assert.ok(back[0].some((s) => s.demo)));
  }

  if (want('touch')) {
    ids = await open('Touch');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.ZoneGlow, ids.Trail, ids.Ripple, ids.Lift], 4500, 20);
    await shot('noteribbon-2-touch');
    check('Touch: the zone under the finger lit; a trail; a ring where it lands; the bubble growing', () => {
      assert.ok(run[0].some((s) => s.glows >= 1 && s.note !== ''), 'a zone lit');
      assert.ok(run[1].some((s) => s.trail >= 4), `${Math.max(...run[1].map((s) => s.trail))} dots`);
      // Its arpeggio lands every eighth and a ring lasts longer than that, so there is always one: they spread.
      const radii = run[2].flatMap((s) => s.ripples);
      assert.ok(radii.length > 10 && Math.max(...radii) > Math.min(...radii) * 3, `rings from ${Math.min(...radii).toFixed(1)} to ${Math.max(...radii).toFixed(1)}`);
      assert.ok(run[3].some((s) => Number(s.lift) > 1.3), [...new Set(run[3].map((s) => s.lift))].slice(0, 5).join(' '));
    });
  }

  if (want('notes')) {
    ids = await open('Notes');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.NoteThrown, ids.ScaleDegrees, ids.Interval, ids.Afterglow], 6000, 25);
    await shot('noteribbon-3-notes');
    check('Notes: names thrown; the scale\'s degrees with the one played lit; the interval; the zones played glowing', () => {
      const names = new Set(run[0].flatMap((s) => s.names));
      assert.ok(names.size >= 3 && [...names].every((n) => /^[A-G][♯♭]?\d$/.test(n)), [...names].join(' '));
      assert.ok(run[1].every((s) => s.degrees.length === 15), 'a degree on every zone of a snapped strip');
      assert.ok(new Set(run[1].flatMap((s) => s.litDegree)).size >= 3, 'the lit one moves');
      const intervals = new Set(run[2].map((s) => s.interval).filter(Boolean));
      assert.ok(intervals.size >= 2 && [...intervals].every((t) => /^(P1|P8 \+ .+|(m2|M2|m3|M3|P4|TT|P5|m6|M6|m7|M7|P8) [↑↓])$/.test(t)), [...intervals].join(' | '));
      assert.ok(run[3].some((s) => s.glows >= 2), 'more than the zone under the finger');
    });
  }

  if (want('glide')) {
    ids = await open('Glide');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.PitchBubble, ids.SnapPull], 4000, 25);
    await shot('noteribbon-4-glide');
    check('Glide: the note and its cents on the gliding strip\'s touch; the snapped strip\'s touch pulled to its zone', () => {
      assert.ok(run[0].some((s) => /^[A-G][♯♭]?\d [+−-]\d+¢$/.test(s.bubble)), [...new Set(run[0].map((s) => s.bubble))].slice(0, 4).join(' | '));
      assert.ok(run[1].some((s) => s.pull >= 1), 'a thread from the finger to the zone\'s centre');
    });
  }

  if (want('attention')) {
    ids = await open('Attention');
    const { attention, missing, still } = await attentionRun(page, kit, ids, sample);
    check('Attention: Pulse and Breathe move the whole strip; Look here when its script plays it', () => {
      assert.deepEqual(missing, [], 'controls without an Attention animation start');
      assert.deepEqual(still, [], 'controls without a visible Attention effect');
      assert.ok(attention.every(run => run.length > 0));
      assert.ok(attention.every((run) => run.every((s) => !s.demo)));
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Notes');
    await kit.preview(true);
    const still = await sample([ids.NoteThrown, ids.ScaleDegrees], 1500, 60);
    check('Reduced motion: no finger plays by itself, and the degrees still show', () => {
      for (const run of still) assert.ok(run.every((s) => !s.demo && s.note === ''));
      assert.ok(still[1].every((s) => s.degrees.length === 15));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('noteRibbonShowcase: all checks passed');
} finally {
  await kit.close();
}
