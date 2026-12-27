// orbitMotion.js — run in the editor's page by meterButtonParts.py (`orbitMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Orbit's motion (the
// Components showcase's Orbit) where orbitShowcase.mjs plays it in Chromium, on the showcase's own panels,
// with a real pointer (xdotool) on an orbit its Demo moves, and takes a picture of each.
//
// None of it is a CSS animation: the orbit redraws its SVG from its clock and one of its own, so what is
// WebKit's to get right is that SVG: arcs along the rings, rings flashing, ticks, meters, shadows, traces,
// sparks, lines between satellites; and how fast it goes, noted, not checked.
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
    const svgOf = (id) => document.querySelector(`.preview-surface [data-control-id="${id}"] svg.orbit`);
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
            demo: svg.dataset.obDemo, held: svg.dataset.obHeld === '1',
            arcs: all('.obm-arc').map(rect), laps: all('.obm-lap').map(rect), ticks: all('.obm-tick[data-lit="1"]').map(rect),
            meters: all('.obm-meter').map(rect), shadows: all('.obm-shadow-dot').map(rect), scope: all('.obm-scope').map(rect),
            sparks: all('.obm-spark').map(rect), links: all('.obm-link').map(rect),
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

    // --- Paths ------------------------------------------------------------------------------------------
    await log('paths');
    let ids = await open('ob-paths');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const paths = await sample([ids.PathArc, ids.LapFlash, ids.EdgeTicks], 4000, 25);
    await cmd({ shot: 'ob-1-paths' });
    check('Paths: three arcs on the rings, inside the orbit, moving', paths[0].every((s) => s.arcs.length === 3 && s.arcs.every((r) => inside(r, s.box))) && new Set(paths[0].map((s) => Math.round(s.arcs[0].x))).size > 10);
    check('Paths: a ring flashing as its satellite comes round', paths[1].some((s) => s.laps.length && s.laps.every((r) => inside(r, s.box))) && paths[1].some((s) => !s.laps.length));
    check('Paths: ticks lit at the edge as satellites pass', paths[2].some((s) => s.ticks.length) && paths[2].every((s) => s.ticks.every((r) => inside(r, s.box, 4))));
    notes.push(`frame rate, Paths panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with four turning`);

    // --- Output -----------------------------------------------------------------------------------------
    await log('output');
    ids = await open('ob-output');
    setPreviewModeEnabled(true);
    await wait(800);
    const output = await sample([ids.Meters, ids.Shadow, ids.Scope, ids.PeakSpark], 4000, 25);
    await cmd({ shot: 'ob-2-output' });
    check('Output: three meters at the left edge, moving', output[0].every((s) => s.meters.length === 3 && s.meters.every((r) => r.x < 24)) && new Set(output[0].map((s) => Math.round(s.meters[0].h))).size > 10);
    check('Output: the shadows at the orbit\'s edges', output[1].every((s) => s.shadows.length === 3 && s.shadows.every((r) => inside(r, s.box, 4))));
    check('Output: the scope\'s traces at the foot', output[2].at(-1).scope.length === 3 && output[2].at(-1).scope.every((r) => r.y > output[2].at(-1).box.h * 0.6 && r.w > 20), JSON.stringify(output[2].at(-1).scope));
    check('Output: sparks at the peaks, inside the orbit', output[3].some((s) => s.sparks.length) && output[3].every((s) => s.sparks.every((r) => inside(r, s.box, 16))));
    notes.push(`frame rate, Output panel: ${(await fps(3000)).toFixed(0)} fps in Preview with four turning`);

    // --- Demo, and a real hand ----------------------------------------------------------------------------
    await log('demo');
    ids = await open('ob-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Drag, ids.Speed], 3000, 40);
    await cmd({ shot: 'ob-3-demo' });
    check('Demo: Drag and Speed move their orbits by themselves', demo[0].every((s) => s.demo === 'drag') && demo[1].every((s) => s.demo === 'speed'));
    const b = svgOf(ids.Speed).getBoundingClientRect();
    const at = [Math.round(b.x + b.width / 2 + 10), Math.round(b.y + b.height / 2 + 10)];
    await cmd({ down: at });
    await cmd({ move: [at[0] + 6, at[1] - 4] });
    await wait(250);
    const held = (await sample([ids.Speed], 10, 10))[0][0];
    check('Demo: a real hand on the orbit takes it over', held.held && held.demo === '', JSON.stringify({ held: held.held, demo: held.demo }));
    await cmd({ up: [at[0] + 6, at[1] - 4] });
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview with two moving`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
