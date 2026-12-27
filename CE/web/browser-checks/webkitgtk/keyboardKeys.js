// keyboardKeys.js — run in the editor's page by meterButtonParts.py (`keyboardKeys.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It holds the Keyboard's keys
// (the Components showcase's Keyboard) where keyboardShowcase.mjs holds them in Chromium, on the
// showcase's own panels, and takes a picture of each, since what is drawn here is WebKit's to get
// right: transforms and opacity eased on SVG elements inside an SVG, a blurred glow blended over the
// keys, and per-key animations whose delays are calc()s over custom properties.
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
    const inPreview = (id) => `.preview-surface [data-control-id="${id}"]`;
    const open = async (key) => {
      setPreviewModeEnabled(false);
      await wait(400);
      const panel = deserializePanel(window.__PANELS[key], `/tmp/${key}.conspire`, null);
      addPanel(panel);
      await wait(1500);
      return Object.fromEntries(panel.controls.map((c) => [c._children.Core.name, c._children.Core.id]));
    };
    /** Every `every` ms for `ms`, what a keyboard draws: keys down, lips closed, lights fading, glows, lamps. */
    const sample = (id, ms, every = 30) => new Promise((resolve) => {
      const out = [];
      const t0 = performance.now();
      const snap = () => {
        const el = document.querySelector(inPreview(id));
        if (el) {
          const keys = [...el.querySelectorAll('[data-key]')];
          out.push({
            down: keys.filter((k) => k.classList.contains('down')).length,
            // The lip's drawn height, as WebKit lays out the eased scaleY.
            lips: [...el.querySelectorAll('.kb-lip')].map((l) => +l.getBoundingClientRect().height.toFixed(2)),
            fading: [...el.querySelectorAll('.kb-light')].filter((l) => !l.classList.contains('on')).map((l) => Number(getComputedStyle(l).opacity)).filter((o) => o > 0.02 && o < 0.98).length,
            glow: el.querySelectorAll('.kb-glow rect').length,
            leds: el.querySelectorAll('.kb-led-lit.on').length,
            delays: keys.map((k) => [Number(k.dataset.key), parseFloat(getComputedStyle(k.querySelector('rect')).animationDelay) || 0, getComputedStyle(k.querySelector('rect')).animationName]),
          });
        }
        if (performance.now() - t0 < ms) setTimeout(snap, every);
        else resolve(out);
      };
      snap();
    });

    // --- Travel: the lips close as a key goes down and open as it comes up, eased ----------------------
    let ids = await open('kb-travel');
    setPreviewModeEnabled(true);
    const heavy = await sample(ids.HeavyAction, 2600, 20);
    await cmd({ shot: 'kb-1-travel' });
    const heights = new Set(heavy.flatMap((s) => s.lips));
    check('Travel: a key goes down and comes back up, its lip eased through the heights between',
      heavy.some((s) => s.down) && heights.size > 6, `${heights.size} lip heights; down in ${heavy.filter((s) => s.down).length} samples`);

    // --- Light: a glow blended over the keys, a key fading, lamps lit ---------------------------------
    ids = await open('kb-light');
    setPreviewModeEnabled(true);
    const [glow, fade, guide] = await Promise.all([sample(ids.HeldGlow, 2600, 30), sample(ids.Afterglow, 2600, 30), sample(ids.LightGuide, 2600, 30)]);
    await cmd({ shot: 'kb-2-light' });
    check('Light: a held key glows; a let-go key fades over its afterglow; the light guide\'s lamps light',
      glow.some((s) => s.glow) && fade.some((s) => s.fading) && guide.some((s) => s.leds),
      JSON.stringify({ glow: glow.some((s) => s.glow), fading: fade.some((s) => s.fading), leds: guide.some((s) => s.leds) }));

    // --- Together: the sweep reaches the keys low to high --------------------------------------------
    ids = await open('kb-together');
    const opening = sample(ids.PowerOnSweep, 900, 40);
    setPreviewModeEnabled(true);
    await wait(500);
    await cmd({ shot: 'kb-3-together' });
    const sweep = (await opening).find((s) => s.delays.filter(([, , name]) => name !== 'none').length > 20);
    const order = sweep ? sweep.delays.sort((a, b) => a[0] - b[0]).map(([, d]) => d) : [];
    check('Together: the power-on sweep plays on every key, each later than the one below it',
      order.length > 20 && order.every((d, i) => i === 0 || d >= order[i - 1]) && order.at(-1) > order[0], order.join(' '));

    // --- Words: a note's name and a chord's thrown --------------------------------------------------
    ids = await open('kb-words');
    setPreviewModeEnabled(true);
    const thrown = new Set();
    for (let k = 0; k < 40; k += 1) { for (const w of document.querySelectorAll('.key-word')) thrown.add(w.textContent.trim()); await wait(90); }
    await cmd({ shot: 'kb-4-words' });
    check('Words: note names and chord names rise from the keys',
      [...thrown].some((w) => /^[A-G][♯♭]?\d$/.test(w)) && [...thrown].some((w) => /^[A-G][♯♭]?m?$/.test(w)), [...thrown].join(' '));
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, error };
  document.title = 'DONE';
})();
