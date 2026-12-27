/**
 * The Components showcase's Listbox panels (CE/panels/Components/Listbox/, scripts/componentPanels.js),
 * opened as File > Open opens them and played in Preview. Each list wears one built-in preset
 * (utils/listboxPresets.js), and this holds what its caption promises, read from what is drawn: the list's
 * `data-lb-*` (the highlight, the pick, whether the Demo plays), its rows' classes, the flash and the pulse
 * over the picked row, the scroll.
 *
 *   - Demo: the highlight walked down the list, picking now and then, the list scrolled with it; any other
 *     row picked; nothing sent; a pointer over the list takes over, and a while after it leaves the Demo
 *     carries on; none of it on the canvas.
 *   - Hover: Glow, Slide, Scale and Icon on the row the Demo's highlight is on.
 *   - Select: the bar gliding to the pick, the scroll gliding (Smooth scroll) or jumping, the flash, the pulse.
 *   - Rows: the rows arriving one after another as the panel opens; the edges faded.
 *   - Attention: the whole list moves; Look here when its script plays it.
 *   - Reduced motion: no Demo, no flash, no pulse, the rows there at once.
 *
 *   node browser-checks/listboxShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2100, height: 1100 });
const { page } = kit;
// Keep the same clock across sections. It runs in real time outside the stepped demo.
await page.clock.install();
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
const PANELS = new URL('../../panels/Components/Listbox/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Listbox ${name}.conspire`, PANELS);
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

/** Every `every` ms for `ms`, what each named list draws. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      const lb = el?.querySelector('.listbox');
      if (!lb) return;
      const rows = [...lb.querySelectorAll('.listbox-row')];
      const hov = rows.findIndex((r) => r.classList.contains('hovered'));
      const hovRow = rows[hov];
      const scroll = lb.querySelector('.listbox-scroll');
      const m = /translateY\((-?[\d.]+)px\)/.exec(scroll?.style.transform ?? '');
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        playing: lb.dataset.lbPlaying === '1', hover: Number(lb.dataset.lbHover), pick: Number(lb.dataset.lbPick),
        hovered: hov, hovClasses: hovRow ? [...hovRow.classList].filter((c) => c.startsWith('hov-')) : [],
        hovTransform: hovRow ? getComputedStyle(hovRow).transform : '', hovShadow: hovRow ? getComputedStyle(hovRow).boxShadow : '',
        hovIcon: hovRow ? Number(getComputedStyle(hovRow.querySelector('.lb-icon-glyph') ?? hovRow).opacity) : -1,
        otherIcon: rows.find((r, k) => k !== hov)?.querySelector('.lb-icon-glyph') ? Number(getComputedStyle(rows.find((r, k) => k !== hov).querySelector('.lb-icon-glyph')).opacity) : -1,
        selected: rows.findIndex((r) => r.getAttribute('aria-selected') === 'true'),
        indicator: lb.querySelector('.listbox-sel-indicator')?.getBoundingClientRect().top ?? null,
        flash: Number(lb.querySelector('.lb-flash')?.style.opacity ?? 0), pulse: !!lb.querySelector('.lb-pulse'),
        pulseOpacity: lb.querySelector('.lb-pulse') ? Number(getComputedStyle(lb.querySelector('.lb-pulse')).opacity) : -1,
        scroll: m ? -Number(m[1]) : 0, scrollDrawn: scroll ? Math.round(scroll.getBoundingClientRect().top - lb.getBoundingClientRect().top) : 0,
        smooth: !!scroll?.classList.contains('lb-demo-scroll'),
        cascading: rows.filter((r) => r.classList.contains('lb-cascade')).length,
        rowOpacity: rows.slice(0, 6).map((r) => Number(getComputedStyle(r).opacity).toFixed(2)),
        fade: lb.classList.contains('fade-edges'),
        moving: el.getAnimations({ subtree: true }).filter((a) => a.playState === 'running').map((a) => a.animationName ?? a.transitionProperty ?? 'x'),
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
const ONLY = String(process.env.LISTBOX_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Browse, ids.Jump], 800, 60, onCanvas);
    check('No Demo browses a list on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => !s.playing) && distinct(run, 'selected') === 1 && run.every((s) => s.hovered === -1), JSON.stringify(run[0]));
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    // Browse derives its row from elapsed time. A busy real frame can span
    // an entire row. Drive the Demo and its sampler on the same page clock.
    await page.clock.pauseAt(await page.evaluate(() => Date.now() + 1000));
    let run;
    try {
      const recording = sample([ids.Browse, ids.Jump], 8000, 16);
      await page.clock.runFor(8016);
      run = await recording;
    } finally {
      await page.clock.resume();
    }
    await shot('listbox-1-demo');
    const sent = await kit.sent();
    check('Demo: Browse walks the highlight down the rows, picking now and then, the list scrolling with it', () => {
      const hovers = run[0].map((s) => s.hovered).filter((h, k, all) => k === 0 || h !== all[k - 1]);
      assert.ok(hovers.length >= 8, hovers.join(' '));
      assert.ok(hovers.slice(1).every((h, k) => h === hovers[k] + 1 || h === 0), `in turn: ${hovers.join(' ')}`);
      assert.ok(distinct(run[0], 'selected') >= 3 && run[0].every((s) => s.selected === s.pick));
      assert.ok(Math.max(...run[0].map((s) => s.scroll)) > 40, 'scrolled down');
    });
    check('Demo: Jump picks any other row, the highlight with it', () => {
      const picks = run[1].map((s) => s.selected).filter((h, k, all) => k === 0 || h !== all[k - 1]);
      assert.ok(picks.length >= 5 && new Set(picks).size >= 4 && run[1].every((s) => s.hovered === s.selected), picks.join(' '));
    });
    check('Demo: nothing is sent while it browses', () => assert.deepEqual(sent, []));
    const b = await page.locator(`${inPreview(ids.Browse)} .listbox`).first().boundingBox();
    await page.mouse.move(b.x + b.width / 2, b.y + 30);
    const held = await sample([ids.Browse], 1500, 80);
    await kit.armHand();
    await page.mouse.move(b.x - 60, b.y - 60);
    const back = await sample([ids.Browse], 3600, 80);
    const handAt = await kit.lastHand();
    check('Demo: a pointer over the list takes it over, and a while after it leaves the Demo browses again', () => {
      assert.ok(held[0].slice(3).every((s) => !s.playing), JSON.stringify(held[0].map((s) => [s.playing, s.hover])));
      assert.ok(back[0].filter((s) => s.at - handAt < 1500).every((s) => !s.playing) && back[0].some((s) => s.playing));
    });
  }

  if (want('hover')) {
    ids = await open('Hover');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Glow, ids.Slide, ids.Scale, ids.Icon], 2500, 60);
    await shot('listbox-2-hover');
    const on = (r) => r.filter((s) => s.hovered >= 0);
    check('Hover: Glow outlines, Slide nudges, Scale grows the row the highlight is on', () => {
      assert.ok(on(run[0]).length > 10 && on(run[0]).every((s) => s.hovClasses.includes('hov-glow') && s.hovShadow !== 'none'));
      assert.ok(on(run[1]).some((s) => /matrix\(1, 0, 0, 1, [1-9]/.test(s.hovTransform)), on(run[1]).map((s) => s.hovTransform).slice(-3).join(' '));
      assert.ok(on(run[2]).some((s) => /matrix\(1\.0[1-9]/.test(s.hovTransform)), on(run[2]).map((s) => s.hovTransform).slice(-3).join(' '));
    });
    check('Hover: Icon shows the row\'s icon there and nowhere else', () => {
      const r = on(run[3]).filter((s) => s.t > 300);
      // Each fades in and out over 120 ms as the highlight moves: most frames, not every one.
      const clear = r.filter((s) => s.hovIcon > 0.9 && s.otherIcon < 0.1);
      assert.ok(r.length > 10 && clear.length >= r.length * 0.7, `${clear.length} of ${r.length}`);
    });
  }

  if (want('select')) {
    ids = await open('Select');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Glide, ids.SmoothScroll, ids.PickFlash, ids.PickPulse], 6000, 25);
    await shot('listbox-3-select');
    check('Select: the selection bar glides to each pick, through the rows between', () => {
      const tops = run[0].map((s) => s.indicator).filter((v) => v !== null);
      assert.ok(tops.length > 20 && new Set(tops.map((v) => Math.round(v))).size > 6, `${new Set(tops.map((v) => Math.round(v))).size} places`);
    });
    check('Select: Smooth scroll glides the list where the others jump', () => {
      assert.ok(run[1].some((s) => s.smooth) && run[0].every((s) => !s.smooth));
      const drawn = new Set(run[1].map((s) => s.scrollDrawn)).size;
      const jumped = new Set(run[2].map((s) => s.scrollDrawn)).size;
      assert.ok(drawn > jumped + 3, `glides through ${drawn} places, jumps through ${jumped}`);
    });
    check('Select: the picked row flashes as each pick lands, and fades', () => {
      assert.ok(run[2].some((s) => s.flash > 0.3) && run[2].some((s) => s.flash === 0));
    });
    check('Select: the picked row breathing', () => {
      const o = run[3].map((s) => s.pulseOpacity).filter((v) => v >= 0);
      assert.ok(run[3].every((s) => s.pulse) && Math.max(...o) > 0.2 && Math.min(...o) < 0.05, `${Math.min(...o)}..${Math.max(...o)}`);
    });
  }

  if (want('rows')) {
    ids = await open('Rows');
    await kit.preview(true);
    const run = await sample([ids.Cascade, ids.FadeEdges], 1400, 20);
    await shot('listbox-4-rows');
    check('Rows: the rows arrive one after another as the panel opens, then stay', () => {
      const early = run[0].find((s) => s.cascading && s.rowOpacity.some((o) => Number(o) < 0.5) && s.rowOpacity.some((o) => Number(o) > 0.9));
      assert.ok(early, JSON.stringify(run[0].slice(0, 4).map((s) => s.rowOpacity)));
      assert.ok(early.rowOpacity.indexOf(early.rowOpacity.find((o) => Number(o) < 0.5)) > early.rowOpacity.findIndex((o) => Number(o) > 0.9), 'the first first');
      assert.ok(run[0].at(-1).cascading === 0 && run[0].at(-1).rowOpacity.every((o) => o === '1.00'));
    });
    check('Rows: the edges faded where the list goes on', () => assert.ok(run[1].every((s) => s.fade)));
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole list; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1).moving));
      assert.ok(attention.every((run) => run.every((s) => !s.playing)), 'no Demo on them');
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Select');
    await kit.preview(true);
    await kit.settle(300);
    const select = await sample([ids.PickFlash, ids.PickPulse], 2400, 60);
    ids = await open('Rows');
    await kit.preview(true);
    const rows = await sample([ids.Cascade], 600, 30);
    check('Reduced motion: no Demo, no flash, no pulse, the rows there at once', () => {
      assert.ok(select.every((r) => r.every((s) => !s.playing && s.flash === 0 && !s.pulse)) && distinct(select[0], 'selected') === 1);
      assert.ok(rows[0].every((s) => s.cascading === 0 && s.rowOpacity.every((o) => o === '1.00')));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('listboxShowcase: all checks passed');
} finally {
  await kit.close();
}
