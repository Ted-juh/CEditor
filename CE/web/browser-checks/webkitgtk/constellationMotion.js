// constellationMotion.js — run in the editor's page by meterButtonParts.py (`constellationMotion.js` as its
// third argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Constellation's
// motion (the Components showcase's Constellation) where constellationShowcase.mjs plays it in Chromium, on
// the showcase's own panels, with a real pointer (xdotool) on a map its Demo moves, and takes a picture of
// each.
//
// None of it is a CSS animation: the map redraws its SVG as its probe wanders or a Demo moves it, so what
// is WebKit's to get right is that SVG: a path behind the probe, ripples about it, lines to the stars,
// sparkles and halos on the stars, a name thrown above one, bars along the foot, light along the links;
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
    const svgOf = (id) => document.querySelector(`.preview-surface [data-control-id="${id}"] svg.constellation`);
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
          const probe = svg.querySelector('.cs-probe');
          out[i].push({
            t: Math.round(performance.now() - t0),
            demo: svg.dataset.csDemo, held: svg.dataset.csHeld === '1', sel: Number(svg.dataset.csSel),
            probe: probe ? rect(probe) : null, probeAt: probe ? at(probe) : null,
            trail: all('.csm-trail').map(rect), ripples: all('.csm-ripple').map(rect),
            weights: all('.csm-weight').map((l) => [Number(l.getAttribute('x2')), Number(l.getAttribute('y2'))]),
            twinkle: all('.csm-twinkle').map((c) => ({ r: rect(c), at: at(c) })), sparkles: all('.csm-sparkle').length,
            halos: all('.csm-halo').map(rect), thrown: all('.csm-thrown').map(rect),
            bars: all('.csm-bar-track').map(rect), pulses: all('.csm-link-pulse').map(rect),
            hand: all('.csm-hand').map(rect),
            stars: all('circle[r="5"], circle[r="6.5"]').map(at),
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

    // --- Probe --------------------------------------------------------------------------------------------
    await log('probe');
    let ids = await open('cs-probe');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const probe = await sample([ids.Trail, ids.Ripple, ids.Weights], 5000, 30);
    await cmd({ shot: 'cs-1-probe' });
    check('Probe: it wanders, its path behind it inside the map', new Set(probe[0].map((s) => JSON.stringify(s.probeAt))).size > 20
      && probe[0].some((s) => s.trail.length >= 4) && probe[0].every((s) => s.trail.every((r) => inside(r, s.box, 3))));
    check('Probe: ripples centred on where it went, about the map', probe[1].some((s) => s.ripples.length) && probe[1].every((s) => s.ripples.every((r) => inside(r, s.box, 30))));
    check('Probe: a line to each star, ending on it', probe[2].every((s) => s.weights.length === 6 && s.weights.every((w) => s.stars.some((q) => near(q, w)))), JSON.stringify(probe[2][0]?.weights));
    notes.push(`frame rate, Probe panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with four wandering`);

    // --- Stars --------------------------------------------------------------------------------------------
    await log('stars');
    ids = await open('cs-stars');
    setPreviewModeEnabled(true);
    await wait(800);
    const stars = await sample([ids.Twinkle, ids.Halo, ids.NameThrown], 8000, 30);
    await cmd({ shot: 'cs-2-stars' });
    check('Stars: each twinkle sits on its star, scaled about it', stars[0].every((s) => s.twinkle.length === 6 && s.sparkles === 12
      && s.twinkle.every((k) => Math.abs(k.r.x + k.r.w / 2 - k.at[0]) < 2 && Math.abs(k.r.y + k.r.h / 2 - k.at[1]) < 2)), JSON.stringify(stars[0][0]?.twinkle?.[0]));
    check('Stars: a halo round each star', stars[1].every((s) => s.halos.length === 6));
    check('Stars: the recalled name thrown up, above the map\'s foot', stars[2].some((s) => s.thrown.length) && stars[2].every((s) => s.thrown.every((r) => r.y + r.h < s.box.h && r.y > -30)));
    notes.push(`frame rate, Stars panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three wandering, one twinkling`);

    // --- Output -------------------------------------------------------------------------------------------
    await log('output');
    ids = await open('cs-output');
    setPreviewModeEnabled(true);
    await wait(800);
    const output = await sample([ids.TargetBars, ids.LinkPulse], 3000, 40);
    await cmd({ shot: 'cs-3-output' });
    check('Output: three bars along the foot, inside the map', output[0].every((s) => s.bars.length === 3 && s.bars.every((r) => r.y > s.box.h - 20 && inside(r, s.box, 1))));
    check('Output: light along the links, inside the map', output[1].every((s) => s.pulses.length >= 3 && s.pulses.every((r) => inside(r, s.box, 2))));
    notes.push(`frame rate, Output panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three wandering`);

    // --- Demo, and a real hand ----------------------------------------------------------------------------
    await log('demo');
    ids = await open('cs-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Drift, ids.Tour], 6000, 40);
    await cmd({ shot: 'cs-4-demo' });
    check('Demo: Drift and Tour move the probe drawn', demo[0].every((s) => s.demo === 'drift') && demo[1].every((s) => s.demo === 'tour')
      && new Set(demo[0].map((s) => JSON.stringify(s.probeAt))).size > 20 && new Set(demo[1].map((s) => s.sel)).size >= 2);
    check('Demo: Tour\'s hand round the probe as it carries it', demo[1].some((s) => s.hand.length) && demo[1].filter((s) => s.hand.length).every((s) => Math.abs(s.hand[0].x + s.hand[0].w / 2 - (s.probe.x + s.probe.w / 2)) < 2));
    const b = svgOf(ids.Drift).getBoundingClientRect();
    const at = [Math.round(b.x + b.width / 2), Math.round(b.y + b.height * 0.42)];
    await cmd({ down: at });
    await cmd({ move: [at[0] + 20, at[1] + 10] });
    await wait(250);
    const held = (await sample([ids.Drift], 10, 10))[0][0];
    check('Demo: a real hand on the probe takes it over', held.held && held.demo === '', JSON.stringify({ held: held.held, demo: held.demo }));
    await cmd({ up: [at[0] + 20, at[1] + 10] });
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview with two moving`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
