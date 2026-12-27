// timbreMotion.js — run in the editor's page by meterButtonParts.py (`timbreMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Timbre's motion (the
// Components showcase's Timbre) where timbreShowcase.mjs plays it in Chromium, on the showcase's own
// panels, with a real pointer (xdotool) on a pad its Demo moves, and takes a picture of each.
//
// None of it is a CSS animation: the pad redraws its SVG as a Demo moves the puck, so what is WebKit's to
// get right is that SVG: a path behind the puck, ripples about it, its tint under it, lines to the axes,
// lines to the anchors, swells on them, a name thrown above one, bars along the top, a ring round the
// puck in arcs; and how fast it goes, noted, not checked.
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
    const svgOf = (id) => document.querySelector(`.preview-surface [data-control-id="${id}"] svg.timbre`);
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
          const puck = svg.querySelector('.ts-puck');
          out[i].push({
            t: Math.round(performance.now() - t0),
            demo: svg.dataset.tsDemo, held: svg.dataset.tsHeld === '1', lead: Number(svg.dataset.tsLead),
            puck: puck ? rect(puck) : null, puckAt: puck ? at(puck) : null,
            trail: all('.tsm-trail').map(rect), ripples: all('.tsm-ripple').map(rect),
            tint: all('.tsm-tint').map(rect), cross: all('.tsm-cross').map(rect),
            weights: all('.tsm-weight').map((l) => [Number(l.getAttribute('x2')), Number(l.getAttribute('y2'))]),
            swell: all('.tsm-swell').map((c) => ({ r: rect(c), at: at(c) })),
            thrown: all('.tsm-thrown').map(rect), bars: all('.tsm-bar-track').map(rect),
            ring: all('.tsm-ring').map(rect), hand: all('.tsm-hand').map(rect),
            anchors: all(':scope > circle[r="7"]').map(at),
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

    // --- Puck ---------------------------------------------------------------------------------------------
    await log('puck');
    let ids = await open('ts-puck');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const puck = await sample([ids.Trail, ids.Ripple, ids.Tint, ids.Crosshair], 5000, 30);
    await cmd({ shot: 'ts-1-puck' });
    check('Puck: it moves, its path behind it inside the pad', new Set(puck[0].map((s) => JSON.stringify(s.puckAt))).size > 20
      && puck[0].some((s) => s.trail.length >= 4) && puck[0].every((s) => s.trail.every((r) => inside(r, s.box, 3))));
    check('Puck: ripples about where it went', puck[1].some((s) => s.ripples.length) && puck[1].every((s) => s.ripples.every((r) => inside(r, s.box, 30))));
    check('Puck: the tint centred under it', puck[2].every((s) => s.tint.length === 1 && centred(s.tint[0], s.puck)), JSON.stringify(puck[2][0]?.tint));
    check('Puck: lines to the left edge and the foot, inside the pad', puck[3].every((s) => s.cross.length === 2 && s.cross.every((r) => inside(r, s.box, 2))));
    notes.push(`frame rate, Puck panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with four wandering`);

    // --- Anchors ------------------------------------------------------------------------------------------
    await log('anchors');
    ids = await open('ts-anchors');
    setPreviewModeEnabled(true);
    await wait(800);
    const anchors = await sample([ids.Weights, ids.Swell, ids.NameThrown], 8000, 30);
    await cmd({ shot: 'ts-2-anchors' });
    check('Anchors: a line to each, ending on it', anchors[0].every((s) => s.weights.length === 4 && s.weights.every((w) => s.anchors.some((q) => near(q, w)))), JSON.stringify(anchors[0][0]?.weights));
    check('Anchors: each swell centred on its anchor', anchors[1].every((s) => s.swell.length === 4
      && s.swell.every((k) => Math.abs(k.r.x + k.r.w / 2 - k.at[0]) < 2 && Math.abs(k.r.y + k.r.h / 2 - k.at[1]) < 2)));
    check('Anchors: the leader\'s name thrown up, not off the pad\'s foot', anchors[2].some((s) => s.thrown.length) && anchors[2].every((s) => s.thrown.every((r) => r.y + r.h < s.box.h && r.y > -30)));
    notes.push(`frame rate, Anchors panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three wandering`);

    // --- Output -------------------------------------------------------------------------------------------
    await log('output');
    ids = await open('ts-output');
    setPreviewModeEnabled(true);
    await wait(800);
    const output = await sample([ids.TargetBars, ids.BlendRing], 3000, 40);
    await cmd({ shot: 'ts-3-output' });
    check('Output: three bars along the top, inside the pad', output[0].every((s) => s.bars.length === 3 && s.bars.every((r) => r.y < 24 && inside(r, s.box, 1))));
    // The arcs together make the ring: their union centred on the puck, its width the ring's (radius 21,
    // a 3 px stroke), whatever share each has.
    const union = (rs) => { const x0 = Math.min(...rs.map((r) => r.x)); const y0 = Math.min(...rs.map((r) => r.y)); return { x: x0, y: y0, w: Math.max(...rs.map((r) => r.x + r.w)) - x0, h: Math.max(...rs.map((r) => r.y + r.h)) - y0 }; };
    const rings = output[1].filter((s) => s.ring.length >= 2).map((s) => ({ u: union(s.ring), p: s.puck }));
    check('Output: the ring round the puck', output[1].every((s) => s.ring.length >= 1) && rings.length > 10
      && rings.every(({ u, p }) => centred(u, p, 3) && u.w > 38 && u.w < 50), JSON.stringify(rings.find(({ u, p }) => !(centred(u, p, 3) && u.w > 38 && u.w < 50))));
    notes.push(`frame rate, Output panel: ${(await fps(3000)).toFixed(0)} fps in Preview with two wandering`);

    // --- Demo, and a real hand ----------------------------------------------------------------------------
    await log('demo');
    ids = await open('ts-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Wander, ids.Visit], 6000, 40);
    await cmd({ shot: 'ts-4-demo' });
    check('Demo: Wander and Visit move the puck drawn', demo[0].every((s) => s.demo === 'wander') && demo[1].every((s) => s.demo === 'visit')
      && new Set(demo[0].map((s) => JSON.stringify(s.puckAt))).size > 20 && new Set(demo[1].map((s) => s.lead)).size >= 2);
    check('Demo: Visit\'s hand round the puck as it carries it', demo[1].some((s) => s.hand.length) && demo[1].filter((s) => s.hand.length).every((s) => centred(s.hand[0], s.puck)));
    const b = svgOf(ids.Wander).getBoundingClientRect();
    const at = [Math.round(b.x + b.width / 2), Math.round(b.y + b.height * 0.5)];
    await cmd({ down: at });
    await cmd({ move: [at[0] + 20, at[1] + 10] });
    await wait(250);
    const held = (await sample([ids.Wander], 10, 10))[0][0];
    check('Demo: a real hand on the puck takes it over', held.held && held.demo === '', JSON.stringify({ held: held.held, demo: held.demo }));
    await cmd({ up: [at[0] + 20, at[1] + 10] });
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview with two moving`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
