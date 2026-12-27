// noteRibbonMotion.js — run in the editor's page by meterButtonParts.py (`noteRibbonMotion.js` as its
// third argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Note Ribbon's
// motion (the Components showcase's Note Ribbon) where noteRibbonShowcase.mjs plays it in Chromium, on
// the showcase's own panels, with a real pointer (xdotool) playing a strip, and takes a picture of each.
//
// None of it is a CSS animation: the strip redraws its SVG from a clock of its own, so what is WebKit's
// to get right is that SVG, redrawn every frame: a zone lit under the touch, dots of a trail, rings, the
// bubble scaled about itself, words thrown up, a pill with the pitch; and how fast it goes, noted, not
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
    const svgOf = (id) => document.querySelector(`.preview-surface [data-control-id="${id}"] svg.ribbon`);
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
          const all = (q) => [...svg.querySelectorAll(q)];
          out[i].push({
            t: Math.round(performance.now() - t0),
            demo: svg.dataset.nrDemo === '1', note: svg.dataset.nrNote ?? '',
            glow: all('.nr-zone-glow').map(rect), trail: all('.nr-trail').map(rect), rings: all('.nr-ripple').map(rect),
            bubble: rect(svg.querySelector('.nr-bubble circle')),
            names: all('.nr-note-thrown').map((t) => t.textContent),
            pitch: svg.querySelector('.nr-pitch-bubble text')?.textContent ?? '',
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

    // --- Demo, then a real hand -------------------------------------------------------------------------
    await log('demo');
    let ids = await open('nr-demo');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Melody, ids.Glide, ids.Arpeggio], 4000, 40);
    await cmd({ shot: 'nr-1-demo' });
    check('Demo: each strip plays by a finger of its own', demo.every((run) => run.some((s) => s.demo) && new Set(run.map((s) => s.note).filter(Boolean)).size >= 3),
      demo.map((run) => [...new Set(run.map((s) => s.note))].join(',')).join(' | '));
    const b = svgOf(ids.Melody).getBoundingClientRect();
    const at = [Math.round(b.x + 8 + 0.02 * (b.width - 16)), Math.round(b.y + 30 + (b.height - 38) * 0.6)];
    await cmd({ down: at });
    await wait(300);
    const held = (await sample([ids.Melody], 10, 10))[0][0];
    await cmd({ up: at });
    check('Demo: a real hand plays the lowest zone, and the Demo waits', held.note === '48' && !held.demo, JSON.stringify(held));
    notes.push(`frame rate, Demo panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with three playing`);

    // --- Touch -------------------------------------------------------------------------------------------
    await log('touch');
    ids = await open('nr-touch');
    setPreviewModeEnabled(true);
    await wait(800);
    const touch = await sample([ids.ZoneGlow, ids.Trail, ids.Ripple, ids.Lift], 4000, 20);
    await cmd({ shot: 'nr-2-touch' });
    const lit = touch[0].filter((s) => s.glow.length && s.bubble);
    check('Touch: the lit zone is under the touch', lit.length > 5 && lit.every((s) => s.glow.some((g) => g.x <= s.bubble.x + s.bubble.w / 2 + 1 && g.x + g.w >= s.bubble.x + s.bubble.w / 2 - 1)),
      JSON.stringify(lit[0]));
    check('Touch: a trail of dots along the strip\'s middle', touch[1].some((s) => s.trail.length >= 4 && s.trail.every((d) => Math.abs(d.y + d.h / 2 - s.box.h * 0.59) < s.box.h * 0.25)), JSON.stringify(touch[1].find((s) => s.trail.length)?.trail?.slice(0, 2)));
    const radii = touch[2].flatMap((s) => s.rings.map((r) => r.w));
    check('Touch: rings spreading where the finger lands', radii.length > 5 && Math.max(...radii) > Math.min(...radii) * 3, radii.slice(0, 6).join(' '));
    const bubbles = touch[3].map((s) => s.bubble?.w).filter(Boolean);
    check('Touch: the bubble grows while the finger is down', Math.max(...bubbles) > Math.min(...bubbles) * 1.3, `${Math.min(...bubbles)} to ${Math.max(...bubbles)}`);
    notes.push(`frame rate, Touch panel: ${(await fps(3000)).toFixed(0)} fps in Preview with four playing`);

    // --- Notes and Glide ------------------------------------------------------------------------------------
    await log('notes');
    ids = await open('nr-notes');
    setPreviewModeEnabled(true);
    await wait(800);
    const words = await sample([ids.NoteThrown], 4000, 25);
    await cmd({ shot: 'nr-3-notes' });
    check('Notes: names thrown up', new Set(words[0].flatMap((s) => s.names)).size >= 3, [...new Set(words[0].flatMap((s) => s.names))].join(' '));
    notes.push(`frame rate, Notes panel: ${(await fps(3000)).toFixed(0)} fps in Preview with four playing`);
    await log('glide');
    ids = await open('nr-glide');
    setPreviewModeEnabled(true);
    await wait(800);
    const glide = await sample([ids.PitchBubble], 3000, 25);
    await cmd({ shot: 'nr-4-glide' });
    check('Glide: the pitch with its cents on the touch', glide[0].some((s) => /¢$/.test(s.pitch)), [...new Set(glide[0].map((s) => s.pitch))].slice(0, 4).join(' | '));
    notes.push(`frame rate, Glide panel: ${(await fps(3000)).toFixed(0)} fps in Preview with two playing`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
