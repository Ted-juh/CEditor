// menuBarMotion.js — run in the editor's page by meterButtonParts.py (`menuBarMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Menu Bar's motion (the
// Components showcase's Menu Bar) on the showcase's own panels, where playerMenuBar.mjs plays it in Chromium,
// and takes a picture of each.
//
// The motion is HTML over the bar (MenuBarMotion.svelte): a line gliding by a CSS transition, a flash and a
// ring over a title, each placed where the browser laid the title out. What is WebKit's to get right: the
// line under the title lit, inside its sides, at the bar's foot; the flash over that title; the Demo's titles
// lit in turn and drawn lit by the bar itself; a real pointer taking the Demo over, the line following it,
// and a real click opening a menu with a flash; and how fast it goes, noted, not checked.
(async () => {
  const checks = [];
  const notes = [];
  const check = (name, ok, detail = '') => checks.push({ name, ok: !!ok, detail: ok ? '' : String(detail) });
  const wait = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
  const cmd = (c) => new Promise((resolve) => { window.__cmdDone = resolve; document.title = `CMD:${JSON.stringify(c)}`; });
  const log = (text) => cmd({ log: text });
  const imp = window.__ceImport;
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
    const open = async (key) => {
      setPreviewModeEnabled(false);
      await wait(400);
      const panel = deserializePanel(window.__PANELS[key], `/tmp/${key}.conspire`, null);
      addPanel(panel);
      await wait(1500);
      await trust();
      const ids = {};
      panel.controls.forEach((c) => { ids[c._children.Core.name] = c._children.Core.id; });
      return ids;
    };
    // Where things are, in the bar's own pixels: the canvas is drawn at a scale, so each is divided by it.
    const sample = (ids, ms, every = 30) => new Promise((resolve) => {
      const out = ids.map(() => []);
      const t0 = performance.now();
      const snap = () => {
        ids.forEach((id, i) => {
          const el = elOf(id);
          const mbm = el?.querySelector('.mbm');
          if (!mbm) return;
          const box = el.getBoundingClientRect();
          const k = box.width / 236;
          const rect = (node) => { if (!node) return null; const r = node.getBoundingClientRect(); return { x: (r.x - box.x) / k, y: (r.y - box.y) / k, w: r.width / k, h: r.height / k }; };
          const line = mbm.querySelector('.mbm-line');
          const shown = mbm.dataset.menubarShown;
          out[i].push({
            t: Math.round(performance.now() - t0),
            shown, playing: mbm.dataset.menubarPlaying === '1',
            title: rect(shown ? el.querySelector(`[data-menubar-item="${shown}"]`) : null),
            lit: [...el.querySelectorAll('.menubar > .title.lit')].map((t) => t.dataset.menubarItem),
            line: line ? { ...rect(line), on: !line.classList.contains('mbm-line-off') } : null,
            flash: rect(mbm.querySelector('.mbm-flash')), ring: rect(mbm.querySelector('.mbm-ring')),
          });
        });
        if (performance.now() - t0 < ms) setTimeout(snap, every);
        else resolve(out);
      };
      snap();
    });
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

    await log('title');
    let ids = await open('mb-title');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const tour = await sample([ids.Slide, ids.Flash, ids.Ring], 5000, 30);
    await cmd({ shot: 'mb-1-title' });
    check('Title: the Demo lights the titles in turn', new Set(tour[0].map((s) => s.shown).filter(Boolean)).size >= 3,
      JSON.stringify([...new Set(tour[0].map((s) => s.shown))]));
    check('Title: the bar draws the Demo\'s title lit, and only it', tour[0].filter((s) => s.shown).every((s) => s.lit.length === 1 && s.lit[0] === s.shown),
      JSON.stringify(tour[0].find((s) => !(s.lit.length === 1 && s.lit[0] === s.shown))));
    // Settled: on the same title for the last 400 ms.
    const settled = tour[0].filter((s) => {
      const since = tour[0].filter((o) => o.t <= s.t && o.t >= s.t - 400);
      return s.t >= 400 && s.title && since.length >= 2 && since.every((o) => o.shown === s.shown);
    });
    const underIt = (s) => s.line?.on && Math.abs(s.line.x - (s.title.x + 4)) < 1.5 && Math.abs(s.line.x + s.line.w - (s.title.x + s.title.w - 4)) < 1.5
      && Math.abs(s.line.y - (s.title.y + s.title.h - 3)) < 1.5 && s.line.y + s.line.h <= 28.5;
    check('Title: the line under the title lit, inside its sides, at the bar\'s foot', settled.length >= 5 && settled.every(underIt),
      `${settled.length} settled; ${JSON.stringify(settled.find((s) => !underIt(s)))}`);
    const between = tour[0].filter((s) => s.line && s.title && !settled.includes(s) && Math.abs(s.line.x - (s.title.x + 4)) > 2);
    check('Title: the line glides between the titles', between.length >= 1, `${between.length} between, of ${tour[0].length}`);
    const flashes = tour[1].filter((s) => s.flash && s.title);
    check('Title: the flash over the title the Demo opened', flashes.length >= 2 && flashes.every((s) => Math.abs(s.flash.x - s.title.x) < 1.5 && Math.abs(s.flash.w - s.title.w) < 1.5),
      JSON.stringify(flashes.slice(0, 2)));
    const rings = tour[2].filter((s) => s.ring && s.title);
    check('Title: the ring spreading from it, wider than the title', rings.length >= 2 && rings.some((s) => s.ring.w > s.title.w + 4), JSON.stringify(rings.slice(0, 2)));
    notes.push(`frame rate, Title panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview, the longest frame ${longest.toFixed(0)} ms`);

    // A real pointer on the Slide bar's View title: the Demo held, the line under View.
    const slideBox = elOf(ids.Slide).getBoundingClientRect();
    const view = elOf(ids.Slide).querySelector('[data-menubar-item="view"]').getBoundingClientRect();
    await cmd({ move: [view.x + view.width / 2, view.y + view.height / 2] });
    await wait(600);
    const held = await sample([ids.Slide], 1500, 60);
    check('Title: a real pointer takes the Demo over, the line under the title it is on', held[0].every((s) => !s.playing && s.shown === 'view' && underIt(s)),
      JSON.stringify(held[0].slice(-2)));
    // A real click on the Flash bar's MIDI title: its menu opens, and the title flashes.
    const flashBar = elOf(ids.Flash);
    const midi = flashBar.querySelector('[data-menubar-item="midi"]').getBoundingClientRect();
    const seen = new Promise((resolve) => {
      const mbm = flashBar.querySelector('.mbm');
      let got = false;
      const watch = new MutationObserver(() => { got ||= !!mbm.querySelector('.mbm-flash'); });
      watch.observe(mbm, { childList: true, subtree: true });
      setTimeout(() => { watch.disconnect(); resolve(got); }, 1500);
    });
    await cmd({ click: [midi.x + midi.width / 2, midi.y + midi.height / 2] });
    const flashed = await seen;
    const menuOpen = !!document.querySelector('.script-menu.placed');
    await cmd({ shot: 'mb-2-open' });
    check('Title: a real click opens the title\'s menu, and it flashes', flashed && menuOpen, JSON.stringify({ flashed, menuOpen }));
    notes.push(`frame rate, Title panel with a menu open: ${(await fps(2000)).toFixed(0)} fps, the longest frame ${longest.toFixed(0)} ms`);
    await cmd({ click: [slideBox.x - 40, slideBox.y + 200] });
    await wait(400);

    await log('demo');
    ids = await open('mb-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Tour], 5000, 60);
    await cmd({ shot: 'mb-3-demo' });
    check('Demo: the titles lit in turn, drawn lit by the bar', new Set(demo[0].map((s) => s.shown).filter(Boolean)).size >= 3
      && demo[0].filter((s) => s.shown).every((s) => s.lit[0] === s.shown), JSON.stringify(demo[0].map((s) => s.shown)));
    check('Demo: nothing opened', !document.querySelector('.script-menu.placed'));
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview, the longest frame ${longest.toFixed(0)} ms`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
