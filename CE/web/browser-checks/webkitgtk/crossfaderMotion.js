// crossfaderMotion.js — run in the editor's page by meterButtonParts.py (`crossfaderMotion.js` as its
// third argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Crossfader's
// motion (the Components showcase's Crossfader) where crossfaderShowcase.mjs plays it in Chromium, on
// the showcase's own panels, under a real pointer (xdotool), and takes a picture of each.
//
// None of it is a CSS animation: the fader redraws its SVG from a clock of its own, so what is
// WebKit's to get right is that SVG, redrawn every frame: the handle scaled about its middle (a lift),
// ghosts of it, lights at the groove's ends, a wash through a gradient whose stops move, words thrown
// up; and how fast it goes, noted, not checked.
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
    const inPreview = (id) => `.preview-surface [data-control-id="${id}"] svg.xfader`;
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
    /** A point `m` (0..1) along a fader's track, as WebKit lays it out. */
    const along = (id, m) => { const b = document.querySelector(inPreview(id)).getBoundingClientRect(); return [Math.round(b.x + 10 + m * (b.width - 20)), Math.round(b.y + b.height / 2)]; };
    /** Every `every` ms for `ms`, what each fader draws, as WebKit lays it out. */
    const sample = (ids, ms, every = 30) => new Promise((resolve) => {
      const out = ids.map(() => []);
      const t0 = performance.now();
      const snap = () => {
        ids.forEach((id, i) => {
          const svg = document.querySelector(inPreview(id));
          if (!svg) return;
          const box = svg.getBoundingClientRect();
          const rect = (el) => { if (!el) return null; const r = el.getBoundingClientRect(); return { x: r.x - box.x, y: r.y - box.y, w: r.width, h: r.height }; };
          out[i].push({
            t: Math.round(performance.now() - t0),
            v: Number(svg.dataset.xfadeMix), held: svg.dataset.xfadeHeld === '1', demo: svg.dataset.xfadeDemo === '1',
            handle: rect(svg.querySelector('.xfade-handle')),
            trail: [...svg.querySelectorAll('.xfade-trail')].map(rect),
            glowA: rect(svg.querySelector('.xfade-glow-a')), glowB: rect(svg.querySelector('.xfade-glow-b')),
            wash: rect(svg.querySelector('.xfade-wash')),
            thrown: svg.querySelector('.xfade-thrown') ? rect(svg.querySelector('.xfade-thrown')).y : null,
            readout: svg.querySelector('.xfade-readout')?.textContent ?? '',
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
    const values = (run) => new Set(run.map((s) => s.v.toFixed(2))).size;

    // --- Demo ------------------------------------------------------------------------------------
    await log('demo');
    let ids = await open('xfade-demo');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Sweep, ids.Cuts, ids.Drift], 3000, 30);
    await cmd({ shot: 'xfade-1-demo' });
    check('Demo: each handle moves by itself', demo.every((run) => run.every((s) => s.demo) && values(run) > 5), demo.map(values).join(' '));
    notes.push(`frame rate, Demo panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with three moving`);

    // --- Handle: a real hand lifts it, scaled about its own middle; ghosts ------------------------------
    await log('handle');
    ids = await open('xfade-handle');
    setPreviewModeEnabled(true);
    await wait(800);
    const restAt = (await sample([ids.Lift], 10, 10))[0][0];
    const from = along(ids.Lift, 0.5);
    const to = along(ids.Lift, 0.25);
    await cmd({ down: from });
    await cmd({ move: to });
    await wait(350);
    const held = (await sample([ids.Lift], 10, 10))[0][0];
    await cmd({ shot: 'xfade-2-handle' });
    await cmd({ up: to });
    await wait(400);
    const down = (await sample([ids.Lift], 10, 10))[0][0];
    check('Handle: held by a real hand it grows about its own middle; let go, it settles back',
      held.held && held.handle.w > restAt.handle.w * 1.12 && Math.abs(held.handle.y + held.handle.h / 2 - (restAt.handle.y + restAt.handle.h / 2)) < 1 && Math.abs(down.handle.w - restAt.handle.w) < 0.5,
      JSON.stringify({ rest: restAt.handle, held: held.handle, down: down.handle }));
    const trail = await sample([ids.ScratchTrail], 3000, 20);
    const ghosts = trail[0].filter((s) => s.trail.length >= 2);
    check('Handle: ghosts of the handle where it just was, on its track', ghosts.length > 3 && ghosts.every((s) => s.trail.every((g) => Math.abs(g.y + g.h / 2 - (s.handle.y + s.handle.h / 2)) < 2)),
      JSON.stringify(ghosts[0]?.trail));
    notes.push(`frame rate, Handle panel: ${(await fps(3000)).toFixed(0)} fps in Preview with two moving`);

    // --- Blend: the ends lit, the wash -----------------------------------------------------------------------
    await log('blend');
    ids = await open('xfade-blend');
    setPreviewModeEnabled(true);
    await wait(800);
    const blend = await sample([ids.SideGlow, ids.BlendWash], 5600, 25);
    await cmd({ shot: 'xfade-3-blend' });
    const lit = blend[0].filter((s) => s.glowA && s.glowB);
    check('Blend: the lights sit at the groove\'s two ends, no wider than the groove is thick and then some',
      lit.length > 10 && lit.every((s) => s.glowA.x + s.glowA.w / 2 < 14 && s.glowB.x + s.glowB.w / 2 > s.box.w - 14 && s.glowA.w < 30),
      JSON.stringify(lit[0]));
    check('Blend: the wash covers the fader', blend[1].every((s) => s.wash && s.wash.w >= s.box.w - 12), JSON.stringify(blend[1][0].wash));
    notes.push(`frame rate, Blend panel: ${(await fps(3000)).toFixed(0)} fps in Preview with four moving`);

    // --- Words: readouts and a name thrown ---------------------------------------------------------------------
    await log('words');
    ids = await open('xfade-words');
    setPreviewModeEnabled(true);
    await wait(800);
    const words = await sample([ids.Percent, ids.SideThrown], 4000, 20);
    await cmd({ shot: 'xfade-4-words' });
    check('Words: the percent readout changes as it moves', new Set(words[0].map((s) => s.readout)).size > 5, words[0][0].readout);
    const thrown = words[1].map((s) => s.thrown).filter((y) => y !== null);
    check('Words: a side\'s name thrown up', thrown.length > 4 && Math.min(...thrown) < thrown[0] - 4, thrown.slice(0, 5).join(' '));
    notes.push(`frame rate, Words panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three moving`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
