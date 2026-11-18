<script>
  import { hostState, setInputChannelStrip } from '../stores/instrumentHost.js';
  import { hostMeters } from '../stores/hostMeters.js';

  let { part, label } = $props();
  const settings = $derived(part.channelStrip);
  const gr = $derived($hostMeters.channels['@input:' + part.partId]?.reductionDb ?? 0);
  const change = fields => setInputChannelStrip(part.partId,fields);
  const bandValue = (index, field, v) =>
    change({bands:settings.bands.map((band,i) => i === index ? {...band,[field]:v} : band)});

  // Query the four biquads' digital responses at the same frequencies and sample rate as
  // the live shelf/peak filters. The offline context never opens a playback device.
  let analyser;
  function response(settings,rate) {
    if (!settings.equalizer) return '0,48 240,48';
    const sr = rate >= 8000 ? rate : 48000;
    if (!analyser || analyser.sampleRate !== sr) analyser = new OfflineAudioContext(1,1,sr);
    const count = 81;
    const freq = Float32Array.from({length:count},(_,i) => Math.min(sr*.49,20*1000**(i/(count-1))));
    const sum = new Float32Array(count);
    const magnitude = new Float32Array(count), phase = new Float32Array(count);
    settings.bands.forEach((band,i) => {
      const filter = analyser.createBiquadFilter();
      filter.type = ['lowshelf','peaking','peaking','highshelf'][i];
      filter.frequency.value = Math.min(sr*.45,band.hz);
      filter.gain.value = band.gain;
      filter.Q.value = 1;
      filter.getFrequencyResponse(freq,magnitude,phase);
      for (let n=0;n<count;n++) sum[n] += 20*Math.log10(magnitude[n]);
    });
    return Array.from(sum,(db,i)=>`${i*240/(count-1)},${48-Math.max(-24,Math.min(24,db))*2}`).join(' ');
  }
  const curve = $derived(response(settings,$hostState.audio.sampleRate));
</script>
<aside aria-label="Input channel strip" data-testid="desk-channel">
  <h3>{label}</h3>
  <label>Trim (dB)<input type="number" min="-24" max="24" step=".5" value={part.inputTrimDb}
    onchange={e=>change({trimDb:e.currentTarget.valueAsNumber})} /></label>
  <section>
    <label><input type="checkbox" checked={settings.highPass} onchange={e=>change({highPass:e.currentTarget.checked})} /> High-pass</label>
    <label>Cutoff (Hz)<input type="number" min="20" max="1000" value={settings.highPassHz}
      onchange={e=>change({highPassHz:e.currentTarget.valueAsNumber})} /></label>
  </section>
  <section>
    <label><input type="checkbox" checked={settings.gate} onchange={e=>change({gate:e.currentTarget.checked})} /> Gate</label>
    <label>Gate threshold (dB)<input type="number" min="-90" max="0" value={settings.gateDb}
      onchange={e=>change({gateDb:e.currentTarget.valueAsNumber})} /></label>
  </section>
  <section>
    <label><input type="checkbox" checked={settings.equalizer} onchange={e=>change({equalizer:e.currentTarget.checked})} /> Four-band EQ</label>
    <svg viewBox="0 0 240 96" role="img" aria-label="EQ response from 20 Hz to 20 kHz">
      <path d="M0 48H240 M80 0V96 M160 0V96" fill="none" stroke="var(--host-line-soft)" />
      <polyline points={curve} fill="none" stroke="var(--host-accent,currentColor)" stroke-width="2" />
    </svg>
    {#each settings.bands as band,i}
      <div class="band"><span>{['Low shelf','Low mid','High mid','High shelf'][i]}</span>
        <label>Hz<input aria-label={'Band '+(i+1)+' frequency'} type="number" min="20" max="20000" value={band.hz}
          onchange={e=>bandValue(i,'hz',e.currentTarget.valueAsNumber)} /></label>
        <label>dB<input aria-label={'Band '+(i+1)+' gain'} type="number" min="-18" max="18" step=".5" value={band.gain}
          onchange={e=>bandValue(i,'gain',e.currentTarget.valueAsNumber)} /></label>
      </div>
    {/each}
  </section>
  <section>
    <label><input type="checkbox" checked={settings.compressor} onchange={e=>change({compressor:e.currentTarget.checked})} /> Compressor</label>
    <label>Threshold (dB)<input type="number" min="-60" max="0" value={settings.thresholdDb}
      onchange={e=>change({thresholdDb:e.currentTarget.valueAsNumber})} /></label>
    <label>Ratio<input type="number" min="1" max="20" step=".1" value={settings.ratio}
      onchange={e=>change({ratio:e.currentTarget.valueAsNumber})} /></label>
    <output>Gain reduction {gr.toFixed(1)} dB</output>
  </section>
  {#if part.effects.length}
    <section><strong>Inserts</strong>
      {#each part.effects as effect}<span>{effect.pluginName}{effect.bypassed ? ' · bypassed' : ''}</span>{/each}
    </section>
  {/if}
</aside>
<style>
  aside { display:grid; align-content:start; gap:.5rem; padding:.65rem; color:var(--host-text); border:1px solid var(--host-line-soft); border-radius:var(--host-radius-panel); }
  h3 { margin:0; }
  section { display:grid; gap:.35rem; padding-top:.4rem; border-top:1px solid var(--host-line-soft); }
  label,.band { display:flex; align-items:center; gap:.4rem; }
  input[type=number] { width:5.5em; margin-left:auto; }
  .band { justify-content:space-between; font-size:.8rem; }
  .band span { flex:1; }
  .band input { width:4.2em; }
  svg { width:100%; background:var(--host-bg-deep); }
</style>
