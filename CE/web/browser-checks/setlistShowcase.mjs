/**
 * The Components showcase's Setlist panels (CE/panels/Components/Setlist/, scripts/componentPanels.js),
 * opened as File > Open opens them and played in Preview. Each setlist wears one built-in preset
 * (utils/setlistPresets.js), and this holds what its caption promises, read from what the drawing says
 * (`data-sl-demo`, `data-sl-held`, `data-sl-index`) and what it draws:
 *
 *   - Demo: the set stepped by a foot on the pedal, and scenes picked by a hand of its own; nothing sent
 *     while they move; a hand on a row takes over, and two seconds after it lets go the Demo moves the
 *     setlist again; none of it on the editor's canvas.
 *   - Change: the highlight sliding, the new scene flashing, its name thrown up, the header's lamp.
 *   - Ahead: the scene up next lit, the set's progress, a beat at the scene's tempo.
 *   - Attention: the whole list moves; Look here when its script plays it.
 *   - Reduced motion: no Demo, no slide; up next and the progress are there.
 *
 *   node browser-checks/setlistShowcase.mjs [screenshot-dir]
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
const PANELS = new URL('../../panels/Components/Setlist/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Setlist ${name}.conspire`, PANELS);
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
      const svg = el?.querySelector('svg.setlist');
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      const num = (n, a) => Number(n.getAttribute(a));
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        demo: svg.dataset.slDemo, held: svg.dataset.slHeld === '1', index: Number(svg.dataset.slIndex),
        slide: all('.slm-slide').length, flash: all('.slm-flash').length, lamp: all('.slm-lamp').length,
        thrown: all('.slm-thrown').map((t) => t.textContent.trim()),
        next: all('.slm-next').length, progress: Math.round(num(svg.querySelector('.slm-progress') ?? svg, 'width')),
        beat: all('.slm-beat').map((c) => Number(c.getAttribute('r'))),
        pedal: all('.slm-pedal').length, hand: all('.slm-hand').length,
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

/** Press on a setlist's second row in Preview, and let go (or not). */
async function drag(id, { release = true } = {}) {
  const [x, y] = await page.evaluate((sel) => {
    const rows = [...document.querySelectorAll(`${sel} svg.setlist > rect[rx="3"]`)];
    const r = rows[1].getBoundingClientRect();
    return [r.x + r.width / 2, r.y + r.height / 2];
  }, inPreview(id));
  await page.mouse.move(x, y);
  await page.mouse.down();
  await wait(60);
  if (release) await page.mouse.up();
}
const distinct = (run, key) => new Set(run.map((s) => JSON.stringify(s[key]))).size;
const ONLY = String(process.env.SETLIST_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Step, ids.Jump], 800, 60, onCanvas);
    check('No Demo moves a setlist on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => s.demo === '' && distinct(run, 'index') === 1));
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    const run = await sample([ids.Step, ids.Jump], 7000, 40);
    await shot('setlist-1-demo');
    const sent = await kit.sent();
    check('Demo: the set stepped by a foot on the pedal, a song at a time', () => {
      const seen = [...new Set(run[0].map((s) => s.index))];
      assert.ok(run[0].every((s) => s.demo === 'step') && seen.length >= 3 && run[0].some((s) => s.pedal) && run[0].some((s) => !s.pedal), seen.join(' '));
      assert.ok(seen.every((v, k) => k === 0 || v === (seen[k - 1] + 1) % 7), 'one at a time, in order');
    });
    check('Demo: scenes picked here and there by a hand reaching for them', () => {
      assert.ok(run[1].every((s) => s.demo === 'jump') && new Set(run[1].map((s) => s.index)).size >= 3 && run[1].some((s) => s.hand));
    });
    check('Demo: nothing is sent while it moves', () => assert.deepEqual(sent, []));
    await drag(ids.Jump, { release: false });
    const holding = await sample([ids.Jump], 300, 50);
    await kit.armHand();
    await page.mouse.up();
    const back = await sample([ids.Jump], 2800, 80);
    const handAt = await kit.lastHand();
    check('Demo: a hand on a row takes over, and two seconds after it lets go the Demo moves it again', () => {
      assert.ok(holding[0].every((s) => s.held && s.demo === ''), JSON.stringify(holding[0][0]));
      assert.ok(back[0].filter((s) => s.at - handAt < 1500).every((s) => s.demo === '') && back[0].at(-1).demo === 'jump');
    });
  }

  if (want('change')) {
    ids = await open('Change');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Slide, ids.Flash, ids.NameThrown, ids.Lamp], 5000, 20);
    await shot('setlist-2-change');
    const between = (r, key) => r.some((s) => s[key] && (Array.isArray(s[key]) ? s[key].length : true)) && r.some((s) => !(Array.isArray(s[key]) ? s[key].length : s[key]));
    check('Change: the highlight sliding to the new scene, and still between', () => assert.ok(between(run[0], 'slide') && new Set(run[0].map((s) => s.index)).size >= 2));
    check('Change: the new scene flashing as it is called, and not between', () => assert.ok(between(run[1], 'flash')));
    check('Change: the new scene\'s name thrown up', () => {
      const names = new Set(run[2].flatMap((s) => s.thrown));
      assert.ok(names.size >= 1 && [...names].every((n) => ['Opener', 'Drive', 'Ballad', 'Hold On', 'Breakdown', 'Anthem', 'Closer'].includes(n)), [...names].join(', '));
    });
    check('Change: the header\'s lamp flaring at each change', () => assert.ok(between(run[3], 'lamp')));
  }

  if (want('ahead')) {
    ids = await open('Ahead');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.UpNext, ids.Progress, ids.TempoPulse], 5000, 30);
    await shot('setlist-3-ahead');
    check('Ahead: the scene up next outlined (none past the last song)', () => assert.ok(run[0].every((s) => s.next === (s.index === 6 ? 0 : 1))));
    check('Ahead: a bar of how far through the set, growing as it steps', () => {
      const widths = run[1].map((s) => s.progress);
      assert.ok(new Set(widths).size >= 2 && run[1].every((s, k) => k === 0 || s.index < run[1][k - 1].index || s.progress >= run[1][k - 1].progress), widths.join(' '));
    });
    check('Ahead: a dot beating at the scene\'s tempo', () => assert.ok(run[2].filter((s) => s.beat.length).length > 10 && new Set(run[2].flatMap((s) => s.beat.map((r) => r.toFixed(1)))).size > 5));
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole list; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1).moving));
      assert.ok(attention.every((run) => run.every((s) => s.demo === '')));
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Change');
    await kit.preview(true);
    const change = await sample([ids.Slide], 2600, 40);
    ids = await open('Ahead');
    await kit.preview(true);
    const ahead = await sample([ids.UpNext, ids.Progress], 1000, 60);
    check('Reduced motion: no Demo, no slide; up next and the progress are there', () => {
      assert.ok(change[0].every((s) => s.demo === '' && !s.slide) && distinct(change[0], 'index') === 1);
      assert.ok(ahead[0].every((s) => s.next === 1) && ahead[1].every((s) => s.progress > 0));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('setlistShowcase: all checks passed');
} finally {
  await kit.close();
}
