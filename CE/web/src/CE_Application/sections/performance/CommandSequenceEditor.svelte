<script>
  import {hostState, setCommandSequence, testCommandSequence, captureCommandSequence} from '../../stores/instrumentHost.js';
  import {performanceCommands as commands, commandTargets, performancePayload} from '../../utils/performanceCommands.js';
  let {owner, steps = []} = $props();
  let open = $state(false), draft = $state([]), search = $state(''), adding = $state(false), dragged = -1;
  let available = $derived(commands.filter(def => (def.title + ' ' + def.group).toLowerCase().includes(search.trim().toLowerCase())));
  const copy = rows => (rows ?? []).map(step => ({...step}));
  const definition = step => commands.find(def => def.id === step.action);
  function add(def) {
    const first = commandTargets($hostState,def.target)[0];
    draft.push({action:def.id, when:'now', ...(def.target ? {target:first?.id ?? '', targetName:first?.label ?? ''} : {}),
      ...(def.valueField ? {value:def.id === 'tempo' ? Math.round($hostState.performance?.transport?.tempo || 120) : def.min} : {})});
    search = ''; adding = false;
  }
  function move(from,to) {
    if (from < 0 || to < 0 || from >= draft.length || to >= draft.length || from === to) return;
    const [step] = draft.splice(from,1);
    draft.splice(to,0,step);
  }
  let valid = $derived(draft.every(step => performancePayload(step.action,step.target,step.value)
    && (step.when !== 'afterBars' || Number.isInteger(step.bars) && step.bars >= 1 && step.bars <= 128)
    && (!step.rampBars || Number.isInteger(step.rampBars) && step.rampBars >= 0 && step.rampBars <= 128)));
</script>
{#if !$hostState.player && !$hostState.stageLocked}
  {#if !open}
    <button type="button" onclick={() => { draft=copy(steps); open=true; }}>Command sequence{steps?.length ? ' · ' + steps.length : ''}</button>
  {:else}
    <fieldset class="sequence"><legend>Command sequence</legend>
      {#each draft as step, index}
        {@const def = definition(step)}
        <div class="step" ondragover={e => e.preventDefault()} ondrop={e => {e.preventDefault(); move(dragged,index); dragged=-1;}} role="group" aria-label={'Step ' + (index + 1)}>
          <button type="button" draggable="true" ondragstart={() => dragged=index} ondragend={() => dragged=-1}
            aria-label={'Reorder step ' + (index+1)} title="Drag to reorder" onkeydown={e => {
              if(e.key === 'ArrowUp' || e.key === 'ArrowDown') { e.preventDefault(); move(index,index + (e.key === 'ArrowUp' ? -1 : 1)); }
            }}>↕</button>
          <strong>{def?.title || step.action}</strong>
          {#if def?.target}
            {@const targets = commandTargets($hostState,def.target)}
            <select aria-label="Command target" value={step.target} onchange={e => {
              step.target=e.currentTarget.value; step.targetName=targets.find(t=>t.id===step.target)?.label ?? '';
            }}>
              {#if !targets.some(t=>t.id===step.target)}<option value={step.target}>{step.targetName || 'Choose a target'}</option>{/if}
              {#each targets as target}<option value={target.id}>{target.label}</option>{/each}
            </select>
          {/if}
          {#if def?.valueField}
            <label>{def.unit} <input type="number" min={def.min} max={def.max} step="any" bind:value={step.value}/></label>
          {/if}
          <select aria-label="Run step" bind:value={step.when} onchange={() => {if(step.when==='afterBars') step.bars ||= 1;}}>
            <option value="now">At once</option><option value="nextBar">Next bar</option><option value="afterBars">After bars</option>
          </select>
          {#if step.when==='afterBars'}<label>Bars <input type="number" min="1" max="128" bind:value={step.bars}/></label>{/if}
          {#if step.action==='macro'}<label>Glide (bars) <input type="number" min="0" max="128" value={step.rampBars ?? 0}
            onchange={e=>step.rampBars=e.currentTarget.valueAsNumber}/></label>{/if}
          <button type="button" aria-label={'Remove step '+(index+1)} onclick={()=>draft.splice(index,1)}>×</button>
        </div>
      {/each}
      {#if adding}
        <input aria-label="Find command" placeholder="Find command" bind:value={search}/>
        <div class="choices">
          {#each available as def}
            <button type="button" onclick={()=>add(def)}>{def.title} <small>{def.group}</small></button>
          {/each}
        </div>
      {/if}
      <div class="actions">
        <button type="button" disabled={draft.length>=64} onclick={()=>adding=!adding}>+ Step</button>
        {#if $hostState.sequenceCapturing}
          <button type="button" onclick={()=>captureCommandSequence(false)}>Stop recording</button>
        {:else}
          <button type="button" onclick={()=>captureCommandSequence(true)}>Record sequence</button>
          {#if $hostState.sequenceCapture?.length}
            <button type="button" disabled={draft.length+$hostState.sequenceCapture.length>64}
              onclick={()=>draft.push(...copy($hostState.sequenceCapture))}>Insert recording ({$hostState.sequenceCapture.length})</button>
          {/if}
        {/if}
        <button type="button" disabled={!valid || !draft.length} onclick={()=>testCommandSequence(copy(draft))}>Try</button>
        <button type="button" disabled={!valid} onclick={()=>{setCommandSequence(owner,copy(draft));open=false;}}>Save sequence</button>
        <button type="button" onclick={()=>open=false}>Close</button>
      </div>
    </fieldset>
  {/if}
{/if}
<style>
  .sequence{min-width:0;border:1px solid var(--border,#41505c);border-radius:4px;padding:.5rem;}
  .step,.actions,.choices{display:flex;align-items:center;flex-wrap:wrap;gap:.4rem;margin:.35rem 0;}
  .step input{width:5em}.choices{max-height:10rem;overflow-y:auto}.choices small{opacity:.65}
</style>
