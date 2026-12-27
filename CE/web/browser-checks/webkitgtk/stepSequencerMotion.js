// stepSequencerMotion.js — run in the editor's page by meterButtonParts.py (`stepSequencerMotion.js` as
// its third argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Step
// Sequencer's motion (the Components showcase's Step Sequencer) where stepSequencerShowcase.mjs plays
// it in Chromium, on the showcase's own panels, under a real pointer (xdotool), and takes a picture of
// each.
//
// None of it is a CSS animation: the sequencer redraws its SVG from a clock of its own as it walks,
// so what is WebKit's to get right is that SVG, redrawn every frame: a cell popped by a transform on
// its group (the sets' shaped cells are groups of their own), rings spreading, words rising and
// fading, a line and rings for a playhead, a step switched and a run painted by a real hand; and how
// fast it all goes, which is noted, not checked. Where a set draws the cells shaped, each has a
// shadow of its own through an SVG filter, which WebKit re-runs under every flash and pop over it:
// the Trigger panel drew 29 frames a second with them, 51 without (2026-11-29). That is the cells'
// own cost, raised separately (docs/design/component-presets.md, The Step Sequencer).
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
    const { addPanel, panels, activePanelId } = await imp('/src/CE_Application/stores/panels.js');
    const { setPreviewModeEnabled } = await imp('/src/CE_Application/stores/interactionPreview.js');
    const inPreview = (id) => `.preview-surface [data-control-id="${id}"] svg.seq`;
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
    const stored = (id) => {
      let list = []; let active = '';
      panels.subscribe((v) => { list = v; })();
      activePanelId.subscribe((v) => { active = v; })();
      const c = list.find((p) => p.id === active)?.controls.find((x) => x._children.Core.id === id);
      return Object.keys(c?._children.StepSequencer.pattern ?? {}).filter((k) => c._children.StepSequencer.pattern[k]?.on).sort();
    };
    /** Where on the window a step's cell is: row `row` (0 at the top) of three, step `step` of sixteen. */
    const cellAt = (id, row, step) => {
      const b = document.querySelector(inPreview(id)).getBoundingClientRect();
      const x0 = b.x + 6 + 64; const w = b.width - 76; const y0 = b.y + 6; const h = b.height - 12;
      return [Math.round(x0 + (step + 0.5) * (w / 16)), Math.round(y0 + (row + 0.5) * (h / 3))];
    };
    /** Every `every` ms for `ms`, what each sequencer draws, as WebKit lays it out. */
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
          const line = svg.querySelector('line.seq-playhead');
          const word = svg.querySelector('.seq-note');
          out[i].push({
            t: Math.round(performance.now() - t0),
            step: svg.dataset.seqStep === '' ? null : Number(svg.dataset.seqStep),
            line: line ? rect(line).x : null,
            rings: all('rect.seq-playhead').map(rect),
            popped: all('[data-seq-pop]').map(rect),
            ripple: all('.seq-ripple').map((c) => rect(c).w),
            flash: all('.seq-flash').length,
            word: word ? { text: word.textContent, y: rect(word).y, a: Number(getComputedStyle(word).opacity) } : null,
            trail: all('.seq-trail').length, ghost: all('.seq-ghost').length,
            cast: !!svg.closest('[data-control-id]').querySelector('[data-shadow-cast], .shadow-cast-raster'),
          });
        });
        if (performance.now() - t0 < ms) setTimeout(snap, every);
        else resolve(out);
      };
      snap();
    });
    /** Frames WebKit painted in `ms`, per second: the page's own clock, which waits on its paint. */
    const fps = (ms = 3000) => new Promise((resolve) => {
      let frames = 0;
      const t0 = performance.now();
      const tick = () => { frames += 1; if (performance.now() - t0 < ms) requestAnimationFrame(tick); else resolve(frames * 1000 / (performance.now() - t0)); };
      requestAnimationFrame(tick);
    });

    // --- Demo: three walking, rings round the step -----------------------------------------------
    await log('demo');
    let ids = await open('seq-demo');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Run, ids.RunPingPong, ids.RunRandom], 2500, 30);
    await cmd({ shot: 'seq-1-demo' });
    check('Demo: each walks by itself, and WebKit draws the rings round the step it is on, one a row',
      demo.every((run) => new Set(run.map((s) => s.step)).size >= 8)
        && demo[0].every((s) => s.rings.length === 3 && s.rings.every((r) => Math.abs(r.x - s.rings[0].x) < 1)),
      JSON.stringify({ steps: demo.map((run) => new Set(run.map((s) => s.step)).size), rings: demo[0][3]?.rings }));
    notes.push(`frame rate, Demo panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with three walking`);

    // --- Playhead: a line that glides ------------------------------------------------------------
    await log('playhead');
    ids = await open('seq-playhead');
    setPreviewModeEnabled(true);
    await wait(800);
    const head = await sample([ids.Line, ids.Glide], 2000, 16);
    await cmd({ shot: 'seq-2-playhead' });
    const xs = new Set(head[0].map((s) => s.line).filter((x) => x !== null).map(Math.round));
    check('Playhead: the line walks the steps', xs.size >= 8, [...xs].join(' '));
    notes.push(`frame rate, Playhead panel: ${(await fps(3000)).toFixed(0)} fps in Preview with four walking`);

    // --- Trigger: a cell popped about its own centre, rings spreading -----------------------------
    await log('trigger');
    ids = await open('seq-trigger');
    setPreviewModeEnabled(true);
    await wait(800);
    const trig = await sample([ids.Pop, ids.Ripple, ids.Flash], 2500, 16);
    await cmd({ shot: 'seq-3-trigger' });
    const pops = trig[0].flatMap((s) => s.popped);
    const cellW = (() => { const svg = document.querySelector(inPreview(ids.Pop)); return (svg.getBoundingClientRect().width - 76) / 16; })();
    check('Trigger: WebKit draws a popped cell larger than a cell, about its own place (its group scaled)',
      pops.length > 3 && pops.some((r) => r.w > cellW * 1.05) && pops.every((r) => r.w < cellW * 1.6),
      JSON.stringify({ cellW, pops: pops.slice(0, 4) }));
    const rings = trig[1].flatMap((s) => s.ripple);
    check('Trigger: rings spread from the cells, and lit cells flash',
      rings.length > 5 && Math.max(...rings) > Math.min(...rings) + 6 && trig[2].some((s) => s.flash > 0),
      JSON.stringify({ rings: rings.slice(0, 8), flash: trig[2].some((s) => s.flash > 0) }));
    notes.push(`frame rate, Trigger panel: ${(await fps(3000)).toFixed(0)} fps in Preview with five walking`);

    // --- Words: notes thrown up and fading ---------------------------------------------------------
    await log('words');
    ids = await open('seq-words');
    setPreviewModeEnabled(true);
    await wait(800);
    const words = await sample([ids.NotesThrown], 3000, 16);
    await cmd({ shot: 'seq-4-words' });
    const thrown = words[0].map((s) => s.word).filter(Boolean);
    check('Words: notes thrown up by name, rising and fading',
      thrown.length > 10 && thrown.every((w) => /^[A-G]♯?\d$/.test(w.text)) && thrown.some((w) => w.a < 0.9)
        && new Set(thrown.map((w) => Math.round(w.y))).size > 4,
      JSON.stringify(thrown.slice(0, 5)));
    notes.push(`frame rate, Words panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three walking`);

    // --- Grid ---------------------------------------------------------------------------------------
    await log('grid');
    ids = await open('seq-grid');
    setPreviewModeEnabled(true);
    await wait(800);
    await cmd({ shot: 'seq-5-grid' });
    notes.push(`frame rate, Grid panel: ${(await fps(3000)).toFixed(0)} fps in Preview with four walking`);

    // --- Edit: a real click and a real drag --------------------------------------------------------
    await log('edit');
    ids = await open('seq-edit');
    setPreviewModeEnabled(true);
    await wait(800);
    const before = stored(ids.StepPop);
    const at = cellAt(ids.StepPop, 1, 2);
    await cmd({ click: at });
    await wait(300);
    const clicked = stored(ids.StepPop);
    // From an empty step, so the drag paints steps on (begun on a lit one, it would rub them out).
    const from = cellAt(ids.PaintTrail, 1, 5);
    const to = cellAt(ids.PaintTrail, 1, 11);
    const painting = sample([ids.PaintTrail], 900, 20);
    await cmd({ down: from });
    for (let k = 1; k <= 8; k += 1) await cmd({ move: [Math.round(from[0] + ((to[0] - from[0]) * k) / 8), from[1]] });
    await cmd({ up: to });
    const trail = (await painting)[0];
    await cmd({ shot: 'seq-6-edit' });
    const painted = stored(ids.PaintTrail);
    check('Edit: a real click switches a step; a real drag paints a run, outlined as it goes',
      clicked.filter((k) => !before.includes(k)).join() === 't1:2'
        && [5, 6, 7, 8, 9, 10, 11].every((s) => painted.includes(`t1:${s}`)) && Math.max(...trail.map((s) => s.trail)) >= 4,
      JSON.stringify({ added: clicked.filter((k) => !before.includes(k)), painted, trail: Math.max(...trail.map((s) => s.trail)) }));
    notes.push(`frame rate, Edit panel: ${(await fps(3000)).toFixed(0)} fps in Preview with two walking`);
    notes.push(`shadows cast from a silhouette: ${[...document.querySelectorAll('.preview-surface [data-shadow-cast], .preview-surface .shadow-cast-raster')].length} layers on the Edit panel`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
