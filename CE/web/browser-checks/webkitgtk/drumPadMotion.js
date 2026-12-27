// drumPadMotion.js — run in the editor's page by meterButtonParts.py (`drumPadMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Drum Pads' motion
// (the Components showcase's Drum Pads) where drumPadShowcase.mjs plays it in Chromium, on the
// showcase's own panels, under a real pointer (xdotool), and takes a picture of each.
//
// None of it is a CSS animation: the grid redraws its SVG from a clock of its own, so what is WebKit's
// to get right is that SVG, redrawn every frame: lights laid over a pad in its own shape, a ring
// spreading across its neighbours, a pad scaled about its middle (a press), a pad pinched out (a
// choke), words thrown up, the header's last hit sliding inside a clip; and how fast it goes, noted,
// not checked.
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
    const inPreview = (id) => `.preview-surface [data-control-id="${id}"] svg.drumpads`;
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
    /** Pad `col`,`row` of a four by four grid (0,0 the top left), as WebKit lays it out. */
    const padAt = (id, col, row, fx = 0.5, fy = 0.5) => {
      const b = document.querySelector(inPreview(id)).getBoundingClientRect();
      const w = (b.width - 16 - 15) / 4;
      const h = (b.height - 38 - 15) / 4;
      return [Math.round(b.x + 8 + col * (w + 5) + w * fx), Math.round(b.y + 30 + row * (h + 5) + h * fy)];
    };
    /** Every `every` ms for `ms`, what each grid draws, as WebKit lays it out. */
    const sample = (ids, ms, every = 30) => new Promise((resolve) => {
      const out = ids.map(() => []);
      const t0 = performance.now();
      const snap = () => {
        ids.forEach((id, i) => {
          const svg = document.querySelector(inPreview(id));
          if (!svg) return;
          const all = (q) => [...svg.querySelectorAll(q)];
          const box = svg.getBoundingClientRect();
          const rect = (el) => { const r = el.getBoundingClientRect(); return { x: r.x - box.x, y: r.y - box.y, w: r.width, h: r.height }; };
          const padOf = (el) => el.closest('g.drum-pad')?.dataset.pad ?? '';
          out[i].push({
            t: Math.round(performance.now() - t0),
            demo: svg.dataset.drumDemo === '1',
            held: all('g.drum-pad[data-drum-held="1"]').map((g) => g.dataset.pad),
            flash: all('.drum-flash').map((el) => ({ pad: padOf(el), box: rect(el) })),
            ripples: all('.drum-ripple').map(rect),
            pressed: all('g.drum-pad[data-drum-pressed]').map((g) => ({ pad: g.dataset.pad, box: rect(g) })),
            snuff: all('.drum-snuff').map((el) => ({ pad: padOf(el), box: rect(el) })),
            strobe: all('.drum-roll-strobe').map(padOf),
            heat: all('.drum-heat-bar').map((el) => ({ pad: padOf(el), w: rect(el).w })),
            names: all('.drum-name-thrown').map((el) => ({ text: el.textContent, y: rect(el).y })),
            ticker: all('.drum-ticker, .drum-ticker-out').map((el) => el.textContent),
            clip: (() => { const c = svg.querySelector('clipPath rect'); return c ? rect(c) : null; })(),
            padBoxes: Object.fromEntries(all('g.drum-pad').map((g) => [g.dataset.pad, rect(g)])),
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
    const near = (a, b, d = 1.5) => Math.abs(a - b) <= d;

    // --- Demo ------------------------------------------------------------------------------------
    await log('demo');
    let ids = await open('drum-demo');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Rock, ids.Breakbeat, ids.FourOnTheFloor], 2500, 25);
    await cmd({ shot: 'drum-1-demo' });
    check('Demo: each grid strikes a groove by itself', demo.every((run) => run.every((s) => s.demo) && new Set(run.flatMap((s) => s.held)).size >= 4),
      demo.map((run) => [...new Set(run.flatMap((s) => s.held))].join(',')).join(' | '));
    notes.push(`frame rate, Demo panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with three grooves`);

    // --- Strike: lights in the pad's shape, a ring, a press about the pad's middle ------------------------------
    await log('strike');
    ids = await open('drum-strike');
    setPreviewModeEnabled(true);
    await wait(800);
    const strike = await sample([ids.Flash, ids.Ripple, ids.Press], 2500, 20);
    await cmd({ shot: 'drum-2-strike' });
    const flashes = strike[0].flatMap((s) => s.flash.map((f) => ({ f, pad: s.padBoxes[f.pad] })));
    check('Strike: a flash laid exactly over the pad it lights', flashes.length > 5 && flashes.every(({ f, pad }) => pad && near(f.box.x, pad.x, 4) && near(f.box.w, pad.w, 8)),
      JSON.stringify(flashes.slice(0, 2)));
    const rings = strike[1].flatMap((s) => s.ripples.map((r) => r.w));
    check('Strike: a ring spreading past its pad', rings.length > 5 && Math.max(...rings) > Math.min(...rings) * 2, rings.slice(0, 6).join(' '));
    const presses = strike[2].flatMap((s) => s.pressed);
    check('Strike: a pad sinks under the hit', presses.length > 3, presses.length);
    notes.push(`frame rate, Strike panel: ${(await fps(3000)).toFixed(0)} fps in Preview with four grooves`);

    // --- Light: heat bars that grow, a choked pad pinched out --------------------------------------------------
    await log('light');
    ids = await open('drum-light');
    setPreviewModeEnabled(true);
    await wait(800);
    const light = await sample([ids.Heat, ids.ChokeSnuff], 3000, 20);
    await cmd({ shot: 'drum-3-light' });
    const kick = light[0].map((s) => s.heat.find((h) => h.pad === 'p0')?.w ?? 0);
    check('Light: the kick\'s heat bar grows', Math.max(...kick) > 12 && Math.max(...kick) > kick.find((w) => w > 0) + 4, kick.filter((_, i) => i % 15 === 0).map((w) => w.toFixed(1)).join(' '));
    const snuffs = light[1].flatMap((s) => s.snuff.map((n) => ({ n, pad: s.padBoxes[n.pad] })));
    check('Light: a choked pad pinched out, smaller than the pad and about its middle', snuffs.length > 2
      && snuffs.some(({ n, pad }) => n.box.w < pad.w - 6) && snuffs.every(({ n, pad }) => near(n.box.x + n.box.w / 2, pad.x + pad.w / 2, 3)),
      JSON.stringify(snuffs.slice(0, 2)));
    notes.push(`frame rate, Light panel: ${(await fps(3000)).toFixed(0)} fps in Preview with four grooves`);

    // --- Roll: a real hand holds the closed hat --------------------------------------------------------------
    await log('roll');
    ids = await open('drum-roll');
    setPreviewModeEnabled(true);
    await wait(3000);
    const hat = padAt(ids.RollStrobe, 2, 2);
    const rolling = sample([ids.RollStrobe], 1100, 15);
    await cmd({ down: hat });
    await wait(900);
    await cmd({ shot: 'drum-4-roll' });
    await cmd({ up: hat });
    const rolled = (await rolling)[0];
    check('Roll: held by a real hand, the closed hat strobes as it rolls', rolled.filter((s) => s.strobe.includes('p6')).length > 3 && rolled.some((s) => s.held.includes('p6')),
      JSON.stringify(rolled.filter((s) => s.strobe.length).slice(0, 3).map((s) => s.strobe)));
    notes.push(`frame rate, Roll panel: ${(await fps(3000)).toFixed(0)} fps in Preview with two grooves`);

    // --- Words: names rising, the ticker inside the header ------------------------------------------------------
    await log('words');
    ids = await open('drum-words');
    setPreviewModeEnabled(true);
    await wait(800);
    const words = await sample([ids.NameThrown, ids.HeaderTicker], 2500, 20);
    await cmd({ shot: 'drum-5-words' });
    const risen = words[0].flatMap((s) => s.names);
    check('Words: the names thrown up', new Set(risen.map((w) => w.text)).size >= 3, [...new Set(risen.map((w) => w.text))].join(' '));
    // A bounding box ignores a clip, so what is held is the clip itself: inside the header strip.
    const sliding = words[1].filter((s) => s.ticker.length === 2);
    check('Words: the last hit slides in, the one before out, clipped to the header', sliding.length > 2
      && sliding.every((s) => s.clip && s.clip.y >= 3 && s.clip.y + s.clip.h <= 23), JSON.stringify(sliding.slice(0, 1)));
    notes.push(`frame rate, Words panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three grooves`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
