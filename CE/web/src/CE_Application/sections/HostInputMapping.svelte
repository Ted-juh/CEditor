<script>
  import { hostAudioDevices, hostState, hostInputLearn, beginInputLearn, cancelInputLearn, mapNamedInput } from '../stores/instrumentHost.js';
  import { hostPartLabel } from '../utils/hostTargetContext.js';

  import { onDestroy } from 'svelte';
  onDestroy(()=>{ if ($hostInputLearn.partId === part.partId) cancelInputLearn(); });
  let { part, index } = $props();
  let name = $state(''), channel = $state(-1);
  $effect(() => {
    name = part.inputConnection || part.midiOutputName || part.pluginName || ('Input ' + (index + 1));
    channel = part.audioReturnChannel;
  });
  let width = $derived(part.audioReturnStereo ? 2 : 1);
  function used(first) {
    return $hostState.rack.parts.some(other => other.partId !== part.partId &&
      (other.hardware || other.liveInput) && other.audioReturnChannel >= 0 &&
      other.inputConnection !== name.trim() && first < other.audioReturnChannel + (other.audioReturnStereo ? 2 : 1) &&
      other.audioReturnChannel < first + width);
  }
</script>

<div class="input-route">
  <strong>{hostPartLabel(part,index)}</strong>
  <label>Connection name <input bind:value={name} maxlength="96" /></label>
  <label>Interface input
    <select aria-label="Interface input" bind:value={channel}>
      <option value={-1}>Not mapped</option>
      {#each Array.from({length:Math.max(0,$hostAudioDevices.availableInputs-width+1)},(_,i)=>i) as first}
        <option value={first} disabled={used(first)}>{width === 2 ? (first+1)+'/'+(first+2) : first+1}{used(first) ? ' · in use' : ''}</option>
      {/each}
    </select>
  </label>
  <button type="button" disabled={$hostState.stageLocked || !name.trim() || (channel >= 0 && used(channel))}
    onclick={()=>mapNamedInput(part.partId,name,channel)}>Apply</button>
  {#if $hostInputLearn.partId === part.partId}
    <span>Play or sing into the input</span>
    {#each $hostInputLearn.levels || [] as level,i}<meter aria-label={'Input '+(i+1)} min="0" max="1" value={level}></meter>{/each}
    <button type="button" onclick={cancelInputLearn}>Cancel</button>
  {:else}
    <button type="button" disabled={$hostState.stageLocked || !name.trim()} onclick={()=>beginInputLearn(part.partId,name)}>Learn by playing</button>
  {/if}
</div>

<style>
.input-route {display:flex; align-items:center; flex-wrap:wrap; gap:8px; padding:5px 0;}
label {display:inline-flex; gap:5px; align-items:center;}
</style>
