<script>
  import {onDestroy} from "svelte";
  import {sendInstrumentHostCommand} from '../../bridge/bridge.js';
  import {setLaneOptions,setPatternOptions} from '../../stores/instrumentHost.js';
  let {pattern,parts,patterns=[],beatbox={}}=$props();
  const drums=$derived(pattern.lanes.filter(l=>l.type==='drum'));
  const modes=[['play','Play drums'],['repeat','Note repeat'],['erase','Erase while playing'],['mute','Save drum mutes'],['liveMute','Live mutes'],['strength','One drum · strengths'],['pitch','One drum · pitches']];
  function send(cmd,fields={}) {sendInstrumentHostCommand({cmd,patternId:pattern.patternId,...fields});}
  function set(fields){setPatternOptions(pattern.patternId,fields);}
  let sharedEnergy=$state(false);
  let grooveBars=$state(4), grooveName=$state(""), strength=$state(true);
  let mic=$state(""),drum=$state(""),bars=$state(1);
  const down=new Set();
  function press(event,i) {
    const key='pointer-kit-'+event.pointerId;
    event.currentTarget.setPointerCapture(event.pointerId);down.add(key);
    send('kitPad',{pad:i,key});
  }
  function release(event) {
    const key='pointer-kit-'+event.pointerId;
    if(down.delete(key)) send('kitRelease',{key});
  }
  function releaseAll(){for(const key of down) send('kitRelease',{key});down.clear();}
  onDestroy(releaseAll);
  const spread=$derived(['strength','pitch'].includes(pattern.kitMode));
</script>
<svelte:window onblur={releaseAll}/>
{#if drums.length}
<section aria-label="Drum kit">
  <header><strong>Drum kit</strong>
    <span>CTRL49</span>{#each ['drums','kit','pattern','energy','groove','beatbox','steps','duck'] as kind}<button onclick={()=>send('showSurfaceStagePage',{kind})}>{kind.toUpperCase()}</button>{/each}
  </header>
  <div class="options">
    <label><input type="checkbox" checked={beatbox.recordPads} onchange={e=>send("armKitPads",{armed:e.currentTarget.checked})}/> Record pad hits</label>
    <label>Pads <select value={pattern.kitMode} onchange={e=>set({kitMode:e.currentTarget.value})}>
      {#each modes as mode}<option value={mode[0]}>{mode[1]}</option>{/each}</select></label>
    {#if pattern.kitMode==='repeat'}<span>{beatbox.pressureSeen?'Pad pressure received':'Repeat uses strike velocity until pad pressure arrives'}</span><label>Rate <select value={pattern.kitRate} onchange={e=>set({kitRate:Number(e.currentTarget.value)})}>
      {#each [[2,'1/8'],[3,'1/8 triplet'],[4,'1/16'],[6,'1/16 triplet'],[8,'1/32'],[12,'1/32 triplet']] as rate}
        <option value={rate[0]}>{rate[1]}</option>{/each}</select></label>{/if}
    {#if spread}<label>Drum <select value={pattern.kitDrum} onchange={e=>set({kitDrum:Number(e.currentTarget.value)})}>
      {#each drums as lane,i}<option value={i}>{lane.name}</option>{/each}</select></label>{/if}
    <label><input type="checkbox" checked={pattern.kitFull} onchange={e=>set({kitFull:e.currentTarget.checked})}/> Full strength</label>
    <span>{beatbox.velocityStatus}</span><label><input type="checkbox" checked={pattern.fixedKitVelocity} onchange={e=>set({fixedKitVelocity:e.currentTarget.checked})}/> Fixed pad velocity</label>
    <label>Fixed / mouse velocity <input type="number" min="1" max="127" value={pattern.kitVelocity} onchange={e=>set({kitVelocity:Number(e.currentTarget.value)})}/></label>
    <label>Fuller towards <select value={pattern.energyDonor} onchange={e=>set({energyDonor:e.currentTarget.value})}><option value="">Fill between hits</option>
      {#each patterns.filter(p=>p.patternId!==pattern.patternId && p.lanes.some(l=>l.type==='drum')) as other}<option value={other.patternId}>{other.name}</option>{/each}</select></label>
    <label>Energy <input type="range" min="-100" max="100" value={pattern.energy} onchange={e=>send('setPatternEnergy',{energy:Number(e.currentTarget.value),shared:sharedEnergy})}/> {pattern.energy}</label><button onclick={()=>send("keepPatternEnergy")}>Keep as pattern</button>
    <label><input type="checkbox" checked={pattern.energyLines} onchange={e=>set({energyLines:e.currentTarget.checked})}/> Thin melodic lines</label>
    <label><input type="checkbox" bind:checked={sharedEnergy}/> Link playing patterns</label>
    {#if pattern.energyPreviews?.length}<div class="density">{#each pattern.energyPreviews as cells,i}<span>{[-100,-50,0,50,100][i]}<svg viewBox="0 0 64 6" aria-label="Occupied steps">{#each [...cells] as on,j}{#if on==='1'}<rect x={j} width=".85" height="6" fill="currentColor"/>{/if}{/each}</svg></span>{/each}</div>{/if}
  </div>
  <div class="pads">
    {#each Array.from({length:spread?8:drums.length}) as _,i}
      <button class:muted={!spread && (drums[i]?.muted || drums[i]?.liveMuted)} onpointerdown={e=>press(e,i)} onlostpointercapture={release} onpointerup={release} onpointercancel={release}
        onclick={e=>{if(e.detail===0)send('kitPad',{pad:i})}}>
        {spread ? (pattern.kitMode==='pitch' ? '+'+i : Math.min(127,(i+1)*16-1)) : drums[i].name}
      </button>
    {/each}
  </div>
  <details><summary>Beatbox to drums</summary>
    <div class="options">
      <label>Microphone <select bind:value={mic}><option value="">Choose live input</option>{#each parts.filter(p=>p.liveInput) as p}<option value={p.partId}>{p.name||p.partId}</option>{/each}</select></label>
      <label>Sound <select bind:value={drum}><option value="">Choose drum</option>{#each drums as l}<option value={l.laneId}>{l.name}</option>{/each}</select></label>
      <button disabled={!mic||!drum} onclick={()=>send('beatboxTrain',{input:mic,laneId:drum})}>Teach four hits</button>
      <span>{beatbox.pattern===pattern.patternId && beatbox.input===mic ? beatbox.classes?.[drum]||0 : 0} / 4</span>
      <label>Bars <input type="number" min="1" max="4" bind:value={bars}/></label>
      <button disabled={!mic} onclick={()=>send('beatboxRecord',{input:mic,bars})}>Count in and record</button>
      {#if beatbox.pattern===pattern.patternId && beatbox.mode}
        <span>{beatbox.mode} · {beatbox.hits?.length||0} hits · {beatbox.hits?.filter(h=>h.unsure).length||0} uncertain</span>
        {#if beatbox.mode==='review'}{#each beatbox.hits as hit,index}<label>Beat {(hit.beat+1).toFixed(2)} {hit.unsure?'· uncertain':''}
          <select value={hit.laneId} onchange={e=>send('correctBeatboxHit',{index,laneId:e.currentTarget.value})}>
          {#each drums as lane}<option value={lane.laneId}>{lane.name}</option>{/each}<option value="">Remove hit</option></select></label>{/each}<button onclick={()=>send('keepBeatboxTake')}>Keep as pattern</button>{/if}
        <button onclick={()=>send('beatboxCancel')}>Cancel</button>
      {/if}
    </div>
  </details>
  <details><summary>Take groove from played pads</summary>
    <div class="options"><label>Last <select bind:value={grooveBars}>{#each [4,8,16] as bars}<option value={bars}>{bars} bars</option>{/each}</select></label>
      <input aria-label="Groove name" placeholder="Groove name" bind:value={grooveName}/>
      <label><input type="checkbox" bind:checked={strength}/> Include strength</label>
      <button onclick={()=>send('takeKitGroove',{bars:grooveBars,name:grooveName,strength})}>Keep groove</button>{#if beatbox.groovePattern===pattern.patternId}<span role="status">{beatbox.grooveReport}</span>{/if}
    </div>
  </details>
  <details><summary>Kit routing</summary><button onclick={()=>send("evenKitLevels")}>Even measured levels</button>{#if beatbox.kitProbe}<span role="status">{beatbox.kitProbe}</span>{/if}
    {#each parts.filter(p=>p.outputChannels>2 && drums.some(l=>l.targetPartId===p.partId)) as source}
      <button onclick={()=>send('splitKitOutputs',{partId:source.partId})}>Split {source.name||source.pluginName} onto mixer strips</button>
    {/each}
    {#each drums as lane (lane.laneId)}
      <div class="route"><span>{lane.name}</span><select aria-label={lane.name+' instrument'} value={lane.targetPartId} onchange={e=>setLaneOptions(pattern.patternId,lane.laneId,{targetPartId:e.currentTarget.value})}>
        <option value="">Choose instrument</option>
        {#each parts.filter(p=>!p.liveInput) as p}<option value={p.partId}>{p.name || p.pluginName || p.partId}</option>{/each}
      </select>
      <label>Level (%) <input type="number" min="0" max="200" value={lane.drumLevel} onchange={e=>setLaneOptions(pattern.patternId,lane.laneId,{drumLevel:Number(e.currentTarget.value)})}/></label>
      {#if parts.find(p=>p.partId===lane.targetPartId)?.outputChannels>2}<button onclick={()=>send("identifyKitOutput",{laneId:lane.laneId})}>Identify output</button>{/if}
      <label>Channel <input type="number" min="1" max="16" value={lane.channel} onchange={e=>setLaneOptions(pattern.patternId,lane.laneId,{channel:Number(e.currentTarget.value)})}/></label>
      <label>Choke group <input type="number" min="0" max="8" value={lane.chokeGroup} onchange={e=>setLaneOptions(pattern.patternId,lane.laneId,{chokeGroup:Number(e.currentTarget.value)})}/></label>
      <label>Duck <select value={lane.duckPartId} onchange={e=>setLaneOptions(pattern.patternId,lane.laneId,{duckPartId:e.currentTarget.value})}>
        <option value="">Off</option>{#each parts as p}<option value={p.partId}>{p.name || p.pluginName || p.partId}</option>{/each}</select></label>
      {#if lane.duckPartId}<label><input type="checkbox" checked={lane.duckPads} onchange={e=>setLaneOptions(pattern.patternId,lane.laneId,{duckPads:e.currentTarget.checked})}/> Pads trigger duck</label><label>Additional targets <select multiple value={lane.duckExtra} onchange={e=>setLaneOptions(pattern.patternId,lane.laneId,{duckExtra:[...e.currentTarget.selectedOptions].map(o=>o.value)})}>{#each parts.filter(p=>p.partId!==lane.duckPartId) as p}<option value={p.partId}>{p.name||p.pluginName}</option>{/each}</select></label>
      {#each [['duckAttackMs','Attack (ms)',1,200],['duckHoldMs','Hold (ms)',0,500]] as field}<label>{field[1]} <input type="number" min={field[2]} max={field[3]} value={lane[field[0]]} onchange={e=>setLaneOptions(pattern.patternId,lane.laneId,{[field[0]]:Number(e.currentTarget.value)})}/></label>{/each}
      {#each lane.duckExtra as id}<label>{parts.find(p=>p.partId===id)?.pluginName||id} depth (dB) <input type="number" min="0" max="30" value={lane.duckLevels[id]??lane.duckDepthDb} onchange={e=>setLaneOptions(pattern.patternId,lane.laneId,{duckLevels:{[id]:Number(e.currentTarget.value)}})}/></label>{/each}
      <label><input type="checkbox" checked={lane.duckNotes} onchange={e=>setLaneOptions(pattern.patternId,lane.laneId,{duckNotes:e.currentTarget.checked})}/> Trigger from incoming drum note</label>
      {#each [['duckStrength','Velocity influence (%)',100],['duckReleaseMs','Release ms (0 = tempo)',4000]] as field}<label>{field[1]} <input type="number" min="0" max={field[2]} value={lane[field[0]]} onchange={e=>setLaneOptions(pattern.patternId,lane.laneId,{[field[0]]:Number(e.currentTarget.value)})}/></label>{/each}
      <label>Depth (dB) <input type="number" min="0" max="30" value={lane.duckDepthDb} onchange={e=>setLaneOptions(pattern.patternId,lane.laneId,{duckDepthDb:Number(e.currentTarget.value)})}/></label>
      <label>Release (16ths) <input type="number" min="1" max="16" value={lane.duckReleaseSteps} onchange={e=>setLaneOptions(pattern.patternId,lane.laneId,{duckReleaseSteps:Number(e.currentTarget.value)})}/></label>{/if}</div>
    {/each}
  </details>
</section>
{/if}
<style>
.density{display:flex;gap:.5em}.density span{width:5em}.density svg{width:100%;background:#172532;color:#69cfda}section{border:1px solid var(--host-line);border-radius:4px;padding:.6rem;margin:.4rem 0}header,.options,.pads,.route{display:flex;align-items:center;flex-wrap:wrap;gap:.5rem;margin:.25rem 0}
header strong{margin-right:auto}input[type=number]{width:4.5rem}.muted{opacity:.55}.route span{min-width:9rem}summary{cursor:pointer}
</style>
