// spinnerMotion.js — run in the editor's page by meterButtonParts.py (`spinnerMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Number's and the Range's
// motion (the Components showcase's Number and Range) where spinnerShowcase.mjs plays it in Chromium, on the
// showcase's own panels, and takes a picture of each.
//
// The overlay is HTML over the spinner's parts, placed from their offsets: a flash over the − or +, a
// flash and an edge glow on the field, the old number and the change floating from it, a bar along the
// foot. What is WebKit's to get right: each on the part it belongs to, the Demo's numbers in the native
// fields; and how fast it goes, noted, not checked.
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
          if (!el) return;
          const box = el.getBoundingClientRect();
          const rect = (node) => { if (!node) return null; const r = node.getBoundingClientRect(); return { x: r.x - box.x, y: r.y - box.y, w: r.width, h: r.height }; };
          const part = (name) => el.querySelector(`.interactive-part[data-part-name="${name}"]`);
          const val = (name) => part(name)?.querySelector('input')?.value ?? '';
          const flash = el.querySelector('.spm-flash');
          out[i].push({
            t: Math.round(performance.now() - t0),
            box: { w: box.width, h: box.height },
            value: val('valueField'), low: val('lowField'), high: val('highField'),
            parts: { decrement: rect(part('decrement')), increment: rect(part('increment')), valueField: rect(part('valueField')), lowField: rect(part('lowField')), highField: rect(part('highField')) },
            flash: rect(flash), flashAt: flash?.dataset.spAt ?? '',
            fieldFlash: rect(el.querySelector('.spm-field-flash')), glow: rect(el.querySelector('.spm-glow')), glowSide: el.querySelector('.spm-glow')?.dataset.spSide ?? '',
            old: rect(el.querySelector('.spm-old')), thrown: rect(el.querySelector('.spm-thrown')),
            bar: rect(el.querySelector('.spm-bar')), fill: rect(el.querySelector('.spm-bar-fill')),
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
    const same = (a, b, d = 1.5) => a && b && Math.abs(a.x - b.x) < d && Math.abs(a.y - b.y) < d && Math.abs(a.w - b.w) < d && Math.abs(a.h - b.h) < d;
    const midX = (r) => r.x + r.w / 2;

    // --- Number: Step and Count -------------------------------------------------------------------------
    await log('number step');
    let ids = await open('sp-number-step');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const step = await sample([ids.StepFlash, ids.Throw, ids.Bar], 4000, 20);
    await cmd({ shot: 'sp-1-number-step' });
    const flashed = step[0].filter((s) => s.flash);
    check('Number Step: the flash over the − or + the value went by', flashed.length > 4 && flashed.some((s) => s.flashAt === 'increment') && flashed.some((s) => s.flashAt === 'decrement')
      && flashed.every((s) => same(s.flash, s.parts[s.flashAt])), JSON.stringify(flashed.find((s) => !same(s.flash, s.parts[s.flashAt])) ?? flashed[0]));
    const thrown = step[1].filter((s) => s.thrown);
    check('Number Step: the change thrown up from above the field\'s middle', thrown.length > 4 && thrown.every((s) => Math.abs(midX(s.thrown) - midX(s.parts.valueField)) < 2 && s.thrown.y + s.thrown.h <= s.parts.valueField.y + 1));
    check('Number Step: the bar along the foot inside the box, filled from its start', step[2].every((s) => s.bar && s.bar.y + s.bar.h <= s.box.h + 0.5 && s.bar.y > s.box.h * 0.8 && s.fill && Math.abs(s.fill.x - s.bar.x) < 1)
      && new Set(step[2].map((s) => Math.round(s.fill.w))).size >= 3);
    notes.push(`frame rate, Number Step panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview`);
    await log('number count');
    ids = await open('sp-number-count');
    setPreviewModeEnabled(true);
    await wait(800);
    const count = await sample([ids.FieldFlash, ids.OldValue, ids.EdgeGlow], 4000, 20);
    await cmd({ shot: 'sp-2-number-count' });
    const ff = count[0].filter((s) => s.fieldFlash);
    check('Number Count: the field flash over the field', ff.length > 2 && ff.every((s) => same(s.fieldFlash, s.parts.valueField)));
    const olds = count[1].filter((s) => s.old);
    check('Number Count: the old number floating from the field\'s middle', olds.length > 4 && olds.every((s) => Math.abs(midX(s.old) - midX(s.parts.valueField)) < 2));
    const glows = count[2].filter((s) => s.glow);
    check('Number Count: the edge glow on the field\'s top or bottom edge, as wide as it', glows.length > 4 && glows.some((s) => s.glowSide === 'top') && glows.some((s) => s.glowSide === 'bottom')
      && glows.every((s) => Math.abs(s.glow.w - s.parts.valueField.w) < 1.5 && (s.glowSide === 'top' ? Math.abs(s.glow.y - s.parts.valueField.y) < 1.5 : Math.abs(s.glow.y + s.glow.h - (s.parts.valueField.y + s.parts.valueField.h)) < 1.5)),
      JSON.stringify(glows[0]));

    // --- Range and the Demos -------------------------------------------------------------------------------
    await log('range');
    ids = await open('sp-range-step');
    setPreviewModeEnabled(true);
    await wait(800);
    const range = await sample([ids.Throw, ids.Bar], 4000, 20);
    await cmd({ shot: 'sp-3-range-step' });
    const rt = range[0].filter((s) => s.thrown);
    check('Range Step: the change thrown from the end that moved', rt.length > 4 && rt.every((s) => [s.parts.lowField, s.parts.highField].some((f) => Math.abs(midX(s.thrown) - midX(f)) < 2)));
    check('Range Step: the bar from low to high, inside the box', range[1].every((s) => s.bar && s.fill && s.fill.x >= s.bar.x - 0.5 && s.fill.x + s.fill.w <= s.bar.x + s.bar.w + 0.5) && new Set(range[1].map((s) => Math.round(s.fill.x))).size >= 2);
    ids = await open('sp-number-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Count, ids.Wander], 4000, 40);
    await cmd({ shot: 'sp-4-number-demo' });
    check('Demo: the numbers counted and wandering, in the native fields', demo.every((r) => new Set(r.map((s) => s.value)).size >= 4));
    notes.push(`frame rate, Number Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
