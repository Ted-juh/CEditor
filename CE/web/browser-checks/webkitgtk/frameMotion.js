// frameMotion.js — run in the editor's page by meterButtonParts.py (`frameMotion.js` as its third argument), in
// WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Group's and the Container's motion (the
// Components showcase's Group and Container) where frameShowcase.mjs plays it in Chromium, on the showcase's
// own panels, and takes a picture of each.
//
// The motion is drawn over the frame (FrameMotion.svelte): an SVG of the border's light and the brackets
// (dashes along paths one long), a glow and a lit border (box-shadow), a ring round a control; and what it
// holds faded and lifted in by the Web Animations API. What is WebKit's to get right: the light on the border
// and the brackets in the corners, inside the frame's box; the children arriving, and to their places after;
// the frame lit by a real press (xdotool) on a knob inside; the ring on each control in turn; and how fast it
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
      const ids = {};
      const walk = (list) => list.forEach((c) => {
        ids[c._children.Core.name] = c._children.Core.id;
        walk(Object.values(c._children.Children?._children ?? {}).filter((x) => x?._children?.Core));
      });
      walk(panel.controls);
      return ids;
    };
    const sample = (ids, ms, every = 40) => new Promise((resolve) => {
      const out = ids.map(() => []);
      const t0 = performance.now();
      const snap = () => {
        ids.forEach((id, i) => {
          const el = elOf(id);
          const frm = el?.querySelector(':scope > .frm');
          if (!frm) return;
          const box = el.getBoundingClientRect();
          const rect = (node) => { if (!node) return null; const r = node.getBoundingClientRect(); return { x: r.x - box.x, y: r.y - box.y, w: r.width, h: r.height }; };
          const layer = el.querySelector(':scope > .children-clip > .children-origin');
          out[i].push({
            t: Math.round(performance.now() - t0), playing: frm.dataset.framePlaying === '1', spot: Number(frm.dataset.frameSpot),
            box: { w: box.width, h: box.height },
            trace: [...frm.querySelectorAll('.frm-trace')].map(rect)[1] ?? null,
            offset: frm.querySelector('.frm-trace') ? Number.parseFloat(getComputedStyle(frm.querySelector('.frm-trace')).strokeDashoffset) : null,
            brackets: [...frm.querySelectorAll('.frm-bracket')].map(rect),
            lit: frm.querySelector('.frm-lit') ? Number(getComputedStyle(frm.querySelector('.frm-lit')).opacity) : 0,
            ring: rect(frm.querySelector('.frm-spot')),
            kids: [...(layer?.children ?? [])].map((k) => ({ ...rect(k), o: Number(getComputedStyle(k).opacity) })),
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
    const inside = (r, s) => r && r.x >= -6 && r.y >= -6 && r.x + r.w <= s.box.w + 6 && r.y + r.h <= s.box.h + 6;

    await log('frame');
    let ids = await open('fr-frame');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    const frame = await sample([ids.Trace, ids.Brackets], 2500, 40);
    await cmd({ shot: 'fr-1-frame' });
    check('Frame: the light on the border, moving round it, inside the frame', frame[0].every((s) => inside(s.trace, s)) && new Set(frame[0].map((s) => s.offset.toFixed(2))).size > 10,
      JSON.stringify(frame[0][0]));
    const b = frame[1].at(-1);
    check('Frame: four brackets, one in each corner', b.brackets.length === 4 && b.brackets.every((r) => inside(r, b))
      && b.brackets[0].x < 6 && b.brackets[0].y < 6 && b.brackets[2].x + b.brackets[2].w > b.box.w - 6 && b.brackets[2].y + b.brackets[2].h > b.box.h - 6, JSON.stringify(b.brackets));
    notes.push(`frame rate, Frame panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview`);

    await log('inside');
    ids = await open('fr-inside');
    setPreviewModeEnabled(true);
    const cascade = await sample([ids.Cascade], 1400, 30);
    check('Inside: what it holds arriving, faded in and lifted, and to its place after', cascade[0][0].kids.length === 4
      // The first is on its way by the time the page is sampled; the rest still to come.
      && cascade[0][0].kids.slice(1).every((k) => k.o < 0.3) && cascade[0].at(-1).kids.every((k) => k.o === 1)
      && cascade[0].some((s) => s.kids.some((k, n) => k.y > cascade[0].at(-1).kids[n].y + 2)), JSON.stringify(cascade[0][0].kids));
    const knob = elOf(ids.LitKnob2).getBoundingClientRect();
    await cmd({ down: [knob.x + knob.width / 2, knob.y + knob.height / 2] });
    await wait(200);
    const held = await sample([ids.Lit], 400, 50);
    await cmd({ shot: 'fr-2-inside' });
    await cmd({ up: [knob.x + knob.width / 2, knob.y + knob.height / 2] });
    await wait(900);
    const after = await sample([ids.Lit], 300, 50);
    check('Inside: lit by a real press on a knob in it, and dark after', held[0].every((s) => s.lit === 1) && after[0].every((s) => s.lit === 0), JSON.stringify([held[0][0]?.lit, after[0][0]?.lit]));
    notes.push(`frame rate, Inside panel: ${(await fps(3000)).toFixed(0)} fps in Preview`);

    await log('demo');
    ids = await open('fr-demo');
    setPreviewModeEnabled(true);
    await wait(1200);
    const demo = await sample([ids.Spotlight], 5600, 60);
    await cmd({ shot: 'fr-3-demo' });
    const settled = demo[0].filter((s, i) => i > 8 && demo[0][i - 8].spot === s.spot && s.ring);
    check('Demo: the ring round each control in turn', new Set(demo[0].map((s) => s.spot)).size === 4
      && settled.length > 10 && settled.every((s) => s.kids.some((k) => Math.abs(s.ring.x + 4 - k.x) < 2 && Math.abs(s.ring.y + 4 - k.y) < 2)), JSON.stringify(settled[0]));
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
