// tabContainerMotion.js — run in the editor's page by meterButtonParts.py (`tabContainerMotion.js` as its
// third argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Tab container's
// motion (the Components showcase's Tab container) where tabContainerShowcase.mjs plays it in Chromium, on the
// showcase's own panels, and takes a picture of each.
//
// The motion is HTML over the container (TabMotion.svelte): a bar gliding by a CSS transition, a flash and a
// ring over the tab, a name over the page, dots along its foot; and the page's children's layer moved and
// faded in by the Web Animations API. What is WebKit's to get right: the bar on the tab showing, at the
// strip's foot; the flash over the new tab; the page's layer coming in from the side and back to its place,
// inside the page's clip; the name over the page; a real click on a tab taking the Demo over; and how fast
// it goes, noted, not checked.
(async () => {
  const checks = [];
  const notes = [];
  const check = (name, ok, detail = '') => checks.push({ name, ok: !!ok, detail: ok ? '' : String(detail) });
  const wait = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
  const cmd = (c) => new Promise((resolve) => { window.__cmdDone = resolve; document.title = `CMD:${JSON.stringify(c)}`; });
  const log = (text) => cmd({ log: text });
  const imp = window.__ceImport;
  const PAGES = ['osc', 'filter', 'amp'];
  let error = '';
  try {
    for (let i = 0; i < 240 && !document.querySelector('.app'); i += 1) await wait(500);
    const { deserializePanel } = await imp('/src/CE_Application/stores/panelModel.js');
    const { addPanel } = await imp('/src/CE_Application/stores/panels.js');
    const { setPreviewModeEnabled } = await imp('/src/CE_Application/stores/interactionPreview.js');
    const elOf = (id) => document.querySelector(`.preview-surface [data-control-id="${id}"]`);
    const trust = async () => {
      for (let k = 0; k < 20; k += 1) {
        const button = [...document.querySelectorAll('button')].find((b) => b.textContent.includes('Enable scripts for this session'));
        if (button) { button.click(); await wait(600); return; }
        await wait(100);
      }
    };
    let pageOf = {};
    const open = async (key) => {
      setPreviewModeEnabled(false);
      await wait(400);
      const panel = deserializePanel(window.__PANELS[key], `/tmp/${key}.conspire`, null);
      addPanel(panel);
      await wait(1500);
      await trust();
      const ids = {};
      pageOf = {};
      const walk = (list) => list.forEach((c) => {
        ids[c._children.Core.name] = c._children.Core.id;
        if (c._children.Core.tabPageId) pageOf[c._children.Core.id] = c._children.Core.tabPageId;
        walk(Object.values(c._children.Children?._children ?? {}).filter((x) => x?._children?.Core));
      });
      walk(panel.controls);
      return ids;
    };
    const sample = (ids, ms, every = 30) => new Promise((resolve) => {
      const out = ids.map(() => []);
      const t0 = performance.now();
      const snap = () => {
        ids.forEach((id, i) => {
          const el = elOf(id);
          const tbm = el?.querySelector('.tbm');
          if (!tbm) return;
          const box = el.getBoundingClientRect();
          const rect = (node) => { if (!node) return null; const r = node.getBoundingClientRect(); return { x: r.x - box.x, y: r.y - box.y, w: r.width, h: r.height }; };
          const clip = el.querySelector(':scope > .children-clip');
          const layer = clip?.querySelector(':scope > .children-origin');
          const kids = [...(layer?.querySelectorAll('[data-control-id]') ?? [])].filter((k) => pageOf[k.dataset.controlId]);
          out[i].push({
            t: Math.round(performance.now() - t0),
            page: Number(tbm.dataset.tabPage), shown: Number(tbm.dataset.tabShown), playing: tbm.dataset.tabPlaying === '1',
            bar: rect(tbm.querySelector('.tbm-indicator')), flash: rect(tbm.querySelector('.tbm-flash')),
            name: tbm.querySelector('.tbm-name')?.textContent ?? '', nameAt: rect(tbm.querySelector('.tbm-name')),
            clip: rect(clip), kids: kids.map((k) => ({ page: pageOf[k.dataset.controlId], at: rect(k) })),
            opacity: layer ? Number(getComputedStyle(layer).opacity) : 1,
          });
        });
        if (performance.now() - t0 < ms) setTimeout(snap, every);
        else resolve(out);
      };
      snap();
    });
    // Frames a second, and the longest frame: a page change mounts the new page's controls, which is what
    // a long frame here is.
    let longest = 0;
    const fps = (ms = 3000) => new Promise((resolve) => {
      let frames = 0;
      longest = 0;
      const t0 = performance.now();
      let last = t0;
      const tick = () => {
        const t = performance.now();
        longest = Math.max(longest, t - last);
        last = t;
        frames += 1;
        if (t - t0 < ms) requestAnimationFrame(tick); else resolve(frames * 1000 / (t - t0));
      };
      requestAnimationFrame(tick);
    });
    const tabW = 236 / 3;

    await log('strip');
    let ids = await open('tc-strip');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(500);
    const strip = await sample([ids.Slide, ids.Flash], 6000, 30);
    await cmd({ shot: 'tc-1-strip' });
    // Settled: on the same page for the last 600 ms (by the clock, not by samples: WebKit's frames are fewer).
    const settled = strip[0].filter((s) => {
      const since = strip[0].filter((o) => o.t <= s.t && o.t >= s.t - 600);
      return s.t >= 600 && since.length >= 2 && since.every((o) => o.shown === s.shown);
    });
    check('Strip: the bar on the tab showing, along the strip\'s foot', settled.length >= 5 && settled.every((s) => Math.abs(s.bar.x - (s.shown * tabW + 6)) < 2 && Math.abs(s.bar.y - 20) < 2),
      `${settled.length} settled; ${JSON.stringify(settled.find((s) => !(Math.abs(s.bar.x - (s.shown * tabW + 6)) < 2)))}`);
    const between = strip[0].filter((s) => ![0, 1, 2].some((p) => Math.abs(s.bar.x - (p * tabW + 6)) < 1));
    check('Strip: the bar glides between the tabs', between.length >= 2, `${between.length} between, of ${strip[0].length}`);
    const flashes = strip[1].filter((s) => s.flash);
    check('Strip: the flash over the new tab', flashes.length >= 3 && flashes.every((s) => Math.abs(s.flash.x - (s.shown * tabW + 1)) < 2 && s.flash.y < 4), JSON.stringify(flashes.slice(0, 2)));
    check('Strip: the children drawn are the page\'s shown', strip[0].every((s) => s.kids.length && s.kids.every((k) => k.page === PAGES[s.page])));
    notes.push(`frame rate, Strip panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview, the longest frame ${longest.toFixed(0)} ms`);

    await log('page');
    ids = await open('tc-page');
    setPreviewModeEnabled(true);
    await wait(500);
    const pg = await sample([ids.SlideIn, ids.FadeIn, ids.Name], 6000, 20);
    await cmd({ shot: 'tc-2-page' });
    // A child's place on its page, once settled; while it comes in, offset along the strip only, and never
    // drawn outside the page (the clip holds it).
    const rest = {};
    pg[0].forEach((s, i) => { if (i > 20 && pg[0][i - 20].page === s.page) s.kids.forEach((k, n) => { rest[`${s.page}:${n}`] = k.at; }); });
    const moving = pg[0].filter((s) => s.kids.some((k, n) => rest[`${s.page}:${n}`] && Math.abs(k.at.x - rest[`${s.page}:${n}`].x) > 1));
    check('Page: the page\'s children come in from the side, along the strip only', moving.length >= 3
      && moving.every((s) => s.kids.every((k, n) => !rest[`${s.page}:${n}`] || Math.abs(k.at.y - rest[`${s.page}:${n}`].y) < 1)),
      JSON.stringify(moving.slice(0, 2)));
    check('Page: and to their places after', Object.keys(rest).length >= 6);
    check('Page: fading in', pg[1].some((s) => s.opacity < 0.5) && pg[1].at(-1).opacity === 1);
    const named = pg[2].filter((s) => s.name);
    check('Page: the name over the page, the page\'s', named.length >= 3 && named.every((s) => s.name === ['OSC', 'FILTER', 'AMP'][s.shown] && s.nameAt.y > 24 && s.nameAt.y + s.nameAt.h < 128),
      JSON.stringify(named.slice(0, 2)));
    notes.push(`frame rate, Page panel: ${(await fps(3000)).toFixed(0)} fps in Preview, the longest frame ${longest.toFixed(0)} ms`);

    await log('demo');
    ids = await open('tc-demo');
    setPreviewModeEnabled(true);
    await wait(500);
    const tour = await sample([ids.Tour], 4000, 60);
    check('Demo: the pages in turn', new Set(tour[0].map((s) => s.page)).size === 3);
    const box = elOf(ids.Tour).getBoundingClientRect();
    await cmd({ click: [box.x + 2.5 * tabW, box.y + 12] });
    await wait(150);
    const held = await sample([ids.Tour], 1400, 60);
    // Held on one page, nothing mounts: what the container costs with no page changing.
    notes.push(`frame rate, Demo panel held on a page: ${(await fps(1500)).toFixed(0)} fps in Preview, the longest frame ${longest.toFixed(0)} ms`);
    await cmd({ shot: 'tc-3-demo' });
    check('Demo: a real click on a tab takes it over: that page, held', held[0].every((s) => !s.playing && s.page === 2 && s.kids.every((k) => k.page === 'amp')),
      JSON.stringify(held[0].map((s) => [s.playing, s.page])));
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
