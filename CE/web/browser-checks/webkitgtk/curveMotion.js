// curveMotion.js — run in the editor's page by meterButtonParts.py (`curveMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Curve Display's motion
// (the Components showcase's Curve Display) on the showcase's own panels, where curveShowcase.mjs plays it in
// Chromium, and takes a picture of each.
//
// The motion is SVG inside the display's own <svg> (CurveDisplayRenderer.svelte), with no filter and no
// foreignObject. What is WebKit's to get right: the curve let out through a clip whose width grows; the
// stop band, the cutoff line and the peak's gradient where the dot is; an equaliser's band drawn as its
// bell, its gain thrown and the tick on the 0 dB line; a waveform moved by a transform on its group and a
// dot riding it; a real hand growing a dot, spreading a ring, drawing guides and a readout, and taking a
// Demo over; and how fast each panel goes, noted, not checked.
//
// Written on Windows on 2026-12-14, where there is no WebKitGTK to run it in: not yet run. Its first run
// on Linux may need its numbers looked at, as every scenario's first run did.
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
      panel.controls.forEach((c) => { ids[c._children.Core.name] = c._children.Core.id; });
      return ids;
    };
    // What each display draws, in its own SVG's units: read from attributes, which no browser scales.
    const sample = (ids, ms, every = 30) => new Promise((resolve) => {
      const out = ids.map(() => []);
      const t0 = performance.now();
      const snap = () => {
        ids.forEach((id, i) => {
          const svg = elOf(id)?.querySelector('svg.curve');
          if (!svg) return;
          const one = (q) => svg.querySelector(q);
          const all = (q) => [...svg.querySelectorAll(q)];
          const num = (node, attr) => (node ? Number(node.getAttribute(attr)) : null);
          const plot = one(':scope > rect');
          const line = one('.curve-line');
          out[i].push({
            t: Math.round(performance.now() - t0),
            line: line?.getAttribute('points') ?? '',
            drawn: num(one('clipPath rect'), 'width') / num(plot, 'width'),
            wave: svg.dataset.wave ?? '',
            dot: one('.curve-dot') ? { x: num(one('.curve-dot'), 'cx'), y: num(one('.curve-dot'), 'cy'), r: num(one('.curve-dot'), 'r') } : null,
            bands: all('.curve-band').map((c) => ({ x: num(c, 'cx'), y: num(c, 'cy'), r: num(c, 'r') })),
            ghost: num(one('.curve-ghost'), 'opacity') ?? 0,
            glow: num(one('.curve-glow'), 'opacity') ?? 0,
            peak: one('.curve-peak') ? num(one('.curve-peak'), 'opacity') : null,
            cutoffX: num(one('.curve-cutoff'), 'x1'),
            stops: all('.curve-stop').map((r) => ({ x: num(r, 'x'), w: num(r, 'width') })),
            bell: !!one('.curve-band-lit'),
            thrown: one('.curve-thrown') ? { text: one('.curve-thrown').textContent, y: num(one('.curve-thrown'), 'y') } : null,
            tick: num(one('.curve-flat-tick'), 'opacity') ?? 0,
            scroll: line?.parentElement?.getAttribute('transform') ?? '',
            scan: one('.curve-scan') ? { x: num(one('.curve-scan'), 'cx'), y: num(one('.curve-scan'), 'cy') } : null,
            breath: num(one('.curve-breath'), 'opacity') ?? 0,
            guides: all('.curve-guide').length,
            ripple: num(one('.curve-ripple'), 'r'),
            dragWords: one('.curve-drag-readout')?.textContent ?? '',
            readout: one('.curve-readout')?.textContent ?? '',
            plot: { x: num(plot, 'x'), w: num(plot, 'width') },
          });
        });
        if (performance.now() - t0 < ms) setTimeout(snap, every);
        else resolve(out);
      };
      snap();
    });
    const distinct = (run, of) => new Set(run.map(of)).size;
    // Where a dot is on the screen. WebKit measures a shape by what it draws, which for a circle is right.
    const dotAt = (id, band = -1) => {
      const svg = elOf(id).querySelector('svg.curve');
      const node = band < 0 ? svg.querySelector('.curve-dot') : svg.querySelectorAll('.curve-band')[band];
      const r = node.getBoundingClientRect();
      return [r.x + r.width / 2, r.y + r.height / 2];
    };
    let longest = 0;
    const fps = (ms = 3000) => new Promise((resolve) => {
      let frames = 0;
      longest = 0;
      const t0 = performance.now();
      let last = t0;
      const tick = () => {
        const t = performance.now();
        longest = Math.max(longest, t - last);
        last = t;
        frames += 1;
        if (t - t0 < ms) requestAnimationFrame(tick); else resolve(frames * 1000 / (t - t0));
      };
      requestAnimationFrame(tick);
    });
    const rate = async (name) => notes.push(`frame rate, ${name} panel: ${(await fps(3000)).toFixed(0)} fps in Preview, the longest frame ${longest.toFixed(0)} ms`);

    await log('curve');
    let ids = await open('cv-curve');
    setPreviewModeEnabled(true);
    const opening = await sample([ids.DrawOn, ids.Ghost, ids.LineGlow], 4600, 30);
    await cmd({ shot: 'cv-1-curve' });
    check('Curve: Draw on lets the curve out from the left, and never back', opening[0][0]?.drawn < 0.6 && opening[0].at(-1)?.drawn === 1
      && opening[0].every((s, i) => i === 0 || s.drawn >= opening[0][i - 1].drawn), JSON.stringify(opening[0].slice(0, 3).map((s) => s.drawn)));
    const ghosts = opening[1].map((s) => s.ghost);
    check('Curve: Ghost holds the old shape, then fades it', Math.max(...ghosts) === 0.5 && ghosts.some((g) => g > 0 && g < 0.4), JSON.stringify([...new Set(ghosts)].slice(0, 8)));
    check('Curve: Line glow lights the line the sweep moves', opening[2].filter((s) => s.glow > 0.2).length > opening[2].length / 2, `${opening[2].filter((s) => s.glow > 0.2).length} of ${opening[2].length}`);
    await rate('Curve');

    await log('filter');
    ids = await open('cv-filter');
    setPreviewModeEnabled(true);
    await wait(600);
    const filter = await sample([ids.PeakGlow, ids.CutoffLine, ids.StopBand], 4000, 40);
    await cmd({ shot: 'cv-2-filter' });
    const lit = filter[0].map((s) => s.peak);
    check('Filter: the peak lit by its resonance', lit.every((v) => v !== null) && Math.max(...lit) - Math.min(...lit) > 0.2, `${Math.min(...lit)}..${Math.max(...lit)}`);
    check('Filter: the line down from the cutoff is at the dot', filter[1].length > 20 && filter[1].every((s) => Math.abs(s.cutoffX - s.dot.x) < 0.01), JSON.stringify(filter[1][0]));
    check('Filter: the stop band from the dot to the plot\'s edge', filter[2].every((s) => s.stops.length === 1 && Math.abs(s.stops[0].x - s.dot.x) < 0.01
      && Math.abs(s.stops[0].x + s.stops[0].w - (s.plot.x + s.plot.w)) < 0.01), JSON.stringify(filter[2][0]));
    await rate('Filter');

    await log('eq');
    ids = await open('cv-eq');
    setPreviewModeEnabled(true);
    await wait(600);
    const eq = await sample([ids.BandLit, ids.GainThrown, ids.FlatTick], 5200, 30);
    await cmd({ shot: 'cv-3-eq' });
    check('EQ: the band in hand drawn as its own bell, and only then', eq[0].some((s) => s.bell) && eq[0].every((s) => s.bell === (s.readout !== '')),
      JSON.stringify(eq[0].find((s) => s.bell !== (s.readout !== ''))));
    const thrown = eq[1].map((s) => s.thrown).filter(Boolean);
    check('EQ: a band\'s gain thrown up as it is let go', thrown.length > 8 && thrown.every((w) => / dB$/.test(w.text)) && thrown.some((w, i) => i > 0 && w.y < thrown[i - 1].y),
      JSON.stringify(thrown.slice(0, 3)));
    check('EQ: a tick as a band crosses flat, and gone', eq[2].some((s) => s.tick > 0.3) && eq[2].some((s) => s.tick === 0), JSON.stringify([...new Set(eq[2].map((s) => s.tick))].slice(0, 6)));
    await rate('EQ');

    await log('wave');
    ids = await open('cv-wave');
    setPreviewModeEnabled(true);
    await wait(600);
    const wave = await sample([ids.Scroll, ids.ScanDot, ids.LevelBreath], 4400, 30);
    await cmd({ shot: 'cv-4-wave' });
    check('Wave: the waveform scrolls by a transform, not redrawn', distinct(wave[0], (s) => s.scroll) > 30 && distinct(wave[0], (s) => s.line) === 1, `${distinct(wave[0], (s) => s.scroll)} positions`);
    const xs = wave[1].map((s) => s.scan.x);
    check('Wave: a dot crosses the plot', Math.max(...xs) - Math.min(...xs) > wave[1][0].plot.w * 0.8, `${Math.min(...xs)}..${Math.max(...xs)}`);
    check('Wave: the shading swells as the script changes its level', wave[2].some((s) => s.breath > 0.15) && wave[2].some((s) => s.breath === 0), JSON.stringify([...new Set(wave[2].map((s) => s.breath))].slice(0, 6)));
    await rate('Wave');

    await log('dot');
    ids = await open('cv-dot');
    setPreviewModeEnabled(true);
    await wait(800);
    const rest = (await sample([ids.GrowUnderHand], 100, 40))[0].at(-1);
    await cmd({ move: dotAt(ids.GrowUnderHand, 1) });
    await wait(300);
    const over = (await sample([ids.GrowUnderHand], 100, 40))[0].at(-1);
    check('Dot: the band under a real pointer grows, and no other', over.bands[1].r > rest.bands[1].r * 1.2 && over.bands[0].r === rest.bands[0].r,
      JSON.stringify({ rest: rest.bands.map((b) => b.r), over: over.bands.map((b) => b.r) }));
    await cmd({ down: dotAt(ids.Ripple) });
    const rings = (await sample([ids.Ripple], 800, 25))[0].map((s) => s.ripple);
    await cmd({ up: dotAt(ids.Ripple) });
    check('Dot: a ring spreads from a dot taken by a real hand, and is gone', rings.filter((r) => r !== null).length > 5 && rings.at(-1) === null, JSON.stringify(rings.slice(0, 6)));
    const from = dotAt(ids.Guides);
    await cmd({ down: from });
    await cmd({ move: [from[0] + 20, from[1] + 6] });
    await wait(200);
    const guided = (await sample([ids.Guides], 100, 40))[0].at(-1);
    await cmd({ shot: 'cv-5-dot' });
    await cmd({ up: [from[0] + 20, from[1] + 6] });
    await wait(200);
    const unguided = (await sample([ids.Guides], 100, 40))[0].at(-1);
    check('Dot: guides to both axes while a dot is dragged, gone when it is let go', guided.guides === 2 && unguided.guides === 0, JSON.stringify({ held: guided.guides, after: unguided.guides }));
    const at = dotAt(ids.DragReadout);
    await cmd({ down: at });
    await cmd({ move: [at[0] - 20, at[1] + 10] });
    await wait(200);
    const worded = (await sample([ids.DragReadout], 100, 40))[0].at(-1);
    await cmd({ up: [at[0] - 20, at[1] + 10] });
    check('Dot: a readout beside the dot while it is dragged', /%/.test(worded.dragWords), JSON.stringify(worded.dragWords));
    await rate('Dot');

    await log('demo');
    ids = await open('cv-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Sweep, ids.BandTour, ids.ShapeCycle], 5200, 40);
    await cmd({ shot: 'cv-6-demo' });
    const sweep = demo[0].map((s) => s.dot.x);
    check('Demo: a filter swept, an equaliser toured, a waveform cycled', Math.max(...sweep) - Math.min(...sweep) > 40
      && Math.max(...demo[1].map((s) => s.bands[0].y)) - Math.min(...demo[1].map((s) => s.bands[0].y)) > 15 && distinct(demo[2], (s) => s.wave) >= 3,
      JSON.stringify({ sweep: Math.max(...sweep) - Math.min(...sweep), shapes: [...new Set(demo[2].map((s) => s.wave))] }));
    const hold = dotAt(ids.Sweep);
    await cmd({ down: hold });
    await wait(300);
    const held = await sample([ids.Sweep], 600, 40);
    await cmd({ up: hold });
    const waiting = await sample([ids.Sweep], 800, 40);
    const again = await sample([ids.Sweep], 2600, 40);
    check('Demo: a real hand on the dot stops it; let go, it waits, then carries on', distinct(held[0].slice(2), (s) => s.dot.x.toFixed(1)) === 1
      && distinct(waiting[0].slice(2), (s) => s.dot.x.toFixed(1)) === 1 && distinct(again[0], (s) => s.dot.x.toFixed(1)) > 8,
      JSON.stringify({ held: distinct(held[0], (s) => s.dot.x.toFixed(1)), waiting: distinct(waiting[0], (s) => s.dot.x.toFixed(1)), again: distinct(again[0], (s) => s.dot.x.toFixed(1)) }));
    await rate('Demo');
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
