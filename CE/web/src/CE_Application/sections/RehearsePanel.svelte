<script>
  import { hostState, setlistGo, startRehearsalRun, finishPerformanceRecording,
           replayPerformanceTake, stopPerformanceReplay, setRehearsalNote, setRehearsalLoop } from '../stores/instrumentHost.js';
  const performance=$derived($hostState.performance);
  const set=$derived(performance.setlist);
  const song=$derived(set.items[set.currentIndex]);
  const sections=$derived(song ? song.sections : performance.arrangement.items);
  let chosen=$state('');
  const section=$derived(sections.find(s=>s.itemId===chosen) ?? sections[0]);
  const last=$derived(performance.performanceTakes.filter(t=>t.rehearsal).at(-1));
  const loop=$derived(performance.arrangement.rehearsalLoopId);
  const recording=$derived(performance.performanceRecorder.recording);
  const replay=$derived(performance.performanceReplay.state!=='idle');
</script>
<main class="rehearse" aria-label="Rehearse">
  <h2>Rehearse</h2>
  <div class="row">
    {#if set.items.length}
      <label>Song <select value={set.currentIndex} onchange={e=>{chosen='';setlistGo(Number(e.currentTarget.value));}}>
        {#if set.currentIndex<0}<option value={-1}>Choose a song</option>{/if}
        {#each set.items as s,i}<option value={i}>{s.name}</option>{/each}
      </select></label>
    {/if}
    {#if sections.length}
      <label>Section <select value={section?.itemId} onchange={e=>chosen=e.currentTarget.value}>
        {#each sections as s}<option value={s.itemId}>{s.name}</option>{/each}
      </select></label>
      <button disabled={section?.missing || replay} aria-pressed={loop===section?.itemId}
        onclick={()=>setRehearsalLoop(loop===section.itemId?'':section.itemId)}>
        {loop===section.itemId?'Stop section loop':'Loop section'}
      </button>
    {/if}
  </div>
  {#if section}
    {#key section.itemId}
      <label>Rehearsal note for {section.name}
        <textarea value={section.rehearsalNote} placeholder="Pin a note to this section" rows="3"
          onchange={e=>setRehearsalNote(song?.itemId ?? '',section.itemId,e.currentTarget.value)}></textarea>
      </label>
    {/key}
    {#if section.chart}<pre>{section.chart}</pre>{/if}
  {:else}<p>Add sections in Songs to rehearse a passage.</p>{/if}
  <h3>Run-through</h3>
  <div class="row">
    <button disabled={replay} onclick={()=>recording?finishPerformanceRecording():startRehearsalRun(song?.name || 'Rehearsal')}>
      {recording?'Finish run-through':'Record MIDI and controls'}
    </button>
    {#if replay}<button onclick={stopPerformanceReplay}>Stop replay</button>
    {:else if last}<button disabled={recording} onclick={()=>replayPerformanceTake(last.takeId)}>Hear last run · {last.name}</button>{/if}
  </div>
</main>
<style>
  .rehearse { padding:1rem; color:var(--host-text); overflow:auto; }
  .row { display:flex;align-items:end;gap:.65rem;flex-wrap:wrap;margin:.75rem 0; }
  label { display:grid;gap:.35rem; }
  textarea,pre { max-width:52rem;white-space:pre-wrap; }
</style>
