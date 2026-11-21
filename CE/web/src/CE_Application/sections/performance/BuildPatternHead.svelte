<script>
 import {hostState,addPattern,setStep,addClip,launchClip,stopClip} from '../../stores/instrumentHost.js';
 import {sendInstrumentHostCommand as send} from '../../bridge/bridge.js';
 import BuildKit from './BuildKit.svelte';
 import DrumFileImport from './DrumFileImport.svelte';
 let {part}=$props();
 let open=$state(''),choice=$state(''),bank=$state(0);
 const patterns=$derived($hostState.performance.patterns);
 const matches=$derived(patterns.filter(p=>p.lanes.some(l=>l.targetPartId===part.partId && l.type===(open==='line'?'note':'drum'))));
 const current=$derived(matches.find(p=>p.patternId===choice) || matches[0]);
 const lanes=$derived(current?.lanes.filter(l=>l.type===(open==='line'?'note':'drum')) || []);
 const max=$derived(Math.max(1,...lanes.map(l=>l.stepCount)));
 const block=$derived(Math.min(bank,Math.floor((max-1)/16)));
 const clip=$derived($hostState.performance.clips.find(c=>c.patternId===current?.patternId));
 function toggle(kind){open=open===kind?'':kind;choice='';bank=0;}
</script>
<div class="head"><button class:on={open==='drums'} onclick={()=>toggle('drums')}>DRUMS</button>
<button class:on={open==='line'} onclick={()=>toggle('line')}>LINE</button></div>
{#if open}
 <section>
  <header>
  {#if current}<select aria-label="Pattern" value={current.patternId} onchange={e=>{choice=e.currentTarget.value;bank=0}}>
   {#each matches as p}<option value={p.patternId}>{p.name}</option>{/each}</select>{/if}
   <button onclick={()=>addPattern(open==='drums'?'Drums':'Line',open==='drums'?'drums':'note')}>New {open==='line'?'line':'kit'}</button>
   {#if current}
    {#if clip}<button onclick={()=>clip.active?stopClip(clip.clipId):launchClip(clip.clipId)}>{clip.active?'Stop clip':'Launch clip'}</button>
    {:else}<button onclick={()=>addClip(current.patternId)}>Create clip</button>{/if}
    <button onclick={()=>send({cmd:'showSurfaceStagePage',kind:open,patternId:current.patternId})}>Show on CTRL49</button>
   {/if}
   <DrumFileImport parts={$hostState.rack.parts} {patterns} songs={$hostState.performance.setlist.items}/>
  </header>
  {#if current}
   {#if max>16}<label>Steps <select value={block} onchange={e=>bank=Number(e.currentTarget.value)}>{#each Array.from({length:Math.ceil(max/16)}) as _,i}<option value={i}>{i*16+1}–{Math.min(max,(i+1)*16)}</option>{/each}</select></label>{/if}
   <div class="scroll"><div class="grid">
    <span></span>{#each Array.from({length:16}) as _,i}<span>{block*16+i+1}</span>{/each}
    {#each lanes as lane (lane.laneId)}<strong>{lane.name}</strong>
    {#each Array.from({length:16}) as _,i}
     {@const at=block*16+i}{@const step=lane.steps[at]}
     <button class:hit={step?.active} disabled={!step} aria-label={lane.name+' step '+(at+1)} aria-pressed={!!step?.active}
       onclick={()=>setStep(current.patternId,lane.laneId,at,{active:!step.active})}>{step?.active?(open==='line'?step.note:'●'):'·'}</button>
    {/each}{/each}
   </div></div>
   {#if open==='drums'}<BuildKit pattern={current} {patterns} parts={$hostState.rack.parts} beatbox={$hostState.performance.beatbox}/>{/if}
  {/if}
 </section>
{/if}
<style>
.head,header{display:flex;align-items:center;gap:.4rem;flex-wrap:wrap;margin:.3rem 0}.on,.hit{color:var(--host-accent,#8dd8f9);border-color:currentColor}.scroll{overflow-x:auto}.grid{display:grid;grid-template-columns:minmax(6rem,auto) repeat(16,minmax(1.6rem,1fr));align-items:center;gap:2px;text-align:center}.grid strong{text-align:left;font-size:.8em}.grid button{padding:2px}section{padding:.5rem;border:1px solid var(--host-line)}
</style>
