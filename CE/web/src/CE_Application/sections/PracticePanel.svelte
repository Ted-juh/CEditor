<script>
  import { onMount, onDestroy } from 'svelte';
  import HostKeyboard from './HostKeyboard.svelte';
  import { hostState, hostPractice, practiceCommand, openPracticeSong, showSurfaceStagePage } from '../stores/instrumentHost.js';
  import { noteName, whiteCount, keySpan } from '../utils/pianoGeometry.js';
  import { hostPartLabel } from '../utils/hostTargetContext.js';

  let song = $derived($hostPractice.song);
  let opts = $derived($hostPractice.options || {});
  let bars = $derived(song?.bars || []);
  let tracks = $derived(song?.tracks || []);
  let setup = $state(false);
  let results = $state(false);
  let seenRuns = $state(null);
  $effect(()=>{
    const current = $hostPractice.completed;
    if (seenRuns !== null && current !== undefined && current !== seenRuns) results = true;
    seenRuns = current ?? null;
  });
  function timingPlot(node, data) {
    function drawTiming({run,end}) {
      const ctx = node.getContext('2d');
      const w = node.width, h = node.height;
      ctx.clearRect(0,0,w,h);
      ctx.fillStyle='#596876'; ctx.fillRect(0,h/2,w,1);
      for (const dot of run.dots || []) {
        const x = clamp(dot.beat / Math.max(end,0.001),0,1) * (w-4);
        ctx.fillStyle = ['wrong','missed'].includes(dot.result) ? '#f27677' : '#76c4da';
        ctx.fillRect(x,h/2+clamp(dot.offset/8,-h/2+3,h/2-3),3,3);
      }
    }
    drawTiming(data);
    return {update:drawTiming};
  }
  let chart = $state();
  let canvasWidth = $state(0), canvasHeight = $state(0);
  let gesture = $state(null);
  const command = practiceCommand;
  const set = fields => command('setPracticeOptions',fields);
  const playing = () => $hostPractice.playing;
  const toggle = () => playing() ? command('practiceStop') : command('practicePlay');
  const clamp = (x,min,max) => Math.min(max,Math.max(min,x));

  let prepared = $derived.by(() => tracks.map(t => {
    let low = 127, high = 0, end = -Infinity;
    const ends = t.notes.map(n => {
      low = Math.min(low,n[2]); high = Math.max(high,n[2]);
      return end = Math.max(end,n[0]+n[1]);
    });
    return {...t,low,high,ends};
  }));
  let range = $derived.by(() => {
    const visible = prepared.filter(t => opts.maps?.find(m=>m.id===t.id)?.role !== 'off');
    return visible.length ? {low:Math.floor(Math.min(...visible.map(t=>t.low))/12)*12,
      high:Math.min(127,Math.ceil((Math.max(...visible.map(t=>t.high))+1)/12)*12-1)} : {low:48,high:83};
  });
  const optsMap = id => opts.maps?.find(m=>m.id === id) || {};
  const setMap = (id,fields) => set({maps:[{...optsMap(id),id,...fields}]});
  function firstEnd(ends,beat) {
    let a=0, b=ends.length;
    while (a<b) {const mid=Math.floor((a+b)/2); if (ends[mid]<beat) a=mid+1; else b=mid;}
    return a;
  }
  function draw(canvas,w,h,beat,range,prepared,mappings,hands,split,bars) {
    if (!canvas || !w || !h) return;
    const ctx = canvas.getContext('2d'), scale = window.devicePixelRatio || 1;
    if (canvas.width !== Math.round(w*scale) || canvas.height !== Math.round(h*scale)) {
      canvas.width=Math.round(w*scale); canvas.height=Math.round(h*scale);
    }
    ctx.setTransform(scale,0,0,scale,0,0);
    ctx.clearRect(0,0,w,h);
    const look=8, key=w/whiteCount(range.low,range.high), y=b=>h-(b-beat)/look*h;
    ctx.fillStyle='#26313b';
    for (let x=0;x<w;x+=key) ctx.fillRect(Math.round(x),0,1,h);
    ctx.font='12px system-ui';
    for (let i=0;i<bars.length;i++) {
      const [b,label]=bars[i]; if (b<beat) continue; if (b>beat+look) break;
      ctx.fillStyle='#455765'; ctx.fillRect(0,y(b),w,1); ctx.fillStyle='#c0ced7'; ctx.fillText(label,4,y(b)-3);
    }
    for (const t of prepared) {
      const map=mappings.find(m=>m.id===t.id); if(!map || map.role==='off') continue;
      for(let i=firstEnd(t.ends,beat); i<t.notes.length; i++) {
        const [b,d,p,,,finger]=t.notes[i]; if(b>beat+look) break; if(b+d<=beat) continue;
        const hand=map.role==='split' ? (p<split?'left':'right') : map.role;
        const self=hand !== 'rig' && (hands==='both'||hands===hand);
        const [left,right]=keySpan(p,range.low), margin=self?1:key*.13;
        const x=left*key+margin, width=Math.max(2,(right-left)*key-2*margin), top=y(b+d);
        ctx.fillStyle=self?'#488dc0':'#68747e'; ctx.fillRect(x,top,width,Math.max(2,d/look*h-1));
        if(width>21 && d/look*h>13) {ctx.fillStyle='#fff';ctx.fillText(noteName(p)+(finger?' · '+finger:''),x+2,Math.min(h-3,y(b)-3),width-3);}
      }
    }
  }
  $effect(()=>draw(chart,canvasWidth,canvasHeight,$hostPractice.beat||0,range,prepared,opts.maps||[],opts.hands,opts.split,bars));
  function barFromPointer(e) {
    const box=e.currentTarget.getBoundingClientRect(); return clamp(Math.floor((e.clientX-box.left)/box.width*bars.length),0,bars.length-1);
  }
  function timelineDown(e) {e.currentTarget.setPointerCapture(e.pointerId);const i=barFromPointer(e);gesture={first:i,last:i};}
  function timelineUp(e) {
    if(!gesture)return;
    const a=gesture.first,b=barFromPointer(e);gesture=null;
    if(a===b) command('practiceSeek',{bar:a});
    else set({loop:true,first:Math.min(a,b),last:Math.max(a,b)});
  }
  function keys(e) {
    if(!bars.length || e.repeat || e.ctrlKey || e.metaKey || e.altKey || e.target?.closest?.('input,select,textarea,button'))return;
    if(e.code==='Space')toggle();
    else if(e.key==='ArrowLeft'||e.key==='ArrowRight') command('practiceSeek',{bar:clamp($hostPractice.bar+(e.key==='ArrowLeft'?-1:1),0,bars.length-1)});
    else if(e.key.toLowerCase()==='l')set({loop:!opts.loop});
    else return;
    e.preventDefault();
  }
  onMount(()=>command('getPractice'));
  onDestroy(()=>{if(playing())command('practiceStop');});
</script>

<svelte:window onkeydown={keys}/>
<section class="practice">
  <header>
    <h2>{song?.title || 'Practice'}</h2>
    <label class="open">Open song <input type="file" accept=".mid,.midi,.musicxml,.xml,.mxl" onchange={e=>{
      if(e.currentTarget.files[0]){void openPracticeSong(e.currentTarget.files[0]);setup=true;results=false;}
      e.currentTarget.value='';
    }}/></label>
    {#if tracks.length}
      <button type="button" onclick={()=>setup=!setup} aria-expanded={setup}>Tracks</button>
      <button type="button" onclick={()=>showSurfaceStagePage('practice')}>Show on CTRL49</button>
      <button type="button" onclick={toggle}>{playing()?'Stop':'Play'}</button>
      <label>Tempo <input type="number" min="10" max="100" value={opts.tempo} onchange={e=>set({tempo:Number(e.currentTarget.value)})}/>%</label>
      <label>You play <select value={opts.hands} onchange={e=>set({hands:e.currentTarget.value})}>
        <option value="both">Both hands</option><option value="left">Left</option><option value="right">Right</option>
      </select></label>
      <label><input type="checkbox" checked={opts.wait} onchange={e=>set({wait:e.currentTarget.checked})}/> Wait for me</label>
      <label><input type="checkbox" checked={opts.loop} onchange={e=>set({loop:e.currentTarget.checked})}/> Loop</label>
      <label>Count-in <select value={opts.countIn} onchange={e=>set({countIn:Number(e.currentTarget.value)})}>
        <option value={0}>Off</option><option value={1}>1 bar</option><option value={2}>2 bars</option></select></label>
      {#if opts.runs?.length}<button type="button" onclick={()=>results=!results} aria-expanded={results}>Results</button>{/if}
    {/if}
  </header>
  {#if !tracks.length}
    <p>Open a MIDI or MusicXML song to practise through the current rack. For sheet music on paper or in a PDF, export a corrected MusicXML score from your notation program first.</p>
  {:else}
    {#if setup}
      <table><thead><tr><th>Track</th><th>Range</th><th>Notes</th><th>Who plays</th><th>Rig output</th></tr></thead><tbody>
      {#each prepared as t (t.id)}
        <tr><td>{t.name}</td><td>{noteName(t.low)}–{noteName(t.high)}<div class="range"><i style:left={t.low/128*100+'%'} style:width={(t.high-t.low+1)/128*100+'%'}></i></div></td><td>{t.notes.length}</td>
        <td><select aria-label={'Who plays '+t.name} value={optsMap(t.id).role} onchange={e=>setMap(t.id,{role:e.currentTarget.value})}>
          {#each [['left','Left hand'],['right','Right hand'],['split','Split at key'],['rig','Rig'],['off','Off']] as [value,label]}<option {value}>{label}</option>{/each}
        </select></td><td><select aria-label={'Rig output for '+t.name} value={optsMap(t.id).part||''} onchange={e=>setMap(t.id,{part:e.currentTarget.value})}>
          <option value="">Through keyboard</option>{#each $hostState.rack.parts as part,i (part.partId)}{#if !part.liveInput}<option value={part.partId}>{hostPartLabel(part,i)}</option>{/if}{/each}
        </select></td></tr>
      {/each}
      </tbody></table>
      <div class="settings"><label>Split key <input type="number" min="0" max="127" value={opts.split} onchange={e=>set({split:Number(e.currentTarget.value)})}/> {noteName(opts.split)}</label>
        <label>Rig level <input type="range" min="0" max="100" value={opts.rigLevel} onchange={e=>set({rigLevel:Number(e.currentTarget.value)})}/> {opts.rigLevel}%</label></div>
    {/if}
    <div class="position"><span>Bar {bars[$hostPractice.bar]?.[1] ?? '1'} / {bars.at(-1)?.[1]}</span>
      <div class="timeline" role="slider" tabindex="0" aria-label="Song position. Drag to set loop bars." aria-valuemin={1} aria-valuemax={bars.length} aria-valuenow={$hostPractice.bar+1}
        onpointerdown={timelineDown} onpointermove={e=>{if(gesture)gesture.last=barFromPointer(e);}} onpointerup={timelineUp} onpointercancel={()=>gesture=null}>
        {#if gesture || opts.loop}<i style:left={(gesture?Math.min(gesture.first,gesture.last):opts.first)/bars.length*100+'%'} style:width={((gesture?Math.abs(gesture.first-gesture.last):opts.last-opts.first)+1)/bars.length*100+'%'}></i>{/if}
        <b style:left={($hostPractice.bar/bars.length)*100+'%'}></b></div>
      {#if opts.loop}<span>Loop {bars[opts.first]?.[1]}–{bars[opts.last]?.[1]}</span>{/if}
    </div>
    <div class="readout">
      {#if $hostPractice.countdown}Count-in · {$hostPractice.countdown}
      {:else if $hostPractice.waiting}Waiting for {$hostPractice.next.slice(0,1).map(noteName).join('')}
      {:else if $hostPractice.feedback}{noteName($hostPractice.feedback.pitch)} · {$hostPractice.feedback.result}
        {#if ['early','late','on time'].includes($hostPractice.feedback.result)} ({Math.abs($hostPractice.feedback.offset)} ms){/if}
      {:else}Space to play · arrows move one bar · drag across the position bar to loop{/if}
    </div>
    <div class="roll" bind:clientWidth={canvasWidth} bind:clientHeight={canvasHeight}><canvas bind:this={chart} aria-label="Falling notes over the playable keyboard"></canvas></div>
    <HostKeyboard practiceRange={range} practiceFeedback={$hostPractice.feedback} practiceRig={$hostPractice.rig||[]}/>
    {#if results && $hostPractice.run}
      {@const run = $hostPractice.run}
      <section class="results"><h3>Last run · {run.accuracy}% right</h3>
      <p>{run.right} right · {run.wrong} wrong · {run.missed} missed {#if !run.wait}· {run.onTime} on time · {run.early} early · {run.late} late{/if}</p>
      {#if run.dots?.length}<canvas class="dots" width="800" height="60" role="img" aria-label="Note timing across the song"
        use:timingPlot={{run,end:song.end}}></canvas>{/if}
      {#each run.worst||[] as b}<button type="button" onclick={()=>{set({loop:true,first:b,last:b});command('practicePlay',{bar:b});}}>Loop bar {bars[b]?.[1]}</button>{/each}
      {#if run.nextTempo}<button type="button" onclick={()=>{set({tempo:run.nextTempo}); command('practicePlay',{bar:opts.loop?opts.first:0});}}>Again at {run.nextTempo}%</button>{/if}
      <details><summary>Runs ({opts.runs?.length||0})</summary>{#each opts.runs||[] as past}<div>{past.tempo}% tempo · {past.accuracy}% right</div>{/each}</details>
      </section>
    {/if}
  {/if}
</section>
<style>
  .practice {height:100%; min-height:340px; display:flex; flex-direction:column; overflow:auto; gap:8px; color:var(--host-text);}
  header,.position,.settings {display:flex; gap:12px; align-items:center; flex-wrap:wrap;}
  h2,h3,p {margin:3px 0;} label {display:inline-flex;align-items:center;gap:5px;}
  input[type=number] {width:54px;} .open {position:relative; border:1px solid var(--host-border,#49535d); border-radius:4px; padding:4px 10px;}
  .open input {position:absolute;inset:0;opacity:0;width:100%;cursor:pointer;} .open:focus-within {outline:2px solid var(--host-accent);}
  table {align-self:flex-start;border-collapse:collapse;} th,td {text-align:left;padding:3px 12px 3px 0;}
  .range,.timeline {position:relative;background:#273745;border-radius:4px;} .range{height:4px;min-width:80px;}
  i,.timeline b {position:absolute;inset-block:0;background:#528aac;} .timeline {flex:1;height:16px; touch-action:none; cursor:crosshair;}
  .timeline b {width:3px;background:white;} .roll {position:relative; flex:1;min-height:200px;background:#141c23;overflow:hidden;}
  .roll canvas {position:absolute;inset:0;width:100%;height:100%;} .readout {min-height:1.4em;}
  .results {padding:8px; border-top:1px solid var(--host-border,#49535d);} .results .dots{width:min(100%,700px);height:60px;display:block;}
</style>
