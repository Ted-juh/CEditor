<script>
  import { controlSources } from '../utils/controlSources.js';
  import { getSection, updateControlProperty } from '../stores/controls.js';
  import { activePanel } from '../stores/panels.js';
  import { CURVE_FILTER_TYPES, CURVE_SLOPES, CURVE_MODES, CURVE_BAND_KINDS, CURVE_WAVE_SHAPES, curveSlope, curveMode, curveBandKind, curveWaveShape, curveWaveHasWidth } from '../utils/curveLayout.js';
  import { componentListWithElement, componentListWithoutElement } from '../utils/componentElements.js';
  import PropertyCell from '../properties/PropertyCell.svelte';
  import NumberCell from '../properties/NumberCell.svelte';
  import PropertySection from '../properties/PropertySection.svelte';
  import PropertyToggle from '../properties/PropertyToggle.svelte';
  import SwatchCluster from '../properties/SwatchCluster.svelte';
  import ChartSpline from 'lucide-svelte/icons/chart-spline';
  import Link2 from 'lucide-svelte/icons/link-2';
  import Ruler from 'lucide-svelte/icons/ruler';
  import Monitor from 'lucide-svelte/icons/monitor';
  import SlidersHorizontal from 'lucide-svelte/icons/sliders-horizontal';
  import AudioWaveform from 'lucide-svelte/icons/audio-waveform';
  import Activity from 'lucide-svelte/icons/activity';
  import FieldList from '../properties/FieldList.svelte';
  import { CURVE_MOTION_FIELDS } from '../models/inspectorFieldSets.js';

  let { control = null } = $props();

  let core = $derived(getSection(control, 'Core'));
  let c = $derived(getSection(control, 'Curve'));

  // What may drive it: a knob or slider for the two values, a selector for the type.
  let rangeSources = $derived(controlSources($activePanel?.controls, 'range', core?.id));
  let choiceSources = $derived(controlSources($activePanel?.controls, 'choice', core?.id));

  const TYPE_LABELS = { lowpass: 'Low-pass', highpass: 'High-pass', bandpass: 'Band-pass', notch: 'Notch' };

  function set(prop, value) {
    if (!core?.id) return;
    updateControlProperty(core.id, `Curve.${prop}`, value);
  }
  function num(v, f = 0) { const n = Number(v); return Number.isFinite(n) ? n : f; }
  const unit = (v, f) => Math.max(0, Math.min(1, num(v, f)));
  const on = (prop) => c?.[prop] !== false;

  const MODE_LABELS = { filter: 'One filter', eq: 'Equaliser', wave: 'Waveform' };
  const WAVE_LABELS = { sine: 'Sine', triangle: 'Triangle', saw: 'Saw', square: 'Square', pulse: 'Pulse', noise: 'Noise' };
  const BAND_LABELS = { lowshelf: 'Low shelf', peak: 'Bell', highshelf: 'High shelf' };
  let mode = $derived(curveMode(c));
  let eq = $derived(mode === 'eq');
  let isWave = $derived(mode === 'wave');
  let bands = $derived(Array.isArray(c?.bands) ? c.bands : []);
  function setBand(index, key, value) {
    set('bands', bands.map((band, i) => (i === index ? { ...band, [key]: value } : band)));
  }
  function addBand() {
    const next = componentListWithElement('Curve', 'bands', bands, c);
    if (next) set('bands', next);
  }
  function removeBand(index) {
    const next = componentListWithoutElement('Curve', 'bands', bands, index);
    if (next) set('bands', next);
  }
</script>

{#if c}
  <PropertySection title="Curve" icon={ChartSpline}>
    <PropertyCell label="Draws" span={4} hint="One filter, with a dot at its cutoff; an equaliser, with several bands added together and a dot for each; or an oscillator's waveform.">
      <select class="val" data-curve-field="mode" value={mode} onchange={(e) => set('mode', e.target.value)}>
        {#each CURVE_MODES as mode (mode)}<option value={mode}>{MODE_LABELS[mode]}</option>{/each}
      </select>
    </PropertyCell>
    {#if isWave}
    <PropertyCell label="Shape" span={2} hint="The waveform drawn. A linked Shape selector overrides this while the panel runs.">
      <select class="val" data-curve-field="waveShape" value={curveWaveShape(c.waveShape)} onchange={(e) => set('waveShape', e.target.value)}>
        {#each CURVE_WAVE_SHAPES as shape (shape)}<option value={shape}>{WAVE_LABELS[shape]}</option>{/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Cycles" span={1} compact hint="How many cycles are drawn across the plot.">
      <NumberCell label="Cyc" value={c.waveCycles ?? 2} min={1} max={8} step={1} defaultValue={2} onchange={(v) => set('waveCycles', Math.max(1, Math.min(8, Math.round(num(v, 2)))))} />
    </PropertyCell>
    <PropertyCell label="Width" span={1} compact hint="A pulse's width, 0.5 a square; a triangle's lean, 0.5 even and 1 a rising saw. The other shapes have none. A linked Width control overrides this while the panel runs.">
      <NumberCell label="Wid" value={c.waveWidth ?? 0.5} min={0} max={1} step={0.01} defaultValue={0.5} onchange={(v) => set('waveWidth', unit(v, 0.5))} />
    </PropertyCell>
    <PropertyCell label="Level" span={1} compact hint="How tall the waveform is drawn, 0 to 1. A linked Level control overrides this while the panel runs.">
      <NumberCell label="Lev" value={c.waveLevel ?? 1} min={0} max={1} step={0.01} defaultValue={1} onchange={(v) => set('waveLevel', unit(v, 1))} />
    </PropertyCell>
    {:else if !eq}
    <PropertyCell label="Type" span={2} hint="The filter drawn. A linked Type selector overrides this while the panel runs.">
      <select class="val" data-curve-field="filterType" value={c.filterType ?? 'lowpass'} onchange={(e) => set('filterType', e.target.value)}>
        {#each CURVE_FILTER_TYPES as type (type)}<option value={type}>{TYPE_LABELS[type]}</option>{/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Slope" span={2} hint="How steeply it cuts, in dB per octave.">
      <select class="val" data-curve-field="slope" value={String(curveSlope(c.slope))} onchange={(e) => set('slope', e.target.value)}>
        {#each CURVE_SLOPES as slope (slope)}<option value={slope}>{slope} dB / octave</option>{/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Cutoff" span={1} compact hint="Where the cutoff sits, 0 to 1 from Lowest to Highest. A linked Cutoff control overrides this while the panel runs.">
      <NumberCell label="Cut" value={c.cutoff ?? 0.6} min={0} max={1} step={0.01} defaultValue={0.6} onchange={(v) => set('cutoff', unit(v, 0.6))} />
    </PropertyCell>
    <PropertyCell label="Resonance" span={1} compact hint="How tall the peak at the cutoff is, 0 to 1. A linked Resonance control overrides this while the panel runs.">
      <NumberCell label="Res" value={c.resonance ?? 0.3} min={0} max={1} step={0.01} defaultValue={0.3} onchange={(v) => set('resonance', unit(v, 0.3))} />
    </PropertyCell>
    {/if}
    <PropertyCell label="Editable" span={1} hint={isWave
      ? 'Drag the dot in preview: sideways for width, up and down for level. It moves the linked controls, so whatever they send is sent.'
      : eq ? 'Drag a band\'s dot in preview: sideways for its frequency, up and down for its gain. It moves the linked controls, so whatever they send is sent.'
      : 'Drag the dot in preview: sideways for cutoff, up and down for resonance. It moves the linked controls, so whatever they send is sent.'}>
      <PropertyToggle value={on('editable')} onchange={() => set('editable', !on('editable'))} />
    </PropertyCell>
  </PropertySection>

  {#if eq}
  <PropertySection title="Bands" icon={SlidersHorizontal}>
    {#snippet tools()}
      <button type="button" class="hdr-btn" title="Add a band" data-curve-action="add-band" onclick={addBand}>+ Add</button>
    {/snippet}
    {#each bands as band, index (band.id ?? index)}
      <PropertyCell label={`Band ${index + 1}`} span={4} compact hint="A shelf lifts or lowers everything below (low) or above (high) its frequency; a bell lifts or lowers a band around it. Frequency is 0 to 1 from Lowest to Highest, gain 0 to 1 with 0.5 flat, and width, a bell's only, 0 broad to 1 narrow. Each follows the control picked under it, and dragging the band's dot moves the Frequency and Gain controls.">
        <div class="band" data-curve-band={index + 1}>
          <div class="band-row">
            <span class="band-title">{index + 1}</span>
            <select class="val" data-band-field="kind" value={curveBandKind(band.kind)} onchange={(e) => setBand(index, 'kind', e.target.value)}>
              {#each CURVE_BAND_KINDS as kind (kind)}<option value={kind}>{BAND_LABELS[kind]}</option>{/each}
            </select>
            <button type="button" class="action-btn danger" title="Remove this band" disabled={bands.length <= 1} onclick={() => removeBand(index)}>✕</button>
          </div>
          <div class="band-row">
            <NumberCell label="Freq" value={band.freq ?? 0.5} min={0} max={1} step={0.01} defaultValue={0.5} onchange={(v) => setBand(index, 'freq', unit(v, 0.5))} />
            <NumberCell label="Gain" value={band.gain ?? 0.5} min={0} max={1} step={0.01} defaultValue={0.5} onchange={(v) => setBand(index, 'gain', unit(v, 0.5))} />
            <NumberCell label="Width" value={band.q ?? 0.35} min={0} max={1} step={0.01} defaultValue={0.35} onchange={(v) => setBand(index, 'q', unit(v, 0.35))} />
          </div>
          {#each [['freqSourceId', 'Frequency'], ['gainSourceId', 'Gain'], ['qSourceId', 'Width']] as [key, what] (key)}
            <select class="val" data-band-field={key} title={`The control this band's ${what.toLowerCase()} follows`} value={band[key] ?? ''} onchange={(e) => setBand(index, key, e.target.value)}>
              <option value="">— {what}: its own —</option>
              {#each rangeSources as s (s.id)}<option value={s.id}>{what}: {s.name}</option>{/each}
            </select>
          {/each}
        </div>
      </PropertyCell>
    {/each}
  </PropertySection>
  {:else if isWave}
  <PropertySection title="Follows" collapseKey="Follows (waveform)" icon={AudioWaveform}>
    <PropertyCell label="Shape" span={4} hint={'A combo box, radio group or other selector. The chosen label is read for a shape: "Sine", "Tri", "Saw", "Square", "Pulse" or "PWM", "Noise". A label that names none leaves the shape as set above.'}>
      <select class="val" data-curve-field="waveSourceId" value={c.waveSourceId ?? ''} onchange={(e) => set('waveSourceId', e.target.value)}>
        <option value="">— Its own shape —</option>
        {#each choiceSources as s (s.id)}<option value={s.id}>{s.name}</option>{/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Width" span={4} hint="A knob or slider: the pulse width, or the triangle's lean. Dragging the dot sideways moves it.">
      <select class="val" data-curve-field="waveWidthSourceId" value={c.waveWidthSourceId ?? ''} onchange={(e) => set('waveWidthSourceId', e.target.value)}>
        <option value="">— Its own width —</option>
        {#each rangeSources as s (s.id)}<option value={s.id}>{s.name}</option>{/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Level" span={4} hint="A knob or slider: the oscillator's level. Dragging the dot up and down moves it.">
      <select class="val" data-curve-field="waveLevelSourceId" value={c.waveLevelSourceId ?? ''} onchange={(e) => set('waveLevelSourceId', e.target.value)}>
        <option value="">— Its own level —</option>
        {#each rangeSources as s (s.id)}<option value={s.id}>{s.name}</option>{/each}
      </select>
    </PropertyCell>
  </PropertySection>
  {:else}
  <PropertySection title="Follows" icon={Link2}>
    <PropertyCell label="Cutoff" span={4} hint="A knob or slider. The curve moves as it does, and dragging the dot sideways moves it.">
      <select class="val" data-curve-field="cutoffSourceId" value={c.cutoffSourceId ?? ''} onchange={(e) => set('cutoffSourceId', e.target.value)}>
        <option value="">— Its own cutoff —</option>
        {#each rangeSources as s (s.id)}<option value={s.id}>{s.name}</option>{/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Resonance" span={4} hint="A knob or slider. The peak grows as it rises, and dragging the dot up and down moves it.">
      <select class="val" data-curve-field="resonanceSourceId" value={c.resonanceSourceId ?? ''} onchange={(e) => set('resonanceSourceId', e.target.value)}>
        <option value="">— Its own resonance —</option>
        {#each rangeSources as s (s.id)}<option value={s.id}>{s.name}</option>{/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Type" span={4} hint={'A combo box, radio group or other selector. The chosen label is read for a type and a slope: "LP 24", "High Pass", "BPF 12", "Notch". What a label does not say stays as set above.'}>
      <select class="val" data-curve-field="typeSourceId" value={c.typeSourceId ?? ''} onchange={(e) => set('typeSourceId', e.target.value)}>
        <option value="">— Its own type —</option>
        {#each choiceSources as s (s.id)}<option value={s.id}>{s.name}</option>{/each}
      </select>
    </PropertyCell>
  </PropertySection>

  {/if}

  {#if !isWave}
  <PropertySection title="Scale" icon={Ruler}>
    <PropertyCell label="Lowest (Hz)" span={2} compact hint="The frequency at the left edge, where a cutoff of 0 sits. The curve is a textbook filter and no device says where its cutoff is in hertz, so set these two from the instrument's manual if the readout should match it.">
      <NumberCell label="Low" value={c.lowestHz ?? 20} min={1} max={100000} step={1} defaultValue={20} onchange={(v) => set('lowestHz', Math.max(1, num(v, 20)))} />
    </PropertyCell>
    <PropertyCell label="Highest (Hz)" span={2} compact hint="The frequency at the right edge, where a cutoff of 1 sits.">
      <NumberCell label="High" value={c.highestHz ?? 20000} min={2} max={200000} step={1} defaultValue={20000} onchange={(v) => set('highestHz', Math.max(2, num(v, 20000)))} />
    </PropertyCell>
    {#if eq}
      <PropertyCell label="Range (dB)" span={2} compact hint="How far a band boosts at a gain of 1 and cuts at a gain of 0. Take it from the instrument: an equaliser of plus and minus 15 dB is 15.">
        <NumberCell label="Range" value={c.gainDb ?? 18} min={1} max={48} step={1} defaultValue={18} onchange={(v) => set('gainDb', Math.max(1, Math.min(48, num(v, 18))))} />
      </PropertyCell>
    {:else}
      <PropertyCell label="Peak (dB)" span={2} compact hint="How tall the peak is drawn at full resonance.">
        <NumberCell label="Peak" value={c.resonanceDb ?? 18} min={0} max={48} step={1} defaultValue={18} onchange={(v) => set('resonanceDb', Math.max(0, Math.min(48, num(v, 18))))} />
      </PropertyCell>
    {/if}
  </PropertySection>

  {/if}

  <PropertySection title="Display" icon={Monitor}>
    <PropertyCell label="Grid" span={1} hint="A line per decade (100 Hz, 1 kHz, 10 kHz) and every 12 dB; for a waveform, one between cycles and one through its centre.">
      <PropertyToggle value={on('showGrid')} onchange={() => set('showGrid', !on('showGrid'))} />
    </PropertyCell>
    <PropertyCell label="Labels" span={1} hint="The frequency under each grid line, and in an equaliser each band's number on its dot.">
      <PropertyToggle value={on('showLabels')} onchange={() => set('showLabels', !on('showLabels'))} />
    </PropertyCell>
    <PropertyCell label="Dot" span={1} hint="The dot at the cutoff.">
      <PropertyToggle value={on('showDot')} onchange={() => set('showDot', !on('showDot'))} />
    </PropertyCell>
    <PropertyCell label="Readout" span={1} hint="The cutoff in hertz, top left; in an equaliser, the frequency and gain of the band being dragged; for a waveform, its shape and width. The hertz and decibels are as right as Lowest, Highest and Range are.">
      <PropertyToggle value={on('showReadout')} onchange={() => set('showReadout', !on('showReadout'))} />
    </PropertyCell>
    <PropertyCell label="Filled" span={1} hint="Shade the area under the curve.">
      <PropertyToggle value={on('filled')} onchange={() => set('filled', !on('filled'))} />
    </PropertyCell>
    <PropertyCell label="Line" span={1} compact hint="Curve thickness (px).">
      <NumberCell label="Line" value={c.lineWidth ?? 2} min={0.5} max={12} step={0.5} defaultValue={2} onchange={(v) => set('lineWidth', Math.max(0.5, num(v, 2)))} />
    </PropertyCell>
    <PropertyCell label="Dot size" span={1} compact hint="Dot radius (px).">
      <NumberCell label="Dot" value={c.dotRadius ?? 6} min={2} max={24} step={1} defaultValue={6} onchange={(v) => set('dotRadius', Math.max(2, num(v, 6)))} />
    </PropertyCell>
    <PropertyCell label="Colours" span={4} hint="Curve, the fill under it, dot, plot background, grid, labels. Click a swatch to edit it in the Colors tab.">
      <SwatchCluster swatches={[
        { key: 'lineColour', label: 'Curve', value: c.lineColour ?? 'FF5B9BD5', target: { type: 'control', controlId: core?.id, path: 'Curve.lineColour' } },
        { key: 'fillColour', label: 'Fill', value: c.fillColour ?? '335B9BD5', target: { type: 'control', controlId: core?.id, path: 'Curve.fillColour' } },
        { key: 'dotColour', label: 'Dot', value: c.dotColour ?? 'FFF2F2F2', target: { type: 'control', controlId: core?.id, path: 'Curve.dotColour' } },
        { key: 'padColour', label: 'Plot', value: c.padColour ?? 'FF141414', target: { type: 'control', controlId: core?.id, path: 'Curve.padColour' } },
        { key: 'gridColour', label: 'Grid', value: c.gridColour ?? '18FFFFFF', target: { type: 'control', controlId: core?.id, path: 'Curve.gridColour' } },
        { key: 'labelColour', label: 'Labels', value: c.labelColour ?? 'FFB9B9B9', target: { type: 'control', controlId: core?.id, path: 'Curve.labelColour' } },
      ]} />
    </PropertyCell>
  </PropertySection>

  <!-- Drawn in Preview and the player only, never sent (utils/curveMotion.js). -->
  <PropertySection title="Motion" icon={Activity}>
    <FieldList fields={CURVE_MOTION_FIELDS} values={c} {set} />
  </PropertySection>
{/if}

<style>
  .val { box-sizing: border-box; width: 100%; min-width: 0; height: var(--pp-field-height, 26px); padding: var(--pp-field-padding, 0 6px); background: var(--pp-field-bg, #1A1A1A); border: 1px solid var(--pp-field-border, #333); border-radius: var(--pp-field-radius, 3px); color: var(--pp-field-fg, #DDD); font-size: var(--pp-field-font, 11px); font-family: inherit; outline: none; }
  .val:focus { border-color: var(--pp-field-focus, #5B9BD5); }
  .band { display: flex; flex-direction: column; gap: 4px; width: 100%; }
  .band-row { display: flex; gap: 4px; align-items: center; }
  .band-row > :global(*) { flex: 1 1 0; min-width: 0; }
  .band-row > .action-btn { flex: 0 0 26px; }
  .band-row > .band-title { flex: 0 0 18px; text-align: center; font-size: 11px; font-weight: 700; color: var(--pp-field-fg, #DDD); }
  .hdr-btn, .action-btn { height: 22px; padding: 0 8px; background: var(--pp-field-bg, #1A1A1A); border: 1px solid var(--pp-field-border, #333); border-radius: 3px; color: var(--pp-field-fg, #DDD); font-size: 11px; cursor: pointer; }
  .action-btn:disabled { opacity: 0.35; cursor: default; }
  .action-btn.danger:hover:not(:disabled) { border-color: #C0392B; color: #E57373; }
</style>
