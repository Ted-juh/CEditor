<script>
  import {hostState, hostAudioDevices, mapNamedOutput, identifyOutput} from '../stores/instrumentHost.js';
  let {slot, route} = $props();
  let name = $state(''), physical = $state(-1), confirming = $state(false);
  let routes = $derived($hostState.product.daw.outputRoutes || []);
  $effect(() => {
    name = route?.name || (slot===0 ? 'Main' : 'Output '+(slot*2+1)+'/'+(slot*2+2));
    physical = route?.physical ?? slot;
    confirming = false;
  });
  let main = $derived(routes[0]?.physical ?? 0);
  function unavailable(pair) {
    return (slot!==0 && pair===0) || routes.some((r,index)=>index!==slot && r.physical===pair);
  }
</script>
<div>
  <strong>Rack out {2*slot+1}/{2*slot+2}</strong>
  <label>Name <input aria-label={'Output connection name '+(slot+1)} bind:value={name} maxlength="96"/></label>
  <label>Physical pair
    <select aria-label={'Physical output '+(slot+1)} bind:value={physical} onchange={()=>confirming=false}>
      <option value={-1}>{slot===0?'Default · 1/2':'Not mapped'}</option>
      {#each Array.from({length:$hostAudioDevices.availableOutputPairs || 0},(_,i)=>i) as pair}
        <option value={pair} disabled={unavailable(pair)}>{pair*2+1}/{pair*2+2}</option>
      {/each}
    </select>
  </label>
  <button type="button" disabled={$hostState.stageLocked || !name.trim()} onclick={()=>mapNamedOutput(slot,name,physical)}>Apply</button>
  {#if confirming}
    <button type="button" onclick={()=>{identifyOutput(physical,true);confirming=false;}}>Play tone on main outputs</button>
    <button type="button" onclick={()=>confirming=false}>Cancel</button>
  {:else}
    <button type="button" disabled={$hostState.stageLocked || physical<0} onclick={()=>{if(physical===main) confirming=true; else identifyOutput(physical,false);}}>Identify</button>
  {/if}
</div>
<style>
div,label {display:flex;align-items:center;gap:7px;flex-wrap:wrap;}
div {padding:5px 0;}
</style>
