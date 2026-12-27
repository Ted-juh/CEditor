// textInputMotion.js — run in the editor's page by meterButtonParts.py (`textInputMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Text input's motion
// (the Components showcase's Text input) where textInputShowcase.mjs plays it in Chromium, on the showcase's
// own panels, clicking into a field with a real pointer (xdotool), and takes a picture of each.
//
// The field is the browser's own `<input>`; the motion is an overlay round it: a ring outside it, a line
// along its foot, its name above it, flashes over it, a count at its right end. What is WebKit's to get
// right: each where it belongs against the field, the Demo's words in the native field, a real click's
// focus lighting the ring; and how fast it goes, noted, not checked.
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
          const rect = (q) => { const n = el.querySelector(q); if (!n) return null; const r = n.getBoundingClientRect(); return { x: r.x - box.x, y: r.y - box.y, w: r.width, h: r.height }; };
          const op = (q) => { const n = el.querySelector(q); return n ? Number(getComputedStyle(n).opacity) : -1; };
          const input = el.querySelector('input.canvas-text-input');
          out[i].push({
            t: Math.round(performance.now() - t0),
            box: { w: box.width, h: box.height },
            value: input?.value ?? '', focused: document.activeElement === input,
            lit: el.querySelector('.tim')?.dataset.tiLit === '1', playing: el.querySelector('.tim')?.dataset.tiPlaying === '1',
            ring: rect('.tim-ring'), ringOpacity: op('.tim-ring'), line: rect('.tim-line'),
            name: rect('.tim-name'), nameOpacity: op('.tim-name'), key: rect('.tim-key'), keyOpacity: Number(el.querySelector('.tim-key')?.style.opacity ?? -1),
            count: rect('.tim-count'), countText: el.querySelector('.tim-count')?.textContent ?? '',
            hangs: getComputedStyle(el.querySelector('.control-content')).overflow === 'visible',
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
    const centreOf = (id) => { const b = elOf(id).getBoundingClientRect(); return [Math.round(b.x + b.width / 2), Math.round(b.y + b.height / 2)]; };
    const away = () => { const b = document.querySelector('.preview-surface').getBoundingClientRect(); return [Math.round(b.x + 20), Math.round(b.y + b.height - 20)]; };

    // --- Focus ----------------------------------------------------------------------------------------------
    await log('focus');
    let ids = await open('ti-focus');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const focus = await sample([ids.FocusRing, ids.FocusLine, ids.FloatName], 5000, 40);
    await cmd({ shot: 'ti-1-focus' });
    const ringed = focus[0].filter((s) => s.lit && s.ringOpacity > 0.9 && s.ring);
    check('Focus: the ring round the field, just outside it, not clipped by it', ringed.length > 5 && ringed.every((s) => s.hangs && s.ring.x < 0 && s.ring.y < 0 && s.ring.x + s.ring.w > s.box.w && s.ring.y + s.ring.h > s.box.h && s.ring.x > -8 && s.ring.y > -8),
      JSON.stringify(ringed[0] ?? focus[0][0]));
    const lined = focus[1].filter((s) => s.lit && s.line && s.line.w > s.box.w * 0.8);
    check('Focus: the line along the field\'s foot, inside it', lined.length > 5 && lined.every((s) => s.line.y > s.box.h * 0.8 && s.line.y + s.line.h <= s.box.h + 0.5 && s.line.x >= 0 && s.line.x + s.line.w <= s.box.w));
    const named = focus[2].filter((s) => s.value && s.nameOpacity > 0.8 && s.name);
    check('Focus: the name above the field while there are words in it, not clipped by it', named.length > 5 && named.every((s) => s.hangs && s.name.y + s.name.h <= 1 && s.name.x >= 0) && focus[2].some((s) => !s.value && s.nameOpacity < 0.1));
    notes.push(`frame rate, Focus panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview`);
    await cmd({ click: centreOf(ids.FocusRing) });
    await wait(500);
    const clicked = (await sample([ids.FocusRing], 10, 10))[0][0];
    check('Focus: a real click into the field takes the keys, lights the ring and stops the Demo', clicked.focused && clicked.lit && !clicked.playing && clicked.ringOpacity > 0.9, JSON.stringify(clicked));
    await cmd({ click: away() });
    await wait(300);

    // --- Type ---------------------------------------------------------------------------------------------
    await log('type');
    ids = await open('ti-type');
    setPreviewModeEnabled(true);
    await wait(800);
    const type = await sample([ids.KeyFlash, ids.Count], 4000, 20);
    await cmd({ shot: 'ti-2-type' });
    check('Type: the key flash over the whole field', type[0].some((s) => s.keyOpacity > 0.5) && type[0].every((s) => !s.key || (Math.abs(s.key.w - s.box.w) < 1.5 && Math.abs(s.key.h - s.box.h) < 1.5)));
    const counted = type[1].filter((s) => s.count);
    check('Type: the count at the field\'s right end, inside it, the letters typed', counted.length > 10 && counted.every((s) => s.count.x > s.box.w * 0.75 && s.count.x + s.count.w <= s.box.w && s.countText === String([...s.value].length)));
    notes.push(`frame rate, Type panel: ${(await fps(3000)).toFixed(0)} fps in Preview`);

    // --- Demo ---------------------------------------------------------------------------------------------
    await log('demo');
    ids = await open('ti-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Type, ids.Words], 5000, 40);
    await cmd({ shot: 'ti-3-demo' });
    check('Demo: words typed and set in the native field', new Set(demo[0].map((s) => s.value.length)).size >= 6 && new Set(demo[1].map((s) => s.value)).size >= 2);
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
