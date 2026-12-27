/**
 * The Components showcase's Recorder panels (CE/panels/Components/Recorder/, scripts/componentPanels.js),
 * opened as File > Open opens them and played in Preview. Each recorder wears one built-in preset
 * (utils/recorderPresets.js), its own take empty, and this holds what its caption promises, read from
 * what the drawing says (`data-rc-demo`, `data-rc-state`, `data-rc-held`) and what it draws:
 *
 *   - Demo: a take played by itself, and one counted in, recorded, played and overdubbed; nothing sent
 *     while they do; a hand arming the recorder takes over, and two seconds after it disarms it the Demo
 *     plays again; none of it on the editor's canvas.
 *   - Playback: each note lit as it sounds, a glow along the playhead, names thrown, the row lit.
 *   - Record: the rim while armed and recording, the ink tip on a note played in, older passes veiled,
 *     the count-in's beats.
 *   - Take: a stalk under each note, the contour, the roll flashing at the seam.
 *   - Attention: the whole recorder moves; Look here when its script plays it.
 *   - Reduced motion: no Demo, nothing moving, the empty roll asking to be armed.
 *
 *   node browser-checks/recorderShowcase.mjs [screenshot-dir]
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
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
const PANELS = new URL('../../panels/Components/Recorder/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Recorder ${name}.conspire`, PANELS);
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

/** Every `every` ms for `ms`, what each named recorder draws. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      const svg = el?.querySelector('svg.recorder');
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        demo: svg.dataset.rcDemo, state: svg.dataset.rcState, held: svg.dataset.rcHeld === '1',
        notes: all(':scope > rect[rx="1.5"]').length,
        head: Number(svg.querySelector(':scope > line[stroke-width="1.5"]')?.getAttribute('x1') ?? NaN),
        empty: all(':scope > text').some((x) => x.textContent.includes('arm, then play')),
        sounding: all('.rcm-sounding').length, glow: all('.rcm-head-glow').length,
        thrown: all('.rcm-thrown').map((x) => x.textContent.trim()),
        rows: all('.rcm-row').length, rowLabels: all('.rcm-row-label').map((x) => x.textContent.trim()),
        rim: all('.rcm-rim').length, ink: all('.rcm-ink').length, veil: all('.rcm-veil').length,
        count: all('.rcm-count').map((x) => x.textContent.trim()),
        stalks: all('.rcm-stalk').length, contour: all('.rcm-contour').length, seam: all('.rcm-seam').length,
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

/** Click a recorder's roll in Preview: arms it (or, armed, changes its mind). */
async function click(id) {
  const b = await page.locator(`${inPreview(id)} svg.recorder`).first().boundingBox();
  await page.mouse.click(b.x + b.width / 2, b.y + b.height / 2);
}
const ONLY = String(process.env.RECORDER_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Play, ids.Record], 800, 60, onCanvas);
    check('No Demo plays on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => s.demo === '' && s.notes === 0));
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    const run = await sample([ids.Play, ids.Record], 15500, 40);
    await shot('recorder-1-demo');
    const sent = await kit.sent();
    check('Demo: a take played round the loop by itself', () => {
      assert.ok(run[0].every((s) => s.demo === 'play' && s.notes >= 12));
      const heads = run[0].map((s) => s.head);
      assert.ok(heads.some((x, i) => i && x < heads[i - 1] - 50), 'the playhead comes round');
    });
    check('Demo: counted in, recorded note by note, played, overdubbed, played', () => {
      const states = run[1].map((s) => s.state);
      for (const st of ['armed', 'recording', 'idle', 'overdub']) assert.ok(states.includes(st), `${st} in ${[...new Set(states)].join(' ')}`);
      const rec = run[1].filter((s) => s.state === 'recording').map((s) => s.notes);
      assert.ok(Math.max(...rec) > Math.min(...rec), 'notes appear as they are played in');
    });
    check('Demo: nothing is sent while it plays', () => assert.deepEqual(sent, []));
    await click(ids.Play);
    const holding = await sample([ids.Play], 300, 50);
    await kit.armHand();
    await click(ids.Play);
    const back = await sample([ids.Play], 2800, 80);
    const handAt = await kit.lastHand();
    check('Demo: a hand arming the recorder takes over, and two seconds after it disarms it the Demo plays again', () => {
      assert.ok(holding[0].every((s) => s.held && s.demo === '' && s.state !== 'idle'), JSON.stringify(holding[0][0]));
      assert.ok(back[0].filter((s) => s.at - handAt < 1500).every((s) => s.demo === '') && back[0].at(-1).demo === 'play', JSON.stringify(back[0].at(-1)));
    });
  }

  if (want('playback')) {
    ids = await open('Playback');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.NoteFlash, ids.HeadGlow, ids.NoteThrown, ids.RowLight], 3500, 20);
    await shot('recorder-2-playback');
    check('Playback: each note lit as it sounds, and not between', () => assert.ok(run[0].some((s) => s.sounding) && run[0].some((s) => !s.sounding)));
    check('Playback: a glow along the playhead', () => assert.ok(run[1].every((s) => s.glow === 1)));
    check('Playback: each note\'s name thrown up as it starts', () => {
      const names = new Set(run[2].flatMap((s) => s.thrown));
      assert.ok(names.size >= 5 && [...names].every((n) => /^[A-G].?\d$/.test(n)), [...names].join(' '));
    });
    check('Playback: the row of what sounds lit, its name too', () => {
      assert.ok(run[3].some((s) => s.rows && s.rowLabels.length) && run[3].some((s) => !s.rows));
    });
  }

  if (want('record')) {
    ids = await open('Record');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.RecPulse, ids.Ink, ids.Layers, ids.CountIn], 15500, 30);
    await shot('recorder-3-record');
    check('Record: the rim while armed and recording, and not while playing', () => {
      assert.ok(run[0].some((s) => s.rim && s.state === 'armed') && run[0].some((s) => s.rim && s.state === 'recording') && run[0].every((s) => !s.rim || s.state !== 'idle'));
    });
    check('Record: a bright tip on a note as it is played in', () => assert.ok(run[1].some((s) => s.ink) && run[1].filter((s) => s.ink).every((s) => s.state === 'recording' || s.state === 'overdub')));
    check('Record: the older pass veiled under the newest', () => assert.ok(run[2].some((s) => s.veil >= 8) && run[2].some((s) => !s.veil)));
    check('Record: the count-in\'s beats, four to one', () => {
      assert.deepEqual([...new Set(run[3].flatMap((s) => s.count))].sort(), ['1', '2', '3', '4']);
    });
  }

  if (want('take')) {
    ids = await open('Take');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Velocity, ids.Contour, ids.LoopSeam], 4000, 25);
    await shot('recorder-4-take');
    check('Take: a stalk under each note', () => assert.ok(run[0].every((s) => s.stalks === 12)));
    check('Take: the melody\'s contour through its notes', () => assert.ok(run[1].every((s) => s.contour === 1)));
    check('Take: the roll flashes as the playhead comes round', () => assert.ok(run[2].some((s) => s.seam) && run[2].some((s) => !s.seam)));
  }

  if (want('attention')) {
    ids = await open('Attention');
    const { attention, missing, still } = await attentionRun(page, kit, ids, sample);
    check('Attention: Pulse and Breathe move the whole recorder; Look here when its script plays it', () => {
      assert.deepEqual(missing, [], 'controls without an Attention animation start');
      assert.deepEqual(still, [], 'controls without a visible Attention effect');
      assert.ok(attention.every(run => run.length > 0));
      assert.ok(attention.every((run) => run.every((s) => s.demo === '' && s.notes === 0)));
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Playback');
    await kit.preview(true);
    const still = await sample([ids.NoteFlash, ids.HeadGlow, ids.NoteThrown], 1200, 60);
    check('Reduced motion: no Demo, nothing moving, the empty roll asking to be armed', () => {
      for (const run of still) assert.ok(run.every((s) => s.demo === '' && s.empty && !s.glow && !s.sounding && !s.thrown.length));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('recorderShowcase: all checks passed');
} finally {
  await kit.close();
}
