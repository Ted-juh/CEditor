<script>
  import { flushSync, untrack } from 'svelte';
  import { finishPageCopy, finishPluginSwap, hostState } from '../stores/instrumentHost.js';
  import { hostTargetContext } from '../utils/hostTargetContext.js';
  let { review, copying=false } = $props();
  let rows = $state(untrack(()=>review.rows.map(r=>({...r,id:r.suggested}))));
  let editing = $state('');
  let labels = $derived(new Map(review.choices.map(c=>[c.id,c.name])));
  function expand(key) { if (editing!==key) flushSync(()=>{editing=key;}); }
  let context = $derived(hostTargetContext($hostState.rack,review.partId));
  function finish(dismiss) {
    const choices = rows.filter(r=>r.checked && r.id).map(({key,oldId,id})=>({key,oldId,id}));
    if(copying){finishPageCopy(review.token,choices,dismiss);return;}
    finishPluginSwap(review.partId,review.token,choices,dismiss);
  }
</script>
<section class="review" aria-label="Review plug-in mappings">
  <strong>{copying ? `Copy ${review.from} to ${review.to}` : `${context?.ownerLabel} · Keep mappings from ${review.from}`}</strong>
  <div class="scroll">
    <table>
      <thead><tr><th>Keep</th><th>Mapping</th><th>Previously</th><th>{review.to}</th><th>Match</th></tr></thead>
      <tbody>
        {#each rows as row (row.key)}
          <tr>
            <td><input type="checkbox" aria-label={'Keep '+row.location} disabled={!row.id} bind:checked={row.checked} /></td>
            <td>{row.location}</td><td>{row.oldName}</td>
            <td><select aria-label={'New parameter for '+row.location} bind:value={row.id} onpointerdown={()=>expand(row.key)} onfocus={()=>expand(row.key)}
              onchange={e=>{row.checked=!!e.currentTarget.value;}}>
              <option value="">Unresolved</option>
              {#if editing===row.key}
                {#each review.choices as choice (choice.id)}<option value={choice.id}>{choice.name}</option>{/each}
              {:else if row.id}<option value={row.id}>{labels.get(row.id)}</option>{/if}
            </select></td>
            <td>{row.id && row.id!==row.suggested ? 'Chosen' : row.quality}</td>
          </tr>
        {/each}
      </tbody>
    </table>
  </div>
  <button type="button" onclick={()=>finish(false)}>{copying?'Create page':'Keep these'}</button>
  <button type="button" onclick={()=>finish(true)}>{copying?'Cancel':'Leave all unresolved'}</button>
</section>
<style>
  .review { background:var(--host-surface); border:1px solid var(--host-line); padding:8px; }
  .scroll { max-height:15rem; overflow:auto; margin:5px 0; }
  th,td { text-align:left; padding:2px 6px; }
  select { max-width:24rem; }
</style>
