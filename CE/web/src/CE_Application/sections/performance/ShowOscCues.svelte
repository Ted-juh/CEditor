<script>
  import { hostAudioDevices, requestAudioDevices } from '../../stores/instrumentHost.js';
  let { cues = [], onsave } = $props();
  let editing = $state(false), draft = $state([]);
  const outputs = $derived(Object.keys($hostAudioDevices.oscOutputs ?? {}));
  function edit() {
    requestAudioDevices();
    draft = cues.map(cue => ({destination:cue.destination, address:cue.address,
      args:cue.args.map((value,i) => ({type:cue.types[i], value}))}));
    editing = true;
  }
  function save() {
    onsave(draft.map(({destination,address,args}) => ({destination,address,types:args.map(a=>a.type).join(''),
      args:args.map(a=>a.type==='s' ? String(a.value) : a.value)})));
    editing=false;
  }
  const valid = $derived(draft.every(cue => cue.destination && /^\/[^\s]*$/.test(cue.address)
    && cue.args.every(a=>!['i','f'].includes(a.type) || (typeof a.value==='number' && Number.isFinite(a.value)
    && (a.type!=='i' || (Number.isInteger(a.value) && a.value>=-2147483648 && a.value<=2147483647))))));
</script>
{#if editing}
  <fieldset class="cues"><legend>OSC cues</legend>
    {#each draft as cue,i}
      <div class="row">
        <label>Destination<select bind:value={cue.destination}>
          {#if !cue.destination}<option value="">Choose output</option>{/if}
          {#if cue.destination && !outputs.includes(cue.destination)}<option value={cue.destination}>{cue.destination} · unmapped</option>{/if}
          {#each outputs as name}<option value={name}>{name}</option>{/each}
        </select></label>
        <label>OSC address<input maxlength="256" bind:value={cue.address} placeholder="/lyrics/page" /></label>
        <button type="button" aria-label={'Remove OSC cue '+(i+1)} onclick={()=>draft.splice(i,1)}>Remove cue</button>
      </div>
      {#each cue.args as arg,j}
        <div class="row">
          <label>Argument {j+1}<select value={arg.type} onchange={e=>{
            arg.type=e.currentTarget.value;arg.value=arg.type==='s'?'':0;}}>
            {#if !['s','i','f'].includes(arg.type)}<option value={arg.type}>OSC {arg.type}</option>{/if}
            <option value="s">Text</option><option value="i">Integer</option><option value="f">Decimal</option>
          </select></label>
          {#if arg.type==='s'}
            <label>Text<input bind:value={arg.value}/></label>
          {:else if ['i','f'].includes(arg.type)}
            <label>Value<input type="number" step={arg.type==='i'?1:'any'} bind:value={arg.value}/></label>
          {:else}
            <output>{JSON.stringify(arg.value)}</output>
          {/if}
          <button type="button" aria-label={'Remove argument '+(j+1)} onclick={()=>cue.args.splice(j,1)}>Remove</button>
        </div>
      {/each}
      <button type="button" disabled={cue.args.length>=32} onclick={()=>cue.args.push({type:'s',value:''})}>Add argument</button>
    {/each}
    <div class="row">
      {#if !outputs.length}<span>Map an OSC output in Audio &amp; MIDI.</span>{/if}
      <button type="button" disabled={!outputs.length || draft.length>=128}
        onclick={()=>draft.push({destination:outputs[0],address:'',args:[]})}>Add OSC cue</button>
      <button type="button" disabled={!valid} onclick={save}>Save OSC cues</button>
      <button type="button" onclick={()=>editing=false}>Cancel</button>
    </div>
  </fieldset>
{:else}
  <button type="button" onclick={edit}>OSC cues{cues.length ? ' · '+cues.length : ''}</button>
{/if}
<style>
  .cues { min-width: 0; max-width: 100%; border: 1px solid var(--border, #35424d); border-radius: 4px; }
  .row { display: flex; flex-wrap: wrap; gap: .5rem; align-items: end; margin: .35rem 0; }
  label { display: grid; gap: .2rem; }
</style>
