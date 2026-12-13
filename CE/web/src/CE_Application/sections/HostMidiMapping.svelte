<script>
  import {hostState,hostAudioDevices,mapNamedMidi,hostMidiPortLearn,beginMidiPortLearn,cancelMidiPortLearn} from '../stores/instrumentHost.js';
  import {onDestroy} from 'svelte';
  onDestroy(()=>{if($hostMidiPortLearn.listening && $hostMidiPortLearn.partId===part.partId) cancelMidiPortLearn();});
  let {part} = $props();
  let name=$state(''),port=$state('');
  $effect(()=>{
    name=part.midiConnection || part.midiOutputName || 'Hardware synth';
    port=part.activeMidiOutputId || '';
  });
</script>
<div>
  <strong>{part.pluginName || part.midiConnection || part.midiOutputName || 'Hardware synth'}</strong>
  <label>MIDI connection <input aria-label="MIDI connection name" bind:value={name} maxlength="96"/></label>
  <label>Output port <select aria-label="Mapped MIDI output" bind:value={port}>
    <option value="">Not mapped</option>
    {#each $hostAudioDevices.midiOutputs as target (target.id)}
      <option value={target.id}>{target.name}{#if $hostAudioDevices.midiOutputs.filter(p=>p.name===target.name).length>1} · {target.id}{/if}</option>
    {/each}
  </select></label>
  <button type="button" disabled={!name.trim() || $hostState.stageLocked} onclick={()=>mapNamedMidi(part.partId,name,port)}>Apply</button>
  {#if $hostMidiPortLearn.partId===part.partId && $hostMidiPortLearn.listening}
    <span>Press a key on the synth</span><button type="button" onclick={cancelMidiPortLearn}>Cancel</button>
  {:else}
    <button type="button" disabled={!name.trim() || $hostState.stageLocked} onclick={()=>beginMidiPortLearn(part.partId,name)}>Learn from synth</button>
    {#if $hostMidiPortLearn.partId===part.partId}<span>{$hostMidiPortLearn.result}</span>{/if}
  {/if}
  {#if part.midiOutError}<span>{part.midiOutError}</span>{/if}
</div>
<style>
div,label {display:flex;align-items:center;gap:7px;flex-wrap:wrap;} div {padding:5px 0;}
</style>
