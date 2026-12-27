// panicMotion.js — run in the editor's page by meterButtonParts.py (`panicMotion.js` as its third argument),
// in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Panic's motion (the Components
// showcase's Panic) where panicShowcase.mjs plays it in Chromium, on the showcase's own panels, with a real
// pointer (xdotool) on a button its Drill presses, and takes a picture of each.
//
// None of it is a CSS animation: the button redraws its SVG as it waits and fires, so what is WebKit's to
// get right is that SVG: a dashed border with its dashes running, a glow round the face, ticks along its
// top, a shockwave round it, a tick and a word in its corner, a hand coming down on it; and how fast it
// goes, noted, not checked.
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
    const svgOf = (id) => document.querySelector(`.preview-surface [data-control-id="${id}"] svg.panic`);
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
          const faces = all(':scope > rect').map(rect);
          out[i].push({
            t: Math.round(performance.now() - t0),
            demo: svg.dataset.pnDemo, held: svg.dataset.pnHeld === '1', fired: svg.dataset.pnFired === '1',
            face: faces[faces.length - 1],
            hazard: all('.pnm-hazard').map(rect), hazardOffset: svg.querySelector('.pnm-hazard')?.getAttribute('stroke-dashoffset') ?? '',
            beacon: all('.pnm-beacon').map(rect), ticks: all('.pnm-tick').map(rect), shock: all('.pnm-shock').map(rect),
            sent: all('.pnm-sent').map(rect), hand: all('.pnm-hand').map(rect),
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

    // --- Alarm --------------------------------------------------------------------------------------------
    await log('alarm');
    let ids = await open('pn-alarm');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const alarm = await sample([ids.Hazard, ids.Beacon, ids.ScopeTicks], 3000, 30);
    await cmd({ shot: 'pn-1-alarm' });
    check('Alarm: the hazard border inside the face, its dashes running', alarm[0].every((s) => s.hazard.length === 1 && within(s.hazard[0], s.face, 2)) && new Set(alarm[0].map((s) => s.hazardOffset)).size > 10);
    check('Alarm: the beacon round the face', alarm[1].every((s) => s.beacon.length === 1 && centred(s.beacon[0], s.face, 1.5) && s.beacon[0].w > s.face.w));
    check('Alarm: sixteen ticks along the face\'s top, inside it', alarm[2].every((s) => s.ticks.length === 16 && s.ticks.every((r) => within(r, s.face, 1) && r.y < s.face.y + 12)));
    notes.push(`frame rate, Alarm panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with two running`);

    // --- Fire ---------------------------------------------------------------------------------------------
    await log('fire');
    ids = await open('pn-fire');
    setPreviewModeEnabled(true);
    await wait(800);
    const fire = await sample([ids.Shockwave, ids.Sweep, ids.SentTick], 7000, 20);
    await cmd({ shot: 'pn-2-fire' });
    check('Fire: the shockwave round the face, growing', fire[0].some((s) => s.shock.length) && fire[0].every((s) => s.shock.every((r) => centred(r, s.face, 1.5) && r.w > s.face.w)));
    check('Fire: the sweep\'s ticks inside the face', fire[1].some((s) => s.ticks.length) && fire[1].every((s) => s.ticks.every((r) => within(r, s.face, 1))));
    check('Fire: "sent" in the face\'s top right corner', fire[2].some((s) => s.sent.length) && fire[2].every((s) => s.sent.every((r) => within(r, s.face, 2) && r.x > s.face.x + s.face.w / 2)));
    notes.push(`frame rate, Fire panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three drilled`);

    // --- Demo, and a real hand ----------------------------------------------------------------------------
    await log('demo');
    ids = await open('pn-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Drill], 7000, 30);
    await cmd({ shot: 'pn-3-demo' });
    check('Demo: the Drill presses the button drawn', demo[0].every((s) => s.demo === 'drill') && demo[0].some((s) => s.fired) && demo[0].some((s) => !s.fired));
    check('Demo: the hand coming down over the button\'s middle', demo[0].some((s) => s.hand.length) && demo[0].every((s) => s.hand.every((h) => Math.abs(h.x + h.w / 2 - (s.face.x + s.face.w / 2)) < 2)));
    const b = svgOf(ids.Drill).getBoundingClientRect();
    const at = [Math.round(b.x + b.width / 2), Math.round(b.y + b.height / 2)];
    await cmd({ down: at });
    await wait(120);
    const held = (await sample([ids.Drill], 10, 10))[0][0];
    check('Demo: a real press takes it over', held.held && held.demo === '', JSON.stringify({ held: held.held, demo: held.demo }));
    await cmd({ up: at });
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview with one drilling`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
