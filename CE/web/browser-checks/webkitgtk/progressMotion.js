// progressMotion.js — run in the editor's page by meterButtonParts.py (`progressMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Progress bar's motion
// (the Components showcase's Progress bar) where progressShowcase.mjs plays it in Chromium, on the
// showcase's own panels, and takes a picture of each.
//
// The meter's renderer draws the bar; the motion is HTML on its row: a layer as long as the lit part with
// stripes and a light running in it, marks at the quarters, the percentage at the fill's end, a flash over
// the row. What is WebKit's to get right: each where it belongs against the fill, on a track and on a
// segmented row; and how fast it goes, noted, not checked.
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
          const row = el.querySelector('.meter-track') ?? el.querySelector('.meter-segments');
          if (!row) return;
          const box = row.getBoundingClientRect();
          const rect = (node) => { if (!node) return null; const r = node.getBoundingClientRect(); return { x: r.x - box.x, y: r.y - box.y, w: r.width, h: r.height }; };
          const clip = el.querySelector('.meter-clip');
          const segs = [...row.querySelectorAll('.seg')];
          const litSegs = segs.filter((g) => g.classList.contains('lit'));
          const fillW = clip ? clip.getBoundingClientRect().width : litSegs.length ? litSegs.at(-1).getBoundingClientRect().right - box.x : 0;
          out[i].push({
            t: Math.round(performance.now() - t0),
            row: { w: box.width, h: box.height }, fillW, segmented: !clip,
            lit: rect(el.querySelector('.mp-lit')), stripes: rect(el.querySelector('.mp-stripes')),
            marks: [...el.querySelectorAll('.mp-mark')].map((m) => ({ ...rect(m), on: m.classList.contains('lit') })),
            percent: rect(el.querySelector('.mp-percent')), percentInside: !!el.querySelector('.mp-percent.inside'),
            done: rect(el.querySelector('.mp-done')), doneOpacity: Number(el.querySelector('.mp-done')?.style.opacity ?? 0),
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

    // --- Fill -----------------------------------------------------------------------------------------------
    await log('fill');
    let ids = await open('pg-fill');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const fill = await sample([ids.Stripes, ids.Shimmer], 4000, 30);
    await cmd({ shot: 'pg-1-fill' });
    const striped = fill[0].filter((s) => s.lit && s.fillW > 10);
    check('Fill: the stripes\' layer from the row\'s start as long as the fill, its height', striped.length > 10 && striped.every((s) => Math.abs(s.lit.x) < 1 && Math.abs(s.lit.h - s.row.h) < 1 && Math.abs(s.lit.w - s.fillW) < (s.segmented ? s.row.w / 6 : 1.5)),
      JSON.stringify(striped.find((s) => !(Math.abs(s.lit.w - s.fillW) < (s.segmented ? s.row.w / 6 : 1.5))) ?? striped[0]));
    notes.push(`frame rate, Fill panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview`);

    // --- Done -----------------------------------------------------------------------------------------------
    await log('done');
    ids = await open('pg-done');
    setPreviewModeEnabled(true);
    await wait(800);
    const done = await sample([ids.DoneFlash, ids.Marks, ids.Percent], 7200, 25);
    await cmd({ shot: 'pg-2-done' });
    check('Done: the flash over the whole row', done[0].some((s) => s.doneOpacity > 0.3) && done[0].filter((s) => s.done).every((s) => Math.abs(s.done.w - s.row.w) < 1 && Math.abs(s.done.h - s.row.h) < 1));
    check('Done: a mark at each quarter of the row, its height', done[1].every((s) => s.marks.length === 4 && s.marks.every((m, k) => Math.abs(m.x + m.w / 2 - s.row.w * (k + 1) / 4) < 2.5 && Math.abs(m.h - s.row.h) < 1)),
      JSON.stringify(done[1][0]?.marks));
    const pc = done[2].filter((s) => s.percent && s.fillW > 2);
    // Centred on the row, which some sets draw thinner than the words (Blueprint's segments are 6 px).
    check('Done: the percentage at the fill\'s end, inside it once there is room, centred on the row', pc.length > 20 && pc.every((s) => (s.percentInside ? Math.abs(s.percent.x + s.percent.w - (s.fillW - 4)) < 3 : Math.abs(s.percent.x - (s.fillW + 4)) < 3) && Math.abs(s.percent.y + s.percent.h / 2 - s.row.h / 2) < 1.5),
      JSON.stringify(pc.find((s) => !(s.percentInside ? Math.abs(s.percent.x + s.percent.w - (s.fillW - 4)) < 3 : Math.abs(s.percent.x - (s.fillW + 4)) < 3)) ?? pc[0]));
    notes.push(`frame rate, Done panel: ${(await fps(3000)).toFixed(0)} fps in Preview`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
