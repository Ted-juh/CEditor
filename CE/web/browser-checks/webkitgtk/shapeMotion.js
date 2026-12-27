// shapeMotion.js — run in the editor's page by meterButtonParts.py (`shapeMotion.js` as its third argument),
// in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Shape's motion (the Components
// showcase's Shape) where shapeShowcase.mjs plays it in Chromium, on the showcase's own panels, and takes a
// picture of each.
//
// The motion is CSS on SVG: a stroke's dash offset along a path one long, the `rotate` property on the svg
// itself, the `scale` property about the view box's centre on copies of the path (composing with their
// rotation attribute). What is
// WebKit's to get right: the outline drawn on, the shape turning and the rings growing about its own
// centre, the trace along it, the Morph's kinds; and how fast it goes, noted, not checked.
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
          const svg = elOf(id)?.querySelector('svg.shape');
          if (!svg) return;
          // Against the control's box, which stays put: the spin turns the svg itself, so its own box grows and
          // shrinks as it goes.
          const box = elOf(id).getBoundingClientRect();
          const rect = (node) => { if (!node) return null; const r = node.getBoundingClientRect(); return { x: r.x - box.x, y: r.y - box.y, w: r.width, h: r.height }; };
          const p = svg.querySelector('.shape-path');
          out[i].push({
            t: Math.round(performance.now() - t0),
            box: { w: box.width, h: box.height }, kind: svg.dataset.shapeKind ?? '',
            path: rect(p), offset: p ? Number.parseFloat(getComputedStyle(p).strokeDashoffset) : 0,
            ripples: [...svg.querySelectorAll('.shape-ripple')].map(rect), trace: rect(svg.querySelector('.shape-trace')),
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
    const centre = (r) => [r.x + r.w / 2, r.y + r.h / 2];
    const near = (a, b, d = 2) => Math.abs(a[0] - b[0]) < d && Math.abs(a[1] - b[1]) < d;

    await log('line');
    let ids = await open('sh-line');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    const line = await sample([ids.DrawOn, ids.Trace], 2600, 30);
    await cmd({ shot: 'sh-1-line' });
    check('Line: the outline drawn on, from nothing to whole', Math.max(...line[0].map((s) => s.offset)) > 0.8 && line[0].at(-1).offset === 0, line[0].slice(0, 6).map((s) => s.offset).join(' '));
    check('Line: the trace on the outline, inside the shape\'s box', line[1].every((s) => s.trace && s.trace.x >= s.path.x - 3 && s.trace.x + s.trace.w <= s.path.x + s.path.w + 3));
    notes.push(`frame rate, Line panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview`);

    await log('body');
    ids = await open('sh-body');
    setPreviewModeEnabled(true);
    await wait(500);
    const body = await sample([ids.Spin, ids.Ripple], 3000, 40);
    await cmd({ shot: 'sh-2-body' });
    const spinCentre = centre(body[0][0].path);
    check('Body: the shape turning about its own centre', new Set(body[0].map((s) => Math.round(s.path.w))).size > 3 && body[0].every((s) => near(centre(s.path), spinCentre, 2)),
      JSON.stringify(body[0].find((s) => !near(centre(s.path), spinCentre, 2))?.path));
    check('Body: the rings growing about the shape\'s centre', body[1].every((s) => s.ripples.length === 2 && s.ripples.every((r) => near(centre(r), centre(s.path), 2)))
      && body[1].some((s) => s.ripples.some((r) => r.w > s.path.w * 1.15)));
    notes.push(`frame rate, Body panel: ${(await fps(3000)).toFixed(0)} fps in Preview`);

    await log('demo');
    ids = await open('sh-demo');
    setPreviewModeEnabled(true);
    await wait(500);
    const demo = await sample([ids.Morph], 6000, 100);
    await cmd({ shot: 'sh-3-demo' });
    check('Demo: the Morph\'s kinds drawn', new Set(demo[0].map((s) => s.kind)).size >= 4);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
