/**
 * The Components showcase's Combobox panels (CE/panels/Components/Combobox/, scripts/componentPanels.js),
 * opened as File > Open opens them and played in Preview. Each combobox wears one built-in preset
 * (utils/comboboxPresets.js), and this holds what its caption promises, read from what is drawn: the
 * shown option (`.text-glyphs`), the overlay (`.cbm`, its flash, dots and count), the arrow, and the list
 * the Preview surface opens (`.panel-combobox-menu`).
 *
 *   - Demo: an option chosen now and then, the next in turn or any other; nothing sent; the list opened
 *     by a hand holds it, and a while after it closes the Demo carries on; none of it on the canvas.
 *   - Choose: each swap plays as a Demo chooses, the old option leaving on a ghost.
 *   - Open: the arrow turned over while the list is open; the list dropping open, its rows one after
 *     another; the highlight one block gliding between rows; the box flashing as a choice lands.
 *   - Place: a dot an option, the chosen lit; the count.
 *   - Attention: the whole box moves; Look here when its script plays it.
 *   - Reduced motion: no Demo, no flash; the dots and the count are there; the arrow turns, unanimated.
 *
 *   node browser-checks/comboboxShowcase.mjs [screenshot-dir]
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
const PANELS = new URL('../../panels/Components/Combobox/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Combobox ${name}.conspire`, PANELS);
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

/** Every `every` ms for `ms`, what each named combobox draws. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      if (!el) return;
      const id = el.getAttribute('data-control-id');
      const glyphs = el.querySelector('.text-span:not(.text-ghost) .text-glyphs');
      const cbm = el.querySelector('.cbm');
      const arrow = el.querySelector('.combobox-arrow');
      const menu = [...document.querySelectorAll('.panel-combobox-menu')].find((m) => m.dataset.controlId === id);
      const block = menu?.querySelector('.cb-glide-block');
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        words: glyphs?.textContent ?? '',
        cbm: !!cbm, playing: cbm?.dataset.cbPlaying === '1', chosen: Number(cbm?.dataset.cbChosen ?? -9),
        flash: Number(el.querySelector('.cbm-flash')?.style.opacity ?? -1),
        dots: el.querySelectorAll('.cbm-dot').length, lit: [...el.querySelectorAll('.cbm-dot')].findIndex((d) => d.classList.contains('lit')),
        count: el.querySelector('.cbm-count')?.textContent ?? '',
        turned: !!arrow?.classList.contains('cb-turned'), turns: !!arrow?.classList.contains('cb-turns'),
        arrowTransform: arrow ? getComputedStyle(arrow).transform : '',
        menu: !!menu, drop: !!menu?.classList.contains('cb-drop'), below: !!menu && menu.getBoundingClientRect().top >= el.getBoundingClientRect().bottom - 1,
        delays: menu ? [...menu.querySelectorAll('[role="option"]')].map((b) => b.style.animationDelay) : [],
        block: block ? Math.round(Number.parseFloat(block.style.top)) : null,
        blockDrawn: block ? Math.round(block.getBoundingClientRect().top - menu.getBoundingClientRect().top) : null,
        ghost: !!el.querySelector('.text-ghost'),
        moving: [...el.getAnimations({ subtree: true }), ...(menu?.getAnimations({ subtree: true }) ?? [])].filter((a) => a.playState === 'running').map((a) => a.animationName ?? a.transitionProperty ?? 'x'),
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
const ONLY = String(process.env.COMBOBOX_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);
const box = async (id) => page.locator(inPreview(id)).first().boundingBox();
const openList = async (id) => { const b = await box(id); await page.mouse.click(b.x + b.width / 2, b.y + b.height / 2); await wait(60); };
const closeList = async () => { await page.keyboard.press('Escape'); await wait(80); };

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Step, ids.Jump], 800, 60, onCanvas);
    check('No Demo chooses on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => !s.cbm) && distinct(run, 'words') === 1, JSON.stringify(run[0]));
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    const run = await sample([ids.Step, ids.Jump], 7000, 50);
    await shot('combobox-1-demo');
    const sent = await kit.sent();
    check('Demo: Step chooses the next option in turn, round again', () => {
      const order = run[0].map((s) => s.words).filter((w, k, all) => k === 0 || w !== all[k - 1]);
      const options = ['Saw', 'Square', 'Triangle', 'Sine', 'Noise'];
      assert.ok(order.length >= 4, order.join(' '));
      for (let k = 1; k < order.length; k += 1) assert.equal(options.indexOf(order[k]), (options.indexOf(order[k - 1]) + 1) % options.length, order.join(' '));
    });
    check('Demo: Jump chooses any other option each time', () => {
      const order = run[1].map((s) => s.words).filter((w, k, all) => k === 0 || w !== all[k - 1]);
      assert.ok(order.length >= 4 && new Set(order).size >= 3, order.join(' '));
    });
    check('Demo: nothing is sent while it chooses', () => assert.deepEqual(sent, []));
    await openList(ids.Step);
    const held = await sample([ids.Step], 1600, 80);
    await kit.armHand();
    await closeList();
    const back = await sample([ids.Step], 3600, 80);
    const handAt = await kit.lastHand();
    check('Demo: the list opened takes it over, and a while after it closes the Demo chooses again', () => {
      assert.ok(held[0].every((s) => s.menu && !s.playing) && distinct(held[0], 'words') === 1, JSON.stringify(held[0].map((s) => [s.menu, s.playing, s.words])));
      assert.ok(back[0].filter((s) => s.at - handAt < 1500).every((s) => !s.playing) && back[0].some((s) => s.playing));
    });
  }

  if (want('choose')) {
    ids = await open('Choose');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Roll, ids.Push, ids.Crossfade, ids.Decode], 4000, 25);
    await shot('combobox-2-choose');
    check('Choose: each swap plays as the Demo chooses, the old option leaving on a ghost (not Decode\'s)', () => {
      for (const r of run) assert.ok(distinct(r, 'words') >= 2 && r.some((s) => s.moving.length));
      for (const r of run.slice(0, 3)) assert.ok(r.some((s) => s.ghost));
      assert.ok(run[3].every((s) => !s.ghost));
    });
  }

  if (want('open')) {
    ids = await open('Open');
    await kit.preview(true);
    await kit.settle(300);
    await openList(ids.ArrowTurn);
    const turned = await sample([ids.ArrowTurn], 400, 40);
    await closeList();
    const unturned = await sample([ids.ArrowTurn], 400, 40);
    check('Open: the arrow turned over while the list is open, back when it closes, turning', () => {
      assert.ok(turned[0].at(-1).turned && turned[0].every((s) => s.turns) && /matrix\(-1/.test(turned[0].at(-1).arrowTransform), turned[0].at(-1).arrowTransform);
      assert.ok(!unturned[0].at(-1).turned && !/matrix\(-1/.test(unturned[0].at(-1).arrowTransform));
    });
    await openList(ids.Drop);
    const drop = await sample([ids.Drop], 300, 15);
    await closeList();
    check('Open: the list drops open under the box, its rows arriving one after another', () => {
      const s = drop[0].find((x) => x.menu);
      assert.ok(s && s.drop && s.delays.length >= 4, JSON.stringify(s));
      assert.ok(drop[0].filter((x) => x.menu).at(-1).below, 'under the box it hangs from');
      const ms = s.delays.map((d) => Number.parseFloat(d));
      assert.ok(ms.every((d, k) => k === 0 || d > ms[k - 1]), s.delays.join(' '));
      assert.ok(drop[0].some((x) => x.moving.some((n) => /cb-(drop|row)/.test(n))), 'it moves');
    });
    await openList(ids.Glide);
    const rows = page.locator('.panel-combobox-menu [role="option"]');
    const first = await rows.nth(0).boundingBox();
    const fourth = await rows.nth(3).boundingBox();
    await page.mouse.move(first.x + 20, first.y + first.height / 2);
    await wait(250);
    await page.mouse.move(fourth.x + 20, fourth.y + fourth.height / 2);
    const glide = await sample([ids.Glide], 260, 10);
    await closeList();
    check('Open: the highlight one block, gliding from row to row', () => {
      const drawn = glide[0].map((s) => s.blockDrawn).filter((v) => v !== null);
      const target = glide[0].at(-1).block;
      assert.ok(drawn.length > 5 && target > 40, JSON.stringify(drawn));
      assert.ok(drawn.some((v) => v > drawn[0] + 4 && v < target - 4), `in between: ${drawn.join(' ')} to ${target}`);
      assert.ok(Math.abs(drawn.at(-1) - target) <= 2, `lands: ${drawn.at(-1)} ${target}`);
    });
    const flash = await sample([ids.PickFlash], 4000, 25);
    await shot('combobox-3-open');
    check('Open: the box flashes as a choice lands, and fades', () => {
      assert.ok(flash[0].some((s) => s.flash > 0.2) && flash[0].some((s) => s.flash === 0), flash[0].map((s) => s.flash).join(' '));
    });
  }

  if (want('place')) {
    ids = await open('Place');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Dots, ids.Count], 4000, 50);
    await shot('combobox-4-place');
    check('Place: a dot an option, the chosen one lit, moving with the choice', () => {
      assert.ok(run[0].every((s) => s.dots === 5 && s.lit === s.chosen) && distinct(run[0], 'lit') >= 2, JSON.stringify(run[0].slice(0, 3)));
    });
    check('Place: the choice\'s place counted, n of the options', () => {
      assert.ok(run[1].every((s) => /^[1-5]\/5$/.test(s.count) && s.count === `${s.chosen + 1}/5`) && distinct(run[1], 'count') >= 2, run[1].map((s) => s.count).join(' '));
    });
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole box; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1).moving));
      assert.ok(attention.every((run) => run.every((s) => !s.cbm)), 'no Combobox motion on them');
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Place');
    await kit.preview(true);
    await kit.settle(300);
    const place = await sample([ids.Dots, ids.Count], 2400, 60);
    ids = await open('Open');
    await kit.preview(true);
    await kit.settle(300);
    await openList(ids.ArrowTurn);
    const arrow = await sample([ids.ArrowTurn], 300, 50);
    await closeList();
    check('Reduced motion: no Demo, no flash; the dots and the count are there; the arrow turns, unanimated', () => {
      assert.ok(place.every((r) => r.every((s) => !s.playing) && distinct(r, 'words') === 1));
      assert.ok(place[0].every((s) => s.dots === 5 && s.lit === 0) && place[1].every((s) => s.count === '1/5'));
      assert.ok(arrow[0].at(-1).turned && arrow[0].every((s) => !s.turns));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('comboboxShowcase: all checks passed');
} finally {
  await kit.close();
}
