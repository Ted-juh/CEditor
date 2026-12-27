// stripMotion.js — run in the editor's page by meterButtonParts.py (`stripMotion.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the touch strip's motion
// (the Components showcase's Touch strip) where stripShowcase.mjs plays it in Chromium, on the showcase's own
// panels, with a real pointer (xdotool) on a strip its Demo touches, and takes a picture of each.
//
// None of it is a CSS animation: the strip redraws its SVG as a Demo touches it, so what is WebKit's to
// get right is that SVG: rings, a glow, a trail and a finger on the strip's middle line, inside its length; a
// light over the strip, a rail and LEDs beside it, a readout and a thrown value; and how fast it goes, noted,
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
    const svgOf = (id) => document.querySelector(`.preview-surface [data-control-id="${id}"] svg.ribbon`);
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
          const svg = svgOf(id);
          if (!svg) return;
          const box = svg.getBoundingClientRect();
          const rect = (el) => { const r = el.getBoundingClientRect(); return { x: r.x - box.x, y: r.y - box.y, w: r.width, h: r.height }; };
          const all = (q) => [...svg.querySelectorAll(q)];
          const at = (el) => [Number(el.getAttribute('cx')), Number(el.getAttribute('cy'))];
          const bodyEl = svg.querySelector('.wheel-body');
          out[i].push({
            t: Math.round(performance.now() - t0),
            held: bodyEl?.dataset.wheelHeld === '1', finger: bodyEl?.dataset.wheelFinger === '1', value: bodyEl?.dataset.wheelValue ?? '',
            strip: rect(bodyEl.querySelector('rect')),
            rings: all('.wheel-touch-ring').map(rect), trail: all('.wheel-trail').map(rect), glow: all('.wheel-touch-glow').map(rect),
            hand: all('.wheel-finger').map(rect), bend: all('.wheel-bend-light').map(rect), rail: all('.wheel-rail-track').map(rect),
            leds: all('.wheel-led').map(rect), thrown: all('.wheel-thrown').map(rect),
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
    const inside = (r, box, slack = 2) => r.x >= -slack && r.y >= -slack && r.x + r.w <= box.w + slack && r.y + r.h <= box.h + slack;
    const near = (a, b, d = 1.5) => Math.abs(a[0] - b[0]) <= d && Math.abs(a[1] - b[1]) <= d;

    const centred = (r, p, d = 2) => Math.abs(r.x + r.w / 2 - (p.x + p.w / 2)) < d && Math.abs(r.y + r.h / 2 - (p.y + p.h / 2)) < d;
    // The strip draws its notch without the wheels' class: what sits on it is on the strip's middle line,
    // somewhere along it.
    const onMiddle = (r, s) => Math.abs(r.y + r.h / 2 - (s.strip.y + s.strip.h / 2)) < 1.5 && r.x + r.w / 2 >= s.strip.x - 1 && r.x + r.w / 2 <= s.strip.x + s.strip.w + 1;
    const within = (r, f, slack = 2) => r.x >= f.x - slack && r.y >= f.y - slack && r.x + r.w <= f.x + f.w + slack && r.y + r.h <= f.y + f.h + slack;

    // --- Touch --------------------------------------------------------------------------------------------
    await log('touch');
    let ids = await open('st-touch');
    const still = await fps(2000);
    setPreviewModeEnabled(true);
    await wait(800);
    const touch = await sample([ids.TouchRings, ids.Trail, ids.Glow], 5000, 20);
    await cmd({ shot: 'st-1-touch' });
    check('Touch: each ring centred on the strip\'s middle line', touch[0].some((s) => s.rings.length) && touch[0].every((s) => s.rings.every((r) => Math.abs(r.y + r.h / 2 - (s.strip.y + s.strip.h / 2)) < 1.5)));
    check('Touch: the trail along the strip\'s middle, inside it', touch[1].some((s) => s.trail.length >= 4) && touch[1].every((s) => s.trail.every((r) => within(r, s.strip, Math.max(4, s.strip.h)))));
    check('Touch: the glow centred on the strip\'s middle line, over the strip', touch[2].some((s) => s.glow.length) && touch[2].every((s) => s.glow.every((g) => onMiddle(g, s))), JSON.stringify(touch[2].filter((s) => s.glow.length).slice(0, 1).map((s) => ({ g: s.glow[0], strip: s.strip }))));
    notes.push(`frame rate, Touch panel: ${still.toFixed(0)} fps still on the canvas, ${(await fps(3000)).toFixed(0)} fps in Preview with three touched`);

    // --- Light and readout --------------------------------------------------------------------------------
    await log('light');
    ids = await open('st-light');
    setPreviewModeEnabled(true);
    await wait(800);
    const light = await sample([ids.BendLight, ids.FillRail, ids.LedLadder], 3000, 30);
    await cmd({ shot: 'st-2-light' });
    check('Light: the bend light over the strip', light[0].some((s) => s.bend.length) && light[0].every((s) => s.bend.every((b) => centred(b, s.strip, 1.5))));
    check('Light: the rail beside the strip, its length', light[1].every((s) => s.rail.length === 1 && Math.abs(s.rail[0].w - s.strip.w) < 2 && (s.rail[0].y >= s.strip.y + s.strip.h - 1 || s.rail[0].y + s.rail[0].h <= s.strip.y + 1)));
    check('Light: the LEDs in a row beside the strip, inside the tile', light[2].every((s) => s.leds.length >= 4 && s.leds.every((r) => inside(r, s.box, 4))));
    ids = await open('st-readout');
    setPreviewModeEnabled(true);
    await wait(800);
    const readout = await sample([ids.ValuesThrown], 5000, 25);
    await cmd({ shot: 'st-3-readout' });
    check('Readout: each value thrown above the strip', readout[0].some((s) => s.thrown.length) && readout[0].every((s) => s.thrown.every((r) => r.y + r.h <= s.strip.y + s.strip.h + 2)));
    notes.push(`frame rate, Readout panel: ${(await fps(3000)).toFixed(0)} fps in Preview with two touched`);

    // --- Demo, and a real hand ----------------------------------------------------------------------------
    await log('demo');
    ids = await open('st-demo');
    setPreviewModeEnabled(true);
    await wait(800);
    const demo = await sample([ids.Tap, ids.Sweep], 5000, 30);
    await cmd({ shot: 'st-4-demo' });
    check('Demo: Tap lands at places, Sweep slides, drawn', new Set(demo[0].filter((s) => s.finger).map((s) => s.value)).size >= 4 && new Set(demo[1].map((s) => s.value)).size > 20);
    check('Demo: the Tap\'s finger on the strip\'s middle line, over the strip', demo[0].some((s) => s.hand.length) && demo[0].every((s) => s.hand.every((h) => onMiddle(h, s))), JSON.stringify(demo[0].filter((s) => s.hand.length).slice(0, 1).map((s) => ({ h: s.hand[0], strip: s.strip }))));
    const b = svgOf(ids.Tap).getBoundingClientRect();
    const at = [Math.round(b.x + b.width * 0.4), Math.round(b.y + b.height / 2)];
    await cmd({ down: at });
    await cmd({ move: [at[0] + 20, at[1]] });
    await wait(200);
    const held = (await sample([ids.Tap], 10, 10))[0][0];
    check('Demo: a real finger takes it over', held.held && !held.hand.length, JSON.stringify({ held: held.held, hand: held.hand.length }));
    await cmd({ up: [at[0] + 20, at[1]] });
    notes.push(`frame rate, Demo panel: ${(await fps(3000)).toFixed(0)} fps in Preview with two touched`);
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
