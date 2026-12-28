/**
 * The Components showcase's Step Sequencer panels (CE/panels/Components/Step Sequencer/,
 * scripts/componentPanels.js), opened as File > Open opens them and played in Preview. Each sequencer
 * wears one built-in preset (utils/stepSequencerPresets.js), and this holds what its caption promises,
 * read from what the drawing says (`data-seq-step`: the step it is on; `data-seq-demo`: walked by the
 * Demo) and from what it draws:
 *
 *   - Demo: each walks by itself, forward, out and back, at random; no note is sent while it does, a
 *     wired synth listening; Running plays for real and takes the playhead over; none of it on the
 *     editor's canvas.
 *   - Playhead: a line, rings, a glide between steps, a comet behind.
 *   - Trigger: a step as it plays flashes, pops, ripples, decays; its row's name lights.
 *   - Grid: beat lines flash, step one is marked and glows, a wash sweeps across, cells are as tall as
 *     they are hard.
 *   - Words: the step of how many, bar.beat.step counting on, the notes thrown up by name.
 *   - Edit: a click switches a step and it pops, a drag paints a run that stays outlined, and a
 *     sequencer made not Editable keeps its pattern.
 *   - Attention: the whole sequencer moves; Look here when its script plays it.
 *   - Reduced motion: nothing walks by itself.
 *
 *   node browser-checks/stepSequencerShowcase.mjs [screenshot-dir]
 */
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { boot } from './behaviourKit.mjs';

const SHOTS = process.argv[2] ?? '';
const kit = await boot({ width: 2100, height: 1100 });
const { page } = kit;
await page.clock.install();
const check = (name, fn) => { fn(); console.log(`  ok  ${name}`); };
const PANELS = new URL('../../panels/Components/Step Sequencer/', import.meta.url);
const shot = async (name) => { if (SHOTS) await page.screenshot({ path: join(SHOTS, `${name}.png`) }); };

/** Open a showcase panel as File > Open does; its controls' ids by name. Preview off. */
async function open(name, { seqs = {} } = {}) {
  await kit.preview(false);
  const path = new URL(`Step Sequencer ${name}.conspire`, PANELS);
  const text = readFileSync(path, 'utf8');
  const ids = await page.evaluate(async ({ text, path, seqs }) => {
    const { deserializePanel } = await window.__ceImport('/src/CE_Application/stores/panelModel.js');
    const { addPanel } = await window.__ceImport('/src/CE_Application/stores/panels.js');
    const panel = deserializePanel(text, path, null);
    for (const c of panel.controls) Object.assign(c._children.StepSequencer ?? {}, seqs[c._children.Core.name] ?? {});
    addPanel(panel);
    return Object.fromEntries(panel.controls.map((c) => [c._children.Core.name, c._children.Core.id]));
  }, { text, path: decodeURIComponent(path.pathname), seqs });
  await kit.settle(600);
  const trust = page.getByRole('button', { name: 'Enable scripts for this session' });
  if (await trust.count()) { await trust.first().click(); await kit.settle(500); }
  return ids;
}
const inPreview = (id) => `.preview-surface [data-control-id="${id}"]`;
const onCanvas = (id) => `.panel-surface:not(.preview-surface) [data-control-id="${id}"]`;

/**
 * Every `every` ms for `ms`, what each named sequencer draws. Asked for every frame (20 ms or less), it
 * snaps on each frame the page draws, not on a timer: a busy page runs a 16 ms timer late, 200 ms apart
 * under load here, and a state drawn for a frame or two between was not seen (2026-12-17).
 */
const sample = (ids, ms, every = 30, where = inPreview) => page.evaluate(({ sels, ms, every }) => new Promise((resolve) => {
  const out = sels.map(() => []);
  const t0 = performance.now();
  const snap = () => {
    sels.forEach((sel, i) => {
      const el = document.querySelector(sel);
      const svg = el?.querySelector('svg.seq');
      if (!svg) return;
      const all = (q) => [...svg.querySelectorAll(q)];
      const head = svg.querySelector('.seq-playhead');
      // Which cell an element is drawn over: its own x and y, the first of its parts that has them, or,
      // a shaped cell's light being a path, the translate that places it.
      const cellOf = (n) => {
        const at = n.hasAttribute('x') ? n : n.querySelector('[x]');
        return at ? `${at.getAttribute('x')},${at.getAttribute('y')}` : (n.getAttribute('transform') ?? '');
      };
      const num = (n, a) => Number(n?.getAttribute(a) ?? NaN);
      out[i].push({
        t: performance.now(),
        step: svg.dataset.seqStep === '' ? null : Number(svg.dataset.seqStep), demo: svg.dataset.seqDemo === '1',
        head: head ? { tag: head.tagName, x: head.tagName === 'line' ? num(head, 'x1') : num(head, 'x'), w: num(head, 'width') } : null,
        rings: all('rect.seq-playhead').length, comet: all('.seq-comet').map((r) => Number(r.getAttribute('opacity'))),
        flash: all('.seq-flash').length, pop: all('[data-seq-pop]').length,
        flashAt: all('.seq-flash').map(cellOf), popAt: all('[data-seq-pop]').map(cellOf), ripple: all('.seq-ripple').map((c) => num(c, 'r')),
        rowLit: all('.seq-row-lit').map((t) => t.textContent), beatFlash: all('.seq-beat-flash').length,
        downbeat: all('.seq-downbeat').length, downbeatGlow: all('.seq-downbeat-glow').length, sweep: all('.seq-sweep').length,
        heights: [...new Set(all('rect[rx="2"]').map((r) => Math.round(num(r, 'height'))))].length,
        count: svg.querySelector('.seq-step-count')?.textContent ?? '', bar: svg.querySelector('.seq-bar-beat')?.textContent ?? '',
        notes: all('.seq-note').map((t) => t.textContent), ghost: all('.seq-ghost').length, trail: all('.seq-trail').length,
        trailAt: all('.seq-trail').map((r) => { const b = r.getBoundingClientRect(); return `${Math.round(b.x)},${Math.round(b.y)}`; }),
        moving: el.getAnimations({ subtree: true }).filter((a) => a.playState === 'running').map((a) => a.animationName),
      });
    });
    if (performance.now() - t0 >= ms) resolve(out);
    else if (every <= 20) requestAnimationFrame(snap);
    else setTimeout(snap, every);
  };
  snap();
}), { sels: ids.map(where), ms, every });
/**
 * Sampled every frame for `ms`, and for as long again, up to four times more, until `seen(runs)`: a page
 * drawing a frame a step shows in `ms` only part of what a quiet one does.
 */
async function sampleUntil(ids, ms, seen, read = sample) {
  const runs = await read(ids, ms, 16);
  for (let more = 0; more < 4 && !seen(runs); more += 1) (await read(ids, ms, 16)).forEach((run, i) => runs[i].push(...run));
  return runs;
}
async function sampleOnClock(ids, duration, seen = () => true) {
  await page.clock.pauseAt(await page.evaluate(() => Date.now() + 1000));
  try {
    const read = async (controls, ms, interval) => {
      const recording = sample(controls, ms, interval);
      await page.clock.runFor(ms + 16);
      return recording;
    };
    return await sampleUntil(ids, duration, seen, read);
  } finally {
    await page.clock.resume();
  }
}
/**
 * Whether a run walked `cycle` (the steps in the order they come, round and round), a step every `per`
 * ms. The step drawn is read off the clock, so a page that draws nothing for longer than a step leaves
 * one out (2 4 5: 8x CPU throttling, 2026-12-19). One may be left out only there, where the time since the
 * frame before last is long enough to have passed it; drawn on time, the steps must come one by one.
 * The first sample is passed over: how long ago what it shows was drawn, nothing says.
 * '' when it did, else where it went wrong.
 */
function walked(run, cycle, per) {
  const seen = run.filter((s) => s.step !== null);
  let at = cycle.flatMap((step, i) => (step === seen[1]?.step ? [i] : []));
  if (!at.length) return 'no step of the walk seen';
  for (let i = 2; i < seen.length; i += 1) {
    if (seen[i].step === seen[i - 1].step) continue;
    const since = seen[i].t - seen[i - 2].t;
    const most = Math.max(1, Math.ceil(since / per));
    const next = new Set();
    for (const from of at) for (let d = 1; d <= most; d += 1) if (cycle[(from + d) % cycle.length] === seen[i].step) next.add((from + d) % cycle.length);
    if (!next.size) return `${seen[i - 1].step} to ${seen[i].step} in ${Math.round(since)} ms, of ${seen.map((s) => s.step).filter((s, j, a) => s !== a[j - 1]).join(' ')}`;
    at = [...next];
  }
  return '';
}
/**
 * Whether some cell is seen in a sample's `field` (the cells flashing, or popping) and later not. Cell
 * by cell, not by how many: a step every 140 ms and a pop of 280 overlap, so the count of cells popping
 * is nought for one frame in two steps, and a run sampled at the wrong moments never sees it.
 */
const comesAndGoes = (run, field) => run.some((s, i) => s[field].some((cell) => cell && run.slice(i + 1).some((later) => !later[field].includes(cell))));
const steps = (run) => new Set(run.map((s) => s.step).filter((s) => s !== null));
const pattern = (id) => page.evaluate(async (id) => {
  const { panels, activePanelId } = await window.__ceImport('/src/CE_Application/stores/panels.js');
  let list = []; let active = '';
  panels.subscribe((v) => { list = v; })();
  activePanelId.subscribe((v) => { active = v; })();
  const c = list.find((p) => p.id === active)?.controls.find((x) => x._children.Core.id === id);
  return Object.keys(c?._children.StepSequencer.pattern ?? {}).filter((k) => c._children.StepSequencer.pattern[k]?.on).sort();
}, id);
/** Where a step's cell is on the page: row `row` (0 at the top) of three, step `step` of sixteen. */
const cellAt = async (id, row, step) => {
  const b = await page.locator(inPreview(id)).first().boundingBox();
  const x0 = b.x + 6 + 64; const w = b.width - 6 - 64 - 6; const y0 = b.y + 6; const h = b.height - 12;
  return { x: x0 + (step + 0.5) * (w / 16), y: y0 + (row + 0.5) * (h / 3) };
};
const ONLY = String(process.env.SEQ_ONLY ?? '').split(',').filter(Boolean);
const want = (section) => !ONLY.length || ONLY.includes(section);

try {
  let ids = {};
  if (want('demo')) {
    ids = await open('Demo');
    const editing = await sample([ids.Run], 1500, 60, onCanvas);   // ten steps' time
    check('Nothing walks on the editor\'s canvas', () => {
      assert.ok(editing[0].length > 2 && editing[0].every((s) => s.step === null && !s.demo), JSON.stringify(editing[0][0]));
    });
    await kit.wire();
    await page.evaluate(() => {
      window.__backendEvents = [];
      const backend = window.__conspire__.backend;
      const keep = backend.emitEvent.bind(backend);
      backend.emitEvent = (name, payload) => { window.__backendEvents.push({ name, payload }); keep(name, payload); };
    });
    await kit.preview(true);
    await kit.settle(300);
    // A 112 BPM step lasts only 134 ms. Draw every frame on one clock,
    // including extra windows if Random has not visited ten cells yet.
    const walk = await sampleOnClock([ids.Run, ids.RunPingPong, ids.RunRandom], 3000,
      (runs) => runs.every((run) => steps(run).size >= 10));
    await shot('seq-1-demo');
    const quiet = await page.evaluate(() => window.__backendEvents.filter((e) => e.name === 'triggerRawMidiAction').length);
    check('Demo: each walks by itself in Preview', () => {
      for (const run of walk) assert.ok(steps(run).size >= 10 && run.every((s) => s.demo), `${steps(run).size} steps`);
    });
    check('Demo: forward in order, out and back, and at random never the same step twice', () => {
      const order = (run) => run.map((s) => s.step).filter((s, i, a) => s !== null && s !== a[i - 1]);
      const per = 60000 / 112 / 4;   // the panel's 112 BPM, four steps a beat
      const up = Array.from({ length: 16 }, (_, i) => i);
      assert.equal(walked(walk[0], up, per), '');
      assert.equal(walked(walk[1], [...up, ...up.slice(1, -1).reverse()], per), '');
      const pp = order(walk[1]);
      assert.ok(pp.some((s, i) => i > 1 && Math.sign(s - pp[i - 1]) !== Math.sign(pp[i - 1] - pp[i - 2])), pp.join(' '));
      const rnd = order(walk[2]);
      assert.ok(rnd.some((s, i) => i > 0 && Math.abs(s - rnd[i - 1]) > 1), rnd.join(' '));
    });
    check('Demo: no note is sent while it walks, a synth wired and listening', () => assert.equal(quiet, 0));
    await kit.set(ids.Run, { 'StepSequencer.running': true });
    await kit.settle(1500);
    const running = await sample([ids.Run], 600, 30);
    const sent = await page.evaluate(() => window.__backendEvents.filter((e) => e.name === 'triggerRawMidiAction').length);
    await kit.set(ids.Run, { 'StepSequencer.running': false });
    check('Demo: Running plays for real, sends its notes, and takes the playhead over', () => {
      assert.ok(sent > 0, 'notes sent');
      assert.ok(running[0].every((s) => !s.demo) && steps(running[0]).size >= 3, JSON.stringify(running[0].slice(-2)));
    });
  }

  if (want('playhead')) {
    ids = await open('Playhead');
    await kit.preview(true);
    await kit.settle(400);
    // Drawn between columns: not a whole number of columns (the head is one wide) from where it was first seen.
    const between = (samples) => {
      const heads = samples.map((s) => s.head).filter(Boolean);
      return heads.filter((h) => { const cols = (h.x - heads[0].x) / h.w; return Math.abs(cols - Math.round(cols)) > 0.02; }).length;
    };
    const fading = (samples) => samples.filter((s) => s.comet.length >= 2);
    // The 84 ms glide can pass between real frames. Draw every frame at
    // the panel's original tempo so a jumping head cannot pass as a glide.
    const run = await sampleOnClock([ids.Line, ids.Glide, ids.Comet, ids.Ring], 2000, (runs) => fading(runs[2]).length > 10);
    await shot('seq-2-playhead');
    check('Playhead: a line marks the step, and rings outline its cells, one a row', () => {
      assert.ok(run[0].every((s) => s.head?.tag === 'line'), JSON.stringify(run[0][3]));
      assert.ok(run[3].every((s) => s.rings === 3), JSON.stringify(run[3][3]));
    });
    check('Playhead: it glides between steps (drawn between columns), and leaves a fading comet', () => {
      const xs = new Set(run[1].map((s) => s.head?.x).filter(Number.isFinite).map((x) => Math.round(x)));
      // Half again as many places as steps, where the page drew three frames a step or more to see them
      // in. A busy page draws fewer, and shows hardly more places than steps: there it has to have been
      // seen between two columns, where a head that jumps never is.
      const perStep = run[1].length / Math.max(1, run[1].filter((s, i, a) => i > 0 && s.step !== a[i - 1].step).length);
      const busy = perStep < 3;
      const off = between(run[1]);
      if (busy) console.log(`  ..  Glide: ${perStep.toFixed(1)} frames a step; held to being seen between columns (${off} times)`);
      assert.ok(off > 0 && (busy || xs.size > steps(run[1]).size * 1.5), `${xs.size} places for ${steps(run[1]).size} steps, ${off} between columns, ${perStep.toFixed(1)} frames a step`);
      const tail = fading(run[2]);
      assert.ok(tail.length > 10 && tail.some((s) => Math.max(...s.comet) > 2 * Math.min(...s.comet)), JSON.stringify(run[2][5]?.comet));
    });
  }

  if (want('trigger')) {
    ids = await open('Trigger');
    await kit.preview(true);
    await kit.settle(400);
    const run = await sampleUntil([ids.Flash, ids.Pop, ids.Ripple, ids.Decay, ids.RowLight], 2500,
      (runs) => comesAndGoes(runs[0], 'flashAt') && comesAndGoes(runs[1], 'popAt') && runs[3].some((s) => s.flash > 0));
    await shot('seq-3-trigger');
    check('Trigger: lit cells flash and pop as their step plays, and decay over the gate', () => {
      assert.ok(comesAndGoes(run[0], 'flashAt'), 'flash comes and goes');
      assert.ok(comesAndGoes(run[1], 'popAt'), 'pop comes and goes');
      assert.ok(run[3].some((s) => s.flash > 0), 'decay');
    });
    check('Trigger: a ring spreads from each lit cell; the rows that play light their names', () => {
      // Every ring drawn, not the largest of each frame: rings overlap, a new one every step and each
      // lasting four, so the largest in a frame is always one well spread, and on a busy page (Windows,
      // 2026-12-19) the largest ranged 27 to 31 over the whole run. A ring just started is small.
      const frames = run[2].filter((s) => s.ripple.length);
      const radii = frames.flatMap((s) => s.ripple);
      assert.ok(frames.length > 5 && Math.max(...radii) > Math.min(...radii) + 4, `${frames.length} frames, rings ${Math.min(...radii).toFixed(1)} to ${Math.max(...radii).toFixed(1)}`);
      assert.deepEqual([...new Set(run[4].flatMap((s) => s.rowLit))].sort(), ['Hat', 'Kick', 'Snare']);
    });
  }

  if (want('grid')) {
    ids = await open('Grid');
    await kit.preview(true);
    await kit.settle(400);
    // A busy frame can skip the glow at the start of the cycle. Step through
    // the same 3500 ms once, with the grid and sampler on the same clock.
    const run = await sampleOnClock([ids.BeatFlash, ids.Downbeat, ids.CycleSweep, ids.VelocityHeight], 3500);
    await shot('seq-4-grid');
    check('Grid: beat lines flash as they are reached; step one is marked and glows as it comes round', () => {
      assert.ok(run[0].some((s) => s.beatFlash > 0) && run[0].some((s) => s.beatFlash === 0));
      assert.ok(run[1].every((s) => s.downbeat === 1), 'step one stays marked');
      assert.ok(run[1].some((s) => s.downbeatGlow === 1), 'step one glows');
      assert.ok(run[1].some((s) => s.downbeatGlow === 0), 'the glow fades');
    });
    check('Grid: a wash sweeps across as it comes round; each lit cell as tall as it is hard', () => {
      assert.ok(run[2].some((s) => s.sweep === 1) && run[2].some((s) => s.sweep === 0));
      assert.ok(run[3][0].heights > 5, `${run[3][0].heights} heights`);
    });
  }

  if (want('words')) {
    ids = await open('Words');
    await kit.preview(true);
    await kit.settle(400);
    const run = await sample([ids.StepCount, ids.NotesThrown, ids.BarAndBeat], 4000, 30);
    await shot('seq-5-words');
    check('Words: the step of how many; bar.beat.step counting on into the next bar', () => {
      const counts = new Set(run[0].map((s) => s.count));
      assert.ok(counts.size >= 10 && [...counts].every((c) => /^\d+ \/ 16$/.test(c)), [...counts].join(', '));
      const bars = run[2].map((s) => s.bar).filter(Boolean);
      assert.ok(bars.every((b) => /^\d+\.[1-4]\.[1-4]$/.test(b)) && new Set(bars.map((b) => b.split('.')[0])).size >= 2, bars.slice(-3).join(' '));
    });
    check('Words: the notes it plays thrown up by name', () => {
      assert.deepEqual([...new Set(run[1].flatMap((s) => s.notes))].sort(), ['C2', 'C3', 'G2']);
    });
  }

  if (want('edit')) {
    ids = await open('Edit', { seqs: { PaintTrail: { demo: false } } });
    await kit.preview(true);
    await kit.settle(400);
    const before = await pattern(ids.StepPop);
    const at = await cellAt(ids.StepPop, 1, 2);
    const popping = sample([ids.StepPop], 500, 16);
    await page.mouse.click(at.x, at.y);
    const popped = (await popping)[0];
    const afterClick = await pattern(ids.StepPop);
    check('Edit: a click switches a step, and it pops', () => {
      assert.deepEqual(afterClick.filter((k) => !before.includes(k)), ['t1:2']);
      assert.ok(popped.some((s) => s.pop > 0), 'popped');
    });
    const off = sample([ids.StepPop], 500, 16);
    await page.mouse.click(at.x, at.y);
    const shrinking = (await off)[0];
    check('Edit: clicked again it goes off, shrinking away', () => {
      assert.ok(shrinking.some((s) => s.ghost > 0));
    });
    const from = await cellAt(ids.PaintTrail, 1, 5);
    const to = await cellAt(ids.PaintTrail, 1, 11);
    // Long enough for the drag however long its ten moves take, and its outlines after: sampled for
    // 900 ms, a drag on a busy page was still painting when the sampling stopped (CI, 2026-12-10 and 16).
    const painting = sample([ids.PaintTrail], 2400, 20);
    await page.mouse.move(from.x, from.y);
    await page.mouse.down();
    await page.mouse.move(to.x, to.y, { steps: 10 });
    await page.mouse.up();
    const trail = (await painting)[0];
    const painted = await pattern(ids.PaintTrail);
    await shot('seq-6-edit');
    check('Edit: a drag paints a run of steps, which stays outlined a moment', () => {
      for (const step of [5, 6, 7, 8, 9, 10, 11]) assert.ok(painted.includes(`t1:${step}`), `t1:${step}`);
      // Each cell painted stays outlined PAINT_TRAIL_MS (650 ms), so how many are outlined at once is how
      // many the hand crossed in that time: five and more here, three on a busy runner whose ten moves
      // took longer (CI, 2026-12-10). Held: the cells outlined in the run are the run painted, and more
      // than one is outlined at a time, so an outline stays as the hand moves on.
      const outlined = new Set(trail.flatMap((s) => s.trailAt));
      assert.ok(outlined.size >= 5, `${outlined.size} outlined in the run`);
      assert.ok(Math.max(...trail.map((s) => s.trail)) >= 2, `${Math.max(...trail.map((s) => s.trail))} outlined at once`);
    });
    await kit.set(ids.StepPop, { 'StepSequencer.editable': false });
    const kept = await pattern(ids.StepPop);
    await page.mouse.click(at.x, at.y);
    await kit.settle(200);
    check('Edit: a sequencer made not Editable keeps its pattern', async () => {});
    assert.deepEqual(await pattern(ids.StepPop), kept);
  }

  if (want('attention')) {
    ids = await open('Attention');
    await kit.preview(true);
    const attention = await sample([ids.Pulse, ids.Breathe, ids.LookHere], 5200, 100);
    check('Attention: Pulse and Breathe move the whole sequencer; Look here when its script plays it', () => {
      for (const run of attention) assert.ok(run.some((s) => s.moving.length), JSON.stringify(run.at(-1)));
      assert.ok(attention.every((run) => run.every((s) => s.step === null)), 'they stand still');
    });
  }

  if (want('reduced')) {
    await page.emulateMedia({ reducedMotion: 'reduce' });
    ids = await open('Playhead');
    await kit.preview(true);
    const still = await sample([ids.Line, ids.Comet], 1500, 60);
    check('Reduced motion: nothing walks by itself', () => {
      for (const run of still) assert.ok(run.every((s) => s.step === null), JSON.stringify(run[0]));
    });
    await page.emulateMedia({ reducedMotion: 'no-preference' });
  }

  assert.deepEqual(kit.failures, [], 'no page errors');
  console.log('stepSequencerShowcase: all checks passed');
} finally {
  await kit.close();
}
