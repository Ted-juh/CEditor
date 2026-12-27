// setlistMotion.js — run in the editor's page by meterButtonParts.py (`setlistMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Setlist's motion (the
// Components showcase's Setlist) where setlistShowcase.mjs plays it in Chromium, on the showcase's own
// panels, with a real pointer (xdotool) on a row of a setlist its Demo moves, and takes a picture of each.
//
// None of it is a CSS animation: the list redraws its SVG as a Demo steps it, so what is WebKit's to get
// right is that SVG: a highlight sliding between rows, a flash over a row, a name thrown above the list,
// a lamp in the header, an outline on the row up next, a bar under the header, a dot in a row, the pedal
// lit, a hand on a row; and how fast it goes, noted, not checked.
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
    const svgOf = (id) => document.querySelector(`.preview-surface [data-control-id="${id}"] svg.setlist`);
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
            demo: svg.dataset.slDemo, held: svg.dataset.slHeld === '1', index: Number(svg.dataset.slIndex),
            rows: all(':scope > rect[rx="3"]').map(rect),
            slide: all('.slm-slide').map(rect), flash: all('.slm-flash').map(rect), thrown: all('.slm-thrown').map(rect),
            lamp: all('.slm-lamp').map(rect), next: all('.slm-next').map(rect), progress: all('.slm-progress-track').map(rect),
            beat: all('.slm-beat').map(rect), pedal: all('.slm-pedal').map(rect), hand: all('.slm-hand').map(rect),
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
    const listOf = (s) => ({ x: Math.min(...s.rows.map((r) => r.x)), y: Math.min(...s.rows.map((r) => r.y)), w: Math.max(...s.rows.map((r) => r.x + r.w)) - Math.min(...s.rows.map((r) => r.x)), h: Math.max(...s.rows.map((r) => r.y + r.h)) - Math.min(...s.rows.map((r) => r.y)) });

    // --- Change -------------------------------------------------------------------------------------------
    await log('change');
    let ids = await open('sl-change');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const change = await sample([ids.Slide, ids.Flash, ids.NameThrown, ids.Lamp], 5000, 20);
    await cmd({ shot: 'sl-1-change' });
    check('Change: the slide a row wide, between the list\'s rows', change[0].some((s) => s.slide.length) && change[0].every((s) => s.slide.every((r) => within(r, listOf(s), 1) && s.rows.some((q) => Math.abs(q.x - r.x) < 1 && Math.abs(q.w - r.w) < 1))));
    check('Change: the flash over a row, a little larger', change[1].some((s) => s.flash.length) && change[1].every((s) => s.flash.every((f) => s.rows.some((q) => centred(f, q, 1.5) && f.w > q.w))));
    check('Change: the name thrown up over the list, centred', change[2].some((s) => s.thrown.length) && change[2].every((s) => s.thrown.every((r) => Math.abs(r.x + r.w / 2 - s.box.w / 2) < 3 && r.y > -30 && r.y + r.h < s.box.h)));
    check('Change: the lamp on the header\'s dot', change[3].some((s) => s.lamp.length) && change[3].every((s) => s.lamp.every((r) => r.x < 30 && r.y < 30)));
    notes.push(`frame rate, Change panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with four stepping`);

    // --- Ahead --------------------------------------------------------------------------------------------
    await log('ahead');
    ids = await open('sl-ahead');
    setPreviewModeEnabled(true);
    await wait(800);
    const ahead = await sample([ids.UpNext, ids.Progress, ids.TempoPulse], 4000, 30);
    await cmd({ shot: 'sl-2-ahead' });
    check('Ahead: the up-next outline on a row', ahead[0].some((s) => s.next.length) && ahead[0].every((s) => s.next.every((r) => s.rows.some((q) => centred(r, q, 1)))));
    check('Ahead: the progress under the header, across the face', ahead[1].every((s) => s.progress.length === 1 && s.progress[0].y < s.rows[0].y && s.progress[0].w > s.box.w * 0.8));
    check('Ahead: the beat\'s dot inside a row', ahead[2].filter((s) => s.beat.length).length > 10 && ahead[2].every((s) => s.beat.every((d) => s.rows.some((q) => within(d, q, 1)))));
    notes.push(`frame rate, Ahead panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three stepping`);

    // --- Demo, and a real hand ----------------------------------------------------------------------------
    await log('demo');
    ids = await open('sl-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Step, ids.Jump], 6000, 40);
    await cmd({ shot: 'sl-3-demo' });
    check('Demo: Step and Jump move the setlist drawn', demo[0].every((s) => s.demo === 'step') && demo[1].every((s) => s.demo === 'jump')
      && demo.every((r) => new Set(r.map((s) => s.index)).size >= 2));
    check('Demo: the pedal lit in the header, the hand on a row', demo[0].some((s) => s.pedal.length) && demo[0].every((s) => s.pedal.every((r) => r.y < 24 && r.x > s.box.w / 2))
      && demo[1].some((s) => s.hand.length) && demo[1].every((s) => s.hand.every((h) => s.rows.some((q) => Math.abs(h.y + h.h / 2 - (q.y + q.h / 2)) < 1.5))));
    const rows = [...svgOf(ids.Jump).querySelectorAll(':scope > rect[rx="3"]')];
    const row = rows[1].getBoundingClientRect();
    const at = [Math.round(row.x + row.width / 2), Math.round(row.y + row.height / 2)];
    await cmd({ down: at });
    await wait(250);
    const held = (await sample([ids.Jump], 10, 10))[0][0];
    check('Demo: a real hand on a row takes it over', held.held && held.demo === '', JSON.stringify({ held: held.held, demo: held.demo }));
    await cmd({ up: at });
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview with two moving`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
