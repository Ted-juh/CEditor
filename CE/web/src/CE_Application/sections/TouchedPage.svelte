<script>
  import { onMount } from 'svelte';
  import { hostState, getTouchedPageCandidates, touchedPageCandidates, createTouchedPage } from '../stores/instrumentHost.js';
  import { hostTargetContext } from '../utils/hostTargetContext.js';
  let { onclose, oncreating } = $props();
  let rows = $state(null), name = $state(''), dragged = $state(-1), expected = $state('');
  onMount(() => {
    getTouchedPageCandidates();
    return touchedPageCandidates.subscribe(received => {
      if (received) rows = received.map((r,i)=>({...r,checked:i<8}));
    });
  });
  let selected = $derived(rows?.filter(row=>row.checked) ?? []);
  function move(from,to) {
    if (from<0 || to<0 || from===to || to>=rows.length) return;
    const reordered = [...rows];
    reordered.splice(to,0,reordered.splice(from,1)[0]); rows = reordered;
  }
  function make() {
    const previous = $hostState.rack.pages.at(-1)?.pageId ?? '';
    expected = previous || 'empty';
    oncreating();
    createTouchedPage(name.trim(),selected.map(({targetId,parameterId,classId})=>({targetId,parameterId,classId})));
  }
  $effect(()=>{
    const newest = $hostState.rack.pages.at(-1);
    if (expected && newest && newest.pageId !== expected && newest.name === name.trim()) onclose();
  });
</script>
<section class="builder" aria-label="Page from touched controls">
  <input type="text" aria-label="New control page name" placeholder="Page name" bind:value={name} />
  {#if rows === null}<p>Reading touched controls…</p>
  {:else if !rows.length}<p>Move a plug-in control, mixer control or macro in Build. Open this list again to pick it.</p>
  {:else}
    <ol>
      {#each rows as row,i (JSON.stringify([row.targetId,row.parameterId]))}
        {@const context = hostTargetContext($hostState.rack,row.targetId)}
        <li draggable="true" ondragstart={e=>{dragged=i;e.dataTransfer.setData('application/x-hostage-page-touch',String(i));}}
          ondragover={e=>{if(dragged>=0)e.preventDefault();}} ondrop={e=>{if(dragged>=0){e.preventDefault();move(dragged,i);dragged=-1;}}} ondragend={()=>dragged=-1}>
          <label><input type="checkbox" bind:checked={row.checked} disabled={!row.checked && selected.length>=8} />
            {row.label} · {context?.ownerLabel || row.targetName}{context?.effect ? ' · '+row.targetName : ''}</label>
          <small>{row.count}</small>
          <button type="button" disabled={i===0} aria-label={'Move '+row.label+' up'} onclick={()=>move(i,i-1)}>↑</button>
          <button type="button" disabled={i===rows.length-1} aria-label={'Move '+row.label+' down'} onclick={()=>move(i,i+1)}>↓</button>
        </li>
      {/each}
    </ol>
  {/if}
  <button type="button" disabled={!name.trim() || selected.length===0} onclick={make}>Make the page</button>
  <button type="button" onclick={onclose}>Cancel</button>
</section>
<style>
  .builder { border:1px solid var(--host-line); background:var(--host-surface); padding:8px; }
  ol { list-style:none; margin:6px 0; padding:0; max-height:15rem; overflow:auto; }
  li { display:flex; align-items:center; gap:6px; padding:3px 0; cursor:grab; }
  label { flex:1; } small { color:var(--host-text-dim); }
</style>
