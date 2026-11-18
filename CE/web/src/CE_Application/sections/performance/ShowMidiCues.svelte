<script>
  import { hostAudioDevices, requestAudioDevices } from '../../stores/instrumentHost.js';
  let { cues = [], onsave } = $props();
  let editing = $state(false);
  let draft = $state([]);
  const ports = $derived($hostAudioDevices.midiOutputs);
  function edit() {
    requestAudioDevices();
    draft = cues.map(cue => ({ ...cue }));
    editing = true;
  }
  function add() {
    const port = ports[0];
    draft.push({kind:'program', portId:port?.id ?? '', portName:port?.name ?? '', channel:1, number:0, value:0});
  }
  const inRange = (n, low, high) => Number.isInteger(n) && n >= low && n <= high;
  const valid = $derived(draft.every(cue => cue.portId && inRange(cue.channel,1,16)
    && inRange(cue.number,0,127) && (cue.kind === 'program' || inRange(cue.value,0,127))));
</script>

{#if editing}
  <fieldset class="cues"><legend>MIDI cues</legend>
    {#each draft as cue, i}
      <div class="row">
        <label>Output
          <select value={cue.portId} onchange={e => {
            cue.portId = e.currentTarget.value;
            cue.portName = ports.find(port => port.id === cue.portId)?.name ?? '';
          }}>
            {#if !cue.portId}<option value="">Choose output</option>{/if}
            {#if cue.portId && !ports.some(port => port.id === cue.portId)}
              <option value={cue.portId}>{cue.portName || cue.portId} · saved</option>
            {/if}
            {#each ports as port}<option value={port.id}>{port.name}</option>{/each}
          </select>
        </label>
        <label>Message
          <select bind:value={cue.kind}>
            <option value="program">Program change</option><option value="cc">Control change</option>
          </select>
        </label>
        <label>Channel<input type="number" min="1" max="16" bind:value={cue.channel} /></label>
        <label>{cue.kind === 'program' ? 'Program (0–127)' : 'CC number'}
          <input type="number" min="0" max="127" bind:value={cue.number} />
        </label>
        {#if cue.kind === 'cc'}<label>Value<input type="number" min="0" max="127" bind:value={cue.value} /></label>{/if}
        <button type="button" aria-label={'Remove MIDI cue '+(i+1)} onclick={()=>draft.splice(i,1)}>Remove</button>
      </div>
    {/each}
    <div class="row">
      <button type="button" disabled={draft.length>=128} onclick={add}>Add MIDI cue</button>
      <button type="button" disabled={!valid} onclick={()=>{onsave($state.snapshot(draft)); editing=false;}}>Save cues</button>
      <button type="button" onclick={()=>editing=false}>Cancel</button>
    </div>
  </fieldset>
{:else}
  <button type="button" onclick={edit}>MIDI cues{cues.length ? ' · '+cues.length : ''}</button>
{/if}

<style>
  .cues { min-width: 0; max-width: 100%; border: 1px solid var(--border, #35424d); border-radius: 4px; }
  .row { display: flex; flex-wrap: wrap; gap: .5rem; align-items: end; margin: .35rem 0; }
  label { display: grid; gap: .2rem; }
  input { width: 5rem; }
</style>
