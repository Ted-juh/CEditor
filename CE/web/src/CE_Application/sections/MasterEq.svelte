<script>
  /**
   * The master EQ: the tone of everything together. Four points you drag on the curve, with their
   * exact numbers beside it, or a graphic EQ of four to thirty-two bands. The same settings as
   * its page on the CTRL49.
   */
  import { hostState, setMasterEq, showSurfaceStagePage } from '../stores/instrumentHost.js';
  import { graphicBands } from '../screen/graphicEq.js';
  import {
    EQ_POINT_COLOURS, GRAPHIC_EQ_PRESETS, MASTER_EQ_BANDS, MASTER_EQ_LIMITS,
    eqAt, eqPosition, eqText, graphicLabels, masterEqDb, readEqText,
  } from '../utils/masterEq.js';
  import EqPlot from './chain/EqPlot.svelte';
  import ParamBar from '../components/controls/ParamBar.svelte';
  import Segmented from '../components/controls/Segmented.svelte';

  const eq = $derived($hostState.rack.masterEq);
  const count = $derived(eq.bandCount);
  const { low, high } = MASTER_EQ_LIMITS.frequency;
  const points = $derived(eq.bands.map((b, i) => ({ name: MASTER_EQ_BANDS[i].name, hz: b.frequency, db: b.gain, q: b.q, low, high })));
  const response = (shown, hz) => masterEqDb(shown.map((p) => ({ frequency: p.hz, gain: p.db, q: p.q })), hz);
  const changeBand = (index, fields) => setMasterEq({ bands: eq.bands.map((b, i) => (i === index ? { ...b, ...fields } : b)) });
  const flat = $derived(eq.bands.every((b) => Math.abs(b.gain) < 0.05));
  let room = $state(0);
</script>

{#snippet bar(field, value, name, normal, change)}
  <div class="field"><span>{name.split(' ').at(-1)}</span>
    <ParamBar inside value={eqPosition(field, value)} text={eqText(field, value)} label={name} bipolar={field === 'gain'}
              onchange={(v) => change(eqAt(field, v))} onreset={() => change(normal)}
              ontype={(t) => { const v = readEqText(field, t); if (v !== null) change(v); }} />
  </div>
{/snippet}

<section class="master-eq" aria-label="Master EQ">
  <header>
    <strong>Master EQ</strong>
    <Segmented options={[{ value: true, label: 'On' }, { value: false, label: 'Off' }]} value={eq.enabled} label="Master EQ on or off"
               testid="master-eq-power" onchange={(enabled) => setMasterEq({ enabled })} />
    <Segmented options={[{ value: 'parametric', label: '4 points' }, { value: 'graphic', label: 'Graphic' }]} value={eq.mode} label="Kind of EQ"
               onchange={(mode) => setMasterEq({ mode })} />
    {#if eq.mode === 'graphic'}
      <span class="with"><small>Bands</small><Segmented options={[4, 8, 16, 32].map((n) => ({ value: n, label: String(n) }))} value={count} label="Bands"
                                onchange={(bandCount) => setMasterEq({ bandCount })} /></span>
      <span class="with"><small>Curve</small><Segmented options={GRAPHIC_EQ_PRESETS.map((label, value) => ({ value, label }))} value={eq.graphicPreset} label="Graphic EQ preset"
                                onchange={(loadGraphicPreset) => setMasterEq({ loadGraphicPreset })} /></span>
      <button type="button" title="Keep this curve as User 1" onclick={() => setMasterEq({ saveGraphicPreset: 3 })}>Save as User 1</button>
      <button type="button" title="Keep this curve as User 2" onclick={() => setMasterEq({ saveGraphicPreset: 4 })}>Save as User 2</button>
    {:else}
      <button type="button" disabled={flat} title="Put all four points back at 0 dB"
              onclick={() => setMasterEq({ bands: eq.bands.map((b) => ({ ...b, gain: 0 })) })}>Flat</button>
    {/if}
    <span class="space"></span>
    <button type="button" title="Show the EQ's own page on the CTRL49" onclick={() => showSurfaceStagePage('eq')}>Show on CTRL49</button>
  </header>

  <div class="columns">
    {#if eq.mode === 'graphic'}
      <div class="faders" class:dim={!eq.enabled}>
        {#each graphicBands[count] as hz, i (hz)}
          <label class="strip"><output>{eq.graphicGain[i] > 0 ? '+' : ''}{(eq.graphicGain[i] ?? 0).toFixed(1)}</output>
            <input type="range" aria-label={`${hz} Hz gain`} title="Drag up or down · double-click for 0 dB" min="-12" max="12" step="0.5" value={eq.graphicGain[i]}
                   ondblclick={() => setMasterEq({ graphicBand: i, gainDb: 0 })}
                   oninput={(e) => setMasterEq({ graphicBand: i, gainDb: Number(e.currentTarget.value) })} />
            <span>{graphicLabels(count)[i]}</span>
          </label>
        {/each}
      </div>
    {:else}
      <div class="picture" bind:clientWidth={room}>
        <EqPlot {points} {response} width={Math.max(300, room)} height={206} dim={!eq.enabled} label="The curve of the master EQ"
                onmove={(i, { hz, db }) => changeBand(i, { frequency: hz, gain: db })} />
      </div>
      {#each eq.bands as band, i (i)}
        {@const { name, hz, q } = MASTER_EQ_BANDS[i]}
        <div class="band" role="group" aria-label={name}>
          <h4><i style={`background:${EQ_POINT_COLOURS[i]}`}>{i + 1}</i>{name}</h4>
          {@render bar('frequency', band.frequency, `${name} Frequency`, hz, (frequency) => changeBand(i, { frequency }))}
          {@render bar('gain', band.gain, `${name} Gain`, 0, (gain) => changeBand(i, { gain }))}
          {@render bar('q', band.q, `${name} Width`, q, (v) => changeBand(i, { q: v }))}
        </div>
      {/each}
    {/if}
    <div class="band after"><h4>After the EQ</h4>
      {@render bar('output', eq.output, 'Output', 0, (output) => setMasterEq({ output }))}
      {#if !eq.enabled}<p>The EQ is off: you hear none of this.</p>{/if}
    </div>
  </div>
</section>

<style>
  header { display: flex; align-items: center; flex-wrap: wrap; gap: 8px; margin-bottom: 10px; }
  header strong { font-size: 16px; margin-right: 6px; }
  .space { flex: 1; }
  .with { display: inline-flex; align-items: center; gap: 6px; margin-left: 8px; }
  small { font-size: 12px; color: var(--host-text-dim, #8d99a5); }
  .columns { display: flex; flex-wrap: wrap; gap: 14px 20px; align-items: flex-start; }
  .picture { flex: 1 1 380px; min-width: 300px; max-width: 760px; overflow: hidden; }
  .band { flex: 0 1 160px; min-width: 112px; display: flex; flex-direction: column; gap: 6px; }
  .after { padding-left: 20px; border-left: 1px solid var(--host-line-soft, #2c353e); }
  .after p { margin: 0; font-size: 13px; line-height: 18px; color: var(--host-text-dim, #8d99a5); }
  h4 { display: flex; align-items: center; gap: 7px; margin: 0; font-size: 14px; line-height: 20px; font-weight: 500; }
  h4 i { width: 18px; height: 18px; border-radius: 50%; display: grid; place-items: center; font: 700 12px var(--host-font, sans-serif); color: #10151b; }
  .field { display: flex; flex-direction: column; gap: 3px; }
  .field span { font-size: 13px; line-height: 16px; color: var(--host-text-soft, #aab5be); }

  .faders { flex: 1 1 600px; min-width: 0; display: flex; gap: 4px; overflow-x: auto; }
  .faders.dim { opacity: .6; }
  .strip { flex: 1 1 0; min-width: 36px; max-width: 120px; display: flex; flex-direction: column; align-items: center; gap: 5px;
           padding: 6px 0; border-radius: 4px; background: var(--host-field, #12171b); }
  .strip output { font: 600 12px var(--host-font-mono, monospace); color: var(--host-text, #d9e0e6); }
  .strip span { font-size: 12px; white-space: nowrap; color: var(--host-text-dim, #8d99a5); }
  .strip input { writing-mode: vertical-lr; direction: rtl; width: 26px; height: 146px; margin: 0; cursor: ns-resize; }
</style>
