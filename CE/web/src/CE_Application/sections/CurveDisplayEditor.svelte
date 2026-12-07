<script>
  import { controlSources } from '../utils/controlSources.js';
  import { getSection, updateControlProperty } from '../stores/controls.js';
  import { activePanel } from '../stores/panels.js';
  import { CURVE_FILTER_TYPES, CURVE_SLOPES, curveSlope } from '../utils/curveLayout.js';
  import PropertyCell from '../properties/PropertyCell.svelte';
  import NumberCell from '../properties/NumberCell.svelte';
  import PropertySection from '../properties/PropertySection.svelte';
  import PropertyToggle from '../properties/PropertyToggle.svelte';
  import SwatchCluster from '../properties/SwatchCluster.svelte';
  import ChartSpline from 'lucide-svelte/icons/chart-spline';
  import Link2 from 'lucide-svelte/icons/link-2';
  import Ruler from 'lucide-svelte/icons/ruler';
  import Monitor from 'lucide-svelte/icons/monitor';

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
</script>

{#if c}
  <PropertySection title="Curve" icon={ChartSpline}>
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
    <PropertyCell label="Editable" span={1} hint="Drag the dot in preview: sideways for cutoff, up and down for resonance. It moves the linked controls, so whatever they send is sent.">
      <PropertyToggle value={on('editable')} onchange={() => set('editable', !on('editable'))} />
    </PropertyCell>
  </PropertySection>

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

  <PropertySection title="Scale" icon={Ruler}>
    <PropertyCell label="Lowest (Hz)" span={2} compact hint="The frequency at the left edge, where a cutoff of 0 sits. The curve is a textbook filter and no device says where its cutoff is in hertz, so set these two from the instrument's manual if the readout should match it.">
      <NumberCell label="Low" value={c.lowestHz ?? 20} min={1} max={100000} step={1} defaultValue={20} onchange={(v) => set('lowestHz', Math.max(1, num(v, 20)))} />
    </PropertyCell>
    <PropertyCell label="Highest (Hz)" span={2} compact hint="The frequency at the right edge, where a cutoff of 1 sits.">
      <NumberCell label="High" value={c.highestHz ?? 20000} min={2} max={200000} step={1} defaultValue={20000} onchange={(v) => set('highestHz', Math.max(2, num(v, 20000)))} />
    </PropertyCell>
    <PropertyCell label="Peak (dB)" span={2} compact hint="How tall the peak is drawn at full resonance.">
      <NumberCell label="Peak" value={c.resonanceDb ?? 18} min={0} max={48} step={1} defaultValue={18} onchange={(v) => set('resonanceDb', Math.max(0, Math.min(48, num(v, 18))))} />
    </PropertyCell>
  </PropertySection>

  <PropertySection title="Display" icon={Monitor}>
    <PropertyCell label="Grid" span={1} hint="A line per decade (100 Hz, 1 kHz, 10 kHz) and every 12 dB.">
      <PropertyToggle value={on('showGrid')} onchange={() => set('showGrid', !on('showGrid'))} />
    </PropertyCell>
    <PropertyCell label="Labels" span={1} hint="The frequency under each grid line.">
      <PropertyToggle value={on('showLabels')} onchange={() => set('showLabels', !on('showLabels'))} />
    </PropertyCell>
    <PropertyCell label="Dot" span={1} hint="The dot at the cutoff.">
      <PropertyToggle value={on('showDot')} onchange={() => set('showDot', !on('showDot'))} />
    </PropertyCell>
    <PropertyCell label="Readout" span={1} hint="The cutoff in hertz, top left. As right as Lowest and Highest are.">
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
{/if}

<style>
  .val { box-sizing: border-box; width: 100%; min-width: 0; height: var(--pp-field-height, 26px); padding: var(--pp-field-padding, 0 6px); background: var(--pp-field-bg, #1A1A1A); border: 1px solid var(--pp-field-border, #333); border-radius: var(--pp-field-radius, 3px); color: var(--pp-field-fg, #DDD); font-size: var(--pp-field-font, 11px); font-family: inherit; outline: none; }
  .val:focus { border-color: var(--pp-field-focus, #5B9BD5); }
</style>
