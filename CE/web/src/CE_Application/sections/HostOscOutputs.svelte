<script>
  import { hostAudioDevices, configureOscOutput } from '../stores/instrumentHost.js';
  let name = $state(''), host = $state(''), port = $state(8000);
  const outputs = $derived($hostAudioDevices.oscOutputs ?? {});
</script>
<details>
  <summary>OSC outputs · {Object.keys(outputs).length}</summary>
  {#each Object.entries(outputs) as [label, endpoint]}
    <div class="row">
      <span>{label} · {endpoint.host}:{endpoint.port}</span>
      <button type="button" onclick={()=>{name=label;host=endpoint.host;port=endpoint.port;}}>Edit</button>
      <button type="button" aria-label={'Forget OSC output '+label} onclick={()=>configureOscOutput({name:label,remove:true})}>Forget</button>
    </div>
  {/each}
  <form class="row" onsubmit={e=>{e.preventDefault();configureOscOutput({name:name.trim(),host:host.trim(),port});}}>
    <label>Output name<input required maxlength="80" bind:value={name} placeholder="Lyrics" /></label>
    <label>Hostname or IPv4 address<input required maxlength="253" bind:value={host} placeholder="127.0.0.1" /></label>
    <label>UDP port<input required type="number" min="1" max="65535" bind:value={port} /></label>
    <button type="submit">Save OSC output</button>
  </form>
</details>
<style>
  summary { cursor: pointer; }
  .row { display: flex; flex-wrap: wrap; align-items: end; gap: .5rem; margin: .5rem 0; }
  label { display: grid; gap: .2rem; }
</style>
