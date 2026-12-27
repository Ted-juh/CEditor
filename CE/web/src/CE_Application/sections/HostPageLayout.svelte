<script>
  import {createControl,COMPONENT_TYPES} from '../models/componentTypes.js';
  import {hostState,layoutDraft,requestPageLayout,setPageLayout,setLayoutBinding,previewPageLayout} from '../stores/instrumentHost.js';
  import { deepClone } from '../utils/deepClone.js';
  import {flatControls} from '../utils/containment.js';
  import {collectExportParameters} from '../utils/exportParameters.js';
  import {commandTargets,performanceCommands} from '../utils/performanceCommands.js';
  let {page}=$props(), error=$state(''), selected=$state('');
  let editing=$state(false), draft=$state.raw(null), type=$state('Knob'), chosen=$state(''), drag;
  $effect(()=>{
    const answer=$layoutDraft;
    if(editing && answer?.pageId===page.pageId)
      draft=deepClone(answer.document ?? {formatVersion:4,name:page.name,width:640,height:320,controls:[]});
  });
  function addControl(){
    const id='layout_'+Array.from(crypto.getRandomValues(new Uint8Array(16)),b=>b.toString(16).padStart(2,'0')).join('');
    const names=new Set(flatControls(draft.controls).map(c=>c._children.Core.name));
    let number=1;
    while(names.has(type+' '+number)) number++;
    const c=createControl(type,{Core:{id,name:type+' '+number},Transform:{x:16,y:16}});
    draft={...draft,controls:[...draft.controls,c]};chosen=id;
  }
  function place(id,x,y) {
    draft={...draft,controls:draft.controls.map(c=>{
      if(c._children.Core.id!==id) return c;
      const t=c._children.Transform;
      return {...c,_children:{...c._children,Transform:{...t,x:Math.round(Math.max(0,Math.min(draft.width-t.width,x))),y:Math.round(Math.max(0,Math.min(draft.height-t.height,y)))}}};
    })};
  }
  function saveDraft(){
    const doc={...draft};
    const existing=doc.exportParameters ?? [];
    const derived=collectExportParameters({...doc,exportParameters:[]});
    const names=new Set(flatControls(doc.controls).map(c=>c._children.Core.name));
    doc.exportParameters=collectExportParameters({...doc,exportParameters:[
      ...existing.filter(p=>names.has(p.controlName)),...derived.filter(p=>!existing.some(e=>e.id===p.id))]});
    setPageLayout(page.pageId,doc,true);editing=false;
  }
  const controls=$derived(page.layoutControls ?? []);
  const control=$derived(controls.find(c=>c.id===selected) ?? controls[0]);
  const binding=$derived(page.layoutBindings?.[control?.id] ?? {});
  const action=$derived(performanceCommands.find(a=>a.id===binding.step?.action));
  function bind(fields) {
    if(control) setLayoutBinding(page.pageId,control.id,{min:control.min,max:control.max,...fields});
  }
  async function load(file) {
    if(!file) return;
    try {
      if(file.size>32*1024*1024) throw Error('Choose a panel smaller than 32 MB.');
      const doc=JSON.parse(await file.text());
      if(!Array.isArray(doc.controls)) throw Error('Choose a CONspire panel.');
      doc.exportParameters=collectExportParameters(doc);
      if(!doc.exportParameters.length) throw Error('This layout has no exported controls.');
      setPageLayout(page.pageId,doc);error='';
    } catch(e) {error=e.message;}
  }
</script>
<details>
  <summary>Panel layout{page.layoutName ? ' · '+page.layoutName : ''}</summary>
  <button type="button" onclick={()=>{requestPageLayout(page.pageId);draft=null;editing=true;}}>Edit layout</button>
  {#if editing && draft}
    <div class="tools">
      <select aria-label="Control type" bind:value={type}>{#each Object.keys(COMPONENT_TYPES) as t}<option>{t}</option>{/each}</select>
      <button onclick={addControl}>Add control</button>
      <button disabled={!chosen} onclick={()=>{draft={...draft,controls:draft.controls.filter(c=>c._children.Core.id!==chosen)};chosen='';}}>Remove control</button>
      <button onclick={saveDraft}>Save layout</button><button onclick={()=>editing=false}>Cancel</button>
    </div>
    <div class="canvas" style:aspect-ratio={draft.width+'/'+draft.height}>
      {#each draft.controls as c (c._children.Core.id)}
        {@const id=c._children.Core.id}
        {@const t=c._children.Transform}
        <button type="button" class:chosen={id===chosen} aria-label={'Position '+c._children.Core.name}
          style:left={100*t.x/draft.width+'%'} style:top={100*t.y/draft.height+'%'}
          style:width={100*t.width/draft.width+'%'} style:height={100*t.height/draft.height+'%'}
          onpointerdown={e=>{chosen=id;const box=e.currentTarget.parentElement.getBoundingClientRect();
            drag={x:e.clientX,y:e.clientY,dx:t.x,dy:t.y,sx:draft.width/box.width,sy:draft.height/box.height};e.currentTarget.setPointerCapture(e.pointerId);}}
          onpointermove={e=>{if(drag && id===chosen) place(id,drag.dx+(e.clientX-drag.x)*drag.sx,drag.dy+(e.clientY-drag.y)*drag.sy);}}
          onpointerup={()=>drag=null} onlostpointercapture={()=>drag=null}
          onkeydown={e=>{const d={ArrowLeft:[-1,0],ArrowRight:[1,0],ArrowUp:[0,-1],ArrowDown:[0,1]}[e.key];if(d){e.preventDefault();chosen=id;place(id,t.x+d[0],t.y+d[1]);}}}>{c._children.Core.name}</button>
      {/each}
    </div>
  {/if}
  <label>Import layout <input type="file" accept=".conspire,application/json" onchange={e=>load(e.currentTarget.files[0])}/></label>
  {#if error}<span role="alert">{error}</span>{/if}
  {#if control}
    <label>Control <select bind:value={selected}>{#each controls as c}<option value={c.id}>{c.label || c.id}</option>{/each}</select></label>
    <label>Target <select value={binding.kind ?? ''} onchange={e=>bind({kind:e.currentTarget.value})}>
      <option value="">Unassigned</option><option value="slot">Page assignment</option><option value="macro">Macro</option><option value="command">Command</option>
    </select></label>
    {#if binding.kind==='slot' || binding.kind==='macro'}
      <select aria-label="Binding destination" value={binding.target ?? ''} onchange={e=>bind({...binding,target:e.currentTarget.value})}>
        <option value="">Choose target</option>
        {#each (binding.kind==='macro'?$hostState.rack.macros:page.slots.filter(s=>s.assigned)) as row}
          <option value={row.slotId ?? row.macroId}>{row.displayName || row.label || row.name || row.slotId}</option>
        {/each}
      </select>
    {:else if binding.kind==='command'}
      <select aria-label="Performance command" value={binding.step?.action ?? ''} onchange={e=>{
        const def=performanceCommands.find(d=>d.id===e.currentTarget.value);
        if(def) bind({...binding,step:{action:def.id,value:def.min ?? 0}});
      }}>
        <option value="">Choose command</option>
        {#each performanceCommands as def}<option value={def.id}>{def.title}</option>{/each}
      </select>
      {#if action?.target}<select aria-label="Command target" value={binding.step.target ?? ''} onchange={e=>bind({...binding,step:{...binding.step,target:e.currentTarget.value}})}>
        <option value="">Choose target</option>{#each commandTargets($hostState,action.target) as t}<option value={t.id}>{t.label}</option>{/each}
      </select>{/if}
      {#if action?.valueField}<input type="number" aria-label="Command value" min={action.min} max={action.max} value={binding.step.value}
        onchange={e=>bind({...binding,step:{...binding.step,value:e.currentTarget.valueAsNumber}})} />{/if}
    {/if}
    <button type="button" onclick={()=>previewPageLayout(page.pageId)}>Preview layout</button>
  {/if}
</details>
<style>
  .canvas { position:relative; width:min(640px,65vw); overflow:hidden; border:1px solid var(--host-text-dim); background:var(--host-bg,#171b20); }
  .canvas button {position:absolute;overflow:hidden;touch-action:none;padding:0;}
  .canvas button.chosen {outline:2px solid var(--host-accent,#60c9d1);}
  .tools {display:flex; flex-wrap:wrap; gap:.3em;}
  details { margin-block:.25rem; }
  summary { cursor:pointer; }
  details[open] label { display:block; margin:.4em 0; }
  select,input { max-width:18em; }
</style>
