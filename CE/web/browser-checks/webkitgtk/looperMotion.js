// looperMotion.js — run in the editor's page by meterButtonParts.py (`looperMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Looper's motion (the
// Components showcase's Looper) where looperShowcase.mjs plays it in Chromium, on the showcase's own
// panels, with a real pointer (xdotool) recording a take, and takes a picture of each.
//
// None of it is a CSS animation: the looper redraws its SVG from its loop's clock and one of its own, so
// what is WebKit's to get right is that SVG, redrawn every frame: translucent slices behind the playhead,
// a path cut off at the playhead, a dashed ghost, circles growing about a point, numbers, levels, a rim;
// and how fast it goes, noted, not checked.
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
    const svgOf = (id) => document.querySelector(`.preview-surface [data-control-id="${id}"] svg.looper`);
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
          out[i].push({
            t: Math.round(performance.now() - t0),
            demo: svg.dataset.lpDemo, rec: svg.dataset.lpRec === '1', laps: Number(svg.dataset.lpLaps),
            curves: all(':scope > path[fill="none"]:not([class*="lp-"])').map((p) => p.getAttribute('d')),
            beads: all(':scope > circle[r="3.5"]:not([class*="lp-"])').map(rect),
            flash: all('.lp-flash').map(rect),
            trail: all('.lp-trail').map(rect),
            played: all('.lp-played').map(rect),
            glows: all('.lp-bead-glow').map(rect),
            readouts: all('.lp-readout').map((x) => ({ text: x.textContent.trim(), ...rect(x) })),
            sparks: all('.lp-spark').map(rect),
            levels: all('.lp-level').map(rect),
            rim: all('.lp-rec-rim').map(rect), pen: all('.lp-pen').map(rect),
            ghost: all('.lp-ghost').map(rect),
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
    const centred = (a, b, slack = 1.5) => Math.abs(a.x + a.w / 2 - (b.x + b.w / 2)) < slack && Math.abs(a.y + a.h / 2 - (b.y + b.h / 2)) < slack;

    // --- Loop ---------------------------------------------------------------------------------------------
    await log('loop');
    let ids = await open('lp-loop');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const loop = await sample([ids.LapFlash, ids.Trail, ids.PlayedLit], 5500, 25);
    await cmd({ shot: 'lp-1-loop' });
    check('Loop: the lanes flash as the loop comes round, over their lanes', loop[0].at(-1).laps >= 1 && loop[0].some((s) => s.flash.length === 2 && s.flash.every((r) => inside(r, s.box)))
      && loop[0].some((s) => !s.flash.length), JSON.stringify({ laps: loop[0].at(-1).laps }));
    const tr = loop[1].filter((s) => s.trail.length);
    check('Loop: the wash lies inside the lanes and moves with the playhead', tr.length > 30 && tr.every((s) => s.trail.every((r) => inside(r, s.box)))
      && new Set(tr.map((s) => Math.round(s.trail[0].x))).size > 20, JSON.stringify(tr[0]?.trail.slice(0, 2)));
    const widths = loop[2].map((s) => s.played[0]?.w ?? 0);
    check('Loop: the part played this lap grows and starts again', Math.max(...widths) > 150 && widths.some((w, i) => i && w < widths[i - 1] - 100),
      widths.filter((_, i) => i % 20 === 0).map((w) => w.toFixed(0)).join(' '));
    notes.push(`frame rate, Loop panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with four playing`);

    // --- Curve --------------------------------------------------------------------------------------------
    await log('curve');
    ids = await open('lp-curve');
    setPreviewModeEnabled(true);
    await wait(800);
    const curve = await sample([ids.BeadGlow, ids.Readout, ids.Peaks, ids.Level], 3500, 25);
    await cmd({ shot: 'lp-2-curve' });
    const glowing = curve[0].filter((s) => s.glows.length === 2 && s.beads.length === 2);
    check('Curve: the glow sits about the bead and grows with it', glowing.length > 20 && glowing.every((s) => s.glows.every((g, k) => centred(g, s.beads[k])))
      && Math.max(...glowing.map((s) => s.glows[0].w)) - Math.min(...glowing.map((s) => s.glows[0].w)) > 5, JSON.stringify(glowing[0]));
    check('Curve: the numbers at each lane\'s top right, changing', curve[1].every((s) => s.readouts.length === 2 && s.readouts.every((x) => /^[01]\.\d\d$/.test(x.text) && x.x > s.box.w / 2 && x.w > 10))
      && new Set(curve[1].map((s) => s.readouts[0].text)).size > 10, JSON.stringify(curve[1][0].readouts));
    const sparked = curve[2].filter((s) => s.sparks.length);
    check('Curve: sparks where a take turns, inside the looper, come and gone', sparked.length > 3 && sparked.length < curve[2].length && sparked.every((s) => s.sparks.every((r) => inside(r, s.box, 16))),
      JSON.stringify(sparked[0]?.sparks));
    check('Curve: the levels at the lanes\' ends, moving', curve[3].every((s) => s.levels.length === 2 && s.levels.every((r) => r.x > s.box.w - 16))
      && new Set(curve[3].map((s) => Math.round(s.levels[0].h))).size > 6, JSON.stringify(curve[3][0].levels));
    notes.push(`frame rate, Curve panel: ${(await fps(3000)).toFixed(0)} fps in Preview with four playing`);

    // --- Record: the Demo's hand, then a real one --------------------------------------------------------
    await log('record');
    ids = await open('lp-record');
    setPreviewModeEnabled(true);
    await wait(800);
    const rec = await sample([ids.RecGlow, ids.Pen, ids.TakeSwap], 4500, 25);
    await cmd({ shot: 'lp-3-record' });
    check('Record: the rim round the lane the Demo\'s hand records', rec[0].some((s) => s.rim.length === 1 && inside(s.rim[0], s.box, 3)) && rec[0].some((s) => !s.rim.length));
    check('Record: the pen moving along as it draws', new Set(rec[1].filter((s) => s.pen.length).map((s) => Math.round(s.pen[0].x))).size > 10);
    check('Record: the take replaced fades, dashed, inside its lane', rec[2].some((s) => s.ghost.length && s.ghost.every((r) => inside(r, s.box))) && rec[2].some((s) => !s.ghost.length));
    const b = svgOf(ids.TakeSwap).getBoundingClientRect();
    const laneY = Math.round(b.y + 8 + (b.height - 22) / 4);
    await cmd({ down: [Math.round(b.x + 20), laneY] });
    for (let k = 1; k <= 6; k += 1) await cmd({ move: [Math.round(b.x + 20 + ((b.width - 40) * k) / 6), laneY + (k % 2 ? -12 : 12)] });
    const held = (await sample([ids.TakeSwap], 10, 10))[0][0];
    check('Record: a real hand records, and the Demo stops', held.rec && held.demo === '', JSON.stringify({ rec: held.rec, demo: held.demo }));
    await cmd({ up: [Math.round(b.x + b.width - 20), laneY] });
    const after = await sample([ids.TakeSwap], 500, 20);
    check('Record: and as it lets go the take it replaced fades', after[0].some((s) => s.ghost.length) && !after[0].at(-1).rec);
    notes.push(`frame rate, Record panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three playing`);

    // --- Demo ----------------------------------------------------------------------------------------------
    await log('demo');
    ids = await open('lp-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Draw, ids.Shapes], 3500, 40);
    await cmd({ shot: 'lp-4-demo' });
    check('Demo: Draw draws takes by itself', demo[0].every((s) => s.demo === 'draw') && new Set(demo[0].map((s) => s.curves.join())).size > 10);
    check('Demo: Shapes turns each take into the next', demo[1].every((s) => s.demo === 'shapes') && new Set(demo[1].map((s) => s.curves.join())).size > 10);
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview with two playing`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
