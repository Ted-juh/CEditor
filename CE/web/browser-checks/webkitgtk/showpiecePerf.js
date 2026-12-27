// showpiecePerf.js — run in the editor's page by meterButtonParts.py (`showpiecePerf.js` as its third argument), in
// WebKitGTK. A classic script, as meterButtonParts.js is. It plays the Showpieces (CE/panels/Showpieces) in Preview
// by a real hand (xdotool) and measures how fast WebKit draws them, where the frame rates in
// docs/design/animation-performance.md were first measured in Chromium. WebKitGTK as the app runs it does not
// composite: it repaints what overlaps whatever changed, so a scene that moves most of a panel costs most of a
// panel every frame.
//
// Serve the editor in production mode for this (`NODE_ENV=production npx vite --port 5181`, with a Vite cache of
// its own in CONSPIRE_VITE_CACHE_DIR): a plain dev server runs Svelte's development build, which collects a stack
// trace for a state written over and over, and under SES that cost a quarter of a knob turn in Chromium that the
// app never pays (the record says more).
//
// For each: the frame rate on the canvas as it opens and once it has settled (nothing plays; the first seconds
// are its first paint), in Preview at rest (what loops by itself), and while the hand works it: the Reactor's core turned up and down; the Night Drive's road pulled slowly, then flicked
// and left to coast, and the pointer moved across its sky; the Deep Zoom's wheel turned notch by notch all
// the way down, its knob turned at the bottom, and the wheel back up; the Storm, built here at each number of
// drops (`?drops=50,150` on the URL; 50, 150, 300 and 500 by default), rolling in by itself, standing, a hand
// sweeping its sky and three strikes. `?showpieces=storm` plays only those named. A frame
// rate is noted with the longest gap between two frames, which is what a hand feels. The checks are only that each
// panel opened and was played; the numbers are notes, to be read against the record.
(async () => {
  const checks = [];
  const notes = [];
  const check = (name, ok, detail = '') => checks.push({ name, ok: !!ok, detail: ok ? '' : String(detail) });
  const wait = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
  // Each command numbered: the runner hears a title change, and two wheel notches in a row would
  // otherwise be the same title twice, which WebKit does not report (the run waited for ever).
  let sent = 0;
  const cmd = (c) => new Promise((resolve) => { window.__cmdDone = resolve; sent += 1; document.title = `CMD:${JSON.stringify({ ...c, n: sent })}`; });
  const log = (text) => cmd({ log: text });
  const imp = window.__ceImport;
  const params = new URLSearchParams(location.search);
  const only = params.get('showpieces')?.split(',');
  const wanted = (key) => window.__PANELS[key] && (!only || only.includes(key));
  let error = '';
  try {
    for (let i = 0; i < 240 && !document.querySelector('.app'); i += 1) await wait(500);
    const { deserializePanel } = await imp('/src/CE_Application/stores/panelModel.js');
    const { addPanel, editorZoom } = await imp('/src/CE_Application/stores/panels.js');
    const { setPreviewModeEnabled } = await imp('/src/CE_Application/stores/interactionPreview.js');
    const elOf = (id) => document.querySelector(`.preview-surface [data-control-id="${id}"]`);
    const trust = async () => {
      for (let k = 0; k < 30; k += 1) {
        const button = [...document.querySelectorAll('button')].find((b) => b.textContent.includes('Enable scripts for this session'));
        if (button) { button.click(); await wait(600); return true; }
        await wait(100);
      }
      return false;
    };
    const open = async (key) => {
      setPreviewModeEnabled(false);
      await wait(400);
      const panel = deserializePanel(window.__PANELS[key], `/tmp/${key}.conspire`, null);
      addPanel(panel);
      editorZoom.set(100);
      await wait(2500);
      const ids = {};
      const walk = (list) => list.forEach((c) => {
        ids[c._children.Core.name] = c._children.Core.id;
        walk(Object.values(c._children.Children?._children ?? {}).filter((x) => x?._children?.Core));
      });
      walk(panel.controls);
      return ids;
    };
    // Frames drawn while `during` runs (or for `ms`): their rate and the longest gap between two.
    const frames = async (during, ms = 0) => {
      const times = [];
      let on = true;
      const tick = (t) => { times.push(t); if (on) requestAnimationFrame(tick); };
      requestAnimationFrame(tick);
      const t0 = performance.now();
      if (during) await during(); else await wait(ms);
      on = false;
      const span = performance.now() - t0;
      let worst = 0;
      for (let i = 1; i < times.length; i += 1) worst = Math.max(worst, times[i] - times[i - 1]);
      return { fps: (times.length * 1000) / span, worst: Math.round(worst), ms: Math.round(span) };
    };
    const say = (label, r) => notes.push(`${label}: ${r.fps.toFixed(0)} fps, longest frame ${r.worst} ms (${(r.ms / 1000).toFixed(1)} s)`);
    const centre = (id) => { const r = elOf(id).getBoundingClientRect(); return [r.x + r.width / 2, r.y + r.height / 2]; };
    // A real hand: down, a move every call, up. Each move is a round trip through xdotool.
    const drag = async ([x, y], dx, dy, steps) => {
      await cmd({ down: [x, y] });
      for (let i = 1; i <= steps; i += 1) await cmd({ move: [x + (dx * i) / steps, y + (dy * i) / steps] });
      await cmd({ up: [x + dx, y + dy] });
    };

    if (wanted('reactor')) {
      await log('reactor');
      const ids = await open('reactor');
      say('Reactor, on the canvas as it opens', await frames(null, 2000));
      await wait(3000);
      say('Reactor, on the canvas, settled', await frames(null, 2000));
      setPreviewModeEnabled(true);
      const trusted = await trust();
      await wait(4500);
      check('Reactor: opened and played in Preview, its script trusted', elOf(ids.Core) && trusted, 'no Core, or no trust bar');
      await cmd({ shot: 'perf-reactor' });
      say('Reactor, in Preview at rest', await frames(null, 3000));
      const core = centre(ids.Core);
      say('Reactor, the core turned up and down by hand', await frames(async () => {
        await drag(core, 0, -120, 24);
        await drag(core, 0, 120, 24);
      }));
    }

    if (wanted('night-drive')) {
      await log('night drive');
      const ids = await open('night-drive');
      say('Night Drive, on the canvas as it opens', await frames(null, 2000));
      await wait(3000);
      say('Night Drive, on the canvas, settled', await frames(null, 2000));
      setPreviewModeEnabled(true);
      const trusted = await trust();
      await wait(4000);
      check('Night Drive: opened and played in Preview, its script trusted', elOf(ids.RoadTouch) && trusted, 'no road, or no trust bar');
      say('Night Drive, in Preview at rest', await frames(null, 3000));
      const road = elOf(ids.RoadTouch).getBoundingClientRect();
      const on = [road.x + road.width / 2, road.y + 20];
      say('Night Drive, the road pulled slowly by hand', await frames(async () => { await drag(on, 0, 120, 30); }));
      let coast = null;
      say('Night Drive, the road flicked by hand', await frames(async () => { await drag(on, 0, 140, 5); }));
      coast = await frames(null, 1500);
      say('Night Drive, the road coasting after the flick', coast);
      await cmd({ shot: 'perf-night' });
      const sky = elOf(ids.SkyTouch).getBoundingClientRect();
      say('Night Drive, the pointer across the sky', await frames(async () => {
        for (let i = 0; i <= 30; i += 1) await cmd({ move: [sky.x + 40 + ((sky.width - 80) * i) / 30, sky.y + sky.height / 2] });
      }));
    }

    if (wanted('deep-zoom')) {
      await log('deep zoom');
      const ids = await open('deep-zoom');
      say('Deep Zoom, on the canvas as it opens', await frames(null, 2000));
      await wait(3000);
      say('Deep Zoom, on the canvas, settled', await frames(null, 2000));
      setPreviewModeEnabled(true);
      const trusted = await trust();
      await wait(3500);
      check('Deep Zoom: opened and played in Preview, its script trusted', elOf(ids.WheelTouch) && elOf(ids.Knob) && trusted, 'no wheel surface or knob, or no trust bar');
      say('Deep Zoom, in Preview at rest', await frames(null, 3000));
      // The wheel up dives (a notch is a forty-eighth of the way down), with the pointer left of the
      // middle, where the knob never is; then a turn of the knob at the bottom, and back up.
      const touch = elOf(ids.WheelTouch).getBoundingClientRect();
      await cmd({ move: [touch.x + touch.width * 0.3, touch.y + touch.height / 2] });
      say('Deep Zoom, the wheel turned up a notch at a time, all the way down', await frames(async () => {
        for (let i = 0; i < 48; i += 1) await cmd({ scroll: 'up' });
      }));
      say('Deep Zoom, settling at the bottom', await frames(null, 1500));
      await cmd({ shot: 'perf-deep' });
      say('Deep Zoom, the knob turned up by hand', await frames(async () => { await drag(centre(ids.Knob), 0, -160, 24); }));
      await cmd({ move: [touch.x + touch.width * 0.2, touch.y + touch.height / 2] });
      say('Deep Zoom, the wheel turned down, all the way back up', await frames(async () => {
        for (let i = 0; i < 48; i += 1) await cmd({ scroll: 'down' });
      }));
    }

    if (wanted('storm')) {
      // Built here at each number of drops, as the Showpieces build it (scripts/showpiecePanels.js).
      const { stormPanel, STORM_DROPS } = await imp('/scripts/showpiecePanels.js');
      const { serializePanel } = await imp('/src/CE_Application/stores/panelModel.js');
      const counts = (params.get('drops') ?? '50,150,300,500').split(',').map(Number).filter((n) => Number.isFinite(n) && n >= 0);
      for (const drops of counts) {
        await log(`storm ${drops}`);
        window.__PANELS[`storm-${drops}`] = serializePanel(stormPanel(drops));
        const ids = await open(`storm-${drops}`);
        setPreviewModeEnabled(true);
        const trusted = await trust();
        check(`Storm, ${drops} drops: opened and played in Preview, its script trusted`, elOf(ids.SkyTouch) && trusted, 'no sky, or no trust bar');
        // The storm rolls in by itself 3.3 s after the script starts, over eight seconds.
        await wait(3300);
        say(`Storm, ${drops} drops, rolling in by itself`, await frames(null, 8000));
        say(`Storm, ${drops} drops, standing`, await frames(null, 4000));
        if (drops === STORM_DROPS) await cmd({ shot: 'perf-storm' });
        const sky = elOf(ids.SkyTouch).getBoundingClientRect();
        say(`Storm, ${drops} drops, a hand sweeping the sky`, await frames(async () => {
          for (let pass = 0; pass < 2; pass += 1) {
            for (let i = 0; i <= 20; i += 1) {
              const f = pass ? 1 - i / 20 : i / 20;
              await cmd({ move: [sky.x + 40 + (sky.width - 80) * f, sky.y + sky.height * 0.4] });
            }
          }
        }));
        say(`Storm, ${drops} drops, three strikes`, await frames(async () => {
          for (const f of [0.25, 0.52, 0.78]) {
            const at = [sky.x + sky.width * f, sky.y + sky.height * 0.3];
            await cmd({ down: at });
            await cmd({ up: at });
            await wait(1500);
          }
        }));
      }
    }
  } catch (e) {
    error = String(e?.stack ?? e);
  }
  window.__report = { checks, notes, error };
  document.title = 'DONE';
})();
