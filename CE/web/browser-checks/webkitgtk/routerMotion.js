// routerMotion.js — run in the editor's page by meterButtonParts.py (`routerMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Router's motion (the
// Components showcase's Router) where routerShowcase.mjs plays it in Chromium, on the showcase's own
// panels, with a real pointer (xdotool) on a curve node of a router its Demo moves, and takes a picture of
// each.
//
// None of it is a CSS animation: the router redraws its SVG as a Demo moves the input, so what is WebKit's
// to get right is that SVG: a line across the input bar, a lamp, a number, a path along the curve inside
// a translated group, the curve's light, rings on its nodes, wires to the lanes, peak ticks, glows; and
// how fast it goes, noted, not checked.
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
    const svgOf = (id) => document.querySelector(`.preview-surface [data-control-id="${id}"] svg.router`);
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
          const dot = svg.querySelector('.rt-dot');
          const field = svg.querySelector('g[transform] rect');
          out[i].push({
            t: Math.round(performance.now() - t0),
            demo: svg.dataset.rtDemo, held: svg.dataset.rtHeld === '1',
            dot: dot ? rect(dot) : null, dotAt: dot ? at(dot) : null, field: field ? rect(field) : null,
            history: all('.rtm-history').map(rect), value: all('.rtm-value').map(rect), lamp: all('.rtm-lamp').map(rect),
            trace: all('.rtm-trace').map(rect), glow: all('.rtm-glow').map(rect),
            flashes: all('.rtm-node-flash').map(rect), nodes: all('g[transform] > circle[r="4"], g[transform] > circle[r="5.5"]').map(rect),
            wires: all('.rtm-wire').map((l) => [Number(l.getAttribute('x2')), Number(l.getAttribute('y2'))]),
            tracks: all(':scope > rect[height="7"]').map(rect).filter((r, k, list) => list.findIndex((q) => q.y === r.y) === k),
            peaks: all('.rtm-peak').map(rect), laneGlow: all('.rtm-lane-glow').map(rect), hand: all('.rtm-hand').map(rect),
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

    // --- Input --------------------------------------------------------------------------------------------
    await log('input');
    let ids = await open('rt-input');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const input = await sample([ids.History, ids.Lamp, ids.Value], 4000, 30);
    await cmd({ shot: 'rt-1-input' });
    check('Input: its history across the bar at the top, inside the router', input[0].some((s) => s.history.length) && input[0].every((s) => s.history.every((r) => r.y < 30 && inside(r, s.box, 2))), JSON.stringify(input[0].find((s) => s.history.length)?.history));
    check('Input: the lamp on the source chip, at the left of the header', input[1].some((s) => s.lamp.length) && input[1].every((s) => s.lamp.every((r) => r.x < 40 && r.y < 32)));
    check('Input: the value inside the bar, at its left', input[2].every((s) => s.value.length === 1 && s.value[0].y < 30 && s.value[0].x > s.box.w * 0.4));
    notes.push(`frame rate, Input panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with three swept`);

    // --- Curve --------------------------------------------------------------------------------------------
    await log('curve');
    ids = await open('rt-curve');
    setPreviewModeEnabled(true);
    await wait(800);
    const curve = await sample([ids.Trace, ids.Light, ids.NodeFlash], 6000, 30);
    await cmd({ shot: 'rt-2-curve' });
    check('Curve: the trace inside the curve\'s field, where the translated group puts it', curve[0].some((s) => s.trace.length >= 4) && curve[0].every((s) => s.trace.every((r) => within(r, s.field, 4))), JSON.stringify([curve[0][5]?.trace?.[0], curve[0][5]?.field]));
    check('Curve: its light inside the field, ending at the output', curve[1].some((s) => s.glow.length) && curve[1].every((s) => s.glow.every((r) => within(r, s.field, 5) && r.x + r.w <= s.dot.x + s.dot.w + 5)));
    check('Curve: a node\'s flash centred on a node', curve[2].some((s) => s.flashes.length) && curve[2].every((s) => s.flashes.every((f) => s.nodes.some((q) => centred(f, q, 2)))));
    notes.push(`frame rate, Curve panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three swept`);

    // --- Lanes --------------------------------------------------------------------------------------------
    await log('lanes');
    ids = await open('rt-lanes');
    setPreviewModeEnabled(true);
    await wait(800);
    const lanes = await sample([ids.Wires, ids.PeakHold, ids.Glow], 4000, 40);
    await cmd({ shot: 'rt-3-lanes' });
    check('Lanes: each wire from the output dot to its lane', lanes[0].every((s) => s.wires.length === 3 && s.wires.every((w) => s.tracks.some((r) => Math.abs(w[0] - (r.x - 2)) < 2 && Math.abs(w[1] - (r.y + 3.5)) < 2))), JSON.stringify([lanes[0][0]?.wires, lanes[0][0]?.tracks]));
    check('Lanes: each peak tick on its lane\'s track', lanes[1].some((s) => s.peaks.length === 3) && lanes[1].every((s) => s.peaks.every((p) => s.tracks.some((r) => p.y <= r.y && p.y + p.h >= r.y + r.h && p.x >= r.x - 2 && p.x <= r.x + r.w + 2))));
    check('Lanes: each glow under its lane\'s bar', lanes[2].every((s) => s.laneGlow.length === 3 && s.laneGlow.every((g) => s.tracks.some((r) => g.y <= r.y && g.y + g.h >= r.y + r.h))));
    notes.push(`frame rate, Lanes panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three swept`);

    // --- Demo, and a real hand ----------------------------------------------------------------------------
    await log('demo');
    ids = await open('rt-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Sweep, ids.Breath], 6000, 40);
    await cmd({ shot: 'rt-4-demo' });
    check('Demo: Sweep and Breath move the input drawn', demo[0].every((s) => s.demo === 'sweep') && demo[1].every((s) => s.demo === 'breath')
      && new Set(demo[0].map((s) => JSON.stringify(s.dotAt))).size > 20 && new Set(demo[1].map((s) => JSON.stringify(s.dotAt))).size > 10);
    check('Demo: Sweep\'s hand on the input bar', demo[0].every((s) => s.hand.length === 1 && s.hand[0].y + s.hand[0].h / 2 > 10 && s.hand[0].y + s.hand[0].h / 2 < 26));
    const node = svgOf(ids.Sweep).querySelectorAll('g[transform] > circle[r="4"]')[1].getBoundingClientRect();
    const at = [Math.round(node.x + node.width / 2), Math.round(node.y + node.height / 2)];
    await cmd({ down: at });
    await cmd({ move: [at[0] + 2, at[1] - 8] });
    await wait(250);
    const held = (await sample([ids.Sweep], 10, 10))[0][0];
    check('Demo: a real hand on a curve node takes it over', held.held && held.demo === '', JSON.stringify({ held: held.held, demo: held.demo }));
    await cmd({ up: [at[0] + 2, at[1] - 8] });
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview with two moving`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
