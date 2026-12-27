// recorderMotion.js — run in the editor's page by meterButtonParts.py (`recorderMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Recorder's motion
// (the Components showcase's Recorder) where recorderShowcase.mjs plays it in Chromium, on the showcase's
// own panels, with a real pointer (xdotool) arming a recorder, and takes a picture of each.
//
// None of it is a CSS animation: the recorder redraws its SVG from its Demo's clock, so what is WebKit's
// to get right is that SVG: outlines round the notes sounding, a glow on the playhead, names thrown, a
// row lit, a rim, an ink tip, veils over older notes, large numbers, stalks, a contour; and how fast it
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
    const svgOf = (id) => document.querySelector(`.preview-surface [data-control-id="${id}"] svg.recorder`);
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
            demo: svg.dataset.rcDemo, state: svg.dataset.rcState, held: svg.dataset.rcHeld === '1',
            notes: all(':scope > rect[rx="1.5"]').map(rect),
            sounding: all('.rcm-sounding').map(rect), glow: all('.rcm-head-glow').map(rect),
            thrown: all('.rcm-thrown').map((x) => ({ text: x.textContent.trim(), ...rect(x) })),
            rows: all('.rcm-row').map(rect), rim: all('.rcm-rim').map(rect), ink: all('.rcm-ink').map(rect),
            veil: all('.rcm-veil').map(rect), count: all('.rcm-count').map(rect), stalks: all('.rcm-stalk').map(rect),
            contour: all('.rcm-contour').map(rect),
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
    const around = (r, notes) => notes.some((n) => Math.abs(n.x - r.x) < 2.5 && Math.abs(n.y - r.y) < 2.5);

    // --- Playback ----------------------------------------------------------------------------------------
    await log('playback');
    let ids = await open('rc-playback');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const play = await sample([ids.NoteFlash, ids.HeadGlow, ids.NoteThrown, ids.RowLight], 3500, 20);
    await cmd({ shot: 'rc-1-playback' });
    const lit = play[0].filter((s) => s.sounding.length);
    check('Playback: each outline round a note sounding', lit.length > 10 && lit.every((s) => s.sounding.every((r) => around(r, s.notes))), JSON.stringify(lit[0]?.sounding));
    check('Playback: the glow on the playhead, inside the roll, moving', play[1].every((s) => s.glow.length === 1 && inside(s.glow[0], s.box, 8)) && new Set(play[1].map((s) => Math.round(s.glow[0].x))).size > 20);
    const names = play[2].flatMap((s) => s.thrown);
    check('Playback: names thrown up inside the recorder', names.length > 10 && names.every((x) => /^[A-G].?\d$/.test(x.text) && x.w > 6 && x.y > -16), JSON.stringify(names.slice(0, 2)));
    check('Playback: the row of what sounds lit across the roll', play[3].some((s) => s.rows.length && s.rows.every((r) => r.w > s.box.w * 0.6)));
    notes.push(`frame rate, Playback panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with four playing`);

    // --- Record ------------------------------------------------------------------------------------------
    await log('record');
    ids = await open('rc-record');
    setPreviewModeEnabled(true);
    await wait(800);
    const rec = await sample([ids.RecPulse, ids.Ink, ids.Layers, ids.CountIn], 15500, 40);
    await cmd({ shot: 'rc-2-record' });
    check('Record: the rim round the face while armed and recording', rec[0].some((s) => s.rim.length && inside(s.rim[0], s.box, 4)) && rec[0].some((s) => !s.rim.length));
    check('Record: the ink tip on the playhead as a note is played in', rec[1].some((s) => s.ink.length) && rec[1].filter((s) => s.ink.length).every((s) => s.ink.every((r) => inside(r, s.box))));
    check('Record: the veils lie on the older notes', rec[2].some((s) => s.veil.length >= 8 && s.veil.every((r) => around(r, s.notes))));
    check('Record: the count-in\'s numbers across the roll', rec[3].some((s) => s.count.length && s.count[0].h > 14 && inside(s.count[0], s.box)));
    notes.push(`frame rate, Record panel: ${(await fps(3000)).toFixed(0)} fps in Preview with four recording`);

    // --- Take, and a real hand ---------------------------------------------------------------------------
    await log('take');
    ids = await open('rc-take');
    setPreviewModeEnabled(true);
    await wait(800);
    const take = await sample([ids.Velocity, ids.Contour], 2500, 40);
    await cmd({ shot: 'rc-3-take' });
    check('Take: a stalk under each note, at the roll\'s foot', take[0].every((s) => s.stalks.length === 12 && s.stalks.every((r) => r.y + r.h > s.box.h - 16)));
    check('Take: the contour inside the roll', take[1].every((s) => s.contour.length === 1 && inside(s.contour[0], s.box)));
    const b = svgOf(ids.Velocity).getBoundingClientRect();
    await cmd({ click: [Math.round(b.x + b.width / 2), Math.round(b.y + b.height / 2)] });
    await wait(300);
    const held = (await sample([ids.Velocity], 10, 10))[0][0];
    check('Take: a real hand arms the recorder, and the Demo stops', held.held && held.demo === '' && held.state !== 'idle', JSON.stringify({ held: held.held, demo: held.demo, state: held.state }));
    await cmd({ click: [Math.round(b.x + b.width / 2), Math.round(b.y + b.height / 2)] });
    notes.push(`frame rate, Take panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three playing`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
