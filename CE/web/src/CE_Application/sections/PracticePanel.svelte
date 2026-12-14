<script>
  import { onMount, onDestroy, untrack } from 'svelte';
  import HostKeyboard from './HostKeyboard.svelte';
  import { hostState, hostPractice, practiceCommand, openPracticeSong, closePracticeSong, showSurfaceStagePage } from '../stores/instrumentHost.js';
  import { noteName, whiteCount, keySpan } from '../utils/pianoGeometry.js';
  import { hostPartLabel } from '../utils/hostTargetContext.js';

  const roles = [
    ['left', 'Left hand'], ['right', 'Right hand'], ['split', 'Split at key']
  ];
  let song = $derived($hostPractice.song);
  let opts = $derived($hostPractice.options || {});
  let bars = $derived(song?.bars || []);
  let tracks = $derived(song?.tracks || []);
  const handColours = {left:'#428bc4', right:'#d49543', rig:'#68747e'};
  let setup = $state(true);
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
  let paintedNotes = [];
  let selectedNote = $state.raw(null);
  $effect(() => {
    if (!visible.some(track=>track.id===selectedNote?.trackId) || selectedNote?.song !== song)
      selectedNote = null;
  });
  function pickNote(event) {
    const box = chart.getBoundingClientRect();
    const x = event.clientX-box.left, y = event.clientY-box.top;
    const hit = paintedNotes.findLast(note=>x>=note.x && x<note.x+note.width && y>=note.top && y<note.bottom);
    selectedNote = hit ? {pitch:hit.pitch,name:hit.name,trackId:hit.trackId,song} : null;
  }
  let canvasWidth = $state(0), canvasHeight = $state(0);
  let gesture = $state(null);
  const command = practiceCommand;
  const set = fields => command('setPracticeOptions',fields);
  const playing = () => $hostPractice.playing;
  const toggle = () => playing() ? command('practiceStop') : command('practicePlay');
  const clamp = (x,min,max) => Math.min(max,Math.max(min,x));

  const displayName = name => name?.replaceAll('b','♭').replaceAll('#','♯') || '';
  let prepared = $derived.by(() => tracks.map(t => {
    let low = 128, high = -1, lowName, highName, end = -Infinity;
    const ends = t.notes.map(n => {
      if (n[2]<low) {low=n[2];lowName=displayName(n[6] || noteName(low));}
      if (n[2]>high) {high=n[2];highName=displayName(n[6] || noteName(high));}
      return end = Math.max(end,n[0]+n[1]);
    });
    return {...t,low,high,lowName,highName,ends};
  }));
  let visible = $derived(prepared.filter(track => optsMap(track.id).show));
  let range = $derived.by(() => {
    return visible.length ? {low:Math.floor(Math.min(...visible.map(t=>t.low))/12)*12,
      high:Math.min(127,Math.ceil((Math.max(...visible.map(t=>t.high))+1)/12)*12-1)} : {low:48,high:83};
  });
  const optsMap = id => opts.maps?.find(m=>m.id === id) || {};
  const setMap = (id,fields) => set({maps:[{id,...fields}]});
  function firstEnd(ends,beat) {
    let a=0, b=ends.length;
    while (a<b) {const mid=Math.floor((a+b)/2); if (ends[mid]<beat) a=mid+1; else b=mid;}
    return a;
  }
  function handAt(role,pitch) {
    return role==='split' ? (pitch<opts.split?'left':'right') : role;
  }
  // Keep track identity here: a left-hand part may cross above the split key.
  let keyHands = $derived.by(() => {
    const active = new Map();
    const beat = $hostPractice.beat || 0;
    for (const t of visible) {
      const role = optsMap(t.id).role;
      for (let i=firstEnd(t.ends,beat); i<t.notes.length; i++) {
        const [start,length,pitch]=t.notes[i];
        if (start>beat) break;
        if (start+length>beat)
          active.set(pitch,handAt(role,pitch));
      }
    }
    return active;
  });
  function practiceKeyColour(pitch) {
    if (selectedNote?.pitch===pitch)
      return handColours[handAt(optsMap(selectedNote.trackId).role,pitch)];
    const feedback=$hostPractice.feedback;
    const role=keyHands.get(pitch) || (feedback?.pitch===pitch && feedback.hand)
      || (($hostPractice.rig||[]).includes(pitch) ? 'rig' : null)
      || (opts.hands==='left'||opts.hands==='right' ? opts.hands : handAt('split',pitch));
    return handColours[role];
  }
  function draw(canvas,w,h,beat,range,prepared,mappings,split,bars) {
    paintedNotes = [];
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
      const map=mappings.find(m=>m.id===t.id); if(!map) continue;
      for(let i=firstEnd(t.ends,beat); i<t.notes.length; i++) {
        const [b,d,p,,,finger,spelling]=t.notes[i]; if(b>beat+look) break; if(b+d<=beat) continue;
        const hand=map.role==='split' ? (p<split?'left':'right') : map.role;
        const [left,right]=keySpan(p,range.low);
        const width=Math.max(2,Math.min(48,key*0.7));
        const x=clamp((left+right)*key/2-width/2,0,w-width);
        const bottom=Math.min(h,y(b));
        const top=Math.max(0,Math.min(y(b+d),bottom-14));
        if(bottom<=top) continue;
        const name=displayName(spelling || noteName(p));
        paintedNotes.push({x,top,bottom,width,pitch:p,name,trackId:t.id});
        ctx.fillStyle=handColours[hand];
        ctx.fillRect(x,top,width,Math.max(1,bottom-top-1));
        ctx.fillStyle=hand==='right'?'#18120a':'#fff';
        const fingerText=finger ? name+' · '+finger : name;
        const label=ctx.measureText(fingerText).width<=width-2 ? fingerText : name;
        ctx.fillText(label,x+1,Math.min(h-2,Math.max(11,bottom-3)),Math.max(1,width-2));
      }
    }
  }
  $effect(()=>draw(chart,canvasWidth,canvasHeight,$hostPractice.beat||0,range,visible,opts.maps||[],opts.split,bars));
  let ruler = $state();
  let rulerWidth = $state(0), scrollLeft = $state(0);
  const cellWidth = 44;
  const scrollLimit = $derived(Math.max(0, bars.length * cellWidth - rulerWidth));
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
  const firstTransportBar = $derived(opts.loop ? opts.first : 0);
  const lastTransportBar = $derived(opts.loop ? opts.last : bars.length-1);
  function stepBar(direction) {
    const bar = clamp(currentBar + direction, firstTransportBar, lastTransportBar);
    command(playing() ? 'practicePlay' : 'practiceSeek', {bar});
  }
  function waterfallWheel(node) {
    let pendingPixels = 0, lastWheel = 0;
    function wheel(e) {
      if (e.ctrlKey || e.metaKey || !e.deltaY || Math.abs(e.deltaX) > Math.abs(e.deltaY)) return;
      e.preventDefault();
      const now = performance.now();
      if (now-lastWheel > 250 || pendingPixels*e.deltaY < 0) pendingPixels = 0;
      lastWheel = now;
      const scale = e.deltaMode === 1 ? 24 : e.deltaMode === 2 ? node.clientHeight : 1;
      pendingPixels += e.deltaY * scale;
      const steps = Math.trunc(pendingPixels/60);
      if (steps) {
        pendingPixels -= steps*60;
        command('practiceSeek',{barDelta:steps});
      }
    }
    node.addEventListener('wheel',wheel,{passive:false});
    return {destroy:()=>node.removeEventListener('wheel',wheel)};
  }
  function keys(e) {
    if(!bars.length || e.repeat || e.ctrlKey || e.metaKey || e.altKey || e.target?.closest?.('input,select,textarea,button'))return;
    if(e.code==='Space')toggle();
    else if(e.key==='ArrowLeft'||e.key==='ArrowRight') stepBar(e.key==='ArrowLeft' ? -1 : 1);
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
      if(e.currentTarget.files[0]){void openPracticeSong(e.currentTarget.files[0]);setup=true;results=false;}
      e.currentTarget.value='';
    }}/></label>
    {#if tracks.length}
      <button type="button" onclick={()=>{closePracticeSong();gesture=null;scrollLeft=0;setup=false;results=false;}}>Clear song</button>
    {/if}
    </div>
    {#if tracks.length}
      <div class="options">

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
    <div class="track-row">
    {#if setup}
      <div class="track-setup"><p class="track-caption">Pitch span shows the lowest and highest notes in each track.
        {#if song.silentMidiTracks?.length}
          {song.silentMidiTracks.length===1 ? 'No playable notes on track' : 'No playable notes on tracks'} {song.silentMidiTracks.join(', ')}.
        {/if}
      </p>
      <div class="track-list"><table aria-label="Practice tracks">
      <colgroup></colgroup><colgroup></colgroup><colgroup></colgroup>
      <colgroup span={roles.length}></colgroup><colgroup></colgroup><colgroup></colgroup><colgroup></colgroup>
      <thead>
        <tr><th rowspan="2" scope="col">Track</th><th rowspan="2" scope="col">Pitch span</th><th rowspan="2" scope="col">Notes</th>
          <th class="role-heading" scope="colgroup" colspan={roles.length}>Who plays</th><th rowspan="2" scope="col">Show</th><th rowspan="2" scope="col">Rig</th><th rowspan="2" scope="col">Rig output</th></tr>
        <tr>{#each roles as [role,label]}<th class="role-heading" scope="col">{#if role==='left' || role==='right'}<i class="hand-colour" style:background={handColours[role]} aria-hidden="true"></i>{/if}{label}</th>{/each}</tr>
      </thead><tbody>
      {#each prepared as t (t.id)}
        <tr><td>{t.name}</td><td>{t.lowName}–{t.highName}<div class="range" aria-hidden="true"><i style:left={t.low/128*100+'%'} style:width={(t.high-t.low+1)/128*100+'%'}></i></div></td><td>{t.notes.length}</td>
        {#each roles as [value,label]}
          <td class="role-cell"><label title={t.name+' · '+label}>
            <input type="radio" name={'practice-role-'+t.id} aria-label={t.name+' · '+label}
              checked={optsMap(t.id).role===value} onchange={()=>setMap(t.id,{role:value})}/>
          </label></td>
        {/each}
        {#each [['show','Show'],['rig','Rig']] as [field,label]}
          <td class="role-cell"><label title={field==='show'?'Show notes in the waterfall':'Play notes through the Rig output'}>
            <input type="checkbox" aria-label={t.name+' · '+label} checked={optsMap(t.id)[field]}
              onchange={e=>setMap(t.id,{[field]:e.currentTarget.checked})}/>
          </label></td>
        {/each}
        <td><select aria-label={'Rig output for '+t.name} value={optsMap(t.id).part||''} onchange={e=>setMap(t.id,{part:e.currentTarget.value})}>
          <option value="">Through keyboard</option>{#each $hostState.rack.parts as part,i (part.partId)}{#if !part.liveInput}<option value={part.partId}>{hostPartLabel(part,i)}</option>{/if}{/each}
        </select></td></tr>
      {/each}
      </tbody></table></div>
      <div class="settings"><label>Split key <input type="number" min="0" max="127" value={opts.split} onchange={e=>set({split:Number(e.currentTarget.value)})}/> {displayName($hostPractice.splitName)}</label>
        <label>Rig level <input type="range" min="0" max="100" value={opts.rigLevel} onchange={e=>set({rigLevel:Number(e.currentTarget.value)})}/> {opts.rigLevel}%</label></div></div>
    {/if}
      <div class="transport" role="group" aria-label="Song transport">
        <button type="button" title="Rewind one bar" disabled={currentBar<=firstTransportBar} onclick={()=>stepBar(-1)}>◂ Rewind</button>
        <button type="button" class="play" disabled={playing()} onclick={()=>command('practicePlay')}>▶ Play</button>
        <button type="button" disabled={!playing()} onclick={()=>command('practiceStop')}>■ Stop</button>
        <button type="button" title="Forward one bar" disabled={currentBar>=lastTransportBar} onclick={()=>stepBar(1)}>Forward ▸</button>
      </div>
    </div>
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
      <input class="bar-scroll" type="range" aria-label="Scroll visible bars" title="Scroll visible bars"
        min="0" max={scrollLimit} step="1" value={scrollLeft} disabled={!scrollLimit}
        style:--thumb-width={Math.min(100,100*rulerWidth/(bars.length*cellWidth || 1))+'%'}
        oninput={e=>{ruler.scrollLeft=e.currentTarget.valueAsNumber;}}/>
    </div>
    <div class="readout">
      {#if selectedNote}<strong class="picked-note">{selectedNote.name}</strong>{/if}
      {#if $hostPractice.countdown}Count-in · {$hostPractice.countdown}
      {:else if $hostPractice.waiting}Waiting for {displayName($hostPractice.nextNames?.[0])}
      {:else if $hostPractice.feedback}{displayName($hostPractice.feedback.name)} · {$hostPractice.feedback.result}
        {#if ['early','late','on time'].includes($hostPractice.feedback.result)} ({Math.abs($hostPractice.feedback.offset)} ms){/if}
      {:else}Space to play · arrows move one bar · drag across the position bar to loop{/if}
    </div>
    <div class="roll" use:waterfallWheel>
      <div class="roll-view" bind:clientWidth={canvasWidth} bind:clientHeight={canvasHeight}>
        <canvas bind:this={chart} onpointerdown={e=>{if(e.button===0) pickNote(e);}} aria-label="Falling notes over the playable keyboard"></canvas>
      </div>
      <input class="roll-scroll" type="range" min="0" max={bars.length-1} step="1" value={currentBar}
        disabled={bars.length<2} aria-label="Scroll waterfall by bar" aria-valuetext={'Bar '+bars[currentBar]?.[1]}
        title="Scroll the waterfall by bar" oninput={e=>command('practiceSeek',{bar:e.currentTarget.valueAsNumber})}/>
    </div>
    <HostKeyboard {practiceKeyColour} practiceContact={$hostPractice.playing ? keyHands : null} practiceSelected={selectedNote?.pitch} practiceRange={range} practiceFeedback={$hostPractice.feedback} practiceRig={$hostPractice.rig||[]}/>
    {#if results && $hostPractice.run}
      {@const run = $hostPractice.run}
      <section class="results"><h3>Last run · {run.accuracy}% right</h3>
      <p>{run.right} right · {run.wrong} wrong · {run.missed} missed {#if !run.wait}· {run.onTime} on time · {run.early} early · {run.late} late{/if}</p>
      {#if run.dots?.length}
        <!-- A drawn chart, named for a screen reader as a picture. Svelte counts every canvas as
             interactive and warns; this one takes no input. -->
        <!-- svelte-ignore a11y_no_interactive_element_to_noninteractive_role -->
        <canvas class="dots" width="800" height="60" role="img" aria-label="Note timing across the song"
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
  .song-row,.options,.transport,.settings,.position-head {display:flex;gap:8px 12px;align-items:center;flex-wrap:wrap;}
  .song-row h2 {flex:1;min-width:12ch;overflow-wrap:anywhere;font-size:17px;}
  .options {padding-top:8px;border-top:1px solid var(--host-line-soft);}
  .track-row {display:flex;align-items:flex-start;gap:8px 20px;flex-wrap:wrap;padding:0 12px;}
  .track-setup {min-width:0;max-width:100%;}
  .transport {margin-left:auto;gap:4px;padding:5px;border:1px solid var(--host-line);border-radius:var(--host-radius-control);background:var(--host-surface);}
  .transport button:disabled {opacity:.5;}
  .play {min-width:58px;border-color:var(--host-accent);}
  h2,h3,p {margin:3px 0;} label {display:inline-flex;align-items:center;gap:5px;}
  input[type=number] {width:62px;} .open {position:relative;background:var(--host-surface-raised);border:1px solid var(--host-line);border-radius:var(--host-radius-control);padding:5px 10px;}
  .open input {position:absolute;inset:0;opacity:0;width:100%;cursor:pointer;} .open:focus-within {outline:2px solid var(--host-accent);}
  .empty {padding:10px 12px;color:var(--host-text-soft);}
  .track-list {overflow:auto;overscroll-behavior-y:contain;max-height:28vh;flex:none;}
  table {border-collapse:collapse;} th,td {text-align:left;padding:4px 12px;}
  colgroup {border:1px solid var(--host-line);}
  thead {position:sticky;top:0;z-index:1;background:var(--host-surface);border-bottom:1px solid var(--host-line);}
  .role-heading,.role-cell {text-align:center;white-space:nowrap;}
  .hand-colour {display:inline-block;width:9px;height:9px;border-radius:2px;margin-right:5px;}
  .role-cell {padding:0;}
  .role-cell label {display:grid;place-items:center;min-height:30px;cursor:pointer;}
  .role-cell input {appearance:none;margin:0;width:16px;height:16px;border:1px solid var(--host-text-soft);border-radius:3px;background:var(--host-surface);cursor:pointer;}
  .role-cell input:checked {background:var(--host-accent);border-color:var(--host-accent);}
  .role-cell input:checked::after {content:'';display:block;width:4px;height:8px;margin:1px auto;border:solid #101820;border-width:0 2px 2px 0;transform:rotate(45deg);}
  .role-cell input:focus-visible {outline:2px solid var(--host-text);outline-offset:2px;}
  .track-caption {text-align:left;padding:4px 12px;color:var(--host-text-soft);}
  .range {position:relative;background:var(--host-line-soft);height:4px;min-width:80px;}
  .range i {position:absolute;inset-block:0;background:var(--host-accent);}
  .position {min-width:0;padding:0 4px;}
  .position-head {margin-bottom:5px;font-variant-numeric:tabular-nums;}
  .position-head label {margin-left:auto;}
  .ruler-scroll {overflow-x:auto;overflow-y:hidden;scrollbar-width:none;}
  .ruler-scroll::-webkit-scrollbar {display:none;}
  .position input.bar-scroll[type=range] {display:block;box-sizing:border-box;width:100%;height:16px;margin:3px 0 0;padding:0;appearance:none;background:transparent;cursor:pointer;}
  .position input.bar-scroll[type=range]::-webkit-slider-runnable-track {height:12px;border:1px solid var(--host-line);background:var(--host-surface);border-radius:4px;}
  .position input.bar-scroll[type=range]::-webkit-slider-thumb {appearance:none;width:clamp(24px,var(--thumb-width),100%);height:10px;margin:0;border:0;border-radius:3px;background:var(--host-text-soft);}
  .position input.bar-scroll[type=range]:disabled {opacity:.4;cursor:default;}
  .timeline {position:relative;height:32px;min-width:0;touch-action:pan-y;user-select:none;cursor:pointer;background:var(--host-surface);}
  .timeline span {box-sizing:border-box;position:absolute;inset-block:0;display:grid;place-items:center;border-left:1px solid var(--host-line);font-variant-numeric:tabular-nums;}
  .timeline span.looped {background:var(--host-accent-surface);}
  .timeline span.current {color:var(--host-accent-strong);box-shadow:inset 0 -3px var(--host-accent);font-weight:bold;}
  .roll {display:flex;position:relative; flex:1;min-height:200px;background:#141c23;overflow:hidden;}
  .picked-note {margin-right:10px;color:var(--host-text);}
  .roll-view {position:relative;flex:1;min-width:0;}
  .roll input.roll-scroll[type=range] {writing-mode:vertical-lr;direction:ltr;position:absolute;inset:0 0 0 auto;width:14px;height:100%;min-height:0;margin:0;}
  .roll input.roll-scroll[type=range]::-webkit-slider-runnable-track {width:10px;height:100%;background:var(--host-surface);border-radius:4px;}
  .roll input.roll-scroll[type=range]::-webkit-slider-thumb {width:10px;height:20px;margin:0;border-radius:3px;background:var(--host-text-soft);}
  .roll canvas {position:absolute;inset:0;width:100%;height:100%;} .readout {min-height:1.4em;}
  .results {padding:8px; border-top:1px solid var(--host-border,#49535d);} .results .dots{width:min(100%,700px);height:60px;display:block;}
</style>
