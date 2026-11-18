<script>
  import {onMount} from 'svelte';
  import {requestLineCheck, hostLineCheck, lineCheckAction, startLineCheck, showSurfaceStagePage} from '../stores/instrumentHost.js';
  onMount(requestLineCheck);
  let {openMap}=$props();
  let check=$derived($hostLineCheck);
  let row=$derived(check.rows?.[check.index]);
</script>

<fieldset><legend>Line check</legend>
  {#if !check.active}
    <button type="button" onclick={startLineCheck}>Start line check</button>
  {:else}
    <span>{check.passed} of {check.rows.length} passed</span>
    <button type="button" onclick={()=>showSurfaceStagePage('lineCheck')}>Show on CTRL49</button>
    <div class="rows">
      {#each check.rows as entry,i}
        <button type="button" class:current={check.index===i} aria-pressed={check.index===i}
          onclick={()=>lineCheckAction('select',i)}>
          <span>{entry.kind}</span><strong>{entry.name}</strong><span>{entry.status}</span>
        </button>
      {/each}
    </div>
    {#if row}
      {#if row.kind==='Input'}<meter aria-label="Input signal" min="0" max="1" value={row.peak}></meter>{/if}
      {#if row.kind==='Output'}
        <button type="button" disabled={!row.mapped} onclick={()=>lineCheckAction('ident')}>{check.confirmMain?'Play tone on main outputs':'Identify'}</button>
        <button type="button" disabled={!row.identified} onclick={()=>lineCheckAction('ok')}>Heard it · OK</button>
      {/if}
      {#if !row.mapped || row.status==='Clip'}
        <button type="button" onclick={()=>{lineCheckAction('close');openMap();}}>Map connections…</button>
      {/if}
      <button type="button" onclick={()=>lineCheckAction('retry')}>Again</button>
      <button type="button" onclick={()=>lineCheckAction('skip')}>Skip</button>
    {/if}
    <button type="button" onclick={()=>lineCheckAction('close')}>Finish</button>
  {/if}
</fieldset>
<style>
.rows {display:grid;gap:3px;padding:6px 0;}
.rows button {display:grid;grid-template-columns:70px 1fr auto;gap:6px;text-align:left;}
.rows button.current {border-color:var(--host-accent);}
</style>
