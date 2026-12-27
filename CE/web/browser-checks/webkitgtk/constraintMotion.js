// constraintMotion.js — run in the editor's page by meterButtonParts.py (`constraintMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Constraint's motion
// (the Components showcase's Constraint) where constraintShowcase.mjs plays it in Chromium, on the
// showcase's own panels, with a real pointer (xdotool) on a bar of a cell its Demo moves, and takes a
// picture of each.
//
// None of it is a CSS animation: the cell redraws its SVG as a Demo drags its bars, so what is WebKit's to
// get right is that SVG: arrows over bars, a stack along the foot, light between bar tops, the badge lit,
// ghost lines a bar wide, a glow round a bar, numbers over bars, a hand on a bar; and how fast it goes,
// noted, not checked.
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
    const svgOf = (id) => document.querySelector(`.preview-surface [data-control-id="${id}"] svg.constraint`);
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
          const rects = all(':scope > rect[rx="3"]').map(rect);
          out[i].push({
            t: Math.round(performance.now() - t0),
            demo: svg.dataset.ctDemo, held: svg.dataset.ctHeld === '1', driver: Number(svg.dataset.ctDriver),
            tracks: rects.filter((r, k) => k % 2 === 0), field: rect(svg.querySelector(':scope > rect[rx="5"]')),
            push: all('.ctm-push').map(rect), stack: all('.ctm-stack').map(rect), chain: all('.ctm-chain').map(rect), badge: all('.ctm-badge').map(rect),
            ghosts: all('.ctm-ghost').map(rect), glow: all('.ctm-glow').map(rect), deltas: all('.ctm-delta').map(rect), hand: all('.ctm-hand').map(rect),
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
    const overBar = (r, s, d = 2) => s.tracks.some((t) => Math.abs(r.x + r.w / 2 - (t.x + t.w / 2)) < d);

    // --- Rule ---------------------------------------------------------------------------------------------
    await log('rule');
    let ids = await open('ct-rule');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const rule = await sample([ids.Push, ids.Stack, ids.ChainPulse, ids.BadgeFlash], 6000, 25);
    await cmd({ shot: 'ct-1-rule' });
    check('Rule: each arrow centred over a bar, inside the field', rule[0].some((s) => s.push.length) && rule[0].every((s) => s.push.every((r) => overBar(r, s, 1.5) && within(r, s.field, 10))));
    check('Rule: the stack along the foot, the field\'s width', rule[1].every((s) => s.stack.length === 3 && Math.abs(s.stack.reduce((a, r) => a + r.w, 0) + 3 - s.field.w) < 8 && s.stack.every((r) => r.y >= s.field.y + s.field.h - 6)));
    check('Rule: the chain\'s light between the bar tops, inside the field', rule[2].some((s) => s.chain.length) && rule[2].every((s) => s.chain.every((r) => within(r, s.field, 4))));
    check('Rule: the badge lit at the field\'s top left', rule[3].some((s) => s.badge.length) && rule[3].every((s) => s.badge.every((r) => r.x <= s.field.x + 2 && r.y <= s.field.y + 4)));
    notes.push(`frame rate, Rule panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with four moving`);

    // --- Bars ---------------------------------------------------------------------------------------------
    await log('bars');
    ids = await open('ct-bars');
    setPreviewModeEnabled(true);
    await wait(800);
    const bars = await sample([ids.Ghosts, ids.Glow, ids.Deltas], 6000, 25);
    await cmd({ shot: 'ct-2-bars' });
    check('Bars: each ghost a bar wide, over its bar', bars[0].some((s) => s.ghosts.length) && bars[0].every((s) => s.ghosts.every((g) => s.tracks.some((t) => Math.abs(g.x - t.x) < 2 && Math.abs(g.w - t.w) < 3))));
    check('Bars: the glow round a bar', bars[1].some((s) => s.glow.length) && bars[1].every((s) => s.glow.every((g) => overBar(g, s, 1.5))));
    check('Bars: each delta centred over its bar', bars[2].some((s) => s.deltas.length) && bars[2].every((s) => s.deltas.every((d) => overBar(d, s, 3))));
    notes.push(`frame rate, Bars panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three moving`);

    // --- Demo, and a real hand ----------------------------------------------------------------------------
    await log('demo');
    ids = await open('ct-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Drag, ids.Cycle], 5000, 40);
    await cmd({ shot: 'ct-3-demo' });
    check('Demo: Drag and Cycle move the bars drawn', demo[0].every((s) => s.demo === 'drag' && s.driver === 0) && demo[1].every((s) => s.demo === 'cycle')
      && new Set(demo[1].map((s) => s.driver).filter((d) => d >= 0)).size >= 2);
    check('Demo: the hand on a bar', demo.every((r) => r.some((s) => s.hand.length) && r.every((s) => s.hand.every((h) => overBar(h, s, 1.5)))));
    const b = svgOf(ids.Cycle).getBoundingClientRect();
    const at = [Math.round(b.x + b.width / 2), Math.round(b.y + b.height * 0.55)];
    await cmd({ down: at });
    await cmd({ move: [at[0], at[1] - 12] });
    await wait(250);
    const held = (await sample([ids.Cycle], 10, 10))[0][0];
    check('Demo: a real hand on a bar takes it over', held.held && held.demo === '', JSON.stringify({ held: held.held, demo: held.demo }));
    await cmd({ up: [at[0], at[1] - 12] });
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview with two moving`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
