// pixelScreen.js — run in the editor's page by meterButtonParts.py (`pixelScreen.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Pixel Display's
// Screen effects (the Components showcase's Pixel Display) where pixelShowcase.mjs plays them in
// Chromium, on the showcase's own panels, and takes a picture of each. The dots are a 2D canvas,
// which is the same in any engine; what is WebKit's to get right is laid over it: the dims (classes
// whose animations Svelte scoped), the flash and the refresh band blended over the glass, a page's
// fade eased on the screen, and a canvas redrawn on a clock of its own while an effect plays.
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
    /** Every `every` ms for `ms`, what a display shows: its canvas's effects and dots, and what lies over it. */
    const sample = (ids, ms, every = 30) => new Promise((resolve) => {
      const out = ids.map(() => []);
      const t0 = performance.now();
      const snap = () => {
        ids.forEach((id, i) => {
          const el = document.querySelector(inPreview(id));
          if (!el) return;
          const canvas = el.querySelector('canvas.lcd-graphic');
          const layer = (attr) => el.querySelector(`[${attr}]`);
          const roll = layer('data-px-roll');
          const flash = layer('data-px-flash');
          out[i].push({
            t: Math.round(performance.now() - t0),
            fx: String(canvas?.dataset.pxFx ?? '').split(' ').filter(Boolean),
            lit: Number(canvas?.dataset.pxLit ?? -1),
            sig: canvas?.dataset.pxSig ?? '',
            glowing: Number(canvas?.dataset.pxGlowing ?? 0),
            powerDim: layer('data-px-power-dim') ? Number(getComputedStyle(layer('data-px-power-dim')).opacity) : -1,
            idleDim: layer('data-px-idle-dim') ? Number(getComputedStyle(layer('data-px-idle-dim')).opacity) : -1,
            flash: flash ? Number(getComputedStyle(flash).opacity) : 0,
            flashBlend: flash ? getComputedStyle(flash).mixBlendMode : '',
            rollY: roll ? new DOMMatrix(getComputedStyle(roll).transform).m42 : null,
            rollBlend: roll ? getComputedStyle(roll).mixBlendMode : '',
            screen: el.querySelector('.screen-fx') ? Number(getComputedStyle(el.querySelector('.screen-fx')).opacity) : 1,
          });
        });
        if (performance.now() - t0 < ms) setTimeout(snap, every);
        else resolve(out);
      };
      snap();
    });
    const kinds = (run) => new Set(run.flatMap((s) => s.fx));

    // --- Power, watched from before Preview opens; then a message, clicked for real -----------------
    let ids = await open('px-power');
    const opening = sample([ids.PowerOn, ids.SelfTest, ids.WarmUp, ids.CrtOn], 2600, 20);
    setPreviewModeEnabled(true);
    await wait(250);
    await cmd({ shot: 'px-1-power' });
    const power = await opening;
    check('Power: the self-test lights every dot, a CRT opens, and both settle',
      power[1].some((s) => s.lit === 128 * 64) && kinds(power[3]).has('power:crt') && !power[1].at(-1).fx.length && !power[3].at(-1).fx.length,
      JSON.stringify({ most: Math.max(...power[1].map((s) => s.lit)), crt: [...kinds(power[3])] }));
    const dims = (run) => run.map((s) => s.powerDim).filter((v) => v >= 0);
    check('Power: Power on\'s and Warm up\'s dark is held until the screen is painted, then lifts, eased by WebKit, to nothing',
      // Held dark until the first painted frame, through the values between, to nothing (a 450 ms fade
      // is a few samples here: WebKit under software rendering is slow to come back to a timer).
      [power[0], power[2]].every((run) => { const d = dims(run); return d.length && d[0] > 0.5 && d.some((v) => v > 0.02 && v < 0.98 * d[0]) && d.at(-1) < 0.02; }),
      JSON.stringify([power[0], power[2]].map((run) => ({ n: dims(run).length, last: dims(run).at(-1), steps: [...new Set(dims(run).map((v) => v.toFixed(2)))].join(' ') }))));
    const save = document.querySelector(inPreview(ids.Save)).getBoundingClientRect();
    const messaging = sample([ids.FlashOnMessage], 900, 16);
    await cmd({ click: [save.x + save.width / 2, save.y + save.height / 2] });
    const message = await messaging;
    await cmd({ shot: 'px-2-message' });
    check('Backlight: a message flashes the backlight, a screen blend over the glass',
      Math.max(...message[0].map((s) => s.flash)) > 0.5 && message[0].some((s) => s.flashBlend === 'screen'),
      JSON.stringify(message[0].filter((s) => s.flash).slice(0, 6)));

    // --- Change and Pages ---------------------------------------------------------------------------
    ids = await open('px-change');
    setPreviewModeEnabled(true);
    const change = await sample([ids.Roll, ids.Flash, ids.TypeOver, ids.Ghosting, ids.Decode, ids.Dissolve], 6000, 20);
    await cmd({ shot: 'px-3-change' });
    const wanted = ['roll', 'flash', 'type', 'ghost', 'decode', 'dissolve'];
    check('Change: each display plays its own in the characters that changed',
      change.every((run, i) => kinds(run).has(`change:${wanted[i]}`)), change.map((run) => [...kinds(run)].join(',')).join(' / '));

    ids = await open('px-pages');
    setPreviewModeEnabled(true);
    const pages = await sample([ids.Fade, ids.Wipe, ids.Pixelate], 6500, 16);
    await cmd({ shot: 'px-4-pages' });
    check('Pages: the fade eases the screen in; a wipe and a pixelation play on the dots',
      pages[0].some((s) => s.screen > 0.05 && s.screen < 0.95) && kinds(pages[1]).has('page:wipe') && kinds(pages[2]).has('page:pixelate'),
      JSON.stringify({ fade: pages[0].map((s) => s.screen.toFixed(2)).filter((v) => v !== '1.00').slice(0, 5), wipe: [...kinds(pages[1])], pixelate: [...kinds(pages[2])] }));

    // --- Phosphor -----------------------------------------------------------------------------------
    ids = await open('px-phosphor');
    setPreviewModeEnabled(true);
    const phosphor = await sample([ids.Afterglow, ids.RefreshRoll, ids.BurnIn], 6200, 40);
    await cmd({ shot: 'px-5-phosphor' });
    const ys = phosphor[1].map((s) => s.rollY).filter((y) => y !== null);
    check('Phosphor: the afterglow trails; the band rolls, a screen blend; a page burns in',
      phosphor[0].filter((s) => s.glowing > 40).length > phosphor[0].length / 2
        && new Set(ys.map(Math.round)).size > 10 && phosphor[1].some((s) => s.rollBlend === 'screen')
        && phosphor[2].filter((s) => s.t > 5600).every((s) => s.glowing > 50),
      JSON.stringify({ glow: phosphor[0].slice(0, 5).map((s) => s.glowing), roll: ys.slice(0, 5), burnt: phosphor[2].slice(-3).map((s) => s.glowing) }));
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, error };
  document.title = 'DONE';
})();
