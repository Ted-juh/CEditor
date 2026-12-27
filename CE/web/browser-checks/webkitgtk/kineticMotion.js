// kineticMotion.js — run in the editor's page by meterButtonParts.py (`kineticMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Kinetic's motion (the
// Components showcase's Kinetic) where kineticShowcase.mjs plays it in Chromium, on the showcase's own
// panels, with a real pointer (xdotool) on a box its Demo moves, and takes a picture of each.
//
// None of it is a CSS animation: the box redraws its SVG from its physics and a Demo's, so what is
// WebKit's to get right is that SVG: a ball scaled about its own centre along its flight, ghosts, a glow,
// an arrow, a wall flashing, rings, a count, lines to the edges, a meter, a lamp; and how fast it goes,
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
    const svgOf = (id) => document.querySelector(`.preview-surface [data-control-id="${id}"] svg.kinetic`);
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
          const ball = svg.querySelector('.kn-ball');
          out[i].push({
            t: Math.round(performance.now() - t0),
            demo: svg.dataset.knDemo, held: svg.dataset.knHeld === '1',
            ball: ball ? rect(ball) : null, centre: ball ? [Number(ball.getAttribute('cx')), Number(ball.getAttribute('cy'))] : null,
            ghosts: all('.knm-ghost').map(rect), wall: all('.knm-wall').map(rect), rings: all('.knm-ring').map(rect),
            cross: all('.knm-cross').map(rect), speed: all('.knm-speed').map(rect),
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

    // --- Ball -------------------------------------------------------------------------------------------
    await log('ball');
    let ids = await open('kn-ball');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const ball = await sample([ids.Squash, ids.Ghosts], 4000, 25);
    await cmd({ shot: 'kn-1-ball' });
    const sq = ball[0].filter((s) => s.ball && s.centre);
    check('Ball: squashed about its own centre, never thrown off it', sq.length > 40 && sq.every((s) => Math.abs(s.ball.x + s.ball.w / 2 - s.centre[0]) < 3 && Math.abs(s.ball.y + s.ball.h / 2 - s.centre[1]) < 3)
      && new Set(sq.map((s) => Math.round((s.ball.w / s.ball.h) * 10))).size > 2, JSON.stringify(sq[0]));
    check('Ball: ghosts behind it, inside the box', ball[1].some((s) => s.ghosts.length >= 4) && ball[1].every((s) => s.ghosts.every((r) => inside(r, s.box, 4))));
    notes.push(`frame rate, Ball panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with four flying`);

    // --- Walls and output -------------------------------------------------------------------------------
    await log('walls');
    ids = await open('kn-walls');
    setPreviewModeEnabled(true);
    await wait(800);
    const walls = await sample([ids.WallFlash, ids.ImpactRing], 5000, 25);
    await cmd({ shot: 'kn-2-walls' });
    check('Walls: the flash lies along a wall', walls[0].some((s) => s.wall.length) && walls[0].filter((s) => s.wall.length).every((s) => s.wall.every((r) => (r.w < 6 || r.h < 6) && inside(r, s.box, 3))));
    check('Walls: rings from the impacts, about the walls', walls[1].some((s) => s.rings.length) && walls[1].every((s) => s.rings.every((r) => inside(r, s.box, 30))));
    ids = await open('kn-output');
    setPreviewModeEnabled(true);
    await wait(800);
    const output = await sample([ids.Crosshair, ids.SpeedMeter], 2500, 40);
    await cmd({ shot: 'kn-3-output' });
    check('Output: the crosshair from the ball to the left edge and the foot', output[0].every((s) => s.cross.length === 2 && s.cross.every((r) => inside(r, s.box, 2))));
    check('Output: the speed meter at the right', output[1].every((s) => s.speed.length === 1 && s.speed[0].x > s.box.w - 20));
    notes.push(`frame rate, Output panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three flying`);

    // --- Demo, and a real hand ----------------------------------------------------------------------------
    await log('demo');
    ids = await open('kn-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Fling, ids.Tilt], 4000, 40);
    await cmd({ shot: 'kn-4-demo' });
    check('Demo: Fling and Tilt move balls of their own', demo[0].every((s) => s.demo === 'fling') && demo[1].every((s) => s.demo === 'tilt') && new Set(demo[1].map((s) => JSON.stringify(s.centre))).size > 20);
    const b = svgOf(ids.Tilt).getBoundingClientRect();
    const at = [Math.round(b.x + b.width / 2), Math.round(b.y + b.height / 2)];
    await cmd({ down: at });
    await cmd({ move: [at[0] + 20, at[1] - 10] });
    await wait(250);
    const held = (await sample([ids.Tilt], 10, 10))[0][0];
    check('Demo: a real hand on the box takes it over', held.held && held.demo === '', JSON.stringify({ held: held.held, demo: held.demo }));
    await cmd({ up: [at[0] + 20, at[1] - 10] });
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview with two moving`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
