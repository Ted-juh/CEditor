/**
 * The Components showcase's Tab container panels (CE/panels/Components/Tab container/, scripts/
 * componentPanels.js), opened as File > Open opens them and played in Preview. Each container wears one
 * built-in preset (utils/tabPresets.js) and has three pages (knobs, sliders, buttons); all but Attention's are
 * paged by a Demo. This holds what each caption promises, read from what TabMotion.svelte draws over the
 * container (its data-tab-* and its marks), the layer that holds the page's children, and the children drawn.
 *
 *   - Strip: a bar gliding to the tab showing; the new tab flashing; a ring spreading from it.
 *   - Page: the page coming in from the side it went; fading in; its name thrown; a dot per page.
 *   - Demo: the pages in turn, the children drawn those of the page shown, and the session never written;
 *     never on the canvas; a hand on a tab takes over, and a while after it carries on from there.
 *   - Attention: the whole container moves; Look here when its script plays it.
 *   - Reduced motion: no Demo, nothing glides, flashes, spreads or comes in; the bar and the dots still say
 *     which page shows.
 *
 *   node browser-checks/tabContainerShowcase.mjs [screenshot-dir]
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
const PANELS = new URL('../../panels/Components/Tab container/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };
const PAGES = ['osc', 'filter', 'amp'];
const LABELS = ['OSC', 'FILTER', 'AMP'];

/** Open a showcase panel as File > Open does; every control's id by name, and each child's page by id. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Tab container ${name}.conspire`, PANELS);
  const text = readFileSync(path, 'utf8');
  const found = await page.evaluate(async ({ text, path }) => {
    const { deserializePanel } = await window.__ceImport('/src/CE_Application/stores/panelModel.js');
    const { addPanel } = await window.__ceImport('/src/CE_Application/stores/panels.js');
    const panel = deserializePanel(text, path, null);
    addPanel(panel);
    const ids = {};
    const pageOf = {};
    const walk = (list) => list.forEach((c) => {
      ids[c._children.Core.name] = c._children.Core.id;
      if (c._children.Core.tabPageId) pageOf[c._children.Core.id] = c._children.Core.tabPageId;
      walk(Object.values(c._children.Children?._children ?? {}).filter((x) => x?._children?.Core));
    });
    walk(panel.controls);
    return { ids, pageOf };
  }, { text, path: decodeURIComponent(path.pathname) });
  await kit.settle(600);
  const trust = page.getByRole('button', { name: 'Enable scripts for this session' });
  if (await trust.count()) { await trust.first().click(); await kit.settle(500); }
  return found;
}
const inPreview = (id) => `.preview-surface [data-control-id="${id}"]`;
const onCanvas = (id) => `.panel-surface:not(.preview-surface) [data-control-id="${id}"]`;

/** Every `every` ms for `ms`, what each named container draws. */
const sample = (ids, pageOf, ms, every = 30, where = inPreview, stepGlide = false) => page.evaluate(({ sels, pageOf, ms, every, stepGlide }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const starts = new WeakMap();
  const px = (el, prop) => (el ? Number.parseFloat(getComputedStyle(el)[prop]) : null);
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      if (!el) return;
      const tbm = el.querySelector(':scope .tbm');
      const layer = el.querySelector(':scope > .children-clip > .children-origin');
      const kids = layer ? [...layer.querySelectorAll('[data-control-id]')].map((k) => pageOf[k.dataset.controlId]).filter(Boolean) : [];
      const m = layer ? new DOMMatrix(getComputedStyle(layer).transform === 'none' ? undefined : getComputedStyle(layer).transform) : null;
      const indicator = tbm?.querySelector('.tbm-indicator');
      // The tour uses the page clock but the browser's CSS transition does
      // not. Read the real glide at the same elapsed time as the sampled tab.
      if (stepGlide && indicator) {
        for (const glide of indicator.getAnimations()) {
          if (glide.transitionProperty !== 'left') continue;
          if (!starts.has(glide)) {
            starts.set(glide, performance.now());
            glide.pause();
          }
          const elapsed = performance.now() - starts.get(glide);
          if (elapsed >= glide.effect.getComputedTiming().endTime) glide.finish();
          else glide.currentTime = elapsed;
        }
      }
      const ring = tbm?.querySelector('.tbm-ring');
      const dots = [...(tbm?.querySelectorAll('.tbm-dot') ?? [])];
      out[i].push({
        t: Math.round(performance.now() - t0),
        live: !!tbm,
        page: tbm ? Number(tbm.dataset.tabPage) : -1,
        shown: tbm ? Number(tbm.dataset.tabShown) : -1,
        playing: tbm?.dataset.tabPlaying === '1',
        kids: [...new Set(kids)],
        bar: px(indicator, 'left'),
        barTop: px(indicator, 'top'),
        flash: tbm?.querySelector('.tbm-flash') ? Number(getComputedStyle(tbm.querySelector('.tbm-flash')).opacity) : 0,
        flashLeft: px(tbm?.querySelector('.tbm-flash'), 'left'),
        ring: ring ? px(ring, 'width') : 0,
        name: tbm?.querySelector('.tbm-name')?.textContent ?? '',
        dots: dots.length,
        dotOn: dots.findIndex((d) => d.classList.contains('tbm-dot-on')),
        dx: m ? Math.round(m.e * 10) / 10 : 0,
        dy: m ? Math.round(m.f * 10) / 10 : 0,
        fade: layer ? Number(getComputedStyle(layer).opacity) : 1,
        running: el.getAnimations({ subtree: true }).filter((a) => a.playState === 'running' && !a.effect?.target?.closest?.('.children-clip, .tbm')).length,
      });
    });
    // Asked for every frame (20 ms or less), on each frame the page draws: a busy page runs a short
    // timer late, and a flash drawn between two late samples was not seen (CI, 2026-12-17).
    if (performance.now() - t0 >= ms) resolve(out);
    else if (every <= 20) requestAnimationFrame(snap);
    else setTimeout(snap, every);
  };
  snap();
}), { sels: ids.map(where), pageOf, ms, every, stepGlide });

const ONLY = String(process.env.TAB_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);
/** The pages a run went through, each once in a row. */
const pagesOf = (run) => run.map((s) => s.page).filter((p, i, all) => i === 0 || p !== all[i - 1]);
/** Every sample's children on the page it says it shows. */
const kidsFollow = (run) => run.every((s) => s.kids.length > 0 && s.kids.every((k) => k === PAGES[s.page]));
/** Where a tab is, from the container's box: the strip along its top, 24 high, three tabs. */
async function tabAt(id, index) {
  const b = await kit.box(id);
  return { x: b.x + (index + 0.5) * (b.w / 3), y: b.y + 12 };
}

try {
  let ids = {};
  let pageOf = {};
  if (want('strip')) {
    ({ ids, pageOf } = await open('Strip'));
    const strip = (controls, ms, interval) => sample(controls, pageOf, ms, interval, inPreview, true);
    const run = await sampleDemo(kit, strip, [ids.Slide, ids.Flash, ids.Ring], 6200, 30);
    await shot('tab-1-strip');
    check('Strip: each is paged by its Demo, the children drawn those of the page shown', () => {
      for (const r of run) {
        const seen = pagesOf(r);
        assert.ok(seen.length >= 4 && new Set(seen).size === 3, seen.join(' '));
        assert.ok(kidsFollow(r), JSON.stringify(r.find((s) => !s.kids.every((k) => k === PAGES[s.page]))));
      }
    });
    check('Strip: a bar gliding along the strip to the tab showing, at its foot', () => {
      const bars = run[0].map((s) => s.bar);
      const settled = run[0].filter((s, i) => i > 15 && run[0][i - 15].page === s.page);
      assert.ok(new Set(bars.map((b) => Math.round(b))).size > 8, 'it glides through places between the tabs');
      assert.ok(settled.every((s) => Math.abs(s.bar - (s.shown * 236 / 3 + 6)) < 1.5), JSON.stringify(settled.slice(0, 3)));
      assert.ok(run[0].every((s) => Math.abs(s.barTop - 20) < 1.5), 'along the foot of the 24-high strip');
    });
    check('Strip: the new tab flashing over it; a ring spreading from it', () => {
      const flashes = run[1].filter((s) => s.flash > 0.05);
      assert.ok(flashes.length >= 3 && flashes.every((s) => Math.abs(s.flashLeft - (s.shown * 236 / 3 + 1)) < 1.5), JSON.stringify(flashes.slice(0, 3)));
      assert.ok(run[1].some((s) => s.flash === 0), 'and gone between changes');
      const rings = run[2].map((s) => s.ring).filter((w) => w > 0);
      assert.ok(rings.length >= 4 && Math.max(...rings) > Math.min(...rings) + 8, rings.slice(0, 10).join(' '));
    });
  }

  if (want('page')) {
    ({ ids, pageOf } = await open('Page'));
    // The dots follow the page two frames after the children mount. Step the
    // tour while sampling so a busy mount cannot skip a page between reads.
    const pages = (controls, ms, interval) => sample(controls, pageOf, ms, interval);
    const run = await sampleDemo(kit, pages, [ids.SlideIn, ids.FadeIn, ids.Name, ids.Dots], 6200, 25);
    await shot('tab-2-page');
    check('Page: the page coming in from the side it went', () => {
      const moved = run[0].filter((s) => s.dx !== 0);
      assert.ok(moved.length >= 3, 'it moves');
      // On to a later page it comes from the right; back to the first, from the left.
      const forward = run[0].filter((s, i) => s.dx !== 0 && s.page > 0);
      const back = run[0].filter((s) => s.dx !== 0 && s.page === 0);
      assert.ok(forward.every((s) => s.dx > 0) && back.every((s) => s.dx < 0), JSON.stringify(moved.map((s) => [s.page, s.dx])));
      assert.ok(run[0].every((s) => s.dy === 0 && s.fade === 1), 'only along the strip, not faded');
      assert.ok(kidsFollow(run[0]));
    });
    check('Page: fading in; its name thrown up over it', () => {
      assert.ok(run[1].some((s) => s.fade < 0.5) && run[1].every((s) => s.dx === 0), 'faded, not moved');
      const named = run[2].filter((s) => s.name);
      assert.ok(named.length >= 3 && named.every((s) => s.name === LABELS[s.shown]), JSON.stringify(named.slice(0, 3)));
      assert.ok(run[2].some((s) => !s.name), 'and gone between changes');
    });
    check('Page: a dot per page along its foot, the one showing drawn long', () => {
      assert.ok(run[3].every((s) => s.dots === 3 && s.dotOn === s.shown));
      // The marks follow the page once it is drawn, two frames on: they lag it only that long.
      const lagging = run[3].filter((s) => s.shown !== s.page).length;
      assert.ok(lagging <= run[3].length / 10, `${lagging} of ${run[3].length} samples behind the page`);
      const seen = [...new Set(run[3].map((s) => s.dotOn))];
      assert.equal(seen.length, 3, `active dots: ${seen.join(' ')}`);
    });
  }

  if (want('demo')) {
    ({ ids, pageOf } = await open('Demo'));
    const editing = await sample([ids.Tour], pageOf, 900, 60, onCanvas);
    check('No Demo pages a container on the editor\'s canvas', () => {
      assert.ok(editing[0].length > 5 && editing[0].every((s) => !s.live && s.kids.every((k) => k === 'osc')), JSON.stringify(editing[0][0]));
    });
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.Tour], pageOf, 6000, 60);
    await shot('tab-3-demo');
    check('Demo: the pages in turn, the children those of the page shown', () => {
      const seen = pagesOf(run[0]);
      assert.ok(seen.length >= 4 && seen.slice(0, 4).join() === '0,1,2,0', seen.join(' '));
      assert.ok(kidsFollow(run[0]));
    });
    const session = await kit.session(ids.Tour);
    check('Demo: drawn only: the session\'s page never written', () => {
      assert.ok(session?.sectionValues?.TabContainer?.pageIndex === undefined, JSON.stringify(session?.sectionValues?.TabContainer));
    });
    await kit.click(await tabAt(ids.Tour, 2));
    const held = await sample([ids.Tour], pageOf, 1500, 60);
    const after = await kit.session(ids.Tour);
    const back = await sample([ids.Tour], pageOf, 3600, 60);
    check('Demo: a hand on a tab takes it over: that page, written; a while after, the Demo carries on from it', () => {
      assert.equal(after?.sectionValues?.TabContainer?.pageIndex, 2);
      assert.ok(held[0].every((s) => !s.playing && s.page === 2 && s.kids.every((k) => k === 'amp')), JSON.stringify(held[0].map((s) => [s.playing, s.page])));
      const resumed = back[0].filter((s) => s.playing);
      assert.ok(resumed.length && resumed[0].page === 2 && resumed.some((s) => s.page === 0), JSON.stringify(back[0].map((s) => [s.playing, s.page])));
    });
  }

  if (want('attention')) {
    ({ ids, pageOf } = await open('Attention'));
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], pageOf, 5200, 100);
    check('Attention: Pulse and Breathe move the whole container; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.running > 0), JSON.stringify(run.at(-1)));
      assert.ok(attention.every((run) => run.every((s) => !s.live && s.kids.every((k) => k === 'osc'))), 'no Tab motion on them, page one shown');
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ({ ids, pageOf } = await open('Strip'));
    await kit.preview(true);
    const strip = await sample([ids.Slide, ids.Flash], pageOf, 2400, 80);
    ({ ids, pageOf } = await open('Page'));
    await kit.preview(true);
    const pg = await sample([ids.SlideIn, ids.Dots], pageOf, 2400, 80);
    check('Reduced motion: no Demo, nothing flashes or comes in; the bar and the dots still say which page shows', () => {
      assert.ok([...strip, ...pg].every((r) => r.every((s) => !s.playing && s.page === 0 && s.flash === 0 && s.dx === 0)));
      assert.ok(strip[0].every((s) => Math.abs(s.bar - 6) < 1.5));
      assert.ok(pg[1].every((s) => s.dots === 3 && s.dotOn === 0));
    });
    await kit.click(await tabAt(ids.SlideIn, 1));
    const moved = await sample([ids.SlideIn], pageOf, 600, 40);
    check('Reduced motion: a hand still changes the page, and it does not slide in', () => {
      assert.ok(moved[0].every((s) => s.page === 1 && s.dx === 0 && s.kids.every((k) => k === 'filter')), JSON.stringify(moved[0][0]));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('tabContainerShowcase: all checks passed');
} finally {
  await kit.close();
}
