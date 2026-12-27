// chordArpMotion.js — run in the editor's page by meterButtonParts.py (`chordArpMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Chord Pad's and the
// Arp's motion (the Components showcase's Chord Pad and Arp) where chordArpShowcase.mjs plays it in
// Chromium, on the showcase's own panels, with a real pointer (xdotool) taking a chord, and takes a
// picture of each.
//
// None of it is a CSS animation: both redraw their SVG from a clock of their own, so what is WebKit's to
// get right is that SVG, redrawn every frame: a ring round a pad, keys flashed in turn, a needle rotated
// about the hub, lines from a pad to its keys, a cell scaled about its middle (a pop), a ring sliding
// along the lane, words thrown up; and how fast it goes, noted, not checked.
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
    const svgOf = (id) => document.querySelector(`.preview-surface [data-control-id="${id}"] svg.chordpad, .preview-surface [data-control-id="${id}"] svg.arp`);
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
    /** Every `every` ms for `ms`, what each control draws, as WebKit lays it out. */
    const sample = (ids, ms, every = 30) => new Promise((resolve) => {
      const out = ids.map(() => []);
      const t0 = performance.now();
      const snap = () => {
        ids.forEach((id, i) => {
          const svg = svgOf(id);
          if (!svg) return;
          const box = svg.getBoundingClientRect();
          const rect = (el) => { if (!el) return null; const r = el.getBoundingClientRect(); return { x: r.x - box.x, y: r.y - box.y, w: r.width, h: r.height }; };
          const all = (q) => [...svg.querySelectorAll(q)];
          out[i].push({
            t: Math.round(performance.now() - t0),
            held: svg.dataset.chordHeld ?? '', demo: svg.dataset.chordDemo === '1' || svg.dataset.arpDemo === '1',
            head: Number(svg.dataset.arpHead ?? NaN),
            bloom: rect(svg.querySelector('.chord-bloom')),
            flashes: all('.chord-key-flash').length,
            needle: rect(svg.querySelector('.chord-needle line')),
            lines: all('.chord-voice-line').map(rect),
            glide: rect(svg.querySelector('.arp-glide')),
            popped: rect(svg.querySelector('[data-arp-pop]')),
            words: all('.chord-thrown, .arp-note-thrown').map((t) => ({ text: t.textContent, y: rect(t).y })),
            box: { w: box.width, h: box.height },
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

    // --- Demo: a progression played by itself, then a chord taken by a real hand --------------------------
    await log('demo');
    let ids = await open('chord-demo');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Progression, ids.Walk], 5500, 40);
    await cmd({ shot: 'chord-1-demo' });
    check('Demo: the Chord Pad plays a progression by itself and the Arp walks',
      new Set(demo[0].map((s) => s.held).filter(Boolean)).size >= 2 && new Set(demo[1].map((s) => s.head)).size >= 6,
      JSON.stringify({ held: [...new Set(demo[0].map((s) => s.held))], heads: new Set(demo[1].map((s) => s.head)).size }));
    const g = [...svgOf(ids.Progression).querySelectorAll('text')].filter((t) => t.textContent === 'G').at(-1).getBoundingClientRect();
    const at = [Math.round(g.x + g.width / 2), Math.round(g.y + g.height / 2)];
    await cmd({ down: at });
    await wait(300);
    const taking = (await sample([ids.Progression], 10, 10))[0][0];
    await cmd({ up: at });
    check('Demo: a real hand takes G, and the progression waits', taking.held === 'w1M' && !taking.demo, JSON.stringify(taking));
    notes.push(`frame rate, Demo panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with three playing`);

    // --- Chord: bloom, keys in turn, the needle, the lines -----------------------------------------------------
    await log('chord');
    ids = await open('chord-chord');
    setPreviewModeEnabled(true);
    await wait(800);
    const chord = await sample([ids.Bloom, ids.StrumLight, ids.Needle, ids.VoiceLines], 5500, 25);
    await cmd({ shot: 'chord-2-chord' });
    check('Chord: a bloom ring round the pad taken', chord[0].some((s) => s.bloom && s.bloom.w > 30), JSON.stringify(chord[0].find((s) => s.bloom)?.bloom));
    check('Chord: the keys flash in turn', new Set(chord[1].map((s) => s.flashes)).has(2), [...new Set(chord[1].map((s) => s.flashes))].join(' '));
    const needles = chord[2].map((s) => s.needle).filter(Boolean).map((n) => `${Math.round(n.x)},${Math.round(n.y)}`);
    check('Chord: the needle turns about the hub', new Set(needles).size >= 3, [...new Set(needles)].slice(0, 5).join(' '));
    // They grow from the pad to the keys over a moment, so it is the drawn-out ones that reach the strip.
    const lined = chord[3].filter((s) => s.lines.length === 3);
    check('Chord: three lines from the pad, drawn out down to the piano strip', lined.length > 3
      && lined.every((s) => s.lines.every((l) => l.y < s.box.h / 2)) && lined.some((s) => s.lines.every((l) => l.y + l.h > s.box.h - 30)), JSON.stringify(lined[0]?.lines));
    notes.push(`frame rate, Chord panel: ${(await fps(3000)).toFixed(0)} fps in Preview with four playing`);

    // --- Walk: the ring sliding, a pop about the cell's middle ----------------------------------------------------
    await log('walk');
    ids = await open('chord-walk');
    setPreviewModeEnabled(true);
    await wait(800);
    const walk = await sample([ids.Glide, ids.StepPop], 2500, 15);
    await cmd({ shot: 'chord-3-walk' });
    const xs = walk[0].map((s) => s.glide?.x).filter((x) => x !== undefined);
    check('Walk: the head\'s ring slides along the lane', new Set(xs.map((x) => Math.round(x))).size > 10, xs.slice(0, 8).map((x) => x.toFixed(1)).join(' '));
    check('Walk: a step\'s cell pops', walk[1].some((s) => s.popped), 'never popped');
    notes.push(`frame rate, Walk panel: ${(await fps(3000)).toFixed(0)} fps in Preview with four walking`);

    // --- Words ---------------------------------------------------------------------------------------------------------
    await log('words');
    ids = await open('chord-words');
    setPreviewModeEnabled(true);
    await wait(800);
    const words = await sample([ids.ChordThrown, ids.NoteThrown], 5500, 25);
    await cmd({ shot: 'chord-4-words' });
    check('Words: chord names thrown up', new Set(words[0].flatMap((s) => s.words.map((w) => w.text))).size >= 2, JSON.stringify(words[0].find((s) => s.words.length)?.words));
    const rising = words[1].flatMap((s) => s.words);
    check('Words: the Arp\'s notes thrown up inside its lane', rising.length > 5 && rising.every((w) => w.y > 18), JSON.stringify(rising.slice(0, 3)));
    notes.push(`frame rate, Words panel: ${(await fps(3000)).toFixed(0)} fps in Preview with three playing`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
