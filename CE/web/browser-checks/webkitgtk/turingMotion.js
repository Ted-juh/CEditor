// turingMotion.js — run in the editor's page by meterButtonParts.py (`turingMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Turing machine's
// motion (the Components showcase's Turing machine) where turingShowcase.mjs plays it in Chromium, on the
// showcase's own panels, with a real pointer (xdotool) painting the bars, and takes a picture of each.
//
// None of it is a CSS animation: the machine redraws its SVG as its head steps and from a clock of its
// own, so what is WebKit's to get right is that SVG: a glow and a rim round a column, a flash over a bar,
// bars tinted behind the head, numbers thrown, dashed ghosts, a padlock and meter, a dashed threshold,
// rings from the gate; and how fast it goes, noted, not checked.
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
    const svgOf = (id) => document.querySelector(`.preview-surface [data-control-id="${id}"] svg.turing`);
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
            demo: svg.dataset.tgDemo, held: svg.dataset.tgHeld === '1', head: Number(svg.dataset.tgHead),
            bars: all(':scope > rect[rx="2"]').filter((r) => r.getAttribute('fill') !== 'rgba(255,255,255,0.04)' && r.getAttribute('fill') !== 'none').map(rect),
            glow: all('.tgm-glow').map(rect), flash: all('.tgm-flash').map(rect), trail: all('.tgm-trail').map(rect),
            thrown: all('.tgm-thrown').map((x) => ({ text: x.textContent.trim(), ...rect(x) })),
            ghost: all('.tgm-ghost').map(rect), lock: all('.tgm-lock-meter').map(rect), seam: all('.tgm-seam').map(rect),
            threshold: all('.tgm-threshold').map(rect), ring: all('.tgm-gate-ring').map(rect), gate: all('.tgm-gate-flash').map(rect),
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
    const onBar = (r, bars, slack = 1.5) => bars.some((b) => Math.abs(b.x - r.x) < slack + 3 && Math.abs(b.x + b.w - (r.x + r.w)) < slack + 3);

    // --- Step -------------------------------------------------------------------------------------------
    await log('step');
    let ids = await open('tg-step');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const step = await sample([ids.HeadGlow, ids.StepFlash, ids.Trail, ids.ValueThrown], 4000, 20);
    await cmd({ shot: 'tg-1-step' });
    check('Step: the glow round the column playing, moving with the head', step[0].every((s) => s.glow.length === 1 && inside(s.glow[0], s.box, 4))
      && new Set(step[0].map((s) => Math.round(s.glow[0].x))).size >= 6, JSON.stringify(step[0][0].glow));
    const flashes = step[1].filter((s) => s.flash.length);
    check('Step: the flash lies on a bar', flashes.length > 3 && flashes.every((s) => onBar(s.flash[0], s.bars)), JSON.stringify(flashes[0]));
    check('Step: three bars lit behind the head, each on its bar', step[2].every((s) => s.trail.length === 3 && s.trail.every((r) => onBar(r, s.bars))));
    const thrown = step[3].flatMap((s) => s.thrown);
    // A tall bar's value rises out over the machine's top, into the room its tile leaves above it (24 px).
    check('Step: values thrown up over their bars, rising', thrown.length > 10 && thrown.every((x) => /^\d+$/.test(x.text) && x.w > 4 && x.y > -26)
      && Math.min(...thrown.map((x) => x.y)) < Math.max(...thrown.map((x) => x.y)) - 8, JSON.stringify(thrown.slice(0, 2)));
    notes.push(`frame rate, Step panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with four stepping`);

    // --- Chance -----------------------------------------------------------------------------------------
    await log('chance');
    ids = await open('tg-chance');
    setPreviewModeEnabled(true);
    await wait(800);
    const chance = await sample([ids.Ghost, ids.Lock, ids.LoopSeam], 6000, 25);
    await cmd({ shot: 'tg-2-chance' });
    const ghosts = chance[0].filter((s) => s.ghost.length);
    check('Chance: a changed step\'s ghost inside the machine', ghosts.length > 3 && ghosts.every((s) => s.ghost.every((r) => inside(r, s.box))), JSON.stringify(ghosts[0]?.ghost));
    const widths = chance[1].map((s) => s.lock[0]?.w ?? 0);
    check('Chance: the lock meter at the top left, shortening as the Drift demo loosens it', chance[1].every((s) => s.lock.length === 1 && s.lock[0].x < s.box.w / 3 && s.lock[0].y < 20)
      && Math.max(...widths) - Math.min(...widths) > 10, `${Math.min(...widths).toFixed(1)}..${Math.max(...widths).toFixed(1)}`);
    check('Chance: the field flashes as the head comes round', chance[2].some((s) => s.seam.length) && chance[2].some((s) => !s.seam.length));
    notes.push(`frame rate, Chance panel: ${(await fps(3000)).toFixed(0)} fps in Preview with four stepping`);

    // --- Gate -------------------------------------------------------------------------------------------
    await log('gate');
    ids = await open('tg-gate');
    setPreviewModeEnabled(true);
    await wait(800);
    const gate = await sample([ids.GateFlash, ids.Threshold, ids.GateRing], 4000, 20);
    await cmd({ shot: 'tg-3-gate' });
    check('Gate: the gate light swells at the foot as a step opens it', gate[0].some((s) => s.gate.length && s.gate[0].y + s.gate[0].h / 2 > s.box.h - 12));
    check('Gate: the threshold across the bars', gate[1].every((s) => s.threshold.length === 1 && s.threshold[0].w > s.box.w * 0.8));
    check('Gate: a ring from the gate, inside the machine\'s foot', gate[2].some((s) => s.ring.length) && gate[2].filter((s) => s.ring.length).every((s) => s.ring[0].y + s.ring[0].h / 2 > s.box.h - 12));
    notes.push(`frame rate, Gate panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three stepping`);

    // --- Demo, and a real hand --------------------------------------------------------------------------
    await log('demo');
    ids = await open('tg-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Seed, ids.Drift], 4000, 40);
    await cmd({ shot: 'tg-4-demo' });
    check('Demo: Seed draws new shapes across, Drift evolves', demo[0].every((s) => s.demo === 'seed') && new Set(demo[0].map((s) => s.bars.map((b) => Math.round(b.h)).join())).size > 3
      && demo[1].every((s) => s.demo === 'drift'));
    const b = svgOf(ids.Seed).getBoundingClientRect();
    const at = [Math.round(b.x + 8 + (b.width - 16) * (2.5 / 8)), Math.round(b.y + (b.height - 10) * 0.45)];
    await cmd({ down: at });
    await cmd({ move: [at[0] + 20, at[1] - 10] });
    await wait(250);
    const held = (await sample([ids.Seed], 10, 10))[0][0];
    check('Demo: a real hand on the bars takes over', held.held && held.demo === '', JSON.stringify({ held: held.held, demo: held.demo }));
    await cmd({ up: [at[0] + 20, at[1] - 10] });
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview with two drawing`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
