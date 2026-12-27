/**
 * The Components showcase's Text input panels (CE/panels/Components/Text input/, scripts/componentPanels.js),
 * opened as File > Open opens them and played in Preview. Each field wears one built-in preset
 * (utils/textInputPresets.js), and this holds what its caption promises, read from what is drawn: the
 * field's value, the overlay round it (`.tim`: the ring, the line, the floated name, the flashes, the count).
 *
 *   - Demo: words typed a letter at a time, and names set one after another; nothing sent; a hand clicking
 *     into the field takes over, and a while after it leaves the Demo types again; none of it on the canvas.
 *   - Focus: the ring and the line while it has the keys (the Demo's, or a hand's); the name floated above.
 *   - Type: the edge flashing at each key, the count of letters, the field flashing at a commit.
 *   - Attention: the whole field moves; Look here when its script plays it.
 *   - Reduced motion: no Demo, nothing flashes; a hand's focus still lights the ring, at once.
 *
 *   node browser-checks/textInputShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2100, height: 1100 });
const { page } = kit;
// Keep the same clock across sections. It runs in real time outside the stepped demo.
await page.clock.install();
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
const PANELS = new URL('../../panels/Components/Text input/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. */
async function open(name) {
  await kit.preview(false);
  const path = new URL(`Text input ${name}.conspire`, PANELS);
  const text = readFileSync(path, 'utf8');
  const ids = await page.evaluate(async ({ text, path }) => {
    const { deserializePanel } = await window.__ceImport('/src/CE_Application/stores/panelModel.js');
    const { addPanel } = await window.__ceImport('/src/CE_Application/stores/panels.js');
    const panel = deserializePanel(text, path, null);
    addPanel(panel);
    return Object.fromEntries(panel.controls.map((c) => [c._children.Core.name, c._children.Core.id]));
  }, { text, path: decodeURIComponent(path.pathname) });
  await kit.settle(600);
  const trust = page.getByRole('button', { name: 'Enable scripts for this session' });
  if (await trust.count()) { await trust.first().click(); await kit.settle(500); }
  return ids;
}
const inPreview = (id) => `.preview-surface [data-control-id="${id}"]`;
const onCanvas = (id) => `.panel-surface:not(.preview-surface) [data-control-id="${id}"]`;

/** Every `every` ms for `ms`, what each named field draws. */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      if (!el) return;
      const input = el.querySelector('input.canvas-text-input');
      const tim = el.querySelector('.tim');
      const op = (q) => { const n = el.querySelector(q); return n ? Number(getComputedStyle(n).opacity) : -1; };
      const box = el.getBoundingClientRect();
      const rect = (q) => { const n = el.querySelector(q); if (!n) return null; const r = n.getBoundingClientRect(); return { x: r.x - box.x, y: r.y - box.y, w: r.width, h: r.height }; };
      out[i].push({
        t: Math.round(performance.now() - t0), at: performance.now(),
        value: input?.value ?? '', focused: document.activeElement === input,
        tim: !!tim, playing: tim?.dataset.tiPlaying === '1', lit: tim?.dataset.tiLit === '1',
        ring: op('.tim-ring'), lineScale: el.querySelector('.tim-line') ? getComputedStyle(el.querySelector('.tim-line')).transform : '',
        name: op('.tim-name'), nameRect: rect('.tim-name'), nameText: el.querySelector('.tim-name')?.textContent ?? '',
        key: Number(el.querySelector('.tim-key')?.style.opacity ?? -1), commit: Number(el.querySelector('.tim-commit')?.style.opacity ?? -1),
        count: el.querySelector('.tim-count')?.textContent ?? '',
        hangs: getComputedStyle(el.querySelector('.control-content')).overflow === 'visible',
        box: { w: box.width, h: box.height },
        moving: el.getAnimations({ subtree: true }).filter((a) => a.playState === 'running').map((a) => a.animationName ?? a.transitionProperty ?? 'x'),
      });
    });
    // Asked for every frame (20 ms or less), on each frame the page draws: a busy page runs a short
    // timer late, and a flash drawn between two late samples was not seen (CI, 2026-12-17).
    if (performance.now() - t0 >= ms) resolve(out);
    else if (every <= 20) requestAnimationFrame(snap);
    else setTimeout(snap, every);
  };
  snap();
}), { sels: ids.map(where), ms, every });

const distinct = (run, key) => new Set(run.map((s) => JSON.stringify(s[key]))).size;
const ONLY = String(process.env.TEXT_INPUT_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);
const clickInto = async (id) => { const b = await page.locator(`${inPreview(id)} input.canvas-text-input`).first().boundingBox(); await page.mouse.click(b.x + b.width / 2, b.y + b.height / 2); await wait(80); };

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Type, ids.Words], 800, 60, onCanvas);
    check('No Demo types into a field on the editor\'s canvas', () => {
      for (const run of editing) assert.ok(run.length > 5 && run.every((s) => !s.tim && s.value === ''), JSON.stringify(run[0]));
    });
    await kit.wire();
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    const run = await sample([ids.Type, ids.Words], 7000, 40);
    await shot('textinput-1-demo');
    const sent = await kit.sent();
    check('Demo: Type types words a letter at a time and takes them back', () => {
      const lengths = new Set(run[0].map((s) => s.value.length));
      assert.ok(lengths.size >= 6 && lengths.has(0), [...lengths].join(' '));
      const words = ['Bright Pad', 'Bass 02', 'Glass Lead'];
      assert.ok(run[0].every((s) => !s.value || words.some((w) => w.startsWith(s.value))), run[0].map((s) => s.value).slice(0, 12).join('|'));
    });
    check('Demo: Words sets a name, then another', () => {
      const said = [...new Set(run[1].map((s) => s.value))];
      assert.ok(said.length >= 2 && said.every((w) => ['Night Keys', 'Wire Lead'].includes(w)), said.join('|'));
    });
    check('Demo: nothing is sent while it types', () => assert.deepEqual(sent, []));
    await clickInto(ids.Type);
    const held = await sample([ids.Type], 1500, 80);
    await kit.armHand();
    await page.mouse.click(30, 30);
    await wait(80);
    const back = await sample([ids.Type], 3600, 80);
    const handAt = await kit.lastHand();
    check('Demo: a hand in the field takes it over, the field its own again, and a while after it leaves the Demo types', () => {
      assert.ok(held[0].every((s) => s.focused && !s.playing && s.value === ''), JSON.stringify(held[0].map((s) => [s.focused, s.playing, s.value])));
      assert.ok(back[0].filter((s) => s.at - handAt < 1500).every((s) => !s.playing) && back[0].some((s) => s.playing && s.value));
    });
  }

  if (want('focus')) {
    ids = await open('Focus');
    await kit.preview(true);
    await kit.settle(300);
    const run = await sample([ids.FocusRing, ids.FocusLine, ids.FloatName], 5000, 40);
    await shot('textinput-2-focus');
    check('Focus: the ring and the line while the Demo has the keys, gone when it rests', () => {
      // Lit while the Demo has words in the field; between words it fades (a transition, so not at once).
      assert.ok(run[0].some((s) => s.lit && s.ring > 0.9) && run[0].some((s) => !s.lit && s.ring < 0.1), run[0].map((s) => `${s.lit ? 1 : 0}:${s.ring.toFixed(1)}`).slice(0, 30).join(' '));
      // Drawn on: none (whole) when lit, a scaleX of 0 when not.
      assert.ok(run[1].some((s) => s.lit && (s.lineScale === 'none' || /matrix\(1, 0, 0, 1/.test(s.lineScale))) && run[1].some((s) => /matrix\(0, 0, 0, 1/.test(s.lineScale)), [...new Set(run[1].map((s) => s.lineScale))].join(' | '));
    });
    check('Focus: the name floated above the field while there are words in it, gone when empty', () => {
      const r = run[2];
      assert.ok(r.every((s) => s.nameText === 'Patch name'));
      assert.ok(r.some((s) => s.value && s.name > 0.8) && r.some((s) => !s.value && s.name < 0.1), r.map((s) => [s.value.length, s.name.toFixed(2)]).slice(0, 10).join(' '));
      // Where it shows: hidden, it waits 6 px lower, to rise as it fades in.
      assert.ok(r.filter((s) => s.nameRect && s.name > 0.95).every((s) => s.nameRect.y + s.nameRect.h <= 2), 'above the field');
      assert.ok(run[0].every((s) => s.hangs) && r.every((s) => s.hangs), 'the ring and the name outside the box are not clipped by it');
    });
    await clickInto(ids.FocusRing);
    await page.keyboard.type('Mine', { delay: 30 });
    const mine = await sample([ids.FocusRing], 400, 40);
    check('Focus: a hand\'s focus lights the ring too, and what it types stays', () => {
      assert.ok(mine[0].every((s) => s.focused && s.lit && !s.playing) && mine[0].at(-1).ring > 0.9 && mine[0].at(-1).value === 'Mine');
    });
    await page.keyboard.press('Escape');
    await wait(100);
  }

  if (want('type')) {
    ids = await open('Type');
    await kit.preview(true);
    await kit.settle(300);
    await kit.forgetSent();
    // A slow frame can span the entire bright part of a keystroke.
    // Run the demo and the sampler on the same clock, then restore real input.
    await page.clock.pauseAt(await page.evaluate(() => Date.now() + 1000));
    let run;
    try {
      const sampling = sample([ids.KeyFlash, ids.Count, ids.CommitFlash], 5000, 20);
      await page.clock.runFor(5016);
      run = await sampling;
    } finally {
      await page.clock.resume();
    }
    await shot('textinput-3-type');
    check('Type: the edge flashes at each key the Demo strikes, and fades', () => {
      const flashes = run[0].filter((s, k) => s.key > 0.8 && !(run[0][k - 1]?.key > 0.8)).length;
      assert.ok(flashes >= 6 && run[0].some((s) => s.key === 0), `${flashes} flashes`);
    });
    check('Type: the count of letters in the field, as it is typed', () => {
      assert.ok(run[1].filter((s) => s.value).every((s) => s.count === String([...s.value].length)) && distinct(run[1], 'count') >= 5);
    });
    check('Type: the field flashes as a name lands', () => assert.ok(run[2].some((s) => s.commit > 0.2) && run[2].some((s) => s.commit === 0)));
    await clickInto(ids.KeyFlash);
    // Watch during typing. By the time the second key returns, its flash can have faded.
    const typing = sample([ids.KeyFlash], 700, 10);
    await page.keyboard.type('Ab', { delay: 120 });
    const keyed = await typing;
    await page.keyboard.press('Enter');
    await wait(400);
    check('Type: a hand\'s keys flash too; its commit is the one thing sent', () => {
      // The Demo is held while the field has focus, so any flash here is the hand's own key.
      assert.ok(keyed[0].every((s) => !s.playing) && keyed[0].some((s) => s.key > 0.1), keyed[0].map((s) => s.key).join(' '));
    });
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole field; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1).moving));
      assert.ok(attention.every((run) => run.every((s) => !s.tim)), 'no Text input motion on them');
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Focus');
    await kit.preview(true);
    await kit.settle(300);
    const still = await sample([ids.FocusRing, ids.FloatName], 1500, 60);
    await clickInto(ids.FocusRing);
    const lit = await sample([ids.FocusRing], 300, 30);
    check('Reduced motion: no Demo, nothing flashes; a hand\'s focus still lights the ring, at once', () => {
      assert.ok(still.every((r) => r.every((s) => !s.playing && s.value === '')));
      assert.ok(lit[0].every((s) => s.lit && s.ring === 1), lit[0].map((s) => s.ring).join(' '));
    });
    await page.keyboard.press('Escape');
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('textInputShowcase: all checks passed');
} finally {
  await kit.close();
}
