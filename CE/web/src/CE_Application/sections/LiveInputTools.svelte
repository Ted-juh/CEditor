<script>
  import {onDestroy} from 'svelte';
  import {inputToolsState} from '../stores/hostMeters.js';
  import {inputPerformanceTool} from '../stores/instrumentHost.js';
  let {partId}=$props();
  const s=$derived($inputToolsState[partId] ?? {});
  const pitch=$derived(s.frequency>0 ? 69+12*Math.log2(s.frequency/440) : null);
  const note=$derived(pitch===null ? '' : Math.round(pitch));
  const names=['C','C♯','D','D♯','E','F','F♯','G','G♯','A','A♯','B'];
  let tuningPart='';
  function act(action){
    if(action==='tune') tuningPart=partId;
    if(action==='endTune') tuningPart='';
    inputPerformanceTool(partId,action);
  }
  onDestroy(()=>{if(tuningPart || s.tuning) inputPerformanceTool(tuningPart || partId,'endTune');});
</script>
<div class="tools">
  <button type="button" aria-pressed={s.tuning===true} onclick={()=>act(s.tuning?'endTune':'tune')}>Tuner</button>
  {#if s.tuning}<strong>{pitch===null?'Play one note':names[(note+120)%12]+(Math.floor(note/12)-1)+' · '+Math.round((pitch-note)*100)+' cents'}</strong><span>Output muted</span>{/if}
  <strong>Audio loop</strong>
  <button disabled={s.mode==='Recording'} onclick={()=>act('record')}>Record</button>
  <button disabled={!s.seconds} onclick={()=>act('play')}>Play</button>
  <button disabled={!s.seconds} onclick={()=>act('overdub')}>Overdub</button>
  <button disabled={!s.seconds && s.mode!=='Recording'} onclick={()=>act('stop')}>Stop</button>
  <button disabled={!s.seconds && s.mode!=='Recording'} onclick={()=>act('clear')}>Clear</button>
  <span>{s.mode ?? 'Empty'}{s.seconds?' · '+s.seconds.toFixed(1)+' s':''}</span>
</div>
<style>.tools{display:flex;gap:.45em;align-items:center;flex-wrap:wrap}</style>
