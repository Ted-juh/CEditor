// wheelMotion.js — run in the editor's page by meterButtonParts.py (`wheelMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the pitch and mod
// wheels' motion (the Components showcase's pitch and mod wheels) where wheelShowcase.mjs plays it in
// Chromium, on the showcase's own panels, under a real pointer (xdotool), and takes a picture of each.
//
// None of it is a CSS animation: the wheel redraws its SVG from a clock of its own, so what is
// WebKit's to get right is that SVG, redrawn every frame: the wheel's body scaled about its centre (a
// lift), its ridges clipped to its rounded face, a light laid over it, a rail, LEDs and a lamp in the
// 8 px beside it, an arc as a quadratic curve, words thrown up; and how fast it goes, noted, not
// checked.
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
    const inPreview = (id) => `.preview-surface [data-control-id="${id}"] svg.ribbon`;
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
    const middle = (id) => { const b = document.querySelector(inPreview(id)).getBoundingClientRect(); return [Math.round(b.x + b.width / 2), Math.round(b.y + b.height / 2)]; };
    /** Every `every` ms for `ms`, what each wheel draws, as WebKit lays it out. */
    const sample = (ids, ms, every = 30) => new Promise((resolve) => {
      const out = ids.map(() => []);
      const t0 = performance.now();
      const snap = () => {
        ids.forEach((id, i) => {
          const svg = document.querySelector(inPreview(id));
          if (!svg) return;
          const all = (q) => [...svg.querySelectorAll(q)];
          const box = svg.getBoundingClientRect();
          const rect = (el) => { if (!el) return null; const r = el.getBoundingClientRect(); return { x: r.x - box.x, y: r.y - box.y, w: r.width, h: r.height }; };
          const body = svg.querySelector('.wheel-body');
          out[i].push({
            t: Math.round(performance.now() - t0),
            v: Number(body?.dataset.wheelValue ?? NaN), held: body?.dataset.wheelHeld === '1',
            body: rect(body?.querySelector('rect')),
            ridges: all('.wheel-ridges line').length,
            light: rect(svg.querySelector('.wheel-bend-light')),
            rail: rect(svg.querySelector('.wheel-rail')),
            leds: all('.wheel-led[data-lit="1"]').length,
            lamp: rect(svg.querySelector('.wheel-lamp')),
            arc: rect(svg.querySelector('.wheel-arc')),
            thrown: svg.querySelector('.wheel-thrown') ? { y: rect(svg.querySelector('.wheel-thrown')).y, a: Number(getComputedStyle(svg.querySelector('.wheel-thrown')).opacity) } : null,
            pad: { w: box.width, h: box.height },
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
    const values = (run) => new Set(run.map((s) => s.v.toFixed(2))).size;

    // --- Demo ------------------------------------------------------------------------------------
    await log('demo');
    let ids = await open('wheel-demo');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.VibratoPitch, ids.SwellMod, ids.SweepMod], 2500, 30);
    await cmd({ shot: 'wheel-1-demo' });
    check('Demo: each wheel moves by itself', demo.every((run) => values(run) > 15), demo.map(values).join(' '));
    notes.push(`frame rate, Demo panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with six moving`);

    // --- Wheel: a real hand lifts a wheel, scaled about its centre --------------------------------------
    await log('wheel');
    ids = await open('wheel-wheel');
    setPreviewModeEnabled(true);
    await wait(800);
    const rest = (await sample([ids.LiftMod], 10, 10))[0][0];
    const at = middle(ids.LiftMod);
    await cmd({ down: at });
    await cmd({ move: [at[0], at[1] - 30] });
    await wait(350);
    const held = (await sample([ids.LiftMod], 10, 10))[0][0];
    await cmd({ shot: 'wheel-2-lift' });
    await cmd({ up: [at[0], at[1] - 30] });
    await wait(400);
    const down = (await sample([ids.LiftMod], 10, 10))[0][0];
    const cx = (r) => r.x + r.w / 2;
    check('Wheel: held by a real hand it lifts, larger about its own centre; let go, it settles back',
      held.held && held.body.w > rest.body.w * 1.04 && Math.abs(cx(held.body) - cx(rest.body)) < 1 && Math.abs(down.body.w - rest.body.w) < 0.5,
      JSON.stringify({ rest: rest.body, held: held.body, down: down.body }));
    const roll = await sample([ids.RollingRidgesMod], 300, 30);
    check('Wheel: its ridges drawn inside its face', roll[0].every((s) => s.ridges > 6), JSON.stringify(roll[0][0]));
    notes.push(`frame rate, Wheel panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three moving`);

    // --- Light, beside the wheel --------------------------------------------------------------------
    await log('light');
    ids = await open('wheel-light');
    setPreviewModeEnabled(true);
    await wait(800);
    const light = await sample([ids.BendLightPitch, ids.FillRailMod, ids.LedLadderMod, ids.CentreLampPitch], 2500, 30);
    await cmd({ shot: 'wheel-3-light' });
    const inPad = (r, s) => r && (r.x >= s.body.x + s.body.w - 0.5 || r.x + r.w <= s.body.x + 0.5);
    check('Light: the light over the wheel, the rail and the lamp beside it, the LEDs counting',
      light[0].some((s) => s.light) && light[1].every((s) => !s.rail || inPad(s.rail, s)) && new Set(light[1].map((s) => Math.round(s.rail?.h ?? 0))).size > 8
        && new Set(light[2].map((s) => s.leds)).size > 4 && light[3].every((s) => inPad(s.lamp, s)),
      JSON.stringify({ rail: light[1][3]?.rail, body: light[1][3]?.body, leds: [...new Set(light[2].map((s) => s.leds))], lamp: light[3][0]?.lamp }));
    notes.push(`frame rate, Light panel: ${(await fps(3000)).toFixed(0)} fps in Preview with six moving`);

    // --- Readout: thrown by a real hand ----------------------------------------------------------------
    await log('readout');
    ids = await open('wheel-readout');
    setPreviewModeEnabled(true);
    await wait(800);
    const from = middle(ids.ValuesThrownMod);
    await cmd({ down: from });
    await cmd({ move: [from[0], from[1] - 40] });
    await wait(150);
    const throwing = sample([ids.ValuesThrownMod], 700, 20);
    await cmd({ up: [from[0], from[1] - 40] });
    const thrown = (await throwing)[0].map((s) => s.thrown).filter(Boolean);
    await cmd({ shot: 'wheel-4-readout' });
    check('Readout: let a real hand go, and the value is thrown up and fades',
      thrown.length > 4 && thrown.at(-1).y < thrown[0].y && thrown.some((w) => w.a < 0.95), JSON.stringify(thrown.filter((_, i) => i % 4 === 0)));
    notes.push(`frame rate, Readout panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three moving`);

    // --- Trace: the arc beside the wheel -----------------------------------------------------------------
    await log('trace');
    ids = await open('wheel-trace');
    setPreviewModeEnabled(true);
    await wait(800);
    const trace = await sample([ids.BendArcPitch], 2000, 30);
    await cmd({ shot: 'wheel-5-trace' });
    const arcs = trace[0].filter((s) => s.arc);
    check('Trace: the arc is drawn beside the wheel, as long as the bend',
      arcs.length > 10 && arcs.every((s) => s.arc.x >= s.body.x + s.body.w - 1) && new Set(arcs.map((s) => Math.round(s.arc.h))).size > 5,
      JSON.stringify(arcs.slice(0, 2)));
    notes.push(`frame rate, Trace panel: ${(await fps(3000)).toFixed(0)} fps in Preview with six moving`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
