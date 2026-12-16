<script>
  import HostPageLayout from './HostPageLayout.svelte';
  import PageMap from './PageMap.svelte';
  let pendingRemoval=$state('');
  import {renameShortcutBank, removeControlPage, hostState, setControllerNavigation, renameControlPage, addControlPage, addEnvelopePage} from '../stores/instrumentHost.js';
  import {controllerPages, groups} from '../screen/controllerPages.js';
  let {close, initialGroup = 0} = $props();
  let group = $state(0), bank = $state(0), editing = $state(false), mapping = $state(false), dragged = $state('');
  let panel;
  let initialized = false;
  $effect(() => { if (!initialized) { group = initialGroup; initialized = true; panel?.scrollIntoView({block:'nearest'}); } });
  const rows = $derived(controllerPages($hostState));
  const list = $derived(rows.filter(r => r.group === group));
  const banks=$derived($hostState.rack.shortcutBanks ?? []);
  const activeBank=$derived(banks.find(b=>b.index===bank));
  const lastBank = $derived(Math.max(bank, ...banks.map(b=>b.index), ...list.map(r=>Math.floor(r.shortcut/5))));
  function bankLabel(index) {
    const entry = banks.find(b=>b.index===index);
    const part = entry && $hostState.rack.parts.findIndex(p=>p.partId===entry.partId);
    if (part != null && part>=0) {
      const number = String(part+1).padStart(2,'0');
      return `Part ${number} · ${entry.name} (Bank ${index+1})`;
    }
    return entry?.name ? `${entry.name} (Bank ${index+1})` : `Bank ${index+1}`;
  }
  function save(next) {
    setControllerNavigation(next.map(({id,shortcut,sequential}) => ({id,shortcut,sequential})));
  }
  function move(id,target) {
    if (!target || id===target) return;
    const next = [...rows], from = next.findIndex(r => r.id===id), to = next.findIndex(r => r.id===target);
    if (from<0 || to<0 || next[from].group !== next[to].group) return;
    next.splice(to,0,next.splice(from,1)[0]); save(next);
  }
  function assign(slot,id) {
    const previous = list.find(r => r.id===id)?.shortcut ?? -1;
    save(rows.map(r => r.group !== group ? r : r.id===id ? {...r,shortcut:slot} :
      r.shortcut===slot ? {...r,shortcut:previous} : r));
  }
</script>
<section bind:this={panel} class="manager" aria-label="Manage pages">
  <header><strong>Manage pages</strong><span>{$hostState.rack.name}</span><button onclick={close}>Done</button></header>
  <nav aria-label="Page groups">{#each groups as name,i}<button aria-pressed={group===i} onclick={() => {group=i;bank=0;dragged='';}}>{name}</button>{/each}</nav>
  <table><thead><tr><th>Order</th><th>Page</th><th>In Page ‹ ›</th><th>Shortcut</th></tr></thead><tbody>
  {#each list as row,i (row.id)}
    <tr draggable="true" ondragstart={e => {dragged=row.id;e.dataTransfer.setData('text/plain',row.id);}} ondragend={() => dragged=''}
        ondragover={e => e.preventDefault()} ondrop={e => {e.preventDefault();move(dragged,row.id);}}>
      <td><button aria-label={'Move '+row.name+' up'} disabled={!i} onclick={()=>move(row.id,list[i-1]?.id)}>↑</button>
      <button aria-label={'Move '+row.name+' down'} disabled={i===list.length-1} onclick={()=>move(row.id,list[i+1]?.id)}>↓</button></td>
      <td>{#if group===0}<input aria-label={'Rename '+row.name} value={row.name} onchange={e=>{const n=e.currentTarget.value.trim();if(n) renameControlPage(row.id,n);}} />
        {#each $hostState.rack.pages.filter(p=>p.pageId===row.id) as page}
          <small>{page.presetRecordId?'Preset · '+page.presetName:page.fromTouches?'From touched controls':page.generated?'Auto · '+($hostState.rack.parts.find(p=>p.partId===page.generatedForPartId)?.pluginName||'Instrument'):'Yours'}</small>
          <HostPageLayout {page} />
          {#each page.usedBy as use}<small>{use}</small>{/each}
        {/each}
        {#if $hostState.rack.pages.some(p=>p.pageId===row.id && p.envelopeLayout)}
          {#if pendingRemoval===row.id}
            <button type="button" onclick={()=>{pendingRemoval='';removeControlPage(row.id);}}>Remove {row.name}?</button>
            <button type="button" onclick={()=>pendingRemoval=''}>Cancel</button>
          {:else}
            <button type="button" aria-label={'Remove '+row.name} onclick={()=>pendingRemoval=row.id}>Remove ADSR page</button>
          {/if}
        {/if}{:else}{row.name}{/if}{#if row.id==='rack'} <small>Main</small>{:else if row.id==='presets'} <small>Browse</small>{:else if row.id==='help'} <small>Shift + Setup</small>{/if}</td>
      <td><input type="checkbox" aria-label={'Include '+row.name+' in Page Left and Right'} checked={row.sequential} disabled={row.locked}
        onchange={()=>save(rows.map(r=>r.id===row.id?{...r,sequential:!r.sequential}:r))}/></td>
      <td>{row.locked?'Needs setlists':row.shortcut<0?'—':'Bank '+(1+Math.floor(row.shortcut/5))+' · '+row.shortcut%5}</td>
    </tr>
  {/each}</tbody></table>
  <footer>{#if !group}<button onclick={()=>addControlPage()}>+ Surface page</button><button onclick={addEnvelopePage}>+ ADSR page</button>{/if}
    <button aria-pressed={editing} onclick={()=>editing=!editing}>Edit shortcuts</button>
    {#if !group}<button aria-pressed={mapping} data-testid="page-map-toggle" title="Each page as a box, each switch above the pads that goes to another page as an arrow" onclick={()=>mapping=!mapping}>Page map</button>{/if}</footer>
  {#if mapping && !group}<PageMap />{/if}
  {#if editing}
    <div class="banks">
      {#if group===0 && banks.length}
        <label>Part bank <select aria-label="Part bank" value={bank} onchange={e=>bank=Number(e.currentTarget.value)}>
          {#each Array.from({length:lastBank+1},(_,i)=>i) as index}
            <option value={index}>{bankLabel(index)}</option>
          {/each}
        </select></label>
      {/if}
      <button aria-label="Previous shortcut bank" disabled={!bank} onclick={()=>bank--}>‹</button>
      {#if group!==0 || !banks.length}<span>Bank {bank+1}</span>{/if}
      <button aria-label="Next shortcut bank" disabled={bank>=199} onclick={()=>bank++}>›</button>
      {#if group===0 && activeBank}
        <label>Bank name <input aria-label="Bank name" maxlength="48" value={activeBank.name}
          onchange={e=>renameShortcutBank(bank,activeBank.partId,e.currentTarget.value)} /></label>
      {/if}
      <span>Shift + {String.fromCharCode(65+group)}, 0–4</span>
    </div>
    <div class="slots">{#each [0,1,2,3,4] as key}<label>{key}<select aria-label={'Shortcut '+key} value={list.find(r=>r.shortcut===bank*5+key)?.id??''} onchange={e=>assign(bank*5+key,e.currentTarget.value)}>
    <option value="">Unassigned</option>{#each list as row}<option value={row.id} disabled={row.locked}>{row.name}</option>{/each}</select></label>{/each}</div>
  {/if}
</section>
<style>
.manager{padding:1rem;background:var(--skin-card, #171d23);border:1px solid var(--skin-gridS, #394650);border-radius:5px;color:var(--skin-text, #dee5ea)}
header,nav,footer,.banks,.slots{display:flex;align-items:center;gap:.6rem;flex-wrap:wrap}header button{margin-left:auto}header span,small{color:var(--skin-label, #9eb0bc)}nav,footer,.banks{margin:.8rem 0}table{width:100%;border-collapse:collapse;text-align:left}td,th{padding:.45rem;border-bottom:1px solid var(--skin-grid, #34404a)}th{font-weight:500;color:var(--skin-label, #a6b7c2)}
button,select,input:not([type=checkbox]){background:var(--skin-raised, #202932);color:inherit;border:1px solid var(--skin-gridS, #44525f);border-radius:4px;padding:.35rem .55rem}button[aria-pressed=true]{border-color:var(--skin-primary, #e6ae53)}button:disabled{opacity:.45}.slots label{display:grid;gap:.3rem}
</style>
