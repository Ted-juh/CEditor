// macroMotion.js — run in the editor's page by meterButtonParts.py (`macroMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Macro's motion (the
// Components showcase's Macro) where macroShowcase.mjs plays it in Chromium, on the showcase's own
// panels, with a real pointer (xdotool) turning a knob, and takes a picture of each.
//
// None of it is a CSS animation: the macro redraws its SVG from a clock of its own, and the set's knob
// it hosts is turned with it, so what is WebKit's to get right is that SVG and that knob redrawn every
// frame: arcs round a ring, ticks, a trail, a value thrown, a light along a bar, outlines, curves, wires
// and chevrons; and how fast it goes, noted, not checked.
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
    const elOf = (id) => document.querySelector(`.preview-surface [data-control-id="${id}"]`);
    const svgOf = (id) => elOf(id)?.querySelector('svg.macro');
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
          // The set's knob the canvas hosts under the macro's own drawing: where it draws its value.
          const knob = [...elOf(id).querySelectorAll('svg[data-drawn]')].find((n) => !n.classList.contains('macro'))?.dataset.drawn ?? '';
          out[i].push({
            t: Math.round(performance.now() - t0),
            demo: svg.dataset.mcDemo, held: svg.dataset.mcHeld === '1', drawn: Number(svg.dataset.drawn), knob,
            readout: [...svg.querySelectorAll(':scope > text')].map((x) => x.textContent.trim()).find((x) => /^\d+$/.test(x)) ?? '',
            tracks: all(':scope > rect[height="8"]').filter((_, k) => k % 2 === 0).map(rect),
            glow: all('.mcm-glow').map(rect), ticks: all('.mcm-tick').map(rect), trail: all('.mcm-trail').map(rect),
            thrown: all('.mcm-thrown').map((x) => ({ text: x.textContent.trim(), ...rect(x) })),
            flow: all('.mcm-flow').map(rect), reach: all('.mcm-reach').map(rect), curves: all('.mcm-curve').map(rect),
            wires: all('.mcm-wire').map(rect), ends: all('.mcm-end').map(rect), chevrons: all('.mcm-chevron').map(rect),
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
    const within = (r, t, slack = 2) => r.x >= t.x - slack && r.x + r.w <= t.x + t.w + slack;

    // --- Knob -----------------------------------------------------------------------------------------
    await log('knob');
    let ids = await open('mc-knob');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const knob = await sample([ids.RingGlow, ids.RingTicks, ids.Trail, ids.ValueThrown], 5000, 25);
    await cmd({ shot: 'mc-1-knob' });
    check('Knob: the set\'s knob turns with the Demo', new Set(knob[0].map((s) => s.knob)).size > 20 && knob[0].every((s) => s.demo === 'sweep'),
      JSON.stringify({ knobs: new Set(knob[0].map((s) => s.knob)).size, drawn: new Set(knob[0].map((s) => s.drawn.toFixed(2))).size, demos: [...new Set(knob[0].map((s) => s.demo))] }));
    const glowing = knob[0].filter((s) => s.glow.length);
    check('Knob: the glow lies on the ring, inside the macro, growing with the turn', glowing.length > 20 && glowing.every((s) => inside(s.glow[0], s.box, 10))
      && Math.max(...glowing.map((s) => s.glow[0].w * s.glow[0].h)) > 2 * Math.min(...glowing.map((s) => s.glow[0].w * s.glow[0].h)), JSON.stringify(glowing[0]?.glow));
    check('Knob: ticks round the ring, inside the macro', knob[1].every((s) => s.ticks.length > 12 && s.ticks.every((r) => inside(r, s.box, 2))), JSON.stringify(knob[1][0].ticks.slice(0, 2)));
    check('Knob: a trail behind the pointer', knob[2].filter((s) => s.trail.length).length > knob[2].length / 2);
    const thrown = knob[3].flatMap((s) => s.thrown);
    check('Knob: the value the Recall hand lets go of, thrown above the knob', thrown.length > 5 && thrown.every((x) => /^\d+$/.test(x.text) && x.w > 8)
      && Math.min(...thrown.map((x) => x.y)) < Math.max(...thrown.map((x) => x.y)) - 8, JSON.stringify(thrown.slice(0, 2)));
    const b = svgOf(ids.ValueThrown).getBoundingClientRect();
    const kb = Math.min(b.height - 28, b.width * 0.44);
    const at = [Math.round(b.x + 14 + kb / 2), Math.round(b.y + b.height / 2 - 4)];
    await cmd({ down: at });
    await cmd({ move: [at[0], at[1] - 20] });
    await cmd({ move: [at[0], at[1] - 40] });
    await wait(250);
    const held = (await sample([ids.ValueThrown], 10, 10))[0][0];
    check('Knob: a real hand takes the knob, the Demo stops', held.held && held.demo === '', JSON.stringify({ held: held.held, demo: held.demo }));
    await cmd({ up: [at[0], at[1] - 40] });
    const after = await sample([ids.ValueThrown], 500, 20);
    const words = after[0].flatMap((s) => s.thrown.map((x) => x.text));
    check('Knob: and its value is thrown as it lets go', words.length > 3 && words.every((w) => w === after[0][0].readout), `${words.slice(0, 3).join(' ')} / ${after[0][0].readout}`);
    notes.push(`frame rate, Knob panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with four turning`);

    // --- Lanes ----------------------------------------------------------------------------------------
    await log('lanes');
    ids = await open('mc-lanes');
    setPreviewModeEnabled(true);
    await wait(800);
    const lanes = await sample([ids.Flow, ids.Reach, ids.Curve], 4000, 25);
    await cmd({ shot: 'mc-2-lanes' });
    const flowing = lanes[0].filter((s) => s.flow.length);
    check('Lanes: the light runs inside each lane\'s track', flowing.length > 20 && flowing.every((s) => s.flow.every((r) => s.tracks.some((t) => within(r, t) && Math.abs(r.y + r.h / 2 - (t.y + t.h / 2)) < 2))),
      JSON.stringify(flowing[0]?.flow.slice(0, 1)));
    check('Lanes: each reach outlined on its own track', lanes[1].every((s) => s.reach.length === 4 && s.reach.every((r, k) => within(r, s.tracks[k], 1))));
    check('Lanes: the curves drawn over their tracks', lanes[2].every((s) => s.curves.length === 4 && s.curves.every((r, k) => within(r, s.tracks[k], 2))));
    notes.push(`frame rate, Lanes panel: ${(await fps(3000)).toFixed(0)} fps in Preview with four turning`);

    // --- Links ----------------------------------------------------------------------------------------
    await log('links');
    ids = await open('mc-links');
    setPreviewModeEnabled(true);
    await wait(800);
    const links = await sample([ids.Wires, ids.EndFlash, ids.ReverseMarks], 6000, 25);
    await cmd({ shot: 'mc-3-links' });
    check('Links: a wire from the knob to each lane, inside the macro', links[0].every((s) => s.wires.length === 4 && s.wires.every((r) => inside(r, s.box))));
    check('Links: a lane flashes as it reaches an end, over its track', links[1].some((s) => s.ends.length) && links[1].filter((s) => s.ends.length).every((s) => s.ends.every((r) => inside(r, s.box))));
    check('Links: chevrons on the lanes going back, inside their tracks, running', links[2].every((s) => s.chevrons.length > 4 && s.chevrons.every((r) => s.tracks.some((t) => within(r, t, 1))))
      && new Set(links[2].map((s) => Math.round(s.chevrons[0].x))).size > 4, JSON.stringify(links[2][0].chevrons.slice(0, 2)));
    notes.push(`frame rate, Links panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three turning`);

    // --- Demo -----------------------------------------------------------------------------------------
    await log('demo');
    ids = await open('mc-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Sweep, ids.Recall, ids.Wander], 3500, 40);
    await cmd({ shot: 'mc-4-demo' });
    check('Demo: each turns its knob, the set\'s knob with it', demo.every((run) => new Set(run.map((s) => s.drawn.toFixed(2))).size > 3 && new Set(run.map((s) => s.knob)).size > 3));
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three turning`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
