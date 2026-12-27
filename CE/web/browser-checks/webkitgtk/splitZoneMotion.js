// splitZoneMotion.js — run in the editor's page by meterButtonParts.py (`splitZoneMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Split Zone's motion
// (the Components showcase's Split Zone) where splitZoneShowcase.mjs plays it in Chromium, on the
// showcase's own panels, with a real pointer (xdotool) on a key of a splitter its Demo plays, and takes a
// picture of each.
//
// None of it is a CSS animation: the splitter redraws its SVG as a Demo plays or drags, so what is
// WebKit's to get right is that SVG: lines from keys up to bands, flashes over bands, words over them, a
// ring on a key, the split marked at a band's edge, tints over the keys, counts in the bands, a hand on
// a key or a split; and how fast it goes, noted, not checked.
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
    const svgOf = (id) => document.querySelector(`.preview-surface [data-control-id="${id}"] svg.split`);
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
          const rects = all(':scope > rect[rx="2"]').map(rect);
          out[i].push({
            t: Math.round(performance.now() - t0),
            demo: svg.dataset.szDemo, held: svg.dataset.szHeld === '1', note: svg.dataset.szNote, split: svg.dataset.szSplit,
            bands: rects.filter((r) => r.h < 14 && r.w > 20), keys: rects.filter((r) => r.h >= 14),
            lines: all('.szm-route').map(rect), flash: all('.szm-flash').map(rect), thrown: all('.szm-thrown').map(rect),
            landing: all('.szm-landing').map(rect), edges: all('.szm-edge').map(rect), tint: all('.szm-tint').map(rect),
            counts: all('.szm-count').map(rect), hand: all('.szm-hand').map(rect),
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
    const boardOf = (s) => ({ x: Math.min(...s.keys.map((k) => k.x)), y: Math.min(...s.keys.map((k) => k.y)), w: Math.max(...s.keys.map((k) => k.x + k.w)) - Math.min(...s.keys.map((k) => k.x)), h: Math.max(...s.keys.map((k) => k.y + k.h)) - Math.min(...s.keys.map((k) => k.y)) });

    // --- Route --------------------------------------------------------------------------------------------
    await log('route');
    let ids = await open('sz-route');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const route = await sample([ids.Lines, ids.BandFlash, ids.ChannelThrown, ids.Landing], 5000, 20);
    await cmd({ shot: 'sz-1-route' });
    check('Route: each line from the keyboard up into a band', route[0].some((s) => s.lines.length) && route[0].every((s) => s.lines.every((l) => l.y + l.h <= boardOf(s).y + 6 && s.bands.some((b) => l.y >= b.y - 2 && l.y <= b.y + b.h))));
    check('Route: each flash over a band, a little larger', route[1].some((s) => s.flash.length) && route[1].every((s) => s.flash.every((f) => s.bands.some((b) => centred(f, b, 1.5) && f.w > b.w))));
    check('Route: each word thrown above its band, inside the splitter', route[2].some((s) => s.thrown.length) && route[2].every((s) => s.thrown.every((r) => r.x >= -2 && r.x + r.w <= s.box.w + 2 && r.y > -20)));
    check('Route: each landing ring on a key', route[3].some((s) => s.landing.length) && route[3].every((s) => s.landing.every((r) => within(r, boardOf(s), 2))));
    notes.push(`frame rate, Route panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with four playing`);

    // --- Zones --------------------------------------------------------------------------------------------
    await log('zones');
    ids = await open('sz-zones');
    setPreviewModeEnabled(true);
    await wait(800);
    const zones = await sample([ids.Edges, ids.Tint, ids.Counts], 3000, 30);
    await cmd({ shot: 'sz-2-zones' });
    check('Zones: the split marked where one band ends and the next begins', zones[0].every((s) => s.edges.length === 1 && s.bands.some((b) => Math.abs(b.x + b.w - (s.edges[0].x + s.edges[0].w / 2)) < 3)));
    check('Zones: each tint over the keys, below the bands', zones[1].every((s) => s.tint.length === 2 && s.tint.every((r) => within(r, boardOf(s), 2))));
    check('Zones: each count inside its band', zones[2].every((s) => s.counts.length === 2 && s.counts.every((c) => s.bands.some((b) => within(c, b, 2)))));
    notes.push(`frame rate, Zones panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three playing`);

    // --- Demo, and a real hand ----------------------------------------------------------------------------
    await log('demo');
    ids = await open('sz-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Play, ids.Split], 5000, 40);
    await cmd({ shot: 'sz-3-demo' });
    check('Demo: Play plays and Split drags, drawn', demo[0].every((s) => s.demo === 'play') && demo[1].every((s) => s.demo === 'split')
      && new Set(demo[0].map((s) => s.note).filter(Boolean)).size >= 3 && new Set(demo[1].map((s) => s.split)).size >= 4);
    check('Demo: the hands on a key and on the split', demo[0].some((s) => s.hand.length) && demo[0].every((s) => s.hand.every((h) => within(h, boardOf(s), 12)))
      && demo[1].every((s) => s.hand.length === 1 && s.bands.some((b) => Math.abs(b.x + b.w - (s.hand[0].x + s.hand[0].w / 2)) < 3)));
    const keysEl = [...svgOf(ids.Play).querySelectorAll(':scope > rect[rx="2"]')];
    const key = keysEl[Math.floor(keysEl.length / 2)].getBoundingClientRect();
    const at = [Math.round(key.x + key.width / 2), Math.round(key.y + key.height * 0.85)];
    await cmd({ down: at });
    await wait(250);
    const held = (await sample([ids.Play], 10, 10))[0][0];
    check('Demo: a real hand on a key takes it over', held.held && held.demo === '', JSON.stringify({ held: held.held, demo: held.demo }));
    await cmd({ up: at });
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview with two moving`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
