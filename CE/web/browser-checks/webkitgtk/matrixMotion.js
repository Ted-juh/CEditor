// matrixMotion.js — run in the editor's page by meterButtonParts.py (`matrixMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Matrix's motion (the
// Components showcase's Matrix) where matrixShowcase.mjs plays it in Chromium, on the showcase's own
// panels, with a real pointer (xdotool) dragging a cell, and takes a picture of each.
//
// None of it is a CSS animation, nor SVG: the matrix is divs, redrawn from a clock of its own, so what is
// WebKit's to get right is those divs, moved every frame: pulses placed along each route, glows that are
// box-shadows inset and out, a halo, a band, a flash, lamps scaled about their middles, a value with a
// text-shadow rising inside the matrix's clip; and how fast it goes, noted, not checked.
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
    const rootOf = (id) => document.querySelector(`.preview-surface [data-control-id="${id}"] .matrix`);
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
          const root = rootOf(id);
          if (!root) return;
          const box = root.getBoundingClientRect();
          const rect = (el) => { const r = el.getBoundingClientRect(); return { x: r.x - box.x, y: r.y - box.y, w: r.width, h: r.height }; };
          const all = (q) => [...root.querySelectorAll(q)];
          out[i].push({
            t: Math.round(performance.now() - t0),
            demo: root.dataset.mxDemo === '1', held: root.dataset.mxHeld === '1',
            cells: all('.mx-cell').map(rect),
            // What each cell draws of its amount: a dot's width, or a bar's height.
            sizes: all('.mx-cell').map((c) => {
              const dot = c.querySelector('.mx-dot');
              const bar = c.querySelector('.mx-bar');
              return Math.round(dot ? dot.getBoundingClientRect().width : bar ? bar.getBoundingClientRect().height : 0);
            }),
            pulses: all('.mxm-pulse').map(rect),
            glows: all('.mxm-glow').map(rect),
            glowShadow: getComputedStyle(root.querySelector('.mxm-glow') ?? root).boxShadow,
            lamps: all('.mxm-source').map(rect),
            sums: all('.mxm-dest').map(rect),
            halo: all('.mxm-halo').map(rect), bands: all('.mxm-band').map(rect),
            flashes: all('.mxm-flash').map(rect),
            thrown: all('.mxm-thrown').map((x) => ({ text: x.textContent.trim(), ...rect(x) })),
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
    const inside = (r, box, slack = 1) => r.x >= -slack && r.y >= -slack && r.x + r.w <= box.w + slack && r.y + r.h <= box.h + slack;
    const onCell = (r, cells) => cells.some((c) => Math.abs(c.x - r.x) < 1.5 && Math.abs(c.y - r.y) < 1.5 && Math.abs(c.w - r.w) < 1.5 && Math.abs(c.h - r.h) < 1.5);

    // --- Routes ------------------------------------------------------------------------------------------
    await log('routes');
    let ids = await open('mx-routes');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(1200);
    const routes = await sample([ids.RoutePulse, ids.CellGlow, ids.SourcePulse, ids.DestinationSum], 2500, 25);
    await cmd({ shot: 'mx-1-routes' });
    const pulses = routes[0].filter((s) => s.pulses.length);
    check('Routes: a pulse on each route, inside the matrix, moving along it', pulses.length > 20 && pulses.every((s) => s.pulses.length === 5 && s.pulses.every((p) => inside(p, s.box, 4)))
      && new Set(pulses.map((s) => s.pulses.map((p) => Math.round(p.x)).join())).size > 15, JSON.stringify(pulses[0]?.pulses));
    const g = routes[1].at(-1);
    check('Routes: the glows lie on their cells, drawn as shadows', g.glows.length >= 6 && g.glows.every((r) => onCell(r, g.cells)) && /inset/.test(g.glowShadow), JSON.stringify({ glows: g.glows.slice(0, 2), shadow: g.glowShadow }));
    const l = routes[2];
    check('Routes: a lamp beside each source, swelling and settling', l.every((s) => s.lamps.length === 4) && new Set(l.map((s) => Math.round(s.lamps[0].w * 10))).size > 3,
      JSON.stringify(l[0].lamps));
    const d = routes[3];
    const header = Math.min(...d[0].cells.map((c) => c.y));
    check('Routes: the sums under the destinations\' names, growing and shrinking', d.every((s) => s.sums.length === 4 && s.sums.every((r) => r.y < header && r.y > header - 6))
      && new Set(d.map((s) => s.sums.map((r) => Math.round(r.w)).join())).size > 5, JSON.stringify(d[0].sums));
    notes.push(`frame rate, Routes panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with four moving`);

    // --- Hand: the Demo's, a script's, then a real one ---------------------------------------------------
    await log('hand');
    ids = await open('mx-hand');
    setPreviewModeEnabled(true);
    await wait(800);
    const hand = await sample([ids.ValueThrown, ids.ActiveHalo, ids.ChangeFlash], 4500, 20);
    await cmd({ shot: 'mx-2-hand' });
    const halos = hand[1].filter((s) => s.halo.length);
    check('Hand: the halo lies on the cell the Demo\'s hand holds, its row and its column banded', halos.length > 3 && halos.every((s) => onCell(s.halo[0], s.cells) && s.bands.length === 2),
      JSON.stringify(halos[0]));
    const thrown = hand[0].flatMap((s) => s.thrown.map((x) => ({ ...x, box: s.box })));
    check('Hand: the value let go of rises inside the matrix', thrown.length > 5 && thrown.every((x) => /^[+−]0\.75$/.test(x.text) && x.w > 20 && x.y >= -1)
      && Math.min(...thrown.map((x) => x.y)) < Math.max(...thrown.map((x) => x.y)) - 8, JSON.stringify(thrown.slice(0, 3)));
    const flashes = hand[2].filter((s) => s.flashes.length);
    check('Hand: a cell the script sets flashes on its cell', flashes.length > 2 && flashes.every((s) => s.flashes.every((r) => onCell(r, s.cells))), JSON.stringify(flashes[0]));
    const cell = rootOf(ids.ValueThrown).querySelectorAll('.mx-cell')[10].getBoundingClientRect();
    const at = [Math.round(cell.x + cell.width / 2), Math.round(cell.y + cell.height / 2)];
    await cmd({ down: at });
    await cmd({ move: [at[0], at[1] - 25] });
    await cmd({ move: [at[0], at[1] - 50] });
    await wait(300);
    const held = (await sample([ids.ValueThrown], 10, 10))[0][0];
    check('Hand: a real hand takes the cell, the Demo stops', held.held && !held.demo, JSON.stringify({ held: held.held, demo: held.demo }));
    await cmd({ up: [at[0], at[1] - 50] });
    const after = await sample([ids.ValueThrown], 500, 20);
    const words = after[0].flatMap((s) => s.thrown.map((x) => x.text));
    check('Hand: and its value is thrown as it lets go', words.length > 3 && words.every((w) => w !== '+0.75' && /^[+−]?\d\.\d\d$/.test(w)), words.join(' '));
    await cmd({ shot: 'mx-3-let-go' });
    notes.push(`frame rate, Hand panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three moving`);

    // --- Demo --------------------------------------------------------------------------------------------
    await log('demo');
    ids = await open('mx-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Sweep, ids.Patch], 3500, 40);
    await cmd({ shot: 'mx-4-demo' });
    check('Demo: the Sweep moves the amounts drawn', demo[0].every((s) => s.demo) && new Set(demo[0].map((s) => s.sizes.join())).size > 15, JSON.stringify(demo[0][0].sizes));
    check('Demo: the Patch patches one route at a time', demo[1].every((s) => s.demo && s.sizes.filter((v) => v > 0).length <= 1)
      && new Set(demo[1].map((s) => s.sizes.findIndex((v) => v > 0)).filter((i) => i >= 0)).size >= 2, JSON.stringify(demo[1].map((s) => s.sizes.findIndex((v) => v > 0))));
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview with two moving`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
