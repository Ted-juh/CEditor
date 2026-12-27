// harmoniserMotion.js — run in the editor's page by meterButtonParts.py (`harmoniserMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Harmoniser's motion
// (the Components showcase's Harmoniser) where harmoniserShowcase.mjs plays it in Chromium, on the
// showcase's own panels, with a real pointer (xdotool) on a key of a harmoniser its Demo plays, and takes a
// picture of each.
//
// None of it is a CSS animation: the keyboard redraws its SVG as a Demo plays, so what is WebKit's to get
// right is that SVG: keys covered as they bloom, arcs over the keys, a name over the keyboard, intervals
// and names inside their keys, glows round them, a released key fading, a hand on a key; and how fast it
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
    const svgOf = (id) => document.querySelector(`.preview-surface [data-control-id="${id}"] svg.harmoniser`);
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
          out[i].push({
            t: Math.round(performance.now() - t0),
            demo: svg.dataset.hmDemo, held: svg.dataset.hmHeld === '1', played: svg.dataset.hmPlayed,
            keys: all(':scope > rect').slice(1).map(rect),
            bloom: all('.hmm-bloom').map(rect), arcs: all('.hmm-arc').map(rect), thrown: all('.hmm-thrown').map(rect),
            intervals: all('.hmm-interval').map(rect), glow: all('.hmm-glow').map(rect), release: all('.hmm-release').map(rect),
            names: all('.hmm-name').map(rect), hand: all('.hmm-hand').map(rect),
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
    const onKey = (r, s, slack = 1) => s.keys.some((k) => within(r, k, slack));
    const boardOf = (s) => ({ x: Math.min(...s.keys.map((k) => k.x)), y: Math.min(...s.keys.map((k) => k.y)), w: Math.max(...s.keys.map((k) => k.x + k.w)) - Math.min(...s.keys.map((k) => k.x)), h: Math.max(...s.keys.map((k) => k.y + k.h)) - Math.min(...s.keys.map((k) => k.y)) });

    // --- Chord --------------------------------------------------------------------------------------------
    await log('chord');
    let ids = await open('hm-chord');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const chord = await sample([ids.Bloom, ids.Arcs, ids.NameThrown, ids.Intervals], 5000, 20);
    await cmd({ shot: 'hm-1-chord' });
    check('Chord: each bloom covering a key exactly', chord[0].some((s) => s.bloom.length) && chord[0].every((s) => s.bloom.every((r) => s.keys.some((k) => centred(r, k, 1) && Math.abs(r.h - k.h) < 1))));
    check('Chord: the arcs over the keyboard\'s top, rising above it', chord[1].some((s) => s.arcs.length >= 2) && chord[1].every((s) => s.arcs.every((r) => r.y < boardOf(s).y + 5 && r.y + r.h <= boardOf(s).y + 6)));
    check('Chord: the name thrown over the keyboard, centred', chord[2].some((s) => s.thrown.length) && chord[2].every((s) => s.thrown.every((r) => Math.abs(r.x + r.w / 2 - s.box.w / 2) < 3 && r.y > -30)));
    check('Chord: each interval inside a key', chord[3].some((s) => s.intervals.length >= 2) && chord[3].every((s) => s.intervals.every((r) => onKey(r, s, 2))));
    notes.push(`frame rate, Chord panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with four playing`);

    // --- Keys ---------------------------------------------------------------------------------------------
    await log('keys');
    ids = await open('hm-keys');
    setPreviewModeEnabled(true);
    await wait(800);
    const keys = await sample([ids.Glow, ids.Release, ids.NoteNames], 5000, 20);
    await cmd({ shot: 'hm-2-keys' });
    check('Keys: each glow round a key', keys[0].some((s) => s.glow.length >= 3) && keys[0].every((s) => s.glow.every((g) => s.keys.some((k) => centred(g, k, 1.5) && g.w > k.w))));
    check('Keys: each released key covered exactly as it fades', keys[1].some((s) => s.release.length) && keys[1].every((s) => s.release.every((r) => s.keys.some((k) => centred(r, k, 1)))));
    check('Keys: each name inside its key, at its foot', keys[2].some((s) => s.names.length >= 3) && keys[2].every((s) => s.names.every((r) => onKey(r, s, 2) && r.y > boardOf(s).y + boardOf(s).h * 0.5)));
    notes.push(`frame rate, Keys panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three playing`);

    // --- Demo, and a real hand ----------------------------------------------------------------------------
    await log('demo');
    ids = await open('hm-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Melody, ids.Scale], 5000, 40);
    await cmd({ shot: 'hm-3-demo' });
    check('Demo: Melody and Scale play, drawn', demo[0].every((s) => s.demo === 'melody') && demo[1].every((s) => s.demo === 'scale')
      && demo.every((r) => new Set(r.map((s) => s.played).filter(Boolean)).size >= 3));
    check('Demo: the Melody hand on a key', demo[0].some((s) => s.hand.length) && demo[0].every((s) => s.hand.every((h) => s.keys.some((k) => Math.abs(h.x + h.w / 2 - (k.x + k.w / 2)) < 1.5))));
    const keysEl = [...svgOf(ids.Melody).querySelectorAll(':scope > rect[rx="2"]')];
    const key = keysEl[Math.floor(keysEl.length / 2)].getBoundingClientRect();
    const at = [Math.round(key.x + key.width / 2), Math.round(key.y + key.height * 0.85)];
    await cmd({ down: at });
    await wait(250);
    const held = (await sample([ids.Melody], 10, 10))[0][0];
    check('Demo: a real hand on a key takes it over', held.held && held.demo === '', JSON.stringify({ held: held.held, demo: held.demo }));
    await cmd({ up: at });
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview with two playing`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
