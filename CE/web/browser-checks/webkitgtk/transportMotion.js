// transportMotion.js — run in the editor's page by meterButtonParts.py (`transportMotion.js` as its
// third argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Transport's
// motion (the Components showcase's Transport) where transportShowcase.mjs plays it in Chromium, on the
// showcase's own panels, with a real pointer (xdotool) pressing Play, and takes a picture of each.
//
// None of it is a CSS animation: the transport redraws its SVG from a clock of its own, so what is
// WebKit's to get right is that SVG, redrawn every frame: a flash over the face, lamps, a needle rotated
// about its pivot, a ring, a readout rolling inside a clip, a line, a numeral scaled about its corner;
// and how fast it goes, noted, not checked.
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
    const { transport } = await imp('/src/CE_Application/stores/transport.js');
    const realBusy = () => { let s = {}; transport.subscribe((v) => { s = v; })(); return s.running === true || s.countingIn === true; };
    const svgOf = (id) => document.querySelector(`.preview-surface [data-control-id="${id}"] svg.transport`);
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
          const rect = (el) => { if (!el) return null; const r = el.getBoundingClientRect(); return { x: r.x - box.x, y: r.y - box.y, w: r.width, h: r.height }; };
          out[i].push({
            t: Math.round(performance.now() - t0),
            demo: svg.dataset.trDemo === '1', beats: Number(svg.dataset.trBeats),
            flash: !!svg.querySelector('.tr-flash'),
            lit: [...svg.querySelectorAll('.tr-lamp')].findIndex((c) => c.dataset.lit === '1'),
            needle: rect(svg.querySelector('.tr-pendulum line')),
            roll: [...svg.querySelectorAll('.tr-roll-in, .tr-roll-out')].map((t) => rect(t)),
            clip: rect(svg.querySelector('clipPath rect')),
            progress: rect(svg.querySelector('.tr-progress')),
            bpm: rect(svg.querySelector('.tr-bpm')),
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

    // --- Demo, then a real Play ---------------------------------------------------------------------------
    await log('demo');
    let ids = await open('tr-demo');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Run], 2500, 40);
    check('Demo: a clock drawn running, the real one never started', demo[0].every((s) => s.demo) && demo[0].at(-1).beats > demo[0][0].beats + 3 && !realBusy(),
      JSON.stringify({ first: demo[0][0], last: demo[0].at(-1), busy: realBusy() }));
    const b = svgOf(ids.Run).getBoundingClientRect();
    await cmd({ click: [Math.round(b.x + 18), Math.round(b.y + b.height / 2)] });
    await wait(600);
    const real = (await sample([ids.Run], 10, 10))[0][0];
    check('Demo: a real hand presses Play, the real clock runs, and the transport shows it', realBusy() && !real.demo, JSON.stringify(real));
    await cmd({ shot: 'tr-1-demo' });
    await cmd({ click: [Math.round(b.x + 18), Math.round(b.y + b.height / 2)] });
    notes.push(`frame rate, Demo panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with two running`);

    // --- Beat ----------------------------------------------------------------------------------------------
    await log('beat');
    ids = await open('tr-beat');
    setPreviewModeEnabled(true);
    await wait(3000);
    const beat = await sample([ids.BeatFlash, ids.BeatLamps, ids.Pendulum], 3000, 20);
    await cmd({ shot: 'tr-2-beat' });
    check('Beat: the flash comes and goes', beat[0].some((s) => s.flash) && beat[0].some((s) => !s.flash));
    check('Beat: the lamps count the bar', new Set(beat[1].map((s) => s.lit)).size === 4, [...new Set(beat[1].map((s) => s.lit))].join(' '));
    const needles = beat[2].map((s) => s.needle).filter(Boolean);
    check('Beat: the needle leans one way and the other about its pivot', needles.some((n) => n.w > 10) && new Set(needles.map((n) => Math.round(n.x))).size > 6
      && needles.every((n) => n.y + n.h > needles[0].y + needles[0].h - 3), JSON.stringify(needles.slice(0, 2)));
    notes.push(`frame rate, Beat panel: ${(await fps(3000)).toFixed(0)} fps in Preview with four running`);

    // --- Position --------------------------------------------------------------------------------------------
    await log('position');
    ids = await open('tr-position');
    setPreviewModeEnabled(true);
    await wait(800);
    const pos = await sample([ids.BarOdometer, ids.BarProgress], 4000, 15);
    await cmd({ shot: 'tr-3-position' });
    const rolling = pos[0].filter((s) => s.roll.length === 2);
    check('Position: the readout rolls inside its line', rolling.length > 2 && rolling.every((s) => s.clip && s.clip.h < 30), JSON.stringify(rolling[0]));
    const widths = pos[1].map((s) => s.progress?.w ?? 0);
    check('Position: the line fills through the bar and starts again', Math.max(...widths) > 150 && widths.some((w, i) => i && w < widths[i - 1] - 50), widths.filter((_, i) => i % 20 === 0).map((w) => w.toFixed(0)).join(' '));
    notes.push(`frame rate, Position panel: ${(await fps(3000)).toFixed(0)} fps in Preview with four running`);

    // --- Tempo -----------------------------------------------------------------------------------------------
    await log('tempo');
    ids = await open('tr-tempo');
    setPreviewModeEnabled(true);
    await wait(800);
    const tempo = await sample([ids.TempoPulse], 2500, 15);
    await cmd({ shot: 'tr-4-tempo' });
    const sizes = tempo[0].map((s) => s.bpm?.h ?? 0);
    check('Tempo: the numerals grow on the beat and settle', Math.max(...sizes) > Math.min(...sizes) * 1.08, `${Math.min(...sizes).toFixed(1)} to ${Math.max(...sizes).toFixed(1)}`);
    notes.push(`frame rate, Tempo panel: ${(await fps(3000)).toFixed(0)} fps in Preview with two running`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
