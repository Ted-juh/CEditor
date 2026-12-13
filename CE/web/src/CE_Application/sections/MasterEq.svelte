<script>
  import { hostState, setMasterEq, showSurfaceStagePage } from '../stores/instrumentHost.js';
  const names = ['Low shelf', 'Bell 1', 'Bell 2', 'High shelf'];
  const defaults = [100, 500, 2500, 10000];
  const eq = $derived($hostState.rack.masterEq ?? { enabled: false, output: 0, bands: defaults.map(frequency => ({ frequency, gain: 0, q: 0.707 })) });
  import { graphicBands } from '../screen/graphicEq.js';
  const count=$derived(eq.bandCount??8);
  const bank=$derived(eq.eqBank??0);
  const frequencies=$derived(graphicBands[count].slice(bank*8,bank*8+8));
  const presets = ['Flat','Warm','Presence','User 1','User 2'];
  let selected = $state(0);
  let saveSlot = $state(3);
  function changeBand(index, key, value) {
    const bands = eq.bands.map((band, i) => i === index ? { ...band, [key]: Number(value) } : band);
    setMasterEq({ bands });
  }
</script>

<section class="master-eq" aria-label="Master EQ">
  <div class="head">
    <strong>Master EQ</strong>
    <label>Mode <select aria-label="EQ mode" value={eq.mode} onchange={e=>setMasterEq({mode:e.currentTarget.value})}>
      <option value="parametric">Parametric</option><option value="graphic">Graphic</option>
    </select></label>
    <label><input type="checkbox" checked={eq.enabled} onchange={e => setMasterEq({ enabled: e.currentTarget.checked })} /> Enabled</label>
    <button onclick={() => showSurfaceStagePage('eq')}>Show on CTRL49</button>
  </div>
  {#if eq.mode === 'graphic'}
    <div class="presets">
      <label>Bands <select aria-label="Bands" value={count} onchange={e=>{selected=0;setMasterEq({bandCount:Number(e.currentTarget.value)});}}>
        {#each [4,8,16,32] as size}<option value={size}>{size}</option>{/each}
      </select></label>
      {#if count>8}
        <button aria-label="Previous EQ bank" disabled={!bank} onclick={()=>setMasterEq({eqBank:bank-1})}>‹</button>
        <span>Bank {bank+1}/{count/8}</span>
        <button aria-label="Next EQ bank" disabled={bank+1>=count/8} onclick={()=>setMasterEq({eqBank:bank+1})}>›</button>
      {/if}
      <label>Preset <select aria-label="Graphic EQ preset" value={eq.graphicPreset} onchange={e=>setMasterEq({loadGraphicPreset:Number(e.currentTarget.value)})}>
        <option value={-1} disabled>Custom</option>
        {#each presets as name,i}<option value={i}>{name}</option>{/each}
      </select></label>
      <label>Save to <select aria-label="User EQ preset slot" bind:value={saveSlot}>
        <option value={3}>User 1</option><option value={4}>User 2</option>
      </select></label><button onclick={()=>setMasterEq({saveGraphicPreset:saveSlot})}>Save curve</button>
    </div>
    <div class="graphic-grid" style:grid-template-columns={'2.6em repeat('+frequencies.length+',minmax(0,1fr))'}>
      <div class="scale"><span>+12</span><span>+6</span><span>0</span><span>−6</span><span>−12</span></div>
      {#each frequencies as hz,i}
        <label class="strip" class:selected={selected===i}>
          <input type="range" aria-label={hz+' Hz gain'} min="-12" max="12" step="0.5" value={eq.graphicGain[bank*8+i]}
            onfocus={()=>selected=i} oninput={e=>{selected=i;setMasterEq({graphicBand:bank*8+i,gainDb:Number(e.currentTarget.value)});}} />
          <span>{count===4 ? ['Bass','Low mids','High mids','Treble'][i] : hz>=1000?hz/1000+'k':hz}</span>
        </label>
      {/each}
    </div>
    <output class="readout">F{Math.min(selected,count-1)+1}　{frequencies[Math.min(selected,count-1)]} Hz　{eq.graphicGain[bank*8+Math.min(selected,count-1)].toFixed(1)} dB</output>
  {:else}
  <div class="bands">
    {#each eq.bands as band, index}
      <fieldset>
        <legend>{names[index]}</legend>
        <label>Frequency (Hz)<input aria-label={names[index] + ' frequency'} type="number" min="20" max="20000" step="1" value={band.frequency} onchange={e => changeBand(index, 'frequency', e.currentTarget.value)} /></label>
        <label>Gain (dB)<input aria-label={names[index] + ' gain'} type="range" min="-18" max="18" step="0.5" value={band.gain} oninput={e => changeBand(index, 'gain', e.currentTarget.value)} /><output>{band.gain.toFixed(1)} dB</output></label>
        <label>Width (Q)<input aria-label={names[index] + ' width'} type="number" min="0.2" max="10" step="0.05" value={band.q} onchange={e => changeBand(index, 'q', e.currentTarget.value)} /></label>
      </fieldset>
    {/each}
  </div>
  {/if}
  <label class="output">Output gain (dB)<input type="number" min="-24" max="12" step="0.5" value={eq.output} onchange={e => setMasterEq({ output: Number(e.currentTarget.value) })} /></label>
</section>

<style>
  .master-eq { padding: 12px; border: 1px solid var(--host-line); border-radius: 6px; }
  .head { display: flex; align-items: center; gap: 16px; flex-wrap: wrap; margin-bottom: 12px; }
  .presets {display:flex;align-items:center;gap:.6rem;flex-wrap:wrap;margin-bottom:.8rem}
  select {background:var(--skin-raised, #19232c);color:var(--skin-text, #e4f4ff);border:1px solid var(--skin-gridS, #445461);padding:.3rem}
  .graphic-grid {display:grid;grid-template-columns:2.6em repeat(8,minmax(0,1fr));background:var(--skin-bg, #071725);padding:.5rem .2rem 0}
  .scale {height:160px;display:flex;flex-direction:column;justify-content:space-between;text-align:right;padding-right:.4rem;color:var(--skin-label, #9cb8cb)}
  .strip {display:flex;flex-direction:column;gap:5px;padding:0 2px 4px;border:1px solid var(--skin-grid, #1c364b);background:linear-gradient(100deg,var(--skin-bg, #0c1c2b),var(--skin-raised, #17384b),var(--skin-card, #102333));color:var(--skin-text, #c9efff)}
  .strip.selected {border-color:var(--skin-primary, #69edff)}
  .strip input[type=range] {writing-mode:vertical-lr;direction:rtl;height:160px;width:100%;margin:0;appearance:none;background:repeating-linear-gradient(to top,transparent 0 24%,var(--skin-gridS, #496372) 24.5% 25%);cursor:ns-resize}
  .strip input::-webkit-slider-thumb {appearance:none;width:85%;height:7px;border:1px solid var(--skin-primary, #71eaff);border-radius:3px;background:linear-gradient(var(--skin-on, #ccfbff),var(--skin-bar, #3691ad))}
  .readout {display:block;background:var(--skin-bg, #0b202e);color:var(--skin-on, #b5f3ff);padding:.45rem}
  .bands { display: grid; grid-template-columns: repeat(auto-fit, minmax(130px, 1fr)); gap: 10px; }
  fieldset { min-width: 0; border: 1px solid var(--host-line); border-radius: 5px; padding: 10px; }
  label { display: flex; gap: 6px; align-items: center; }
  fieldset label { align-items: stretch; flex-direction: column; margin: 8px 0; }
  input[type=number] { min-width: 0; width: 100%; box-sizing: border-box; padding: 5px; background: var(--host-bg, #10151b); color: inherit; border: 1px solid var(--host-line); }
  input[type=range] { width: 100%; }
  .output { margin-top: 12px; }
  .output input { width: 90px; }
  button { background: var(--host-surface, #202830); color: inherit; border: 1px solid var(--host-line); padding: 6px 10px; border-radius: 4px; }
</style>
