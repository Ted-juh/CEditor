// labelMotion.js — run in the editor's page by meterButtonParts.py (`labelMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Label's motion (the
// Components showcase's Label) where labelShowcase.mjs plays it in Chromium, on the showcase's own panels,
// and takes a picture of each.
//
// The marks are HTML laid over HTML words, placed on a hidden copy of them; the marquee moves the words'
// span with `translate`; the swaps are the text engine's CSS animations. What is WebKit's to get right: an
// underline under the words and as wide, a marker over their length, a caret just after the last letter,
// words scrolled inside the label and back, the words changed and swapped; and how fast it goes, noted,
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
          const span = el.querySelector('.text-span:not(.text-ghost)');
          const glyphs = span?.querySelector('.text-glyphs');
          const text = (glyphs?.textContent ?? '').replace(/​/g, '');
          let words = null;
          if (glyphs && text) { const range = document.createRange(); range.selectNodeContents(glyphs); words = rect(range); }
          out[i].push({
            t: Math.round(performance.now() - t0),
            text, words, box: { w: box.width, h: box.height },
            playing: el.querySelector('.lm')?.dataset.lmPlaying === '1',
            underline: rect(el.querySelector('.lm-underline')), marker: rect(el.querySelector('.lm-marker')),
            caret: rect(el.querySelector('.lm-caret')), ghost: !!el.querySelector('.text-ghost'),
            translate: span?.style.translate ?? '',
            moving: el.getAnimations ? el.getAnimations({ subtree: true }).filter((a) => a.playState === 'running').length : 0,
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

    // --- Ink ----------------------------------------------------------------------------------------------
    await log('ink');
    let ids = await open('lb-ink');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const ink = await sample([ids.Underline, ids.Marker, ids.Caret, ids.Marquee], 7000, 30);
    await cmd({ shot: 'lb-1-ink' });
    const drawn = (r, key) => r.filter((s) => s.words && s[key] && s[key].w > 4);
    const under = drawn(ink[0], 'underline').filter((s) => Math.abs(s.underline.w - s.words.w) < 2.5);
    check('Ink: the underline under the words, as wide as them once drawn', under.length > 10 && under.every((s) => Math.abs(s.underline.x - s.words.x) < 2.5 && s.underline.y >= s.words.y + s.words.h * 0.6 && s.underline.y <= s.words.y + s.words.h + 4),
      JSON.stringify(drawn(ink[0], 'underline').slice(-1).map((s) => ({ u: s.underline, w: s.words }))));
    check('Ink: the underline drawn on from nothing', ink[0].some((s) => s.underline && s.underline.w < 3) && under.length > 0);
    const marked = drawn(ink[1], 'marker').filter((s) => s.marker.w > s.words.w + 5);
    check('Ink: the marker over the words\' length and their height', marked.length > 10 && marked.every((s) => s.marker.x < s.words.x && s.marker.x + s.marker.w > s.words.x + s.words.w && s.marker.y >= s.words.y - 2 && s.marker.y + s.marker.h <= s.words.y + s.words.h + 2),
      JSON.stringify(drawn(ink[1], 'marker').slice(-1).map((s) => ({ m: s.marker, w: s.words }))));
    const typed = ink[2].filter((s) => s.words && s.caret);
    check('Ink: the caret just after the last letter, as the words are typed', typed.length > 20 && typed.every((s) => s.caret.x - (s.words.x + s.words.w) >= -0.5 && s.caret.x - (s.words.x + s.words.w) < 5 && s.caret.y >= s.words.y - 3 && s.caret.y + s.caret.h <= s.words.y + s.words.h + 3),
      JSON.stringify(typed.slice(-1).map((s) => ({ c: s.caret, w: s.words }))));
    const xs = ink[3].filter((s) => s.words).map((s) => s.words.x);
    check('Ink: the marquee\'s words scrolled across inside the label and back', Math.max(...xs) - Math.min(...xs) > 60 && ink[3].every((s) => s.translate),
      `${Math.min(...xs)}..${Math.max(...xs)}`);
    notes.push(`frame rate, Ink panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview`);

    // --- Change -------------------------------------------------------------------------------------------
    await log('change');
    ids = await open('lb-change');
    setPreviewModeEnabled(true);
    await wait(800);
    const change = await sample([ids.Roll, ids.Push, ids.Crossfade, ids.Decode], 4000, 25);
    await cmd({ shot: 'lb-2-change' });
    check('Change: the words changed and swapped, the old leaving on a ghost (not on Decode)', change.every((r) => new Set(r.map((s) => s.text)).size >= 2 && r.some((s) => s.moving))
      && change.slice(0, 3).every((r) => r.some((s) => s.ghost)) && change[3].every((s) => !s.ghost));
    check('Change: the words inside the label once swapped', change.every((r) => r.filter((s) => s.words && !s.moving).every((s) => s.words.x >= -1 && s.words.x + s.words.w <= s.box.w + 1)));
    notes.push(`frame rate, Change panel: ${(await fps(3000)).toFixed(0)} fps in Preview with four swapping`);

    // --- Demo ---------------------------------------------------------------------------------------------
    await log('demo');
    ids = await open('lb-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Words, ids.Type], 6000, 40);
    await cmd({ shot: 'lb-3-demo' });
    check('Demo: Words changes them, Type types them a letter at a time', new Set(demo[0].map((s) => s.text)).size >= 3 && new Set(demo[1].map((s) => s.text.length)).size >= 6);
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
