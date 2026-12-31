<script>
  /**
   * A plug-in's own settings in the dock: the starred ones first, then the ones last moved in
   * its window, then its first ones, three rows of them at most. All of them are in Params.
   */
  import { untrack } from 'svelte';
  import ParameterCell from './ParameterCell.svelte';
  import { dockParameterIds } from '../../utils/chainView.js';
  import { hostParameters } from '../../stores/instrumentHost.js';

  let { targetId, name = 'This plug-in', onstart = () => {}, onend = () => {} } = $props();

  let ready = $derived($hostParameters.partId === targetId);
  let shown = $state.raw([]);
  $effect.pre(() => {
    const next = !ready ? [] : dockParameterIds($hostParameters.parameters, $hostParameters.favourites,
                                                $hostParameters.touched, untrack(() => shown));
    untrack(() => { if (next.join('\n') !== shown.join('\n')) shown = next; });
  });
  let byId = $derived(new Map($hostParameters.parameters.map((p) => [p.id, p])));
  let rows = $derived(ready ? shown.map((id) => byId.get(id)).filter(Boolean) : []);
</script>

{#if !ready}
  <p class="note">Reading the settings of {name}…</p>
{:else if rows.length === 0}
  <p class="note">{name} shares no settings with HoSTage. Open its own window to change it.</p>
{:else}
  <div class="grid" data-testid="chain-parameters">
    {#each rows as p (p.id)}<ParameterCell {targetId} {p} {onstart} {onend} />{/each}
  </div>
{/if}

<style>
  /* Six across at most, fewer in a narrow dock. */
  .grid { display: grid; grid-template-columns: repeat(auto-fill, minmax(max(170px, calc((100% - 50px) / 6)), 1fr)); gap: 9px 10px; }
  .note { margin: 0; font-size: 13px; color: var(--host-text-dim, #8d99a5); }
</style>
