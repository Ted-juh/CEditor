// comboboxMotion.js — run in the editor's page by meterButtonParts.py (`comboboxMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Combobox's motion
// (the Components showcase's Combobox) where comboboxShowcase.mjs plays it in Chromium, on the showcase's
// own panels, opening lists with a real pointer (xdotool), and takes a picture of each.
//
// The overlay is HTML over the box; the arrow turns with a CSS transform and transition; the list drops
// open with CSS animations and its highlight is one block moved by a transition. What is WebKit's to get
// right: the arrow over while the list is open, the list and its rows animated in under the box, the
// block landing on the row under the pointer, the dots inside the box along its foot, the count in its
// corner, the flash over the box; and how fast it goes, noted, not checked.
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
          if (!el) return;
          const box = el.getBoundingClientRect();
          const rect = (node) => { if (!node) return null; const r = node.getBoundingClientRect(); return { x: r.x - box.x, y: r.y - box.y, w: r.width, h: r.height }; };
          const menu = [...document.querySelectorAll('.panel-combobox-menu')].find((m) => m.dataset.controlId === id);
          const arrow = el.querySelector('.combobox-arrow');
          out[i].push({
            t: Math.round(performance.now() - t0),
            box: { w: box.width, h: box.height },
            words: el.querySelector('.text-span:not(.text-ghost) .text-glyphs')?.textContent ?? '',
            turned: !!arrow?.classList.contains('cb-turned'), arrowTransform: arrow ? getComputedStyle(arrow).transform : '',
            menu: rect(menu), drop: !!menu?.classList.contains('cb-drop'),
            animating: menu ? menu.getAnimations({ subtree: true }).filter((a) => a.playState === 'running').length : 0,
            rows: menu ? [...menu.querySelectorAll('[role="option"]')].map(rect) : [],
            block: rect(menu?.querySelector('.cb-glide-block')),
            dots: [...el.querySelectorAll('.cbm-dot')].map(rect), lit: [...el.querySelectorAll('.cbm-dot')].findIndex((d) => d.classList.contains('lit')),
            count: rect(el.querySelector('.cbm-count')), countText: el.querySelector('.cbm-count')?.textContent ?? '',
            flash: rect(el.querySelector('.cbm-flash')), flashOpacity: Number(el.querySelector('.cbm-flash')?.style.opacity ?? -1),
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
    const inside = (r, box, slack = 1) => r && r.x >= -slack && r.y >= -slack && r.x + r.w <= box.w + slack && r.y + r.h <= box.h + slack;
    const centreOf = (id) => { const b = elOf(id).getBoundingClientRect(); return [Math.round(b.x + b.width / 2), Math.round(b.y + b.height / 2)]; };
    const away = () => { const b = document.querySelector('.preview-surface').getBoundingClientRect(); return [Math.round(b.x + 20), Math.round(b.y + b.height - 20)]; };

    // --- Open -----------------------------------------------------------------------------------------------
    await log('open');
    let ids = await open('cb-open');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    await cmd({ click: centreOf(ids.ArrowTurn) });
    await wait(400);
    const turned = (await sample([ids.ArrowTurn], 10, 10))[0][0];
    await cmd({ click: away() });
    await wait(400);
    const back = (await sample([ids.ArrowTurn], 10, 10))[0][0];
    check('Open: the arrow over while the list is open, back after', turned.turned && /matrix\(-1/.test(turned.arrowTransform) && !back.turned && !/matrix\(-1/.test(back.arrowTransform), JSON.stringify({ turned, back }));
    await cmd({ click: centreOf(ids.Drop) });
    const drop = await sample([ids.Drop], 400, 15);
    await cmd({ shot: 'cb-1-drop' });
    const opened = drop[0].filter((s) => s.menu);
    check('Open: the list drops open under the box, animated, its rows inside it', opened.length > 3 && opened[0].drop && opened.some((s) => s.animating) && opened.at(-1).menu.y >= opened.at(-1).box.h - 1
      && opened.at(-1).rows.length >= 4 && opened.at(-1).rows.every((r) => r.x >= opened.at(-1).menu.x - 1 && r.x + r.w <= opened.at(-1).menu.x + opened.at(-1).menu.w + 1),
      JSON.stringify(opened.at(-1)));
    await cmd({ click: away() });
    await wait(300);
    await cmd({ click: centreOf(ids.Glide) });
    await wait(400);
    const listed = (await sample([ids.Glide], 10, 10))[0][0];
    const box = elOf(ids.Glide).getBoundingClientRect();
    const target = listed.rows[3];
    if (target) await cmd({ move: [Math.round(box.x + target.x + 20), Math.round(box.y + target.y + target.h / 2)] });
    await wait(500);
    const glided = (await sample([ids.Glide], 10, 10))[0][0];
    check('Open: the highlight block lands on the row under the pointer', !!target && glided.block && Math.abs(glided.block.y - glided.rows[3].y) < 1.5 && Math.abs(glided.block.h - glided.rows[3].h) < 1.5,
      JSON.stringify({ block: glided.block, row: glided.rows[3] }));
    await cmd({ shot: 'cb-2-glide' });
    await cmd({ click: away() });
    await wait(300);
    const flash = await sample([ids.PickFlash], 3600, 25);
    check('Open: the flash over the box as a choice lands', flash[0].some((s) => s.flashOpacity > 0.2) && flash[0].every((s) => !s.flash || (Math.abs(s.flash.w - s.box.w) < 1.5 && Math.abs(s.flash.h - s.box.h) < 1.5)));
    notes.push(`frame rate, Open panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview`);

    // --- Place -----------------------------------------------------------------------------------------------
    await log('place');
    ids = await open('cb-place');
    setPreviewModeEnabled(true);
    await wait(800);
    const place = await sample([ids.Dots, ids.Count], 3600, 40);
    await cmd({ shot: 'cb-3-place' });
    check('Place: the dots in a row along the foot, inside the box, the chosen lit, moving', place[0].every((s) => s.dots.length === 5 && s.dots.every((d) => inside(d, s.box) && d.y > s.box.h * 0.7) && s.lit >= 0)
      && new Set(place[0].map((s) => s.lit)).size >= 2);
    check('Place: the count in the box\'s corner, under the arrow', place[1].every((s) => inside(s.count, s.box) && s.count.x > s.box.w * 0.7 && s.count.y > s.box.h * 0.5 && /^\d\/5$/.test(s.countText)));
    notes.push(`frame rate, Place panel: ${(await fps(3000)).toFixed(0)} fps in Preview`);

    // --- Demo ---------------------------------------------------------------------------------------------
    await log('demo');
    ids = await open('cb-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Step, ids.Jump], 5000, 40);
    await cmd({ shot: 'cb-4-demo' });
    check('Demo: Step and Jump choose, drawn', demo.every((r) => new Set(r.map((s) => s.words)).size >= 3));
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
