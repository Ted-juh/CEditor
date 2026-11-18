<script>
  import { hostState, addMidiLfo, addEnvelope, addRandomModulator } from '../stores/instrumentHost.js';
  import { modulationDrag, modulationSources } from '../stores/modulationDrag.js';
  let sources = $derived(modulationSources($hostState.rack));
  function start(event, source) {
    event.dataTransfer.setData('application/x-hostage-modulation', source.label);
    event.dataTransfer.effectAllowed = 'copy';
    modulationDrag.set(source);
  }
</script>
<div class="sources" role="group" aria-label="Modulation sources">
  <span>Modulate</span>
  {#each sources as source (source.sourceId || source.sourceType)}
    <button type="button" disabled={$hostState.stageLocked} draggable={!$hostState.stageLocked} title={'Drag ' + source.label + ' to a parameter'}
      ondragstart={event => start(event, source)} ondragend={() => modulationDrag.set(null)}>{source.label}</button>
  {/each}
  <button type="button" disabled={$hostState.stageLocked} onclick={() => addMidiLfo()}>+ LFO</button>
  <button type="button" disabled={$hostState.stageLocked} onclick={() => addEnvelope()}>+ Envelope</button>
  <button type="button" disabled={$hostState.stageLocked} onclick={() => addRandomModulator()}>+ Random</button>
</div>
<style>
  .sources { display: flex; align-items: center; flex-wrap: wrap; gap: 4px; margin: 4px 0; }
  .sources span { color: var(--text-muted, #9baab7); margin-right: 4px; }
  .sources button[draggable] { cursor: grab; }
</style>
