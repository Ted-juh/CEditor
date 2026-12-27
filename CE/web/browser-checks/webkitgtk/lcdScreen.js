// lcdScreen.js — run in the editor's page by meterButtonParts.py (`lcdScreen.js` as its third
// argument), in WebKitGTK. A classic script, as meterButtonParts.js is. It holds the LCD's Screen
// effects (utils/lcdEffects.js) where lcdShowcase.mjs holds them in Chromium, on the showcase's own
// panels, and takes a picture of each, since what is drawn here is WebKit's to get right:
//
//   - Power: a screen coming up dark, a row of solid blocks, a VFD warming, a splash typed.
//   - The backlight: dimmed over the characters (a layer over the screen's own, z-index 2), and a
//     message's flash, a screen blend of the backlight's colour, as SAVE is clicked for real.
//   - Change: characters rolling in their cells (each clipped by its cell), flashing, retyped,
//     ghosting and decoding, as a script turns the knobs.
//   - Pages: a page wiped, slid, blanked and dissolved in, as a script turns the pages.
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
    /** Every `every` ms for `ms`, what each LCD shows, as lcdShowcase.mjs samples it. */
    const sample = (ids, ms, every = 30) => new Promise((resolve) => {
      const out = ids.map(() => []);
      const t0 = performance.now();
      const snap = () => {
        ids.forEach((id, i) => {
          const el = document.querySelector(inPreview(id));
          if (!el) return;
          const rows = [...el.querySelectorAll('.lcd-line')].map((line) => [...line.querySelectorAll('.lcd-cell')].map((cell) => {
            const chars = cell.querySelectorAll('.lcd-char');
            return chars.length ? chars[chars.length - 1].textContent : ' ';
          }).join(''));
          const dimLayer = el.querySelector('[data-lcd-dim]');
          const rolling = el.querySelector('.lcd-rolling');
          out[i].push({
            rows,
            fx: [...el.querySelectorAll('[data-lcd-fx]')].map((c) => c.dataset.lcdFx),
            dim: Number(dimLayer?.dataset.lcdDim ?? 0),
            dimZ: dimLayer ? getComputedStyle(dimLayer).zIndex : '',
            dimOpacity: dimLayer ? Number(getComputedStyle(dimLayer).opacity) : 0,
            flash: Number(el.querySelector('[data-lcd-flash]')?.dataset.lcdFlash ?? 0),
            blend: el.querySelector('[data-lcd-flash]') ? getComputedStyle(el.querySelector('[data-lcd-flash]')).mixBlendMode : '',
            // A rolling cell: clipped by its cell, its characters moved, not laid out further along.
            roll: rolling ? {
              overflow: getComputedStyle(rolling).overflow,
              moved: [...rolling.querySelectorAll('.lcd-char')].map((c) => getComputedStyle(c).transform !== 'none'),
              inCell: [...rolling.querySelectorAll('.lcd-char')].every((c) => Math.abs(c.getBoundingClientRect().left - rolling.getBoundingClientRect().left) < 2),
            } : null,
          });
        });
        if (performance.now() - t0 < ms) setTimeout(snap, every);
        else resolve(out);
      };
      snap();
    });
    const trust = async () => {
      for (let k = 0; k < 20; k += 1) {
        const button = [...document.querySelectorAll('button')].find((b) => b.textContent.includes('Enable scripts for this session'));
        if (button) { button.click(); await wait(600); return; }
        await wait(100);
      }
    };
    /** Opens a showcase panel and its scripts; Preview is the caller's to start. */
    const open = async (key) => {
      setPreviewModeEnabled(false);
      await wait(400);
      const panel = deserializePanel(window.__PANELS[key], `/tmp/${key}.conspire`, null);
      addPanel(panel);
      await wait(1500);
      await trust();
      return Object.fromEntries(panel.controls.map((c) => [c._children.Core.name, c._children.Core.id]));
    };
    const texts = (run) => run.map((s) => s.rows.join('|'));

    // --- Power, watched from before Preview opens ------------------------------------------------
    let ids = await open('lcd-power');
    const powering = sample([ids.PowerOn, ids.SelfTest, ids.WarmUp, ids.BootSplash], 3200, 30);
    setPreviewModeEnabled(true);
    await wait(250);
    await cmd({ shot: 'lcd-1-power-coming-up' });
    const power = (await powering).map((run) => run.filter((s) => s.rows.length));
    await cmd({ shot: 'lcd-2-power-up' });
    check('Power on: dark at first, over the characters, then the top row before the second',
      power[0].some((s) => s.dim > 0.5 && s.dimZ === '2') && power[0].some((s) => s.rows[0].trim() && !s.rows[1].trim()) && power[0].at(-1).dim === 0,
      JSON.stringify(power[0].slice(0, 4)));
    check('Self-test: a row of solid blocks, then the screen',
      power[1].some((s) => /^█{16}$/.test(s.rows[0])) && power[1].at(-1).rows[0].trim() === 'SYSTEM OK', texts(power[1]).slice(0, 3).join(' / '));
    check('Warm up: a 16-segment VFD dim, then full',
      power[2].length && power[2][0].dim > 0.3 && power[2].at(-1).dim === 0, power[2].map((s) => s.dim).slice(0, 8).join(' '));
    check('Boot splash: CE-1 typed and held, then the screen',
      power[3].some((s) => s.rows[0].trim() === 'CE-1' && s.rows[1].trim() === 'VERSION 2.0') && power[3].at(-1).rows[0].trim() === 'P01 INIT VOICE',
      [...new Set(texts(power[3]))].slice(0, 8).join(' / '));

    // --- A message: SAVE clicked for real --------------------------------------------------------
    const save = document.querySelector(inPreview(ids.Save)).getBoundingClientRect();
    const messaging = sample([ids.FlashOnMessage], 1400, 20);
    await cmd({ click: [save.x + save.width / 2, save.y + save.height / 2] });
    // At the first pulse's height: the backlight's colour blended over the screen.
    for (let k = 0; k < 40 && !(Number(document.querySelector(`${inPreview(ids.FlashOnMessage)} [data-lcd-flash]`)?.dataset.lcdFlash) > 0.6); k += 1) await wait(10);
    await cmd({ shot: 'lcd-3-message-flash' });
    const message = (await messaging)[0];
    const flashes = message.map((s) => s.flash);
    check('Flash on message: SAVE brings SAVED up and the backlight flashes, a screen blend',
      message.some((s) => s.rows[0].includes('SAVED')) && Math.max(...flashes) > 0.5 && message.some((s) => s.blend === 'screen'),
      JSON.stringify({ rows: [...new Set(texts(message))], flash: Math.max(...flashes) }));

    // --- Idle: nothing new since the panel opened -----------------------------------------------
    await wait(6500);
    const idle = (await sample([ids.DimWhenIdle], 2000, 200))[0];
    await cmd({ shot: 'lcd-4-idle-dimmed' });
    const last = idle.at(-1);
    check('Dim when idle: dimmed to 30% after ten seconds, the dark over the characters',
      Math.abs(last.dim - 0.7) < 0.05 && last.dimZ === '2' && Math.abs(last.dimOpacity - last.dim) < 0.02, JSON.stringify(last));

    // --- Change, as a script turns the knobs --------------------------------------------------------
    ids = await open('lcd-change');
    setPreviewModeEnabled(true);
    await wait(400);
    const watching = sample([ids.RollDigits, ids.FlashField, ids.TypeOver, ids.Ghosting, ids.Decode], 6500, 20);
    await wait(2600);
    await cmd({ shot: 'lcd-5-change' });
    const change = await watching;
    const kinds = (run) => new Set(run.flatMap((s) => s.fx));
    const rolls = change[0].map((s) => s.roll).filter(Boolean);
    check('Roll digits: only what changed rolls, each character moved inside its own cell, which clips it',
      kinds(change[0]).has('roll') && rolls.length && rolls.every((r) => r.overflow === 'hidden' && r.inCell && r.moved.some(Boolean)),
      JSON.stringify({ kinds: [...kinds(change[0])], roll: rolls[0] }));
    check('Flash field, Type over, Ghosting and Decode each play in the cells that changed',
      kinds(change[1]).has('flash') && kinds(change[2]).has('glyph') && kinds(change[3]).has('ghost') && change[4].some((s) => /[A-Z#%&*+=<>?]/.test(s.rows[1])),
      JSON.stringify(change.slice(1).map((run) => [...kinds(run)])));

    // --- Pages, as a script turns them ----------------------------------------------------------------
    ids = await open('lcd-pages');
    setPreviewModeEnabled(true);
    await wait(400);
    const paging = sample([ids.Wipe, ids.Slide, ids.Blank, ids.Dissolve], 6000, 16);
    await wait(2000);
    await cmd({ shot: 'lcd-6-pages' });
    const pages = await paging;
    const PAGE_ROWS = new Set(['MAIN       P01 >', 'OSC 1      SAW >', 'FILTER    LP24 >']);
    const between = (run) => run.filter((s) => !PAGE_ROWS.has(s.rows[0]) && s.rows[0].trim()).length;
    check('Pages: Wipe, Slide and Dissolve show a page coming in over the last; Blank blanks between',
      [pages[0], pages[1], pages[3]].every((run) => between(run) > 0) && pages[2].some((s) => s.rows.every((row) => !row.trim())),
      JSON.stringify([pages[0], pages[1], pages[3]].map(between)));
  } catch (e) {
    error = String(e && e.stack || e);
  }
  window.__report = { checks, error };
  document.title = 'DONE';
})();
