<script>
  import { controlSources } from '../utils/controlSources.js';
  import { componentListWithElement } from '../utils/componentElements.js';
  import { getSection, updateControlProperty } from '../stores/controls.js';
  import { activePanel, selectedComponentIds } from '../stores/panels.js';
  import FieldList from '../properties/FieldList.svelte';
  import {
    METER_ARC_FIELDS, METER_FIELDS, METER_FILL_FIELDS, METER_MOTION_FIELDS, METER_PEAK_FIELDS, METER_READOUT_FIELDS, METER_VALUE_FIELDS,
  } from '../models/inspectorFieldSets.js';
  import PropertyCell from '../properties/PropertyCell.svelte';
  import NumberCell from '../properties/NumberCell.svelte';
  import PropertySection from '../properties/PropertySection.svelte';
  import SwatchCluster from '../properties/SwatchCluster.svelte';
  import HeaderPill from '../properties/HeaderPill.svelte';
  import Gauge from 'lucide-svelte/icons/gauge';
  import Hash from 'lucide-svelte/icons/hash';
  import PaintBucket from 'lucide-svelte/icons/paint-bucket';
  import SquareDashed from 'lucide-svelte/icons/square-dashed';
  import Mountain from 'lucide-svelte/icons/mountain';
  import Ruler from 'lucide-svelte/icons/ruler';
  import Radius from 'lucide-svelte/icons/radius';
  import Activity from 'lucide-svelte/icons/activity';
  import MeterPartsEditor from './MeterPartsEditor.svelte';
  import AttachedLabelsEditor from './AttachedLabelsEditor.svelte';
  import { meterDeviceDrawn, meterNeedsPeak } from '../models/meterDeviceParts.js';
  import { meterValueAxis } from '../utils/meterBoxLayout.js';
  import { anatomyForm } from '../models/controlAnatomy.js';

  let { control = null } = $props();

  let core = $derived(getSection(control, 'Core'));
  let m = $derived(getSection(control, 'Meter'));

  // Value-producing controls (slider / knob / range / number) that can drive the meter.
  let valueSources = $derived(
    controlSources($activePanel?.controls, 'range', core?.id)
  );

  function set(prop, value) {
    if (!core?.id) return;
    updateControlProperty(core.id, `Meter.${prop}`, value);
  }
  function toggle(prop) { set(prop, !(m?.[prop] === true)); }

  let zones = $derived(Array.isArray(m?.zones) ? m.zones : []);

  // Drawn with its own parts (models/meterDeviceParts.js, sections/MeterPartsEditor.svelte), a
  // meter has no use for the plain meter's fill, arc, ticks or peak marker colour: those are hidden,
  // as the Knob tab hides the slider's. Its zones, peak hold and readout still apply. A bar drawn
  // with its parts keeps Orientation, horizontal or vertical: it is laid out in its box along it and
  // a design drawn the other way is turned (utils/meterBoxLayout.js). A picture (a needle, a
  // counter) has no way to run, and shows none.
  let partsMode = $derived(!anatomyForm(core?.controlType, core?.controlForm) && meterDeviceDrawn(control));
  let partsBar = $derived(partsMode && !!meterValueAxis(control?._children?.Parts?._children ?? {}));
  let needsPeak = $derived(meterNeedsPeak(control));
  const without = (fields, keys) => fields.filter((field) => !keys.includes(field.key ?? field.slot));
  const BAR_ORIENTATIONS = [['horizontal', 'Horizontal'], ['vertical', 'Vertical']];
  let meterFields = $derived(!partsMode ? METER_FIELDS
    : partsBar ? METER_FIELDS.map((field) => (field.key === 'orientation'
      ? { ...field, options: BAR_ORIENTATIONS, hint: 'Which way the bar runs: its drawing is laid along the box that way, turned if it was drawn the other way.' }
      : field))
      : without(METER_FIELDS, ['orientation']));
  // Steps or Blend is the zones' own setting now, in the Zones section.
  let fillFields = $derived(without(METER_FILL_FIELDS, ['gradient']));
  let peakFields = $derived(partsMode ? without(METER_PEAK_FIELDS, ['peakColour']) : METER_PEAK_FIELDS);
  let readoutFields = $derived(partsMode ? without(METER_READOUT_FIELDS, ['showTicks', 'tickCount']) : METER_READOUT_FIELDS);
  // A part showing the held peak, or a clip lamp, keeps the peak whether or not the marker is on.
  let peakValues = $derived(needsPeak ? { ...m, peakHold: true } : m);
  function setZones(next) { set('zones', next); }
  function addZone() {
    setZones(componentListWithElement('Meter', 'zones', zones, m));
  }
  function updateZone(i, key, value) {
    setZones(zones.map((z, idx) => idx === i ? { ...z, [key]: value } : z));
  }
  function removeZone(i) {
    const next = [...zones]; next.splice(i, 1); setZones(next);
  }
  // AARRGGBB <-> #RRGGBB for the colour inputs (alpha preserved).
</script>

{#if m}
  <!-- Ordinary fields are data (models/inspectorFieldSets.js); the cells below are the editor's own. -->
  {#snippet source()}
    <PropertyCell label="Source" span={4} hint="A knob / slider / number whose live value drives the meter in preview (a bound device parameter drives it at runtime).">
      <select class="val" value={m.valueSourceId ?? ''} onchange={(e) => set('valueSourceId', e.target.value)}>
        <option value="">— Static / bound level —</option>
        {#each valueSources as s (s.id)}
          <option value={s.id}>{s.name}</option>
        {/each}
      </select>
    </PropertyCell>
  {/snippet}
  {#snippet track()}
    <PropertyCell label="Track" span={2} hint="Unlit background colour. Click the swatch to edit it in the Colors tab.">
      <SwatchCluster swatches={[
        { key: 'trackColour', label: 'Track', value: m.trackColour ?? 'FF1B1B1B', target: { type: 'control', controlId: core?.id, path: 'Meter.trackColour' } },
      ]} />
    </PropertyCell>
  {/snippet}
  {#snippet peakColour()}
    <PropertyCell label="Colour" span={2} hint="Peak marker colour. Click the swatch to edit it in the Colors tab.">
      <SwatchCluster swatches={[
        { key: 'peakColour', label: 'Peak', value: m.peakColour ?? 'FFF2F2F2', target: { type: 'control', controlId: core?.id, path: 'Meter.peakColour' } },
      ]} />
    </PropertyCell>
  {/snippet}
  {#snippet suffix()}
    <PropertyCell label="Suffix" span={1} hint="Unit after the number (e.g. dB, %).">
      <input class="val" type="text" value={m.valueSuffix ?? ''} onchange={(e) => set('valueSuffix', e.target.value)} />
    </PropertyCell>
  {/snippet}

  {#if $selectedComponentIds.size <= 1}
    <AttachedLabelsEditor {control} />
  {/if}

  <PropertySection title="Meter" icon={Gauge}>
    <FieldList fields={meterFields} values={partsBar && String(m?.orientation) === 'arc' ? { ...m, orientation: 'horizontal' } : m} {set} />
  </PropertySection>

  <PropertySection title="Value" icon={Hash}>
    <FieldList fields={METER_VALUE_FIELDS} values={m} {set} slots={{ source }} />
  </PropertySection>

  {#if !partsMode}
    <PropertySection title="Fill" icon={PaintBucket}>
      <FieldList fields={fillFields} values={m} {set} slots={{ track }} />
    </PropertySection>
  {/if}

  <PropertySection title="Colour Zones" icon={SquareDashed}>
    {#snippet tools()}
      <button type="button" class="hdr-btn" title="Add zone" onclick={addZone}>+ Add</button>
    {/snippet}
    <PropertyCell label="" span={4} hint="Each zone colours the meter from its level upward, in %; leave one at 0 for the base colour." compact>
      <div class="zones">
        {#if zones.length === 0}
          <div class="empty">No zones — the fill uses one colour. Add a zone to colour by level.</div>
        {/if}
        {#each zones as z, i (i)}
          <div class="zrow">
            <span class="zfrom nc-wrap" title="From, in % of the meter">
              <NumberCell label="From %" min={0} max={100} step={1} value={Math.round((z.from ?? 0) * 1000) / 10} defaultValue={0} onchange={(v) => updateZone(i, 'from', Math.max(0, Math.min(100, Number(v) || 0)) / 100)} />
            </span>
            <SwatchCluster swatches={[
              { key: `zone-${i}`, label: 'Zone', value: z.colour ?? 'FF39D98A', target: { type: 'callback', apply: (hex) => updateZone(i, 'colour', hex) } },
            ]} />
            <button type="button" class="action-btn danger" onclick={() => removeZone(i)}>✕</button>
          </div>
        {/each}
      </div>
    </PropertyCell>
    <PropertyCell label="Between Zones" span={2} path="Meter.gradient" hint="Steps: each zone its own colour. Blend: one runs into the next.">
      <select class="val" aria-label="Between zones" value={m.gradient === false ? 'steps' : 'blend'} onchange={(e) => set('gradient', e.target.value === 'blend')}>
        <option value="steps">Steps</option>
        <option value="blend">Blend</option>
      </select>
    </PropertyCell>
  </PropertySection>

  <PropertySection title="Peak hold" icon={Mountain}>
    {#snippet tools()}
      <HeaderPill value={m.peakHold === true}
                  title="Show a marker at the recent maximum that holds then falls."
                  onchange={() => toggle('peakHold')} />
    {/snippet}
    <FieldList fields={peakFields} values={peakValues} {set} slots={{ peakColour }} />
  </PropertySection>

  <!-- How the drawing gets to a new level, and a level made up in Preview (utils/meterMotion.js). -->
  <PropertySection title="Motion" icon={Activity}>
    <FieldList fields={METER_MOTION_FIELDS} values={m} {set} />
  </PropertySection>

  <MeterPartsEditor {control} />

  <PropertySection title={partsMode ? 'Reading' : 'Scale & reading'} icon={Ruler}>
    <FieldList fields={readoutFields} values={m} {set} slots={{ suffix }} />
  </PropertySection>

  {#if !partsMode && String(m.orientation) === 'arc'}
    <PropertySection title="Arc" icon={Radius}>
      <FieldList fields={METER_ARC_FIELDS} values={m} {set} />
    </PropertySection>
  {/if}
{/if}

<style>
  .val { box-sizing: border-box; width: 100%; min-width: 0; height: var(--pp-field-height, 26px); padding: var(--pp-field-padding, 0 6px); background: var(--pp-field-bg, #1A1A1A); border: 1px solid var(--pp-field-border, #333); border-radius: var(--pp-field-radius, 3px); color: var(--pp-field-fg, #DDD); font-size: var(--pp-field-font, 11px); font-family: inherit; outline: none; }
  .val:focus { border-color: var(--pp-field-focus, #5B9BD5); }
  .zones { display: flex; flex-direction: column; gap: 6px; }
  .zrow { display: flex; align-items: center; gap: 6px; }
  .zrow .zfrom { flex: 0 0 70px; }
  .nc-wrap { display: flex; }
  .empty { border: 1px dashed #3A3A3A; border-radius: 4px; color: #8A8A8A; font-size: 11px; padding: 8px; }
  .action-btn {
    background: #252525; border: 1px solid #3B3B3B; border-radius: 3px; color: #DDD;
    font-size: 11px; padding: 4px 8px; cursor: pointer; align-self: flex-start;
  }
  .action-btn:hover { border-color: #5B9BD5; }
  .action-btn.danger { flex: 0 0 auto; padding: 3px 7px; }
  .action-btn.danger:hover { border-color: #C96A6A; }
  .hdr-btn {
    height: 16px; font-size: 9px; padding: 0 8px; border-radius: 8px;
    background: #252525; border: 1px solid #333; color: #777;
    font-family: inherit; cursor: pointer; line-height: 1;
  }
  .hdr-btn:hover { border-color: #4A6E8C; color: #CCC; }
</style>
