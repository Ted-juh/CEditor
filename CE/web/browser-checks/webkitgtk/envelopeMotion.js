// envelopeMotion.js — run in the editor's page by meterButtonParts.py (`envelopeMotion.js` as its
// third argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Envelope's
// motion (the Components showcase's Envelope) where envelopeShowcase.mjs plays it in Chromium, on the
// showcase's own panels, and takes a picture of each. What is WebKit's to get right is SVG drawn by
// CSS: a line drawn on through a dash offset on a path whose length is 1 (`pathLength`), points and
// pulses scaled about their own centres (`transform-box: fill-box`), words thrown up and faded, the
// fill swept up to the playhead through a clip path, a glow's radial gradient, and a ring that comes
// up under a real pointer.
(async () => {
  const checks = [];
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
    const inPreview = (id) => `.preview-surface [data-control-id="${id}"] svg.envelope`;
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
    /** Every `every` ms for `ms`, what each envelope draws, as WebKit has it. */
    const sample = (ids, ms, every = 30) => new Promise((resolve) => {
      const out = ids.map(() => []);
      const t0 = performance.now();
      const snap = () => {
        ids.forEach((id, i) => {
          const svg = document.querySelector(inPreview(id));
          if (!svg) return;
          const one = (q) => svg.querySelector(q);
          const line = one('.env-line');
          const word = one('.env-word-rise');
          const sweep = one('clipPath rect');
          const box = svg.getBoundingClientRect();
          // Each point's box, against where its centre should be: scaled about the wrong origin, it
          // would slide toward the corner of the drawing.
          const nodes = [...svg.querySelectorAll('.env-node')].map((c) => {
            const r = c.getBoundingClientRect();
            const cx = box.x + Number(c.getAttribute('cx')) * (box.width / svg.viewBox.baseVal.width);
            const cy = box.y + Number(c.getAttribute('cy')) * (box.height / svg.viewBox.baseVal.height);
            return { scale: new DOMMatrix(getComputedStyle(c).transform).a, off: Math.hypot(r.x + r.width / 2 - cx, r.y + r.height / 2 - cy), w: r.width };
          });
          out[i].push({
            t: Math.round(performance.now() - t0),
            active: svg.dataset.envActive ?? '',
            stage: svg.dataset.envStage ?? '',
            dash: line ? Number.parseFloat(getComputedStyle(line).strokeDashoffset) || 0 : 0,
            nodes,
            words: [...svg.querySelectorAll('.env-word')].map((w) => w.textContent),
            wordY: word ? new DOMMatrix(getComputedStyle(word).transform).m42 : null,
            wordOpacity: word ? Number(getComputedStyle(word).opacity) : null,
            pulse: one('.env-pulse') ? new DOMMatrix(getComputedStyle(one('.env-pulse')).transform).a : null,
            breathe: one('line.env-breathe') ? Number(getComputedStyle(one('line.env-breathe')).opacity) : null,
            sweep: sweep ? Number(sweep.getAttribute('width')) : -1,
            glow: !!one('.env-glow') && !!svg.querySelector('radialGradient'),
            ring: !!one('.env-hover-ring'),
            radius: Number(one('.env-node[data-env-node="1"]')?.getAttribute('r') ?? 0),
          });
        });
        if (performance.now() - t0 < ms) setTimeout(snap, every);
        else resolve(out);
      };
      snap();
    });

    // --- Shape: drawn on, popping in, from the first painted frame ---------------------------------
    let ids = await open('env-shape');
    const opening = sample([ids.DrawOn, ids.PointsIn], 1800, 20);
    setPreviewModeEnabled(true);
    await wait(380);
    await cmd({ shot: 'env-1-opening' });
    const open_ = await opening;
    const dashes = open_[0].map((s) => s.dash);
    check('Shape: the line is drawn on, its dash offset eased from 1 to 0 on a path of length 1',
      dashes.some((d) => d > 0.9) && dashes.some((d) => d > 0.05 && d < 0.9) && dashes.at(-1) < 0.01,
      dashes.map((d) => d.toFixed(2)).filter((v, i, a) => v !== a[i - 1]).join(' '));
    const pops = open_[1].filter((s) => s.nodes.length);
    check('Shape: the points pop in one after another, each about its own centre',
      pops.some((s) => s.nodes[0].scale > 0.9 && s.nodes.at(-1).scale < 0.5)
        && pops.every((s) => s.nodes.every((n) => n.w < 0.5 || n.off < 1.5))
        && pops.at(-1).nodes.every((n) => Math.abs(n.scale - 1) < 0.01),
      JSON.stringify(pops.filter((_, i) => i % 6 === 0).map((s) => s.nodes.map((n) => `${n.scale.toFixed(2)}@${n.off.toFixed(1)}`).join(','))));

    // --- Stages: words thrown, a point pulsing, the sustain line breathing -------------------------
    ids = await open('env-stages');
    setPreviewModeEnabled(true);
    const stages = await sample([ids.StageNames, ids.PointPulse, ids.SustainBreath], 5200, 20);
    await cmd({ shot: 'env-2-stages' });
    const ys = stages[0].map((s) => s.wordY).filter((y) => y !== null);
    check('Stages: a stage\'s name rises and fades, eased by WebKit',
      new Set(stages[0].flatMap((s) => s.words)).size >= 4 && new Set(ys.map(Math.round)).size > 5
        && stages[0].some((s) => s.wordOpacity !== null && s.wordOpacity > 0.05 && s.wordOpacity < 0.95),
      JSON.stringify({ words: [...new Set(stages[0].flatMap((s) => s.words))], ys: ys.slice(0, 8) }));
    const pulses = stages[1].map((s) => s.pulse).filter((p) => p !== null);
    check('Stages: a point passed pulses out about its own centre',
      pulses.some((p) => p > 1.3), pulses.slice(0, 8).join(' '));
    const breaths = stages[2].map((s) => s.breathe).filter((b) => b !== null);
    check('Stages: the sustain line breathes while held',
      breaths.some((b) => b < 0.7) && breaths.some((b) => b > 0.9), breaths.slice(0, 10).map((b) => b.toFixed(2)).join(' '));

    // --- Trace: the fill swept, a glow -------------------------------------------------------------
    ids = await open('env-trace');
    setPreviewModeEnabled(true);
    const trace = await sample([ids.SweepFill, ids.GlowDot], 3600, 30);
    await wait(10);
    await cmd({ shot: 'env-3-trace' });
    const widths = trace[0].map((s) => s.sweep).filter((w) => w >= 0);
    check('Trace: the fill is swept up to the playhead through a clip path, and the glow is a gradient',
      new Set(widths.map(Math.round)).size > 5 && trace[1].some((s) => s.glow),
      JSON.stringify({ widths: widths.slice(0, 8), glow: trace[1].some((s) => s.glow) }));

    // --- Edit: a ring under a real pointer ---------------------------------------------------------
    ids = await open('env-edit');
    setPreviewModeEnabled(true);
    await wait(600);
    const peak = document.querySelector(`${inPreview(ids.GrowUnderHand)} .env-node[data-env-node="1"]`).getBoundingClientRect();
    const before = (await sample([ids.GrowUnderHand], 10, 10))[0][0];
    await cmd({ move: [peak.x + peak.width / 2, peak.y + peak.height / 2] });
    await wait(300);
    const over = (await sample([ids.GrowUnderHand], 10, 10))[0][0];
    await cmd({ shot: 'env-4-hover' });
    await cmd({ move: [peak.x - 80, peak.y + 80] });
    await wait(300);
    const away = (await sample([ids.GrowUnderHand], 10, 10))[0][0];
    check('Edit: under a real pointer the point grows and a ring comes up, and both go as it leaves',
      over.ring && over.radius > before.radius && !away.ring && away.radius === before.radius,
      JSON.stringify({ before, over: { ring: over.ring, r: over.radius }, away: { ring: away.ring, r: away.radius } }));
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, error };
  document.title = 'DONE';
})();
