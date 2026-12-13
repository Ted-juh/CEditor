<script>
 import {sendInstrumentHostCommand as send} from '../../bridge/bridge.js';
 let {parts}=$props();
 let kitName=$state(''),bank=$state(0),allowMissing=$state(false);
 let pad=$state(0), id=$state(''),error=$state('');
 const samplers=$derived(parts.filter(p=>p.pluginCeId==='hostage.builtin.oneshots'));
 const target=$derived(samplers.find(p=>p.partId===id)||samplers[0]);
 const sample=$derived(target?.samplePads?.[pad]);
 function configure(key,value){send({cmd:'configureSamplePad',partId:target.partId,pad,[key]:value});}
 function load(file,index=pad,note=null){
   if(!file||!target)return;
   if(file.size>16*1024*1024){error='Choose a sample of up to 16 MiB.';return;}
   const partId=target.partId;
   error='';const reader=new FileReader();
   reader.onerror=()=>error='Could not read the sample.';
   reader.onload=()=>send({cmd:'loadSamplePad',partId,pad:index,...(note===null?{}:{root:note,low:note,high:note}),name:file.name,bytes:String(reader.result).split(',')[1]});
   reader.readAsDataURL(file);
 }
 function loadMany(files){
   if(files.length>8){error='Choose up to eight samples.';return;}
   const notes=[36,38,39,42,46,45,51,49];
   const names=[/kick|bass.?drum/i,/snare/i,/clap/i,/closed.*hat|chh/i,/open.*hat|ohh/i,/tom/i,/ride/i,/crash/i];
   const free=new Set(names.map((_,i)=>i));
   const pending=[];
   for(const file of files){
     const slot=names.findIndex((match,i)=>free.has(i)&&match.test(file.name));
     if(slot<0)pending.push(file);else{free.delete(slot);load(file,bank*16+slot,notes[slot]);}
   }
   for(const file of pending){const slot=free.values().next().value;free.delete(slot);load(file,bank*16+slot);}
 }
 function trim(e){
   const rect=e.currentTarget.getBoundingClientRect();
   const t=Math.max(0,Math.min(1,(e.clientX-rect.left)/rect.width));
   if(Math.abs(t-sample.start)<Math.abs(t-sample.end))configure('start',Math.min(t,sample.end-.001));
   else configure('end',Math.max(t,sample.start+.001));
 }
</script>
<details><summary>Sample pads</summary>
<button onclick={()=>send({cmd:'addSamplePart'})}>Add sample instrument</button>
{#if target}
<label>Instrument <select bind:value={id}>{#each samplers as p}<option value={p.partId}>{p.name || p.pluginName}</option>{/each}</select></label>
<span>{target.samplePads.filter(p=>p.asset).length} samples · {(target.samplePads.reduce((sum,p)=>sum+(p.bytes||0),0)/1048576).toFixed(1)} MiB</span>
<label>Bank <select value={bank} onchange={e=>{bank=Number(e.currentTarget.value);pad=bank*16}}>{#each [0,1,2,3] as i}<option value={i}>{i+1}</option>{/each}</select></label>
<label>Kit name <input bind:value={kitName} list="sample-kit-library"/></label><datalist id="sample-kit-library">{#each target.sampleKits||[] as name}<option value={name}></option>{/each}</datalist>
<button disabled={!kitName.trim()} onclick={()=>send({cmd:'saveSampleKit',partId:target.partId,name:kitName})}>Save kit</button>
<button disabled={!target.sampleKits?.includes(kitName)} onclick={()=>{send({cmd:'recallSampleKit',partId:target.partId,name:kitName,allowMissing});allowMissing=false;}}>Recall kit</button>
<label><input type="checkbox" bind:checked={allowMissing}/> Allow missing samples on next recall</label>
{#each ['samples','keys'] as kind}<button onclick={()=>send({cmd:'showSurfaceStagePage',kind,partId:target.partId})}>{kind.toUpperCase()}</button>{/each}
<label>Pad <select bind:value={pad}>{#each Array.from({length:16}) as _,i}<option value={bank*16+i}>{bank*16+i+1} · {target.samplePads?.[bank*16+i]?.name || 'Empty'}</option>{/each}</select></label>
<label>Load sound <input type="file" accept="audio/*,.flac,.wav,.aif,.aiff" onchange={e=>{load(e.currentTarget.files[0]);e.currentTarget.value=''}}/></label>
<label class="bulk" ondragover={e=>e.preventDefault()} ondrop={e=>{e.preventDefault();loadMany([...e.dataTransfer.files]);}}>Load kit samples <input type="file" multiple accept="audio/*,.wav,.aif,.flac" onchange={e=>{loadMany([...e.currentTarget.files]);e.currentTarget.value=''}}/></label>
{#if sample?.asset}
{#if sample.missing}<strong role="alert">Missing sample · {sample.name}. Choose Load sound to relink this pad.</strong>{/if}
{#if sample.peaks?.length}<button class="wave" aria-label="Adjust nearest trim boundary" onclick={trim}><svg viewBox="0 0 128 32" preserveAspectRatio="none" aria-hidden="true">
<rect x={sample.start*128} width={(sample.end-sample.start)*128} height="32" fill="#234350"/>
{#each sample.peaks as peak,i}<line x1={i*128/sample.peaks.length} x2={i*128/sample.peaks.length} y1={16-peak*16} y2={16+peak*16} stroke="#76d8ec" stroke-width=".8"/>{/each}
</svg></button>{/if}
<div>{#each [['root','Root key',0,127,1],['low','Lowest key',0,127,1],['high','Highest key',0,127,1],['transpose','Transpose',-48,48,1],['start','Start fraction',0,.999,.001],['end','End fraction',.001,1,.001],['fadeIn','Fade in (ms)',0,5000,1],['fadeOut','Fade out (ms)',0,5000,1],['level','Level',0,2,.01],['dynamics','Velocity response',0,1,.01],['choke','Choke group',0,8,1]] as field}
<label>{field[1]} <input type="number" min={field[2]} max={field[3]} step={field[4]} value={sample[field[0]]} onchange={e=>configure(field[0],Number(e.currentTarget.value))}/></label>
{/each}<label><input type="checkbox" checked={sample.held} onchange={e=>configure('held',e.currentTarget.checked)}/> While held</label></div>
{/if}{/if}{#if error}<span role="alert">{error}</span>{/if}
</details>
<style>.wave{display:block;width:100%;height:64px;padding:0}.wave svg{width:100%;height:100%}summary{cursor:pointer}div{display:flex;flex-wrap:wrap;gap:.5em}input[type=number]{width:5em}label{margin:.3em}</style>
