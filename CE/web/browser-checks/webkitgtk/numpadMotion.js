// numpadMotion.js — run in the editor's page by meterButtonParts.py (`numpadMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Numpad's motion (the
// Components showcase's Numpad) where numpadShowcase.mjs plays it in Chromium, on the showcase's own panels,
// with a real pointer (xdotool) on a key of a pad its Demo types on, and takes a picture of each.
//
// None of it is a CSS animation: the pad redraws its SVG as a Demo types, so what is WebKit's to get right
// is that SVG: a flash over a key, a ring round it, a digit between a key and the readout, a cursor in
// the readout, the readout lit, a roll clipped to the readout (a nested svg), a bar along its foot, a hand
// on a key; and how fast it goes, noted, not checked.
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
    const svgOf = (id) => document.querySelector(`.preview-surface [data-control-id="${id}"] svg.numpad`);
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
          const rects = all(':scope > rect').map(rect);
          out[i].push({
            t: Math.round(performance.now() - t0),
            demo: svg.dataset.npDemo, held: svg.dataset.npHeld === '1',
            display: rects[0], keys: rects.slice(1),
            flash: all('.nmm-flash').map(rect), ripple: all('.nmm-ripple').map(rect), flight: all('.nmm-flight').map(rect),
            // A nested svg's own box, from its attributes: WebKit measures one by what it holds, not by its clip.
            cursor: all('.nmm-cursor').map(rect), commit: all('.nmm-commit').map(rect),
            roll: all('.nmm-roll').map((el) => { const k = box.width / Number(svg.getAttribute('width')); return { x: Number(el.getAttribute('x')) * k, y: Number(el.getAttribute('y')) * k, w: Number(el.getAttribute('width')) * k, h: Number(el.getAttribute('height')) * k }; }),
            range: all('.nmm-range-track').map(rect), hand: all('.nmm-hand').map(rect),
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
    const same = (r, f, d = 1) => Math.abs(r.x - f.x) < d && Math.abs(r.y - f.y) < d && Math.abs(r.w - f.w) < d && Math.abs(r.h - f.h) < d;

    // --- Keys ---------------------------------------------------------------------------------------------
    await log('keys');
    let ids = await open('np-keys');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const keys = await sample([ids.PressFlash, ids.Ripple, ids.DigitFlight], 5000, 20);
    await cmd({ shot: 'np-1-keys' });
    check('Keys: each flash exactly over a key', keys[0].some((s) => s.flash.length) && keys[0].every((s) => s.flash.every((f) => s.keys.some((k) => same(f, k, 1)))));
    check('Keys: each ring centred on a key, larger than it', keys[1].some((s) => s.ripple.length) && keys[1].every((s) => s.ripple.every((r) => s.keys.some((k) => centred(r, k, 1.5) && r.w > k.w))));
    check('Keys: each digit in flight between the keys and the readout, inside the pad', keys[2].some((s) => s.flight.length) && keys[2].every((s) => s.flight.every((r) => inside(r, s.box, 6))),
      JSON.stringify(keys[2].flatMap((s) => s.flight.filter((r) => !inside(r, s.box, 6)).map((r) => ({ r, box: s.box }))).slice(0, 2)));
    notes.push(`frame rate, Keys panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with three typing`);

    // --- Display ------------------------------------------------------------------------------------------
    await log('display');
    ids = await open('np-display');
    setPreviewModeEnabled(true);
    await wait(800);
    const display = await sample([ids.Cursor, ids.CommitFlash, ids.Roll, ids.Range], 6000, 20);
    await cmd({ shot: 'np-2-display' });
    check('Display: the cursor inside the readout, at its right', display[0].some((s) => s.cursor.length) && display[0].every((s) => s.cursor.every((r) => within(r, s.display, 1) && r.x > s.display.x + s.display.w - 8)));
    check('Display: the commit flash exactly over the readout', display[1].some((s) => s.commit.length) && display[1].every((s) => s.commit.every((r) => same(r, s.display, 1))));
    check('Display: the roll clipped to the readout', display[2].some((s) => s.roll.length) && display[2].every((s) => s.roll.every((r) => same(r, s.display, 1))),
      JSON.stringify(display[2].filter((s) => s.roll.length).slice(0, 1).map((s) => ({ roll: s.roll[0], display: s.display }))));
    // A picture mid-roll, to see the clip hold: the digits rolling in from below must not show over the keys.
    for (let k = 0; k < 200; k += 1) {
      const el = svgOf(ids.Roll)?.querySelector('.nmm-roll');
      if (el && el.querySelectorAll('text').length > 1) break;
      await wait(15);
    }
    await cmd({ shot: 'np-2b-roll' });
    check('Display: the range along the readout\'s foot', display[3].every((s) => s.range.length === 1 && within(s.range[0], s.display, 1) && s.range[0].y > s.display.y + s.display.h - 6));
    notes.push(`frame rate, Display panel: ${(await fps(3000)).toFixed(0)} fps in Preview with four typing`);

    // --- Demo, and a real hand ----------------------------------------------------------------------------
    await log('demo');
    ids = await open('np-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Type, ids.Mistype], 5000, 40);
    await cmd({ shot: 'np-3-demo' });
    check('Demo: Type and Mistype type, drawn', demo[0].every((s) => s.demo === 'type') && demo[1].every((s) => s.demo === 'mistype'));
    check('Demo: the hand centred on a key', demo.every((r) => r.some((s) => s.hand.length) && r.every((s) => s.hand.every((h) => s.keys.some((k) => centred(h, k, 1.5))))));
    const keysEl = [...svgOf(ids.Type).querySelectorAll(':scope > rect')].slice(1);
    const key = keysEl[4].getBoundingClientRect();
    const at = [Math.round(key.x + key.width / 2), Math.round(key.y + key.height / 2)];
    await cmd({ down: at });
    await wait(250);
    const held = (await sample([ids.Type], 10, 10))[0][0];
    check('Demo: a real hand on a key takes it over', held.held && held.demo === '', JSON.stringify({ held: held.held, demo: held.demo }));
    await cmd({ up: at });
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview with two typing`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
