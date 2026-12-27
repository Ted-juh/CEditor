// imageMotion.js — run in the editor's page by meterButtonParts.py (`imageMotion.js` as its third argument),
// in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Image's motion (the Components
// showcase's Image) where imageShowcase.mjs plays it in Chromium, on the showcase's own panels, and takes a
// picture of each.
//
// The motion is HTML in the control's box (ImageMotion.svelte): a copy of the picture in three nested layers
// (a clip, a filter, a transform, each animated by CSS), a sheen over it, and a 3D tilt on the box itself.
// What is WebKit's to get right: the copy drawn and the box's own picture gone under it; the drift's
// transform inside the box's clip; the develop's filter and the wipe's clip-path running on HTML; the box
// tilting toward a real pointer (xdotool), its near side larger; the Demo's hand going round; and how fast it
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
    const sample = (ids, ms, every = 40) => new Promise((resolve) => {
      const out = ids.map(() => []);
      const t0 = performance.now();
      const snap = () => {
        ids.forEach((id, i) => {
          const el = elOf(id);
          const content = el?.querySelector(':scope > .control-content');
          const imm = content?.querySelector(':scope > .imm');
          if (!imm) return;
          const box = el.getBoundingClientRect();
          const rect = (node) => { if (!node) return null; const r = node.getBoundingClientRect(); return { x: r.x - box.x, y: r.y - box.y, w: r.width, h: r.height }; };
          const layers = [...imm.querySelectorAll('.imm-layer')];
          const pic = imm.querySelector('.imm-picture');
          out[i].push({
            t: Math.round(performance.now() - t0), playing: imm.dataset.imgPlaying === '1',
            own: getComputedStyle(content).backgroundImage, copy: getComputedStyle(pic).backgroundImage.slice(0, 12),
            box: { w: box.width, h: box.height }, content: rect(content), picture: rect(pic),
            clip: getComputedStyle(layers[0]).clipPath || getComputedStyle(layers[0]).webkitClipPath || '',
            filter: getComputedStyle(layers[1]).filter, hand: rect(imm.querySelector('.imm-hand')),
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

    await log('picture');
    let ids = await open('im-picture');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    const pic = await sample([ids.Drift, ids.Develop, ids.Reveal], 3000, 40);
    await cmd({ shot: 'im-1-picture' });
    check('Picture: the copy drawn, the box\'s own picture gone under it', pic.every((r) => r.length && r.every((s) => s.own === 'none' && s.copy.startsWith('url('))), JSON.stringify(pic[0][0]));
    check('Picture: Drift grows the picture past its box, which clips it', new Set(pic[0].map((s) => Math.round(s.picture.w))).size > 3 && pic[0].every((s) => s.picture.w > s.box.w + 1),
      JSON.stringify(pic[0][0]));
    check('Picture: Develop\'s filter running, from grey to none', /grayscale/.test(pic[1][0].filter) && new Set(pic[1].map((s) => s.filter)).size > 5, pic[1][0].filter);
    check('Picture: Reveal\'s clip running, from cut to whole', /inset/.test(pic[2][0].clip) && new Set(pic[2].map((s) => s.clip)).size > 5, pic[2][0].clip);
    notes.push(`frame rate, Picture panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview`);

    await log('light');
    ids = await open('im-light');
    setPreviewModeEnabled(true);
    await wait(600);
    const tilt = elOf(ids.Tilt).getBoundingClientRect();
    await cmd({ move: [tilt.x + tilt.width * 0.92, tilt.y + tilt.height * 0.5] });
    await wait(700);
    const right = await sample([ids.Tilt], 400, 50);
    await cmd({ shot: 'im-2-light' });
    check('Light: Tilt toward a real pointer: the box turned, its near side larger', right[0].every((s) => s.content.h > s.box.h + 1), JSON.stringify(right[0][0]));
    await cmd({ move: [10, 10] });
    await wait(900);
    const away = await sample([ids.Tilt], 300, 50);
    check('Light: and flat again once it has gone', away[0].every((s) => Math.abs(s.content.h - s.box.h) < 0.5 && Math.abs(s.content.w - s.box.w) < 0.5), JSON.stringify(away[0][0]));
    notes.push(`frame rate, Light panel: ${(await fps(3000)).toFixed(0)} fps in Preview`);

    await log('demo');
    ids = await open('im-demo');
    setPreviewModeEnabled(true);
    await wait(500);
    const demo = await sample([ids.LookAround], 3000, 60);
    check('Demo: the hand going round, the box tilting after it', demo[0].every((s) => s.playing && s.hand) && new Set(demo[0].map((s) => Math.round(s.hand.x))).size > 8
      && demo[0].some((s) => s.content.h > s.box.h + 1));
    const box = elOf(ids.LookAround).getBoundingClientRect();
    await cmd({ move: [box.x + box.width / 2, box.y + box.height / 2] });
    await wait(300);
    const held = await sample([ids.LookAround], 1000, 60);
    await cmd({ shot: 'im-3-demo' });
    check('Demo: a real pointer over it takes over', held[0].every((s) => !s.playing && !s.hand), JSON.stringify(held[0][0]));
    notes.push(`frame rate, Demo panel: ${(await fps(2000)).toFixed(0)} fps in Preview, held`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
