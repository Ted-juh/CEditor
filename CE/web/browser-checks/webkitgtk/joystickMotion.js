// joystickMotion.js — run in the editor's page by meterButtonParts.py (`joystickMotion.js` as its
// third argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the XY pad's
// motion (the Components showcase's XY pad) where joystickShowcase.mjs plays it in Chromium, on the
// showcase's own panels, under a real pointer (xdotool), and takes a picture of each.
//
// None of it is a CSS animation: the pad redraws its SVG from a clock of its own, so what is WebKit's
// to get right is the SVG itself, redrawn every frame. A frame drawn on through a dash offset on a
// path whose length is 1 (`pathLength`); a ripple across the grid through a mask filled with a radial
// gradient, both in user space (a filter in user space is drawn somewhere else by WebKit: CLAUDE.md);
// a glow that is a radial gradient; the puck stretched and bounced by a transform on its group; an
// axis's name turned down the edge; and how fast it all goes, which is noted, not checked. (It was
// slow where a set gives the pad a bevel or a shadow: 13 frames a second for the Demo panel, until
// those were cast from a still silhouette and drawn once, components/ShadowCast.svelte.)
(async () => {
  const checks = [];
  const notes = [];
  const check = (name, ok, detail = '') => checks.push({ name, ok: !!ok, detail: ok ? '' : String(detail) });
  const wait = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
  const cmd = (c) => new Promise((resolve) => { window.__cmdDone = resolve; document.title = `CMD:${JSON.stringify(c)}`; });
  const imp = window.__ceImport;
  let error = '';
  try {
    for (let i = 0; i < 240 && !document.querySelector('.app'); i += 1) await wait(500);
    const { deserializePanel } = await imp('/src/CE_Application/stores/panelModel.js');
    const { addPanel } = await imp('/src/CE_Application/stores/panels.js');
    const { setPreviewModeEnabled } = await imp('/src/CE_Application/stores/interactionPreview.js');
    const inPreview = (id) => `.preview-surface [data-control-id="${id}"] svg.joystick`;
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
    /** Where on the window a point of a pad is, a fraction across and down its pad. */
    const padAt = (id, fx = 0.5, fy = 0.5) => {
      const box = document.querySelector(inPreview(id)).getBoundingClientRect();
      return [Math.round(box.x + 10 + (box.width - 20) * fx), Math.round(box.y + 10 + (box.height - 20) * fy)];
    };
    /** Every `every` ms for `ms`, what each pad draws, as WebKit lays it out. */
    const sample = (ids, ms, every = 30) => new Promise((resolve) => {
      const out = ids.map(() => []);
      const t0 = performance.now();
      const snap = () => {
        ids.forEach((id, i) => {
          const svg = document.querySelector(inPreview(id));
          if (!svg) return;
          const one = (q) => svg.querySelector(q);
          const all = (q) => [...svg.querySelectorAll(q)];
          const box = svg.getBoundingClientRect();
          const rect = (el) => { if (!el) return null; const r = el.getBoundingClientRect(); return { x: r.x - box.x, y: r.y - box.y, w: r.width, h: r.height }; };
          const frame = svg.querySelector('path[stroke-dasharray]');
          out[i].push({
            t: Math.round(performance.now() - t0),
            x: Number(svg.dataset.joyX), y: Number(svg.dataset.joyY), held: svg.dataset.joyHeld === '1',
            dashed: all('[stroke-dasharray]').length,
            dash: frame ? Number.parseFloat(getComputedStyle(frame).strokeDashoffset) || 0 : -1,
            puck: rect(one('.puck circle')),
            transform: one('.puck')?.getAttribute('transform') ?? '',
            lines: Number(one('.trail[data-segments]')?.dataset.segments ?? 0), widths: Number(one('.trail[data-widths]')?.dataset.widths ?? 0),
        runs: all('.trail[data-segments] path').length,
            dots: all('.trail-dots circle').length, echoes: all('.trail-echo circle').length,
            ripple: one('.touch-ripple') ? Number(one('.touch-ripple').getAttribute('r')) : 0,
            glow: rect(one('.held-glow')), lit: all('path[stroke-width="1.5"]').length,
            quadrant: one('.quadrant') ? `${one('.quadrant').getAttribute('x')},${one('.quadrant').getAttribute('y')}` : '',
            wave: one('mask') ? rect(one('mask rect')) : null,
            shares: all('.corner-share').map((t) => t.textContent), radii: all('.corner-mark').map((c) => Number(c.getAttribute('r'))),
            cornerThrown: one('.thrown-corner')?.textContent ?? '',
            coords: rect(one('.coordinates rect')), rulers: all('.rulers text').map((t) => t.textContent),
            names: all('.axis-name').map((t) => ({ text: t.textContent, ...rect(t) })),
            thrown: one('.thrown-values') ? { text: one('.thrown-values').textContent, y: Number(one('.thrown-values').getAttribute('y')), a: Number(one('.thrown-values').getAttribute('opacity')) } : null,
            pad: { w: box.width, h: box.height },
          });
        });
        if (performance.now() - t0 < ms) setTimeout(snap, every);
        else resolve(out);
      };
      snap();
    });
    /** Frames WebKit painted in `ms`, per second: the page's own clock, which waits on its paint. */
    const fps = (ms = 3000) => new Promise((resolve) => {
      let frames = 0;
      const t0 = performance.now();
      const tick = () => { frames += 1; if (performance.now() - t0 < ms) requestAnimationFrame(tick); else resolve(frames * 1000 / (performance.now() - t0)); };
      requestAnimationFrame(tick);
    });
    const log = (text) => cmd({ log: text });
    const positions = (run) => new Set(run.map((s) => `${s.x.toFixed(2)},${s.y.toFixed(2)}`)).size;

    await log('field');
    // --- Field: drawn in as Preview opens; the grid lit, a quadrant tinted, a ripple from a touch ----
    let ids = await open('joy-field');
    const still = await fps(2000);
    const opening = sample([ids.DrawOn], 1500, 20);
    setPreviewModeEnabled(true);
    await wait(420);
    await cmd({ shot: 'joy-1-drawing-on' });
    const drawing = (await opening)[0];
    const dashes = drawing.map((s) => s.dash).filter((d) => d >= 0);
    check('Field: the frame is drawn on, its dash offset eased from 1 to 0 on a path of length 1, then plain',
      dashes.some((d) => d > 0.85) && dashes.some((d) => d > 0.05 && d < 0.85) && drawing.at(-1).dashed === 0,
      JSON.stringify({ dashes: dashes.map((d) => d.toFixed(2)).filter((v, i, a) => v !== a[i - 1]), last: drawing.at(-1).dashed }));
    const field = await sample([ids.LitGrid, ids.QuadrantTint], 3000, 40);
    check('Field: the grid lines near the moving puck are lit, and which ones changes as it goes',
      field[0].some((s) => s.lit > 0) && new Set(field[0].map((s) => s.lit)).size > 1 && positions(field[0]) > 10,
      JSON.stringify(field[0].slice(0, 10).map((s) => s.lit)));
    check('Field: the quadrant the puck is in is tinted, and the tint moves with it',
      new Set(field[1].map((s) => s.quadrant).filter(Boolean)).size >= 2, JSON.stringify([...new Set(field[1].map((s) => s.quadrant))]));
    await log('grid ripple');
    const at = padAt(ids.GridRipple, 0.3, 0.4);
    const rippling = sample([ids.GridRipple], 1400, 20);
    await cmd({ down: at });
    await wait(180);
    await cmd({ shot: 'joy-2-grid-ripple' });
    await cmd({ up: at });
    const waves = (await rippling)[0];
    const masked = waves.filter((s) => s.wave);
    check('Field: a touch sends a ripple across the grid, through a mask WebKit lays over the pad',
      masked.length > 3 && masked.every((s) => s.wave.w > s.pad.w * 0.8 && s.wave.x >= -1 && s.wave.y >= -1) && !waves.at(-1).wave,
      JSON.stringify({ masked: masked.length, first: masked[0]?.wave, pad: waves[0]?.pad, last: !!waves.at(-1)?.wave }));
    notes.push(`frame rate, Field panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with two pads moving`);

    await log('puck');
    // --- Puck: under a real pointer ----------------------------------------------------------------
    ids = await open('joy-puck');
    setPreviewModeEnabled(true);
    await wait(700);
    const centre = padAt(ids.GrowUnderHand);
    const before = (await sample([ids.GrowUnderHand], 10, 10))[0][0];
    await cmd({ move: centre });
    await wait(300);
    const over = (await sample([ids.GrowUnderHand], 10, 10))[0][0];
    await cmd({ move: [centre[0], centre[1] - 400] });
    await wait(300);
    const away = (await sample([ids.GrowUnderHand], 10, 10))[0][0];
    check('Puck: it grows under the pointer and back as the pointer leaves, drawn about its centre',
      over.puck.w > before.puck.w * 1.15 && Math.abs(away.puck.w - before.puck.w) < 0.5
        && Math.abs(over.puck.x + over.puck.w / 2 - (before.puck.x + before.puck.w / 2)) < 1,
      JSON.stringify({ before: before.puck, over: over.puck, away: away.puck }));

    const touch = padAt(ids.TouchRipple, 0.7, 0.3);
    const rings = sample([ids.TouchRipple], 800, 20);
    await cmd({ down: touch });
    await wait(150);
    await cmd({ up: touch });
    const radii = (await rings)[0].map((s) => s.ripple).filter((r) => r > 0);
    check('Puck: a ring spreads from where the pad is touched, and goes',
      radii.length > 4 && radii.at(-1) > radii[0] && (await sample([ids.TouchRipple], 10, 10))[0][0].ripple === 0,
      radii.map((r) => r.toFixed(0)).join(' '));

    const hold = padAt(ids.HeldGlow, 0.4, 0.6);
    await cmd({ down: hold });
    await wait(150);
    const held = (await sample([ids.HeldGlow], 1000, 40))[0];
    await cmd({ shot: 'joy-3-held-glow' });
    await cmd({ up: hold });
    await wait(300);
    const let_ = (await sample([ids.HeldGlow], 10, 10))[0][0];
    const glows = held.filter((s) => s.glow);
    check('Puck: while held it glows about the puck, a radial gradient WebKit draws there; let go, it is gone',
      glows.length > 10 && held.every((s) => s.held) && glows.every((s) => Math.abs(s.glow.x + s.glow.w / 2 - (s.puck.x + s.puck.w / 2)) < 2) && !let_.glow && !let_.held,
      JSON.stringify({ glows: glows.length, of: held.length, first: glows[0] && { glow: glows[0].glow, puck: glows[0].puck } }));

    const stretched = (await sample([ids.Stretch], 2500, 30))[0];
    const ratios = stretched.map((s) => (s.puck ? Math.max(s.puck.w, s.puck.h) / Math.max(1, Math.min(s.puck.w, s.puck.h)) : 1));
    check('Puck: as its demo moves it fast, the puck is drawn stretched along its way (its box no longer square)',
      ratios.some((r) => r > 1.1) && stretched.some((s) => /scale/.test(s.transform)),
      ratios.filter((_, i) => i % 8 === 0).map((r) => r.toFixed(2)).join(' '));

    const from = padAt(ids.Settle, 0.85, 0.2);
    await cmd({ down: from });
    await cmd({ move: [from[0] - 30, from[1] + 20] });
    const settling = sample([ids.Settle], 1400, 20);
    await cmd({ up: [from[0] - 30, from[1] + 20] });
    const settle = (await settling)[0];
    const widths = settle.map((s) => s.puck?.w ?? 0);
    const rest = widths.at(-1);
    check('Puck: let go, it springs back to the middle and bounces as it comes to rest, then is round again',
      Math.abs(settle.at(-1).x - 0.5) < 0.02 && widths.some((w) => w > rest * 1.05) && settle.at(-1).transform === '',
      JSON.stringify({ x: settle.at(-1).x, widths: widths.filter((_, i) => i % 5 === 0).map((w) => w.toFixed(1)), transform: settle.at(-1).transform }));

    await log('trail');
    // --- Trail: each style drawn behind its moving puck --------------------------------------------
    ids = await open('joy-trail');
    setPreviewModeEnabled(true);
    await wait(1800);
    const trails = await sample([ids.Comet, ids.Ribbon, ids.Dots, ids.Echo, ids.Ink], 1200, 60);
    await cmd({ shot: 'joy-4-trails' });
    const most = (run, key) => Math.max(...run.map((s) => s[key]));
    check('Trail: a comet and a ribbon taper (lines of many widths), ink is drawn, dots dropped, echoes left',
      most(trails[0], 'widths') > 3 && most(trails[1], 'widths') > 3 && most(trails[4], 'lines') > 20
        && most(trails[2], 'dots') > 3 && most(trails[3], 'echoes') > 2,
      JSON.stringify({ comet: most(trails[0], 'widths'), ribbon: most(trails[1], 'widths'), ink: most(trails[4], 'lines'), dots: most(trails[2], 'dots'), echoes: most(trails[3], 'echoes') }));
    notes.push(`frame rate, Trail panel: ${(await fps(3000)).toFixed(0)} fps in Preview with five pads moving, each with its trail`);

    await log('corners');
    // --- Corners -----------------------------------------------------------------------------------
    ids = await open('joy-corners');
    setPreviewModeEnabled(true);
    await wait(600);
    const corners = await sample([ids.CornerWeights, ids.NearestCorner, ids.BlendReadout], 4500, 40);
    await cmd({ shot: 'joy-5-corners' });
    notes.push(`frame rate, Corners panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three pads moving`);
    const sums = corners[2].map((s) => s.shares.reduce((n, t) => n + Number.parseInt(t, 10), 0));
    check('Corners: the four shares, in per cent, come to 100 as it moves',
      sums.length > 20 && sums.every((n) => Math.abs(n - 100) <= 2) && new Set(corners[2].map((s) => s.shares.join())).size > 5, sums.slice(0, 12).join(' '));
    const biggest = corners[0].map((s) => s.radii.indexOf(Math.max(...s.radii)));
    check('Corners: each corner\'s mark grows with its share; the nearest corner\'s name is thrown as it changes',
      corners[0].some((s) => Math.max(...s.radii) - Math.min(...s.radii) > 1.5) && new Set(biggest).size >= 3
        && new Set(corners[1].map((s) => s.cornerThrown).filter(Boolean)).size >= 2,
      JSON.stringify({ radii: corners[0][5]?.radii, biggest: [...new Set(biggest)], thrown: [...new Set(corners[1].map((s) => s.cornerThrown))] }));

    await log('readout');
    // --- Readout -----------------------------------------------------------------------------------
    ids = await open('joy-readout');
    setPreviewModeEnabled(true);
    await wait(800);
    const readout = await sample([ids.Coordinates, ids.Rulers, ids.AxisNames], 2500, 50);
    notes.push(`frame rate, Readout panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three pads moving`);
    const named = readout[2].at(-1).names;
    check('Readout: X along the top, and Y turned down the right edge (WebKit rotates it: taller than wide)',
      named.length === 2 && named[0].text === 'CUTOFF' && named[0].w > named[0].h && named[1].text === 'RESONANCE' && named[1].h > named[1].w * 2
        && named[1].x > readout[2].at(-1).pad.w * 0.8,
      JSON.stringify(named));
    const coords = readout[0].filter((s) => s.coords);
    check('Readout: the coordinates follow the puck and stay on the pad; the rulers read X and Y',
      coords.length > 20 && coords.every((s) => s.coords.x >= 0 && s.coords.y >= 0 && s.coords.x + s.coords.w <= s.pad.w + 1 && s.coords.y + s.coords.h <= s.pad.h + 1)
        && readout[1].every((s) => s.rulers.length === 2) && new Set(readout[1].map((s) => s.rulers.join())).size > 5,
      JSON.stringify({ coords: coords.length, first: coords[0]?.coords, pad: coords[0]?.pad, rulers: readout[1][0]?.rulers }));
    const grab = padAt(ids.ValuesThrown, 0.5, 0.5);
    await cmd({ down: grab });
    await cmd({ move: [grab[0] + 40, grab[1] - 30] });
    await wait(150);
    const throwing = sample([ids.ValuesThrown], 1100, 25);
    await cmd({ up: [grab[0] + 40, grab[1] - 30] });
    await wait(200);
    await cmd({ shot: 'joy-6-values-thrown' });
    const thrown = (await throwing)[0].map((s) => s.thrown).filter(Boolean);
    check('Readout: let go, X and Y are thrown up from the puck and fade',
      thrown.length > 4 && /X .*·.*Y /.test(thrown[0].text) && thrown.at(-1).y < thrown[0].y && thrown.some((t) => t.a < 0.95),
      JSON.stringify(thrown.filter((_, i) => i % 4 === 0)));

    await log('demo');
    // --- Demo: three pads moving by themselves; how fast WebKit keeps up ---------------------------
    ids = await open('joy-demo');
    setPreviewModeEnabled(true);
    await wait(600);
    const demo = await sample([ids.Circle, ids.FigureEight, ids.Scribble], 2000, 40);
    check('Demo: each puck moves by itself in Preview', demo.every((run) => positions(run) > 20), demo.map(positions).join(' '));
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three pads moving`);
    await cmd({ shot: 'joy-7-demo' });
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
