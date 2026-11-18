<script>
  import { importBackingFile, setSetlistItem } from '../../stores/instrumentHost.js';

  let { song } = $props();
  const stems = $derived(song.backing ?? []);
  function saveRegion(event, index) {
    event.preventDefault();
    const fields = new FormData(event.currentTarget);
    const start = Number(fields.get('start'));
    const end = Number(fields.get('end'));
    if (end > 0 && end <= start) {
      const input = event.currentTarget.elements.namedItem('end');
      input.setCustomValidity('End must be after Start.');
      input.reportValidity();
      return;
    }
    const backing = stems.map((stem,i) => i === index
      ? {...stem, start, end, loop:fields.has('loop')} : stem);
    setSetlistItem(song.itemId,{backing});
  }
</script>
<details>
  <summary>Backing files · {stems.length}</summary>
  {#each stems as stem,index (stem.asset+':'+index)}
    <form onsubmit={e=>saveRegion(e,index)} oninput={e=>e.currentTarget.elements.namedItem('end').setCustomValidity('')}>
      <span>{stem.name}</span>
      <label>Start (s)<input type="number" step="any" min="0" name="start" value={stem.start} /></label>
      <label>End (s)<input type="number" step="any" min="0" name="end" value={stem.end || ''} placeholder="File end" /></label>
      <label><input type="checkbox" name="loop" checked={stem.loop} /> Loop</label>
      <button type="submit">Apply</button>
      <button type="button" aria-label={'Remove '+stem.name}
        onclick={()=>setSetlistItem(song.itemId,{backing:stems.filter((_,i)=>i!==index)})}>Remove</button>
    </form>
  {/each}
  <button type="button" disabled={stems.length >= 64} onclick={()=>importBackingFile(song.itemId)}>Add audio file…</button>
</details>
<style>
  summary { cursor: pointer; }
  form { display:flex; flex-wrap:wrap; align-items:center; gap:.5rem; margin:.5rem 0; }
  input[type=number] { width:6em; margin-left:.3em; }
</style>
