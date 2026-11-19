<script>
  import { hostMidiActivity, hostLayerNote, hostState, partColor, focusRackPart, setPartMidiRules,
    movePartLayerGroup, setLayerMember, addLayerGroup } from '../stores/instrumentHost.js';
  import {hostPartLabel,hostPartTitle} from '../utils/hostTargetContext.js';
  import {isBlack,keySpan,noteAtFraction,noteName,whiteCount,zoneExtent} from '../utils/pianoGeometry.js';
  let {parts,groups}=$props();
  let chosen=$state([]), method=$state('velocity'), drag=$state(null), learn=$state(null);
  const keys=Array.from({length:128},(_,i)=>i), whites=whiteCount(0,127);
  const labels={keyLow:'Lowest key',keyHigh:'Highest key',velocityLow:'Softest velocity',velocityHigh:'Hardest velocity'};
  const focus=$derived(parts.find(p=>p.partId===$hostState.rack.focusedPartId) ?? parts[0]);
  const groupOf=p=>groups.find(g=>g.members.some(m=>m.partId===p.partId));
  const memberOf=(p,g)=>g?.members.find(m=>m.partId===p.partId);
  const live=$derived($hostLayerNote);
  const canPair=p=>!p.liveInput && !p.midiSourcePartId && !groupOf(p);
  const pair=$derived(chosen.filter(id=>parts.some(p=>p.partId===id && canPair(p))));
  function pick(part) {
    if(part.partId!==focus?.partId) { learn=null; focusRackPart(part.partId,{followEditor:false}); }
  }
  function toggle(id) {
    chosen=pair.includes(id)?pair.filter(x=>x!==id):[...pair.slice(-1),id];
  }
  const bounds=(part,field)=>({keyLow:[0,part.keyHigh], keyHigh:[part.keyLow,127],
    velocityLow:[1,part.velocityHigh], velocityHigh:[part.velocityLow,127]})[field];
  function setBoundary(part,field,value) {
    if(!Number.isFinite(value)) return;
    const [low,high]=bounds(part,field);
    setPartMidiRules(part.partId,{[field]:Math.min(high,Math.max(low,Math.round(value)))});
  }
  function begin(e,part,field) {
    if(e.button!==0) return;
    pick(part);
    e.currentTarget.setPointerCapture(e.pointerId);
    const b=e.currentTarget.closest('.lane').getBoundingClientRect();
    const member=memberOf(part,groupOf(part));
    drag={id:part.partId,field,pointer:e.pointerId,value:field==='fade'?member.crossfade:part[field],
      left:b.left,top:b.top,width:b.width,height:b.height,initialX:e.clientX,initialY:e.clientY,original:member?.crossfade ?? 0};
  }
  function move(e,part) {
    if(drag?.pointer!==e.pointerId || drag.id!==part.partId) return;
    const f=drag.field;
    if(f==='fade') {
      const dx=(e.clientX-drag.initialX)/drag.width, dy=(drag.initialY-e.clientY)/drag.height;
      drag.value=Math.max(0,Math.min(.5,drag.original+(groupOf(part)?.source==='velocity'?dy:dx)));
    } else {
      const value=f.startsWith('key')?noteAtFraction((e.clientX-drag.left)/drag.width)
        :Math.round(127-126*(e.clientY-drag.top)/drag.height);
      const [lo,hi]=bounds(part,f);
      drag.value=Math.min(hi,Math.max(lo,value));
    }
  }
  function commit(e,part) {
    if(!drag || drag.pointer!==e.pointerId || drag.id!==part.partId) return;
    const {value,field}=drag;
    drag=null;
    if(field==='fade') {
      const group=groupOf(part);
      if(group) setLayerMember(group.layerGroupId,part.partId,{crossfade:value});
    } else setBoundary(part,field,value);
  }
  function lane(part) { return drag?.id===part.partId && drag.field!=='fade'?{...part,[drag.field]:drag.value}:part; }
  function result(part) {
    if(part.liveInput) return 'Audio input';
    if(part.midiSourcePartId) return 'Via '+hostPartTitle(parts.find(p=>p.partId===part.midiSourcePartId));
    if(!live || !live.routes?.[part.partId]) return '';
    const route=live.routes[part.partId];
    if(!part.enabled) return 'Off';
    if(part.channel && part.channel!==live.channel) return 'Other channel';
    if(live.note<part.keyLow || live.note>part.keyHigh) return 'Outside keys';
    if(!route.velocity) return 'Layer skipped';
    if(route.velocity<part.velocityLow || route.velocity>part.velocityHigh) return 'Outside velocity';
    if(part.mute) return 'Muted';
    if(!part.hasInstrument && !part.hardware) return 'Empty part';
    if(part.hardware && !part.activeMidiOutputId) return 'MIDI unmapped';
    if(part.volume===0 || (!part.solo && parts.some(p=>p.solo))) return 'Mixer silenced';
    return route.percent===100?'Routed':'Routed '+route.percent+'%';
  }
  function arm(field) {learn={id:focus.partId,field,seq:$hostMidiActivity.seq};}
  $effect(()=>{
    const input=$hostMidiActivity;
    if(!learn || input.seq<=learn.seq || !input.attack || focus?.partId!==learn.id) return;
    const {field}=learn; learn=null;
    setBoundary(focus,field,field.startsWith('key')?input.attack.note:input.attack.velocity);
  });
  function blendStyle(part,group,member) {
    if(!group?.enabled || !member || !['key','velocity'].includes(group.source)) return '';
    const fade=drag?.id===part.partId && drag.field==='fade'?drag.value:member.crossfade;
    const scale=v=> group.source==='key' ? 100*(keySpan(Math.round(Math.max(0,Math.min(1,v))*127))[0]/whites) : 100*v;
    const lo=member.minimum, hi=member.maximum;
    return 'linear-gradient('+(group.source==='key'?'to right':'to top')+',transparent '+(lo===0?-1:scale(lo-fade))+'%, var(--part) '+scale(lo===0?0:lo+fade)+'%,var(--part) '+scale(hi===1?1:hi-fade)+'%,transparent '+(hi===1?101:scale(hi+fade))+'%)';
  }
</script>

{#if parts.length}
<section class="map" aria-label="Keys and velocity">
  <div class="lanes">
    {#each parts as part,i (part.partId)}
      {@const row=lane(part)}
      {@const extent=zoneExtent(row.keyLow,row.keyHigh)}
      {@const group=groupOf(part)}
      {@const member=memberOf(part,group)}
      {@const answer=result(part)}
      <div class="row" style={'--part:'+partColor(i)}>
        <div class="identity" class:active={part.partId===focus?.partId}>
          <input type="checkbox" disabled={!canPair(part)} checked={pair.includes(part.partId)}
            aria-label={'Pair '+hostPartLabel(part,i)} onchange={()=>toggle(part.partId)}/>
          <button type="button" onclick={()=>pick(part)} aria-pressed={part.partId===focus?.partId}>
            {hostPartLabel(part,i)}<small>{[group?.name,part.channel?'Ch '+part.channel:'',part.transpose?(part.transpose>0?'+':'')+part.transpose+' st':''].filter(Boolean).join(' · ')}</small>
          </button>
        </div>
        <div class="lane" role="group" aria-label={'Zone for '+hostPartLabel(part,i)}>
          <div class="zone" style:left={extent.left*100+'%'} style:width={extent.width*100+'%'}
            style:bottom={(row.velocityLow-1)/127*100+'%'} style:height={(row.velocityHigh-row.velocityLow+1)/127*100+'%'}></div>
          {#if member && group.enabled && ['velocity','key'].includes(group.source)}
            <div class="blend" style:background={blendStyle(part,group,member)}
              style:clip-path={`inset(${(127-row.velocityHigh)/127*100}% ${(1-extent.left-extent.width)*100}% ${(row.velocityLow-1)/127*100}% ${extent.left*100}%)`}></div>
          {/if}
          {#if live && live.routes?.[part.partId]}
            <span class="note" style:left={(keySpan(live.note)[0]+keySpan(live.note)[1])/2/whites*100+'%'}>
              <i class:filled={answer.startsWith('Routed') && live.routes[part.partId].percent>0} style:bottom={live.velocity/127*100+'%'}></i>
            </span>
          {/if}
          {#if !part.liveInput}
            {#each Object.keys(labels) as field}
              {@const horizontal=field.startsWith('key')}
              <button type="button" class="handle" class:horizontal class:vertical={!horizontal}
                style:left={(field==='keyLow'?extent.left:field==='keyHigh'?extent.left+extent.width:extent.left+extent.width*(field==='velocityLow'?.38:.62))*100+'%'}
                style:bottom={((field==='velocityLow'?row.velocityLow:field==='velocityHigh'?row.velocityHigh:(row.velocityLow+row.velocityHigh)/2)/127)*100+'%'}
                title={labels[field]} aria-label={labels[field]+' for '+hostPartLabel(part,i)}
                onpointerdown={e=>begin(e,part,field)} onpointermove={e=>move(e,part)} onpointerup={e=>commit(e,part)}
                onlostpointercapture={()=>drag=null} onkeydown={e=>{
                  if(e.key==='Escape') drag=null;
                  if(['ArrowLeft','ArrowRight','ArrowUp','ArrowDown'].includes(e.key)) {
                    e.preventDefault();setBoundary(part,field,part[field]+(['ArrowRight','ArrowUp'].includes(e.key)?1:-1));
                  }
                }}></button>
            {/each}
            {#if member && group.enabled}
              <button type="button" class="fade" aria-label={'Fade for '+hostPartLabel(part,i)} title="Crossfade"
                onpointerdown={e=>begin(e,part,'fade')} onpointermove={e=>move(e,part)} onpointerup={e=>commit(e,part)}
                onlostpointercapture={()=>drag=null} onkeydown={e=>{if(['ArrowLeft','ArrowRight'].includes(e.key)) {
                  e.preventDefault();setLayerMember(group.layerGroupId,part.partId,{crossfade:Math.max(0,Math.min(.5,member.crossfade+(e.key==='ArrowRight'?.01:-.01)))});
                }}}>◇</button>
            {/if}
          {/if}
        </div>
        <small class="answer">{answer}</small>
      </div>
    {/each}
    <div class="row scale"><span></span><div class="piano">
      {#each keys as k}
        {@const span=keySpan(k)}
        <span class:black={isBlack(k)} style:left={span[0]/whites*100+'%'} style:width={(span[1]-span[0])/whites*100+'%'}>
          {k%12===0?noteName(k):''}
        </span>
      {/each}
    </div></div>
    {#if pair.length>0}
      <div class="pair">
        <label>Layer two parts <select bind:value={method}><option value="velocity">By velocity</option><option value="key">By key</option>
          <option value="controller">By a controller</option><option value="turns">Taking turns</option></select></label>
        <button type="button" disabled={pair.length!==2} onclick={()=>{addLayerGroup('',pair,method);chosen=[];}}>Create layer</button>
      </div>
    {/if}
  </div>
  {#if focus && !focus.liveInput}
    <aside aria-label="Selected part zone"><strong>{hostPartTitle(focus)}</strong>
      <p>{noteName(focus.keyLow)}–{noteName(focus.keyHigh)} · velocity {focus.velocityLow}–{focus.velocityHigh}</p>
      {#if groups.length && !focus.midiSourcePartId}
        <label>Layer group <select value={groupOf(focus)?.layerGroupId ?? ''}
          onchange={e=>movePartLayerGroup(focus.partId,e.currentTarget.value)}>
          <option value="">Independent</option>
          {#each groups as group}<option value={group.layerGroupId}>{group.name}</option>{/each}
        </select></label>
      {/if}
      {#each Object.entries(labels) as [field,title]}
        {@const range=bounds(focus,field)}
        <label>{title}<input type="number" min={range[0]} max={range[1]} value={focus[field]}
          onchange={e=>setBoundary(focus,field,e.currentTarget.valueAsNumber)}/></label>
        <button type="button" onclick={()=>learn?.field===field?learn=null:arm(field)}>{learn?.field===field?'Listening…':'Play to set '+title.toLowerCase()}</button>
      {/each}
    </aside>
  {/if}
</section>
{/if}
<style>
  .map{display:flex;gap:1rem;align-items:start;flex-wrap:wrap;margin:0 0 1rem;color:var(--host-text)}
  .lanes{min-width:min(100%,26rem);flex:1}.row{display:grid;grid-template-columns:minmax(6rem,10rem) minmax(10rem,1fr) minmax(3rem,6rem);gap:.45rem;align-items:center;margin:.3rem 0}
  .identity{border-left:3px solid var(--part);display:flex;align-items:center;gap:.25rem;min-width:0}
  .identity button{text-align:left;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;color:inherit;background:none;border:0}
  .identity small{display:block;color:var(--host-text-soft)}.identity.active{background:var(--host-panel)}
  .lane,.piano{position:relative;height:3.2rem;min-width:0;border:1px solid var(--host-line);background:var(--host-panel)}
  .zone,.blend{position:absolute;pointer-events:none}.zone{background:var(--part);opacity:.58}.blend{inset:0;opacity:.28}
  .handle{position:absolute;transform:translate(-50%,50%);padding:0;min-width:0;min-height:0;background:var(--host-text);border:0;touch-action:none}
  .horizontal{height:.9rem;width:5px;cursor:ew-resize}.vertical{width:1rem;height:5px;cursor:ns-resize}
  .fade{position:absolute;right:.2rem;top:1px;font-size:.75rem;padding:0 .2rem;line-height:1.2;touch-action:none}
  .note{position:absolute;inset-block:0;width:1px;background:var(--host-text);pointer-events:none}
  .note i{position:absolute;left:-3px;width:6px;height:6px;border:1px solid var(--host-text);border-radius:50%;background:var(--host-panel)}
  .note i.filled{background:var(--host-text)}.piano{height:1.65rem}.piano span{position:absolute;inset-block:0;background:#ddd;color:#171717;border-right:1px solid #777;font:9px/2.4 sans-serif;text-align:center}
  .piano span.black{height:58%;background:#272a30;color:#fff;z-index:1}.answer,.pair{font-size:.8rem}
  .pair,aside label{display:flex;align-items:center;gap:.5rem}.pair{margin-top:.6rem}
  aside{display:grid;grid-template-columns:1fr auto;gap:.3rem .5rem;font-size:.8rem}
  aside p,aside strong{grid-column:1/-1;margin:0}aside input{width:4em;margin-left:auto}
  @media(max-width:540px){.row{grid-template-columns:6rem minmax(6rem,1fr) 3rem}.lanes{min-width:100%}}
</style>
