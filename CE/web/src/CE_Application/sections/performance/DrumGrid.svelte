<script>
  /** A drum block: a row per drum, a cell per step. Press a cell to set or clear it, and drag
      along to do the same to the ones after it. */
  import { copySteps, changedSteps } from '../../utils/noteGrid.js';
  import { playingAt, playingStep } from '../../utils/songGrid.js';
  import { hostPlayhead } from '../../utils/playhead.js';
  import Playhead from './Playhead.svelte';

  let { pattern, clip = null, onedit = () => {}, onhear = () => {} } = $props();
  const lanes = $derived(pattern.lanes.filter((lane) => lane.type === 'drum'));
  let draft = $state(null);         // { laneId, steps, on } while painting, and until it is back
  const stepsOf = (lane) => (draft?.laneId === lane.laneId ? draft.steps : lane.steps);
  let painting = false;

  const indexAt = (event, lane) => {
    const r = event.currentTarget.getBoundingClientRect();
    return Math.max(0, Math.min(lane.stepCount - 1, Math.floor(((event.clientX - r.left) / r.width) * lane.stepCount)));
  };
  function paint(event, lane) {
    const steps = copySteps(draft.steps);
    steps[indexAt(event, lane)].active = draft.on;
    draft = { ...draft, steps };
  }
  function down(event, lane) {
    if (event.button !== 0) return;
    event.preventDefault();
    event.currentTarget.setPointerCapture?.(event.pointerId);
    const on = !lane.steps[indexAt(event, lane)].active;
    painting = true;
    draft = { laneId: lane.laneId, steps: copySteps(lane.steps), on };
    paint(event, lane);
    if (on) onhear(lane);
  }
  function up(event, lane) {
    if (!painting) return;
    painting = false;
    const edits = event.type === 'pointercancel' ? [] : changedSteps(lane.steps, draft.steps, false);
    if (edits.length) onedit(lane, edits);
    else draft = null;
  }
  $effect(() => { pattern.lanes; if (!painting) draft = null; });
</script>

<div class="drums" data-testid="drum-grid">
  {#each lanes as lane (lane.laneId)}
    {@const playing = playingStep(clip, lane, $hostPlayhead)}
    <button type="button" class="name" title="Hear it" onclick={() => onhear(lane)}>{lane.name || lane.drumNote}</button>
    <!-- svelte-ignore a11y_no_static_element_interactions -->
    <div class="row" onpointerdown={(e) => down(e, lane)} onpointermove={(e) => painting && paint(e, lane)}
         onpointerup={(e) => up(e, lane)} onpointercancel={(e) => up(e, lane)}>
      {#each stepsOf(lane) as step, i (i)}
        <i class:on={step.active} class:beat={i % lane.stepsPerBeat === 0} class:bar={i % (lane.stepsPerBeat * 4) === 0}
           class:playing={playing === i} style:--loud={0.45 + step.velocity / 230}></i>
      {/each}
    </div>
  {/each}
  <div class="line"><Playhead at={playingAt(clip, lanes[0], $hostPlayhead)} /></div>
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
  .row i.playing { box-shadow: inset 0 0 0 2px #b9e0ff; }
</style>
