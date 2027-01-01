<script>
  /** A drum block: a row per drum, a cell per step. Press a cell to set or clear it, and drag
      along to do the same to the ones after it. Select (or Shift) draws a box round steps. */
  import { changedSteps, copySteps, FIELDS } from '../../utils/noteGrid.js';
  import { playingAt, playingStep } from '../../utils/songGrid.js';
  import { hostPlayhead } from '../../utils/playhead.js';
  import { NotePicks, picking } from '../../utils/notePicks.svelte.js';
  import PickTool from '../../components/controls/PickTool.svelte';
  import Playhead from './Playhead.svelte';

  let { pattern, clip = null, onedit = () => {}, onhear = () => {} } = $props();
  const lanes = $derived(pattern.lanes.filter((lane) => lane.type === 'drum'));
  let draft = $state(null);         // every lane's steps, while a drag lasts and until the change is back
  const steps = $derived(draft ?? lanes.map((lane) => lane.steps));
  let painting = null;              // { row, on, from }
  let area = $state(null);

  // A picked step is a note whose pitch is its row.
  const picks = new NotePicks({
    kind: 'drums', id: () => pattern.patternId, base: () => steps, show: (next) => (draft = next), send,
    notes: () => steps.flatMap((own, row) => own.flatMap((step, index) => (step.active ? [{ index, pitch: row, length: 1, step, drum: lanes[row].drumNote }] : []))),
    fits: (n) => n.pitch >= 0 && n.pitch < lanes.length && n.index >= 0 && n.index < lanes[n.pitch].stepCount,
    perBeat: (row) => lanes[row]?.stepsPerBeat ?? 4, row: (row) => row, rise: (up) => -up,
    x: (n) => [n.index / lanes[n.pitch].stepCount, (n.index + 1) / lanes[n.pitch].stepCount],
    // In another block the same drum can be on another row.
    at: (n) => ({ ...n, pitch: lanes[n.pitch]?.drumNote === n.drum ? n.pitch : lanes.findIndex((lane) => lane.drumNote === n.drum) }),
    build: (from, remove, put) => {
      const next = from.map(copySteps);
      for (const n of remove) next[n.pitch][n.index].active = false;
      for (const n of put) {
        const { note: _, ...fields } = Object.fromEntries(FIELDS.filter((f) => n.step[f] !== undefined).map((f) => [f, n.step[f]]));
        Object.assign(next[n.pitch][n.index], fields, { active: true });
      }
      return next;
    },
    hear: (some) => onhear(lanes[some[0].pitch]),
  });
  $effect(() => picks.register());
  const patternId = $derived(pattern.patternId);      // an id, so an edit keeps what is selected
  $effect(() => { patternId; picks.clear(); });

  const changes = (from, next) => next.map((own, row) => ({ laneId: lanes[row].laneId, steps: changedSteps(from[row], own, false) })).filter((lane) => lane.steps.length);
  let settle;
  function send(next, from = steps) {
    const edits = changes(from, next);
    draft = next;
    if (edits.length) onedit(edits);
    clearTimeout(settle);
    settle = setTimeout(() => { if (!painting && !picks.dragging) draft = null; }, 1500);      // refused: show what is there
  }
  $effect(() => { const now = lanes.map((lane) => lane.steps); if (draft && !painting && !picks.dragging && (draft.length !== now.length || !changes(now, draft).length)) draft = null; });
  $effect(() => () => clearTimeout(settle));

  function at(event, row) {
    const r = area.getBoundingClientRect(), x = (event.clientX - r.left) / r.width;
    const level = ((event.clientY - r.top) / r.height) * lanes.length;
    const column = x * lanes[row].stepCount;
    return { x, column, row: level, pitch: Math.max(0, Math.min(lanes.length - 1, Math.floor(level))), index: Math.max(0, Math.min(lanes[row].stepCount - 1, Math.floor(column))) };
  }
  function paint(event) {
    const { index } = at(event, painting.row);
    const next = [...draft];
    next[painting.row] = copySteps(next[painting.row]);
    next[painting.row][index].active = painting.on;
    draft = next;
  }
  function down(event, row) {
    if (event.button !== 0) return;
    event.preventDefault();
    event.currentTarget.setPointerCapture?.(event.pointerId);
    area.parentElement.focus({ preventScroll: true });      // the keys are for these steps now
    const p = { ...at(event, row), pitch: row };
    const on = !steps[row][p.index].active;
    if (picks.down(event, p, on ? null : { index: p.index, pitch: row, length: 1 })) return;
    painting = { row, on, from: steps };
    draft = steps;
    paint(event);
    if (on) onhear(lanes[row]);
  }
  function move(event, row) { if (!picks.move(event, at(event, row)) && painting) paint(event); }
  function up(event) {
    if (picks.up(event) || !painting) return;
    const { from } = painting;
    painting = null;
    if (event.type === 'pointercancel') draft = null;
    else send(draft, from);
  }
</script>

<div class="tools">
  <PickTool />
  <span class="help">{picking.notice || (picks.count
    ? `${picks.count} selected · drag or arrow keys move · Ctrl+C, X, V · Ctrl+D repeats · Delete`
    : picking.tool === 'select' ? 'Drag a box round steps · click an empty place to paste there' : 'Click or drag to set or clear · Shift+drag selects')}</span>
</div>
<!-- svelte-ignore a11y_no_noninteractive_tabindex, a11y_no_noninteractive_element_interactions -->
<div class="drums" role="group" aria-label="Drum steps" data-testid="drum-grid" tabindex="0" onkeydown={(e) => picks.key(e)}>
  {#each lanes as lane, row (lane.laneId)}
    {@const playing = playingStep(clip, lane, $hostPlayhead)}
    <button type="button" class="name" title="Hear it" onclick={() => onhear(lane)}>{lane.name || lane.drumNote}</button>
    <!-- svelte-ignore a11y_no_static_element_interactions -->
    <div class="row" class:select={picking.tool === 'select'} onpointerdown={(e) => down(e, row)} onpointermove={(e) => move(e, row)} onpointerup={up} onpointercancel={up}>
      {#each steps[row] ?? [] as step, i (i)}
        <i class:on={step.active} class:beat={i % lane.stepsPerBeat === 0} class:bar={i % (lane.stepsPerBeat * 4) === 0}
           class:picked={step.active && picks.has({ index: i, pitch: row })} class:spot={picks.spot === i && !picks.keys.length}
           class:playing={playing === i} style:--loud={0.45 + step.velocity / 230}></i>
      {/each}
    </div>
  {/each}
  <div class="line" bind:this={area}>
    {#if picks.box}<b class="pick-box" style:left={`${picks.box.x0 * 100}%`} style:width={`${(picks.box.x1 - picks.box.x0) * 100}%`} style:top={`${(picks.box.y0 / lanes.length) * 100}%`} style:height={`${((picks.box.y1 - picks.box.y0) / lanes.length) * 100}%`}></b>{/if}
    <Playhead at={playingAt(clip, lanes[0], $hostPlayhead)} />
  </div>
</div>

<style>
  .line { position: absolute; inset: 0 0 0 118px; pointer-events: none; }
  .drums { position: relative; display: grid; grid-template-columns: 110px minmax(0, 1fr); gap: 4px 8px; user-select: none; }
  .name { height: 32px; padding: 0 8px; text-align: left; font-size: 13px; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .row { display: flex; gap: 2px; touch-action: none; cursor: pointer; }
  .row i { flex: 1; min-width: 0; border-radius: 3px; background: var(--skin-card, #1b2127); box-shadow: inset 0 0 0 1px #2c353e; }
  .row i.beat { background: #26303a; }
  .row i.bar:not(:first-child) { margin-left: 4px; }
  .row i.on { background: color-mix(in srgb, var(--skin-bar, #d7863b) calc(var(--loud) * 100%), #2a2017); box-shadow: none; }
  .row i.picked { background: #fff; box-shadow: 0 0 0 2px #79b9ee; }
  .row i.spot { box-shadow: inset 0 0 0 1px #79b9ee; }
  .row.select { cursor: default; }
  .drums:focus-visible { outline: 0; }
  .tools { display: flex; align-items: center; gap: 12px; margin: 4px 0 10px; font-size: 13px; }
  .help { color: var(--skin-label, #98a4ae); }
  .pick-box { position: absolute; border: 2px dashed #79b9ee; background: rgb(121 185 238 / .13); }
  .row i.playing { box-shadow: inset 0 0 0 2px #b9e0ff; }
</style>
