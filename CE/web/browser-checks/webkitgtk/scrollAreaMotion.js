// scrollAreaMotion.js — run in the editor's page by meterButtonParts.py (`scrollAreaMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Scroll area's motion (the
// Components showcase's Scroll area) where scrollAreaShowcase.mjs plays it in Chromium, on the showcase's own
// panels, and takes a picture of each.
//
// The motion moves the layer holding the rows (its top), fades them with a CSS mask on the clip, and draws
// HTML over the area (ScrollMotion.svelte). What is WebKit's to get right: the rows drawn where the Demo has
// them and kept inside the clip; the mask (WebKit's -webkit-mask-image) fading the rows at an edge, and the
// rows still drawn where it does not; the light over the renderer's thumb; the chevron at the foot; a real
// wheel taking the Demo over; and how fast it goes, noted, not checked.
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
          const el = elOf(id);
          const scm = el?.querySelector('.scm');
          if (!scm) return;
          const box = el.getBoundingClientRect();
          const rect = (node) => { if (!node) return null; const r = node.getBoundingClientRect(); return { x: r.x - box.x, y: r.y - box.y, w: r.width, h: r.height }; };
          const clip = el.querySelector(':scope > .children-clip');
          const layer = clip?.querySelector(':scope > .children-origin');
          const rows = [...(layer?.querySelectorAll('[data-control-id]') ?? [])].map(rect);
          out[i].push({
            t: Math.round(performance.now() - t0), playing: scm.dataset.scrollPlaying === '1',
            y: layer ? -Number.parseFloat(layer.style.top) : 0, first: rows[0], clip: rect(clip),
            mask: clip ? (clip.style.webkitMaskImage || clip.style.maskImage || '') : '',
            thumb: rect(el.querySelector('svg.scroll rect[rx="3"]')), lit: rect(scm.querySelector('.scm-thumb')),
            hint: rect(scm.querySelector('.scm-hint')),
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
    // The pixel at (x, y) of the area, from a picture of the page: how bright, 0..765.
    const MAX = 6 + 11 * 26 + 22 - 132;

    await log('content');
    let ids = await open('sa-content');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(500);
    const content = await sample([ids.Glide, ids.Fade], 6000, 30);
    await cmd({ shot: 'sa-1-content' });
    check('Content: the rows drawn where the content is (the first row 6 below its top)', content[0].every((s) => Math.abs(s.first.y - (6 - s.y)) < 1.5),
      JSON.stringify(content[0].find((s) => !(Math.abs(s.first.y - (6 - s.y)) < 1.5))));
    check('Content: browsed to the end, gliding between', content[0].some((s) => Math.abs(s.y - MAX) < 2) && new Set(content[0].map((s) => Math.round(s.y))).size > 10);
    check('Content: the fade set on the clip as -webkit-mask-image', content[1].every((s) => (s.y < MAX - 0.5) === /transparent 100%\)/.test(s.mask)), content[1][0].mask);
    notes.push(`frame rate, Content panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview`);

    await log('bar');
    ids = await open('sa-bar');
    setPreviewModeEnabled(true);
    await wait(500);
    const bar = await sample([ids.Light, ids.Hint], 4500, 30);
    await cmd({ shot: 'sa-2-bar' });
    const lit = bar[0].filter((s) => s.lit);
    check('Bar: the light over the renderer\'s thumb', lit.length >= 3 && lit.every((s) => Math.abs(s.lit.y - s.thumb.y) < 1.5 && Math.abs(s.lit.h - s.thumb.h) < 1.5), JSON.stringify(lit.slice(0, 2)));
    check('Bar: the chevron at the foot, in the middle', bar[1].every((s) => s.hint && s.hint.y > 132 - 26 && Math.abs(s.hint.x + s.hint.w / 2 - (220 - 8) / 2) < 6), JSON.stringify(bar[1][0].hint));
    notes.push(`frame rate, Bar panel: ${(await fps(3000)).toFixed(0)} fps in Preview`);

    await log('demo');
    ids = await open('sa-demo');
    setPreviewModeEnabled(true);
    await wait(500);
    const drift = await sample([ids.Drift], 2500, 60);
    check('Demo: Drift moves it', new Set(drift[0].map((s) => Math.round(s.y))).size > 10);
    const box = elOf(ids.Drift).getBoundingClientRect();
    await cmd({ move: [box.x + box.width / 2, box.y + box.height / 2] });
    await cmd({ scroll: 'down' });
    await wait(300);
    const held = await sample([ids.Drift], 1200, 60);
    await cmd({ shot: 'sa-3-demo' });
    check('Demo: a real wheel takes it over, held where the wheel put it', held[0].every((s) => !s.playing && s.y === held[0][0].y), JSON.stringify(held[0].map((s) => [s.playing, s.y])));
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
