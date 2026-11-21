<script>
  import {onMount} from 'svelte';
  import {onDrumFile,sendInstrumentHostCommand} from '../../bridge/bridge.js';
  let {parts,patterns=[],songs=[]}=$props();
  let file=$state(null), info=$state(null), request=0, error=$state('');
  let song=$state('');
  let destination=$state(''), even=$state(false), melodic=$state(false), newLanes=$state(true),report=$state('');
  let track=$state(''), first=$state(1), count=$state(1), rate=$state(0), keepFeel=$state(true), partId=$state('');
  onMount(()=>onDrumFile(packet=>{
    if(packet.request!==request) return;
    if(packet.imported){report='Imported · '+packet.collisions+' overlapping hits merged · '+packet.skipped+' unmapped lanes skipped';info=null;file=null;return;}
    info=packet;
    track=(packet.tracks.find(t=>t.drums)||packet.tracks[0])?.id || '';
    partId=parts.find(p=>!p.liveInput)?.partId || '';
  }));
  const density=$derived(info?.tracks.find(t=>t.id===track)?.density||[]);
  async function inspect(input){
    if(!input) return;
    const id=++request;
    file=null; info=null; error='';report=''; first=count=1;
    if(input.size>32*1024*1024){error='Choose a MIDI file up to 32 MiB.';return;}
    const reader=new FileReader();
    reader.onerror=()=>{if(id===request) error='Could not read the MIDI file.'};
    reader.onload=()=>{
      if(id!==request) return;
      file={name:input.name,bytes:String(reader.result).split(',')[1]};
      sendInstrumentHostCommand({cmd:'inspectDrumMidi',...file,request:id});
    };
    reader.readAsDataURL(input);
  }
</script>
<label class="drop" ondragover={e=>e.preventDefault()} ondrop={e=>{e.preventDefault();inspect(e.dataTransfer.files[0])}}>
  Import pattern MIDI<input aria-label="Import drum MIDI" type="file" accept=".mid,.midi" onchange={e=>{inspect(e.currentTarget.files[0]);e.currentTarget.value='';}}/>
</label>
{#if report}<span role="status">{report}</span>{/if}
{#if error}<span role="alert">{error}</span>{/if}
{#if info}
  <div class="options">
    <strong>{file.name}</strong>
    <label>Track <select bind:value={track}>{#each info.tracks as t}<option value={t.id}>{t.name}</option>{/each}</select></label>
    {#if density.length}<div class="overview" aria-label="Note density by measure">{#each density as n,i}
      {@const bar=1+Math.floor(i*info.bars/density.length)}
      <button aria-label={'Start at bar '+bar} title={'Bar '+bar+' · '+n+' notes'} class:chosen={bar>=first && bar<first+count} onclick={()=>{first=bar;count=Math.min(count,info.bars-first+1)}}><i style:height={Math.max(3,100*n/Math.max(1,...density))+'%'}></i></button>
    {/each}</div>{/if}
    <label>Instrument <select bind:value={partId}>{#each parts.filter(p=>!p.liveInput) as p}<option value={p.partId}>{p.name || p.pluginName || p.partId}</option>{/each}</select></label>
    <label>Destination <select bind:value={destination}><option value="">New pattern</option>{#each patterns as p}<option value={p.patternId}>{p.name}</option>{/each}</select></label>
    {#if destination}<label><input type="checkbox" bind:checked={newLanes}/> Add missing lanes</label>{/if}
    <label><input type="checkbox" bind:checked={melodic}/> Melodic line</label>
    <label><input type="checkbox" bind:checked={even}/> Even strength</label>
    <label>Start bar <input type="number" min="1" max={info.bars} bind:value={first}/> / {info.bars}</label>
    <label>Bars <input type="number" min="1" max={info.bars-first+1} bind:value={count}/></label>
    <label>Grid <select bind:value={rate}><option value={0}>Best fit</option><option value={4}>Sixteenths</option><option value={6}>Sixteenth triplets</option></select></label>
    <label><input type="checkbox" bind:checked={keepFeel}/>Keep feel</label>
    <button disabled={!partId||!track||!count||!first} onclick={()=>sendInstrumentHostCommand({cmd:'importDrumBars',...file,track,partId,first,count,rate,keepFeel,request,destination,even,melodic,newLanes})}>{destination?"Replace matching lanes":"Create pattern"}</button>
    <label>Whole-song backing <select bind:value={song}><option value="">Choose setlist song</option>{#each songs as s}<option value={s.itemId}>{s.name}</option>{/each}</select></label>
    <button disabled={!song} onclick={()=>sendInstrumentHostCommand({cmd:'useDrumMidiBacking',...file,itemId:song})}>Use whole file</button>
    <button onclick={()=>{info=null;file=null;}}>Close</button>
  </div>
{/if}
<style>
  .overview{display:flex;width:100%;height:2.2rem}.overview button{flex:1;min-width:0;padding:0;display:flex;align-items:end}.overview i{width:100%;background:#698598}.overview .chosen i{background:#55cdef}
  .drop {position:relative;display:inline-block;cursor:pointer;padding:4px 8px;border:1px solid var(--host-line);border-radius:3px;}
  .drop input {position:absolute;inset:0;opacity:0;width:100%;cursor:pointer;}
  .options {display:flex;flex-wrap:wrap;align-items:center;gap:8px;}
  .options input[type=number] {width:5em;}
</style>
