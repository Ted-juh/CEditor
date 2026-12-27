/**
 * The Components showcase's Label panels (CE/panels/Components/Label/, scripts/componentPanels.js), opened
 * as File > Open opens them and played in Preview. Each label wears one built-in preset
 * (utils/labelPresets.js), and this holds what its caption promises, read from what is drawn: the words
 * (`.text-glyphs`), the marks over them (`.lm-underline`, `.lm-marker`, `.lm-caret`), the words' span
 * scrolled (`translate`, `data-lm-marquee`) and the text engine's animations on the pieces.
 *
 *   - Demo: the words changed one after another, and typed a letter at a time; nothing sent; words
 *     written to the label take over, and a while after the Demo carries on; none of it on the canvas.
 *   - Change: each swap plays as a Demo changes the words, the old words leaving on a ghost.
 *   - Arrive: the text engine brings the words in as the panel opens.
 *   - Ink: an underline and a marker drawn on as the words change, the marker behind them; a caret after
 *     the last letter; words too long scrolled across and back, resting at each end.
 *   - Attention: the whole label moves; Look here when its script plays it.
 *   - Reduced motion: no Demo; the underline drawn whole, the caret lit and still, the marquee at the start.
 *
 *   node browser-checks/labelShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';
import { attentionRun } from './playFrames.mjs';
import { MARQUEE_REST_MS, MARQUEE_SPEED, inkAt } from '../src/CE_Application/utils/labelMotion.js';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2100, height: 1100 });
const { page } = kit;
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
const PANELS = new URL('../../panels/Components/Label/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Label ${name}.conspire`, PANELS);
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

/** Every `every` ms for `ms`, what each named label draws. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const box = (el) => { const r = el?.getBoundingClientRect(); return r ? { x: r.x, y: r.y, w: r.width, h: r.height } : null; };
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      if (!el) return;
      const span = el.querySelector('.text-span:not(.text-ghost)');
      const glyphs = span?.querySelector('.text-glyphs');
      const lm = el.querySelector('.lm');
      const underline = el.querySelector('.lm-underline');
      const marker = el.querySelector('.lm-marker');
      const caret = el.querySelector('.lm-caret');
      // The words' own box (not their span's, which fills the room): a range over the glyphs.
      let inkWords = null;
      if (glyphs && glyphs.textContent.replace(/\u200B/g, '')) { const range = document.createRange(); range.selectNodeContents(glyphs); inkWords = box(range); }
      out[i].push({
        t: Math.round(performance.now() - t0),
        words: (glyphs?.textContent ?? '').replace(/​/g, ''),
        lm: !!lm, demo: lm?.dataset.lmDemo ?? '', playing: lm?.dataset.lmPlaying === '1',
        ghost: !!el.querySelector('.text-ghost'),
        underline: underline ? Math.round(box(underline).w) : -1,
        marker: marker ? Math.round(box(marker).w) : -1,
        markerZ: marker ? getComputedStyle(marker).zIndex : '',
        wordsBox: inkWords, caretBox: box(caret), underlineBox: box(underline), markerBox: box(marker),
        caretBlink: caret ? caret.classList.contains('lm-caret-blink') : null,
        caretOpacity: caret ? Number(getComputedStyle(caret).opacity) : -1,
        translate: span?.style.translate ?? '', marquee: span?.dataset.lmMarquee ?? '',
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

const distinct = (run, key) => new Set(run.map((s) => JSON.stringify(s[key]))).size;
const ONLY = String(process.env.LABEL_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Words, ids.Type], 800, 60, onCanvas);
    check('No Demo changes a label\'s words on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => !s.lm) && distinct(run, 'words') === 1, JSON.stringify(run[0]));
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    const run = await sample([ids.Words, ids.Type], 7000, 40);
    await shot('label-1-demo');
    const sent = await kit.sent();
    check('Demo: Words, its words changed one after another, its own among them', () => {
      const said = [...new Set(run[0].map((s) => s.words))];
      assert.ok(said.length >= 3 && said.includes('Filter Cutoff') && said.includes('Resonance'), said.join(' | '));
    });
    check('Demo: Type, its words typed a letter at a time and taken back, a caret steady as it types', () => {
      const lengths = [...new Set(run[1].map((s) => s.words.length))];
      assert.ok(lengths.length >= 6 && lengths.includes(0), lengths.join(' '));
      const words = run[1].map((s) => s.words).filter(Boolean);
      assert.ok(words.every((w) => ['Oscillator 1', 'Oscillator 2', 'Sub', 'Noise'].some((full) => full.startsWith(w))), words.slice(0, 8).join(' | '));
      assert.ok(run[1].some((s) => s.caretBlink === false) && run[1].some((s) => s.caretBlink === true), 'steady while typing, blinking after');
    });
    check('Demo: nothing is sent while it plays', () => assert.deepEqual(sent, []));
    await kit.set(ids.Words, { 'Text.content': 'Written' });
    const held = await sample([ids.Words], 1500, 60);
    const back = await sample([ids.Words], 3200, 80);
    check('Demo: words written to the label take over, and a while after the Demo carries on', () => {
      assert.ok(held[0].every((s) => s.words === 'Written' && !s.playing), JSON.stringify(held[0].map((s) => s.words)));
      assert.ok(back[0].some((s) => s.playing && s.words !== 'Written'), JSON.stringify(back[0].map((s) => s.words)));
    });
  }

  if (want('change')) {
    ids = await open('Change');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Roll, ids.Push, ids.Crossfade, ids.Decode], 4200, 25);
    await shot('label-2-change');
    check('Change: each swap plays as a Demo changes the words', () => {
      for (const [i, r] of run.entries()) {
        assert.ok(distinct(r, 'words') >= 2, `${i}: ${distinct(r, 'words')}`);
        assert.ok(r.some((s) => s.moving.length), `${i}: nothing moved`);
      }
    });
    check('Change: the old words leave on a ghost as the new arrive (Roll, Push, Crossfade), not on Decode', () => {
      for (const r of run.slice(0, 3)) assert.ok(r.some((s) => s.ghost) && r.some((s) => !s.ghost));
      assert.ok(run[3].every((s) => !s.ghost));
    });
  }

  if (want('arrive')) {
    ids = await open('Arrive');
    await kit.preview(true);
    const run = await sample([ids.Typewriter, ids.Explode, ids.Reel, ids.Part, ids.Wipe, ids.Shimmer], 2600, 40);
    await shot('label-3-arrive');
    check('Arrive: the text engine brings the words in as the panel opens, and they stay; the Shimmer runs on', () => {
      for (const [i, r] of run.entries()) {
        assert.ok(r.some((s) => s.moving.length), `${i}: nothing moved`);
        assert.ok(r.at(-1).words.length > 3 && !r.at(-1).lm, `${i}: ${r.at(-1).words}`);
      }
      assert.ok(run[5].slice(-10).every((s) => s.moving.length), 'the Shimmer does not stop');
      assert.ok(run.slice(0, 5).every((r) => r.at(-1).moving.length === 0), 'the rest are done');
    });
  }

  // Drawn on: at each change of words the line (or the marker) starts again from nothing and grows to
  // their width over INK_MS. Its frame at nothing is one frame, which samples 30 ms apart see only some of
  // the time: here 'Drive' at 0 px and 'Resonance' at 10 of 114, and CI saw no underline at 2 px or under
  // in 7.6 s (2026-12-10, a busy runner). What is held instead: after a change it is seen part-way, a
  // tenth to nine tenths of its width (some 260 ms of the easing, nine samples or so), and the first
  // sample after a change is no wider than inkAt of the gap since the sample before (and a frame) allows,
  // so one standing at full width across a change fails, however late the sample. With LabelMotion's ink
  // held at 1 it failed both (2026-12-10).
  const drawnOnAtChange = (r, key) => {
    const runOf = (i) => { const out = []; for (let k = i; k < r.length && r[k].words === r[i].words; k += 1) out.push(r[k]); return out; };
    const changes = r.map((s, i) => (i > 0 && s.words && s.words !== r[i - 1].words ? i : -1)).filter((i) => i > 0);
    const seen = changes.map((i) => {
      const same = runOf(i);
      const settled = Math.max(...same.map((s) => s[key]));
      const partway = same.filter((s) => s[key] > settled * 0.1 && s[key] < settled * 0.9).length;
      return { words: r[i].words, first: r[i][key], gap: Math.round(r[i].t - r[i - 1].t), settled, partway, n: same.length };
    }).filter((c) => c.n > 4 && c.settled > 40);
    assert.ok(seen.length >= 2 && seen.filter((c) => c.partway > 0).length >= 2, `${key}: ${JSON.stringify(seen)}`);
    assert.ok(seen.every((c) => c.first <= c.settled * inkAt(c.gap + 34) + 3), `${key}: ${JSON.stringify(seen)}`);
  };

  if (want('ink')) {
    ids = await open('Ink');
    await kit.preview(true);
    await kit.settle(200);
    const run = await sample([ids.Underline, ids.Marker, ids.Caret, ids.Marquee], 7600, 30);
    await shot('label-4-ink');
    // The marquee once more, for one whole round: rest, across, rest, back. 7.6 s caught both rests only
    // when it began inside the first, and a round is longer (2026-12-09: words 250 px over the room, a
    // round of 10.7 s, and the first rest over before sampling began). Any window of a travel and a rest
    // reaches both ends, so the run above gives the span the round is timed from (utils/labelMotion.js
    // marqueeAt), and a window one round long holds all of each rest wherever in the round it starts.
    const reach = run[3].map((s) => Number.parseFloat(s.translate)).filter(Number.isFinite);
    const round = 2 * (MARQUEE_REST_MS + ((Math.max(...reach) - Math.min(...reach)) / MARQUEE_SPEED) * 1000);
    const [marquee] = await sample([ids.Marquee], Math.min(20000, round + 300), 30);
    check('Ink: the underline drawn on from nothing to the words\' width as they change, under them', () => {
      const r = run[0];
      drawnOnAtChange(r, 'underline');
      const whole = r.filter((s) => s.wordsBox && s.underlineBox && Math.abs(s.underline - s.wordsBox.w) < 2);
      assert.ok(whole.length > 10, 'as wide as the words, once drawn');
      const under = (s) => Math.abs(s.underlineBox.x - s.wordsBox.x) < 2 && s.underlineBox.y >= s.wordsBox.y + s.wordsBox.h * 0.7 && s.underlineBox.y <= s.wordsBox.y + s.wordsBox.h + 2;
      assert.ok(whole.every(under), JSON.stringify(whole.filter((s) => !under(s)).slice(0, 2)));
    });
    check('Ink: the marker swept on behind the words', () => {
      const r = run[1];
      drawnOnAtChange(r, 'marker');
      assert.ok(r.every((s) => s.markerZ === '-1'));
      const whole = r.filter((s) => s.wordsBox && s.markerBox && s.markerBox.w > s.wordsBox.w + 5);
      assert.ok(whole.length > 10 && whole.every((s) => s.markerBox.x < s.wordsBox.x && s.markerBox.x + s.markerBox.w > s.wordsBox.x + s.wordsBox.w), JSON.stringify(whole[0]));
    });
    check('Ink: a caret just after the last letter, blinking when it is not typing', () => {
      const r = run[2].filter((s) => s.caretBox && s.wordsBox && s.words.length);
      assert.ok(r.length > 20 && r.every((s) => s.caretBox.x - (s.wordsBox.x + s.wordsBox.w) >= 0 && s.caretBox.x - (s.wordsBox.x + s.wordsBox.w) < 5), JSON.stringify(r.find((s) => !(s.caretBox.x - (s.wordsBox.x + s.wordsBox.w) >= 0 && s.caretBox.x - (s.wordsBox.x + s.wordsBox.w) < 5))));
      assert.ok(run[2].some((s) => s.caretOpacity === 0) && run[2].some((s) => s.caretOpacity === 1));
    });
    check('Ink: words too long for it scrolled across and back, resting at each end', () => {
      const r = marquee;
      const x = r.map((s) => Number.parseFloat(s.translate));
      assert.ok(r.every((s) => s.marquee === '1'), 'too long');
      const lo = Math.min(...x);
      const hi = Math.max(...x);
      assert.ok(hi - lo > 60, `${lo}..${hi}`);
      assert.ok(x.filter((v) => Math.abs(v - hi) < 0.5).length > 10 && x.filter((v) => Math.abs(v - lo) < 0.5).length > 10, 'rests at each end');
    });
  }

  if (want('attention')) {
    ids = await open('Attention');
    const { attention, missing, still } = await attentionRun(page, kit, ids, sample);
    check('Attention: Pulse and Breathe move the whole label; Look here when its script plays it', () => {
      assert.deepEqual(missing, [], 'controls without an Attention animation start');
      assert.deepEqual(still, [], 'controls without a visible Attention effect');
      assert.ok(attention.every(run => run.length > 0));
      assert.ok(attention.every((run) => run.every((s) => !s.lm)), 'no Label motion on them');
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Ink');
    await kit.preview(true);
    await kit.settle(400);
    const run = await sample([ids.Underline, ids.Caret, ids.Marquee], 2000, 60);
    check('Reduced motion: no Demo; the underline drawn whole, the caret lit and still, the marquee at the start', () => {
      assert.ok(distinct(run[0], 'words') === 1 && run[0].every((s) => !s.playing && s.underline > 40));
      assert.ok(run[1].every((s) => s.caretBlink === false && s.caretOpacity === 1));
      assert.ok(distinct(run[2], 'translate') === 1 && run[2].length > 5);
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('labelShowcase: all checks passed');
} finally {
  await kit.close();
}
