<script>
  import { onDestroy } from 'svelte';
  import { playRecordingPreview, stopRecordingPreview, loadLibraryRecord, recordingMatches, recordingPreviewError, matchRecording } from '../../stores/instrumentHost.js';
  let {partId} = $props();
  let fileInput, buffer = $state.raw(null), playback = $state(''), generation = 0, serial = 0;
  let name = $state(''), message = $state(''), start = $state(0), release = $state(0), end = $state(0);
  let request = $state(''), pending = $state(false);
  let result = $derived(request && $recordingMatches.requestId === request ? $recordingMatches : null);
  function stop() {
    if (playback) stopRecordingPreview(playback);
    playback = '';
  }
  function close() {
    ++generation;
    stop();
    buffer = null; name = ''; message = ''; pending = false; request = '';
    if (fileInput) fileInput.value = '';
  }
  onDestroy(close);
  export function accepts(transfer) {
    const file = transfer?.files?.[0];
    return file ? file.type.startsWith('audio/') || /\.(wav|aiff?|flac|mp3|ogg|m4a)$/i.test(file.name)
      : Array.from(transfer?.items || []).some(i=>i.kind === 'file' && i.type.startsWith('audio/'));
  }
  export function choose() { fileInput?.click(); }
  export async function openFile(file) {
    if (!file) return;
    close();
    const current = generation;
    name = file.name; message = 'Opening recording…';
    try {
      const decoder = new OfflineAudioContext(2,1,44100);
      const decoded = await decoder.decodeAudioData(await file.arrayBuffer());
      if (current !== generation) return;
      if (decoded.duration < .1) throw new Error('The recording is shorter than 0.1 seconds.');
      buffer = decoded; start = 0; end = Math.min(2,decoded.duration); release = end*.6;
      message = '';
    } catch (error) { if (current === generation) message = error.message || 'This audio format could not be opened.'; }
  }
  function select(position,value) {
    value = Number(value);
    if (!Number.isFinite(value)) return;
    if (position === 'start') start = Math.max(0, Math.min(buffer.duration-.1,value));
    if (position === 'end') end = Math.min(buffer.duration,Math.max(.1,value));
    if (position === 'start') end = Math.min(buffer.duration,start+12,Math.max(start+.1,end));
    if (position === 'end') start = Math.max(0,end-12,Math.min(start,end-.1));
    release = Math.max(start+.001,Math.min(end-.001,position === 'release' ? value : release));
    request = ''; pending = false; stop();
  }
  function clipFields() {
    const first = Math.round(start*44100), frames = Math.min(buffer.length-first,Math.round((end-start)*44100));
    const channels = Math.min(2,buffer.numberOfChannels);
    const bytes = new Uint8Array(frames*channels*2), words = new DataView(bytes.buffer);
    for (let ch=0; ch<channels; ch++) {
      const samples = buffer.getChannelData(ch);
      for (let i=0; i<frames; i++) words.setInt16((i*channels+ch)*2,Math.round(Math.max(-1,Math.min(1,samples[first+i]))*32767),true);
    }
    let packed = '';
    for (let i=0; i<bytes.length; i+=16384) packed += String.fromCharCode(...bytes.subarray(i,i+16384));
    return {channels,releaseFrame:Math.round((release-start)*44100),samples:btoa(packed)};
  }
  function analyse() {
    request = 'recording-'+Date.now()+'-'+(++serial); pending = true;
    matchRecording({requestId:request,...clipFields()});
  }
  function play(nextRecordId) {
    stop();
    playback = 'preview-'+Date.now()+'-'+(++serial);
    playRecordingPreview({requestId:playback,nextRecordId,...clipFields()});
  }
  let dragStart = null;
  const wave = $derived.by(() => {
    if (!buffer) return '';
    const data = buffer.getChannelData(0), right = buffer.getChannelData(Math.min(buffer.numberOfChannels-1,1)), width = 640;
    const peaks = [];
    for (let x=0;x<width;x++) {
      let peak = 0;
      const first = Math.floor(x*data.length/width), last = Math.floor((x+1)*data.length/width);
      for (let i=first;i<last;i+=Math.max(1,Math.floor((last-first)/256))) peak = Math.max(peak,Math.abs(data[i]),Math.abs(right[i]));
      peaks.push('M'+x+' '+(32-peak*30)+'v'+(peak*60));
    }
    return peaks.join('');
  });
  function position(e) {
    const rect = e.currentTarget.getBoundingClientRect();
    return Math.max(0,Math.min(buffer.duration,buffer.duration*(e.clientX-rect.left)/rect.width));
  }
  function markRange(e) {
    if (dragStart === null) return;
    const pos = position(e);
    const first = Math.min(dragStart,pos), last = Math.max(dragStart,pos);
    if (last-first < .1) return;
    start = pos < dragStart ? Math.max(first,last-12) : first;
    end = Math.min(last,start+12);
    release = start+.6*(end-start);
    request = ''; pending = false;
  }
  function reason(axes) {
    const closest = axes.slice(0,2).map(a=>a.axis).join(' and ');
    const far = axes.at(-1);
    const words = {brightness:['darker','brighter'],attack:['faster attack','slower attack'],tail:['shorter tail','longer tail'],width:['narrower','wider'],noisiness:['more tonal','noisier']};
    return 'Closest in '+closest+(far && Math.abs(far.delta)>.05 ? ' · '+words[far.axis][Number(far.delta>0)] : '');
  }
</script>
<div class="finder">
  <input type="file" accept="audio/*,.aif,.aiff,.flac,.wav" aria-label="Reference recording" bind:this={fileInput}
    onchange={e=>openFile(e.currentTarget.files[0])} />
  {#if name}
    <strong>{name}</strong><button type="button" onclick={close}>Close</button>
    {#if buffer}
      <svg class="wave" viewBox="0 0 640 64" preserveAspectRatio="none" role="img" aria-label="Recording waveform. Drag to select an excerpt."
        onpointerdown={e=>{if(e.button===0){stop();dragStart=position(e);e.currentTarget.setPointerCapture(e.pointerId);}}}
        onpointermove={markRange} onpointerup={e=>{markRange(e);dragStart=null;}} onlostpointercapture={()=>dragStart=null}>
        <rect x={640*start/buffer.duration} width={640*(end-start)/buffer.duration} height="64" fill="#255369" />
        <path d={wave} fill="none" stroke="#88bdc4" stroke-width="1" />
        <line x1={640*release/buffer.duration} x2={640*release/buffer.duration} y1="0" y2="64" stroke="#f6c16c" />
      </svg>
      <div class="markers">
        {#each [['start',start],['release',release],['end',end]] as [key,value]}
          <label>{key} (s) <input type="number" step=".01" min="0" max={buffer.duration} value={Number(value.toFixed(3))}
            onchange={e=>select(key,e.currentTarget.value)} /></label>
        {/each}
        <button type="button" onclick={()=>play('')}>Play selection</button>
        {#if playback}<button type="button" onclick={stop}>Stop preview</button>{/if}
        <button type="button" onclick={analyse}>Find matches</button>
      </div>
    {/if}
    {#if playback && $recordingPreviewError.requestId === playback && $recordingPreviewError.error}<span role="status">{$recordingPreviewError.error}</span>{/if}
    {#if message}<span role="status">{message}</span>
    {:else if pending && !result}<span role="status">Measuring selection…</span>
    {:else if result?.error}<span role="status">{result.error}</span>
    {:else if result}
      <div class="matches">
        {#each result.matches as m (m.recordId)}
          <div><strong>{m.name}</strong> · {m.instrument} · {m.percent}% <span>{reason(m.axes)}</span>
            <button type="button" onclick={()=>play(m.recordId)}>Recording → Sound</button>
            <button type="button" disabled={!partId} onclick={()=>{stop(); loadLibraryRecord(m.recordId,'focused',partId);}}>Load</button>
          </div>
        {:else}<span>No measured, available instrument presets.</span>{/each}
      </div>
    {/if}
  {/if}
</div>
<style>
  .finder,.markers { display:flex; align-items:center; flex-wrap:wrap; gap:6px; }
  .finder { flex:none; font-size:12px; }
  input[type=file] { display:none; }
  .wave { width:100%; height:54px; background:#142128; touch-action:none; cursor:crosshair; }
  .markers,.matches { flex-basis:100%; }
  .markers input { width:6em; }
  .matches { max-height:12rem; overflow:auto; }
  .matches div { display:flex; align-items:center; flex-wrap:wrap; gap:7px; padding:3px; }
</style>
