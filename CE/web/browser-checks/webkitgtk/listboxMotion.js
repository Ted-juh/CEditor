// listboxMotion.js — run in the editor's page by meterButtonParts.py (`listboxMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Listbox's motion (the
// Components showcase's Listbox) where listboxShowcase.mjs plays it in Chromium, on the showcase's own
// panels, and takes a picture of each.
//
// The list is HTML: rows transformed and outlined under the highlight, a selection indicator moved by a
// transition, the scroll a transform (with a transition when smooth), a flash and a pulse laid over the
// picked row, the rows' cascade a CSS animation. What is WebKit's to get right: the indicator landing on the
// picked row, the flash and the pulse over it, the picked row inside the list as it scrolls, a slid or
// grown row still in its place, the rows arriving in order; and how fast it goes, noted, not checked.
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
      return Object.fromEntries(panel.controls.map((c) => [c._children.Core.name, c._children.Core.id]));
    };
    const sample = (ids, ms, every = 30) => new Promise((resolve) => {
      const out = ids.map(() => []);
      const t0 = performance.now();
      const snap = () => {
        ids.forEach((id, i) => {
          const el = elOf(id);
          const lb = el?.querySelector('.listbox');
          if (!lb) return;
          const box = lb.getBoundingClientRect();
          const rect = (node) => { if (!node) return null; const r = node.getBoundingClientRect(); return { x: r.x - box.x, y: r.y - box.y, w: r.width, h: r.height }; };
          const rows = [...lb.querySelectorAll('.listbox-row')];
          const picked = rows.findIndex((r) => r.getAttribute('aria-selected') === 'true');
          const hov = rows.findIndex((r) => r.classList.contains('hovered'));
          out[i].push({
            t: Math.round(performance.now() - t0),
            box: { w: box.width, h: box.height },
            playing: lb.dataset.lbPlaying === '1',
            picked, pickedRow: rect(rows[picked]), hov, hovRow: rect(rows[hov]), otherRow: rect(rows.find((r, k) => k !== hov)),
            indicator: rect(lb.querySelector('.listbox-sel-indicator')),
            flash: rect(lb.querySelector('.lb-flash')), flashOpacity: Number(lb.querySelector('.lb-flash')?.style.opacity ?? 0),
            pulse: rect(lb.querySelector('.lb-pulse')),
            opacity: rows.slice(0, 6).map((r) => Number(getComputedStyle(r).opacity)),
            moving: el.getAnimations ? el.getAnimations({ subtree: true }).filter((a) => a.playState === 'running').length : 0,
          });
        });
        if (performance.now() - t0 < ms) setTimeout(snap, every);
        else resolve(out);
      };
      snap();
    });
    const fps = (ms = 3000) => new Promise((resolve) => {
      let frames = 0;
      const t0 = performance.now();
      const tick = () => { frames += 1; if (performance.now() - t0 < ms) requestAnimationFrame(tick); else resolve(frames * 1000 / (performance.now() - t0)); };
      requestAnimationFrame(tick);
    });
    const same = (a, b, d = 1.5) => a && b && Math.abs(a.x - b.x) < d && Math.abs(a.y - b.y) < d && Math.abs(a.w - b.w) < d && Math.abs(a.h - b.h) < d;

    // --- Select -------------------------------------------------------------------------------------------
    await log('select');
    let ids = await open('lbx-select');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const select = await sample([ids.Glide, ids.PickFlash, ids.PickPulse, ids.SmoothScroll], 6000, 30);
    await cmd({ shot: 'lbx-1-select' });
    const rested = select[0].filter((s, k, all) => s.indicator && s.pickedRow && k > 8 && all.slice(k - 8, k).every((p) => p.picked === s.picked));
    check('Select: the indicator lands on the picked row', rested.length > 10 && rested.every((s) => Math.abs(s.indicator.y - s.pickedRow.y) < 1.5 && Math.abs(s.indicator.h - s.pickedRow.h) < 1.5),
      JSON.stringify(rested.find((s) => !(Math.abs(s.indicator.y - s.pickedRow.y) < 1.5)) ?? rested[0]));
    const flashed = select[1].filter((s) => s.flash);
    check('Select: the flash over the picked row, as the pick lands', flashed.length > 2 && flashed.every((s) => same(s.flash, s.pickedRow)), JSON.stringify(flashed[0]));
    check('Select: the pulse over the picked row', select[2].filter((s) => s.pulse).length > 20 && select[2].filter((s) => s.pulse).every((s) => same(s.pulse, s.pickedRow)));
    // Once the highlight has rested a while: a smooth scroll is still gliding for 320 ms after a move.
    const rested400 = (r) => r.filter((s, k) => s.hovRow && r.slice(0, k).filter((p) => p.t >= s.t - 400).every((p) => p.hov === s.hov) && r.slice(0, k).some((p) => p.t <= s.t - 400));
    const inView = (r) => rested400(r).length > 5 && rested400(r).every((s) => s.hovRow.y >= -1 && s.hovRow.y + s.hovRow.h <= s.box.h + 1);
    check('Select: the list scrolled to keep the highlight in view, gliding or jumping', inView(select[3]) && inView(select[1]) && new Set(select[3].map((s) => Math.round(s.hovRow?.y ?? 0))).size > 6);
    notes.push(`frame rate, Select panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview`);

    // --- Hover --------------------------------------------------------------------------------------------
    await log('hover');
    ids = await open('lbx-hover');
    setPreviewModeEnabled(true);
    await wait(800);
    const hover = await sample([ids.Slide, ids.Scale], 3000, 40);
    await cmd({ shot: 'lbx-2-hover' });
    const slid = hover[0].filter((s) => s.hovRow && s.t > 200);
    check('Hover: a slid row nudged right, in its own place', slid.length > 10 && slid.some((s) => s.hovRow.x > 1.5) && slid.every((s) => s.hovRow.x < 6));
    const grown = hover[1].filter((s) => s.hovRow && s.t > 200);
    check('Hover: a grown row wider than the others, about the same centre', grown.length > 10 && grown.some((s) => s.hovRow.w > s.otherRow.w + 1)
      && grown.every((s) => Math.abs(s.hovRow.x + s.hovRow.w / 2 - (s.otherRow.x + s.otherRow.w / 2)) < 1.5), JSON.stringify(grown.at(-1)));
    notes.push(`frame rate, Hover panel: ${(await fps(3000)).toFixed(0)} fps in Preview`);

    // --- Rows ---------------------------------------------------------------------------------------------
    await log('rows');
    ids = await open('lbx-rows');
    setPreviewModeEnabled(true);
    const rows = await sample([ids.Cascade], 1200, 20);
    await cmd({ shot: 'lbx-3-rows' });
    const early = rows[0].find((s) => s.opacity.some((o) => o < 0.5) && s.opacity.some((o) => o > 0.9));
    check('Rows: the rows arrive one after another, the first first, then stay', !!early && early.opacity.findIndex((o) => o > 0.9) < early.opacity.findIndex((o) => o < 0.5) && rows[0].at(-1).opacity.every((o) => o === 1),
      JSON.stringify(rows[0].slice(0, 6).map((s) => s.opacity)));

    // --- Demo ---------------------------------------------------------------------------------------------
    await log('demo');
    ids = await open('lbx-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Browse, ids.Jump], 5000, 40);
    await cmd({ shot: 'lbx-4-demo' });
    check('Demo: Browse and Jump pick, drawn, the highlight in view', demo.every((r) => new Set(r.map((s) => s.picked)).size >= 3) && inView(demo[0]) && inView(demo[1]));
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
