<script>
  import { onMount, onDestroy, untrack } from 'svelte';
  import HostKeyboard from './HostKeyboard.svelte';
  import { hostState, hostPractice, practiceCommand, openPracticeSong, closePracticeSong, showSurfaceStagePage } from '../stores/instrumentHost.js';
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
  let ruler = $state();
  let rulerWidth = $state(0), scrollLeft = $state(0);
  const cellWidth = 44;
  const firstVisible = $derived(Math.max(0, Math.floor(scrollLeft / cellWidth) - 1));
  const visibleBars = $derived(bars.slice(firstVisible, firstVisible + Math.ceil(rulerWidth / cellWidth) + 3));
  const currentBar = $derived($hostPractice.bar ?? 0);
  $effect(() => {
    const selected = currentBar, node = ruler, score = song;
    if (!node || !score) return;
    untrack(() => {
      if (gesture) return;
      const x = selected * cellWidth;
      if (x < node.scrollLeft || x + cellWidth > node.scrollLeft + node.clientWidth)
        node.scrollLeft = Math.max(0, x - Math.floor(node.clientWidth / cellWidth / 3) * cellWidth);
    });
  });
  function barFromPointer(e) {
    const box = ruler.getBoundingClientRect();
    return clamp(Math.floor((e.clientX - box.left + ruler.scrollLeft) / cellWidth), 0, bars.length - 1);
  }
  function timelineDown(e) {
    if (e.button !== 0 || !e.isPrimary) return;
    e.currentTarget.setPointerCapture(e.pointerId);
    const i = barFromPointer(e);
    gesture = {first:i,last:i};
  }
  function timelineMove(e) {
    if (!gesture || !e.isPrimary) return;
    const box = ruler.getBoundingClientRect();
    if (e.clientX < box.left || e.clientX > box.right)
      ruler.scrollLeft += clamp(e.clientX - clamp(e.clientX,box.left,box.right), -cellWidth, cellWidth);
    gesture.last = barFromPointer(e);
  }
  function timelineUp(e) {
    if (!gesture || !e.isPrimary) return;
    const a=gesture.first,b=barFromPointer(e);gesture=null;
    if(a===b) command('practiceSeek',{bar:a});
    else set({loop:true,first:Math.min(a,b),last:Math.max(a,b)});
  }
  function jumpToBar(input) {
    const n = Number(input.value);
    if (input.value && Number.isInteger(n)) command('practiceSeek',{bar:clamp(n,1,bars.length)-1});
    input.value = String(input.value && Number.isInteger(n) ? clamp(n,1,bars.length) : currentBar+1);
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
    <div class="song-row"><h2>{song?.title || 'Practice'}</h2>
    <label class="open">Open song <input type="file" accept=".mid,.midi,.musicxml,.xml,.mxl" onchange={e=>{
      if(e.currentTarget.files[0]){void openPracticeSong(e.currentTarget.files[0]);setup=false;results=false;}
      e.currentTarget.value='';
    }}/></label>
    {#if tracks.length}
      <button type="button" onclick={()=>{closePracticeSong();gesture=null;scrollLeft=0;setup=false;results=false;}}>Clear song</button>
    {/if}
    </div>
    {#if tracks.length}
      <div class="transport">
      <button class="play" type="button" onclick={toggle}>{playing()?'Stop':'Play'}</button>

      <label>Speed <input type="number" min="10" max="100" value={opts.tempo} onchange={e=>set({tempo:Number(e.currentTarget.value)})}/>%</label>
      <label>You play <select value={opts.hands} onchange={e=>set({hands:e.currentTarget.value})}>
        <option value="both">Both hands</option><option value="left">Left</option><option value="right">Right</option>
      </select></label>
      <label><input type="checkbox" checked={opts.wait} onchange={e=>set({wait:e.currentTarget.checked})}/> Wait for me</label>
      <label><input type="checkbox" checked={opts.loop} onchange={e=>set({loop:e.currentTarget.checked})}/> Loop</label>
      <label>Count-in <select value={opts.countIn} onchange={e=>set({countIn:Number(e.currentTarget.value)})}>
        <option value={0}>Off</option><option value={1}>1 bar</option><option value={2}>2 bars</option></select></label>
      <button type="button" onclick={()=>setup=!setup} aria-expanded={setup}>Tracks ({tracks.length})</button>
      <button type="button" onclick={()=>showSurfaceStagePage('practice')}>Show on CTRL49</button>
      {#if opts.runs?.length}<button type="button" onclick={()=>results=!results} aria-expanded={results}>Results</button>{/if}
      </div>
    {/if}
  </header>
  {#if !tracks.length}
    <p class="empty">Choose a MIDI or MusicXML song to practise with your rack.</p>
  {:else}
    {#if setup}
      <div class="track-list"><table><caption>Pitch span shows the lowest and highest notes in each track.
        {#if song.silentMidiTracks?.length}
          {song.silentMidiTracks.length===1 ? 'No playable notes on track' : 'No playable notes on tracks'} {song.silentMidiTracks.join(', ')}.
        {/if}
      </caption><thead><tr><th>Track</th><th>Pitch span</th><th>Notes</th><th>Who plays</th><th>Rig output</th></tr></thead><tbody>
      {#each prepared as t (t.id)}
        <tr><td>{t.name}</td><td>{noteName(t.low)}–{noteName(t.high)}<div class="range" aria-hidden="true"><i style:left={t.low/128*100+'%'} style:width={(t.high-t.low+1)/128*100+'%'}></i></div></td><td>{t.notes.length}</td>
        <td><select aria-label={'Who plays '+t.name} value={optsMap(t.id).role} onchange={e=>setMap(t.id,{role:e.currentTarget.value})}>
          {#each [['left','Left hand'],['right','Right hand'],['split','Split at key'],['rig','Rig'],['off','Off']] as [value,label]}<option {value}>{label}</option>{/each}
        </select></td><td><select aria-label={'Rig output for '+t.name} value={optsMap(t.id).part||''} onchange={e=>setMap(t.id,{part:e.currentTarget.value})}>
          <option value="">Through keyboard</option>{#each $hostState.rack.parts as part,i (part.partId)}{#if !part.liveInput}<option value={part.partId}>{hostPartLabel(part,i)}</option>{/if}{/each}
        </select></td></tr>
      {/each}
      </tbody></table></div>
      <div class="settings"><label>Split key <input type="number" min="0" max="127" value={opts.split} onchange={e=>set({split:Number(e.currentTarget.value)})}/> {noteName(opts.split)}</label>
        <label>Rig level <input type="range" min="0" max="100" value={opts.rigLevel} onchange={e=>set({rigLevel:Number(e.currentTarget.value)})}/> {opts.rigLevel}%</label></div>
    {/if}
    <div class="position">
      <div class="position-head"><strong>Bar {bars[currentBar]?.[1]}</strong>
        {#if opts.loop}<span>Loop {bars[opts.first]?.[1]}–{bars[opts.last]?.[1]}</span>{/if}
        <label>Go to bar <input type="number" min="1" max={bars.length} value={currentBar+1}
          onchange={e=>jumpToBar(e.currentTarget)} onkeydown={e=>{if(e.key==='Enter') e.currentTarget.blur();}} /> of {bars.length}</label>
      </div>
      <div class="ruler-scroll" bind:this={ruler} bind:clientWidth={rulerWidth} onscroll={e=>scrollLeft=e.currentTarget.scrollLeft}>
        <div class="timeline" style:width={bars.length*cellWidth+'px'} role="slider" tabindex="0"
          aria-label="Song bar" aria-valuemin={1} aria-valuemax={bars.length} aria-valuenow={currentBar+1}
          aria-valuetext={'Bar '+bars[currentBar]?.[1]}
          onpointerdown={timelineDown} onpointermove={timelineMove} onpointerup={timelineUp} onpointercancel={()=>gesture=null}>
          {#each visibleBars as bar,i (firstVisible+i)}
            {@const index = firstVisible+i}
            <span class:current={index===currentBar}
              class:looped={gesture ? index>=Math.min(gesture.first,gesture.last) && index<=Math.max(gesture.first,gesture.last) : opts.loop && index>=opts.first && index<=opts.last}
              style:left={index*cellWidth+'px'} style:width={cellWidth+'px'}>{bar[1]}</span>
          {/each}
        </div>
      </div>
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
  header {display:grid;gap:8px;padding:10px 12px;background:var(--host-surface);border-bottom:1px solid var(--host-line);}
  .song-row,.transport,.settings,.position-head {display:flex;gap:8px 12px;align-items:center;flex-wrap:wrap;}
  .song-row h2 {flex:1;min-width:12ch;overflow-wrap:anywhere;font-size:17px;}
  .transport {padding-top:8px;border-top:1px solid var(--host-line-soft);}
  .play {min-width:58px;border-color:var(--host-accent);}
  h2,h3,p {margin:3px 0;} label {display:inline-flex;align-items:center;gap:5px;}
  input[type=number] {width:62px;} .open {position:relative;background:var(--host-surface-raised);border:1px solid var(--host-line);border-radius:var(--host-radius-control);padding:5px 10px;}
  .open input {position:absolute;inset:0;opacity:0;width:100%;cursor:pointer;} .open:focus-within {outline:2px solid var(--host-accent);}
  .empty {padding:10px 12px;color:var(--host-text-soft);}
  .track-list {overflow:auto;max-height:28vh;flex:none;}
  table {border-collapse:collapse;} th,td {text-align:left;padding:4px 12px;}
  caption {text-align:left;padding:4px 12px;color:var(--host-text-soft);}
  .range {position:relative;background:var(--host-line-soft);height:4px;min-width:80px;}
  .range i {position:absolute;inset-block:0;background:var(--host-accent);}
  .position {min-width:0;padding:0 4px;}
  .position-head {margin-bottom:5px;font-variant-numeric:tabular-nums;}
  .position-head label {margin-left:auto;}
  .ruler-scroll {overflow-x:auto;}
  .timeline {position:relative;height:32px;min-width:0;touch-action:pan-y;user-select:none;cursor:pointer;background:var(--host-surface);}
  .timeline span {box-sizing:border-box;position:absolute;inset-block:0;display:grid;place-items:center;border-left:1px solid var(--host-line);font-variant-numeric:tabular-nums;}
  .timeline span.looped {background:var(--host-accent-surface);}
  .timeline span.current {color:var(--host-accent-strong);box-shadow:inset 0 -3px var(--host-accent);font-weight:bold;}
  .roll {position:relative; flex:1;min-height:200px;background:#141c23;overflow:hidden;}
  .roll canvas {position:absolute;inset:0;width:100%;height:100%;} .readout {min-height:1.4em;}
  .results {padding:8px; border-top:1px solid var(--host-border,#49535d);} .results .dots{width:min(100%,700px);height:60px;display:block;}
</style>
