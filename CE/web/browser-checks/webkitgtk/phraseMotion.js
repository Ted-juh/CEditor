// phraseMotion.js — run in the editor's page by meterButtonParts.py (`phraseMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Phrase's motion (the
// Components showcase's Phrase) where phraseShowcase.mjs plays it in Chromium, on the showcase's own
// panels, with a real pointer (xdotool) painting a cell of a phrase its Demo draws, and takes a picture of
// each.
//
// None of it is a CSS animation: the grid redraws its SVG as the head steps or a Demo draws, so what is
// WebKit's to get right is that SVG: a column outlined round its cells, flashes over the notes, columns
// behind, names above their cells, a line through cell centres, the gutter lit, a bar line in a gap,
// velocity bars inside their cells, a hand on a cell; and how fast it goes, noted, not checked.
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
    const svgOf = (id) => document.querySelector(`.preview-surface [data-control-id="${id}"] svg.phrase`);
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
          const svg = svgOf(id);
          if (!svg) return;
          const box = svg.getBoundingClientRect();
          const rect = (el) => { const r = el.getBoundingClientRect(); return { x: r.x - box.x, y: r.y - box.y, w: r.width, h: r.height }; };
          const all = (q) => [...svg.querySelectorAll(q)];
          const at = (el) => [Number(el.getAttribute('cx')), Number(el.getAttribute('cy'))];
          out[i].push({
            t: Math.round(performance.now() - t0),
            demo: svg.dataset.phDemo, held: svg.dataset.phHeld === '1', step: Number(svg.dataset.phStep),
            cells: all(':scope > rect[rx="2"]').map(rect),
            column: all('.phm-column').map(rect), flash: all('.phm-flash').map(rect), trail: all('.phm-trail').map(rect),
            thrown: all('.phm-thrown').map(rect),
            contour: (svg.querySelector('.phm-contour')?.getAttribute('points') ?? '').split(' ').filter(Boolean).map((p) => p.split(',').map(Number)),
            rows: all('.phm-row').map(rect), bar: all('.phm-bar').map(rect), velocity: all('.phm-velocity').map(rect),
            hand: all('.phm-hand').map(rect),
            box: { w: box.width, h: box.height },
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
    const inside = (r, box, slack = 2) => r.x >= -slack && r.y >= -slack && r.x + r.w <= box.w + slack && r.y + r.h <= box.h + slack;
    const near = (a, b, d = 1.5) => Math.abs(a[0] - b[0]) <= d && Math.abs(a[1] - b[1]) <= d;

    const centred = (r, p, d = 2) => Math.abs(r.x + r.w / 2 - (p.x + p.w / 2)) < d && Math.abs(r.y + r.h / 2 - (p.y + p.h / 2)) < d;
    const within = (r, f, slack = 2) => r.x >= f.x - slack && r.y >= f.y - slack && r.x + r.w <= f.x + f.w + slack && r.y + r.h <= f.y + f.h + slack;
    // The cells of a column: those whose left edge is the column's.
    const column = (s, r) => s.cells.filter((c) => Math.abs(c.x + c.w / 2 - (r.x + r.w / 2)) < 2);

    // --- Play ---------------------------------------------------------------------------------------------
    await log('play');
    let ids = await open('ph-play');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const play = await sample([ids.ColumnGlow, ids.NoteFlash, ids.Trail, ids.NoteThrown], 4000, 25);
    await cmd({ shot: 'ph-1-play' });
    check('Play: the outline round the playing column\'s cells, top to bottom', play[0].every((s) => s.column.length === 1 && column(s, s.column[0]).length === 8
      && s.column[0].y <= Math.min(...column(s, s.column[0]).map((c) => c.y)) && s.column[0].y + s.column[0].h >= Math.max(...column(s, s.column[0]).map((c) => c.y + c.h)) - 1), JSON.stringify(play[0][0]?.column));
    check('Play: each flash over a cell, a little larger', play[1].some((s) => s.flash.length) && play[1].every((s) => s.flash.every((f) => s.cells.some((c) => centred(f, c, 1.5) && f.w > c.w))));
    check('Play: the trail\'s columns behind, inside the face', play[2].every((s) => s.trail.length === 3 && s.trail.every((r) => inside(r, s.box, 2))));
    check('Play: each name above a cell of its column', play[3].some((s) => s.thrown.length) && play[3].every((s) => s.thrown.every((r) => s.cells.some((c) => Math.abs(r.x + r.w / 2 - (c.x + c.w / 2)) < 3 && r.y + r.h <= c.y + 4))));
    notes.push(`frame rate, Play panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with four playing`);

    // --- Shape --------------------------------------------------------------------------------------------
    await log('shape');
    ids = await open('ph-shape');
    setPreviewModeEnabled(true);
    await wait(800);
    const shape = await sample([ids.Contour, ids.RowLight, ids.BarFlash, ids.Velocity], 4000, 25);
    await cmd({ shot: 'ph-2-shape' });
    check('Shape: the contour through cell centres', shape[0].every((s) => s.contour.length >= 5 && s.contour.every(([x, y]) => s.cells.some((c) => Math.abs(c.x + c.w / 2 - x) < 1 && Math.abs(c.y + c.h / 2 - y) < 1))));
    check('Shape: the lit labels in the gutter, left of the grid', shape[1].some((s) => s.rows.length) && shape[1].every((s) => s.rows.every((r) => r.x + r.w <= Math.min(...s.cells.map((c) => c.x)) + 1)));
    check('Shape: the bar line in the gap before its column, the grid\'s height', shape[2].some((s) => s.bar.length) && shape[2].every((s) => s.bar.every((r) => r.w <= 3 && s.cells.some((c) => Math.abs(c.x - (r.x + r.w / 2)) < 2.5))));
    check('Shape: each velocity bar inside its cell', shape[3].every((s) => s.velocity.length >= 7 && s.velocity.every((v) => s.cells.some((c) => within(v, c, 0.6)))));
    notes.push(`frame rate, Shape panel: ${(await fps(3000)).toFixed(0)} fps in Preview with four playing`);

    // --- Demo, and a real hand ----------------------------------------------------------------------------
    await log('demo');
    ids = await open('ph-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Compose, ids.Transpose], 5000, 40);
    await cmd({ shot: 'ph-3-demo' });
    check('Demo: Compose and Transpose draw, each walking a head', demo[0].every((s) => s.demo === 'compose') && demo[1].every((s) => s.demo === 'transpose')
      && demo.every((r) => new Set(r.map((s) => s.step)).size > 8));
    check('Demo: the Compose hand on a cell', demo[0].some((s) => s.hand.length) && demo[0].every((s) => s.hand.every((h) => s.cells.some((c) => centred(h, c, 1.5)))));
    const cells = [...svgOf(ids.Compose).querySelectorAll(':scope > rect[rx="2"]')];
    const cell = cells[Math.floor(cells.length / 2) + 3].getBoundingClientRect();
    const at = [Math.round(cell.x + cell.width / 2), Math.round(cell.y + cell.height / 2)];
    await cmd({ down: at });
    await wait(250);
    const held = (await sample([ids.Compose], 10, 10))[0][0];
    check('Demo: a real hand painting the grid takes it over', held.held && held.demo === '', JSON.stringify({ held: held.held, demo: held.demo }));
    await cmd({ up: at });
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview with two drawing`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
