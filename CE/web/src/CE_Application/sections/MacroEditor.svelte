<script>
  import { getSection, updateControlProperty } from '../stores/controls.js';
  import { macroSlots, macroValue } from '../utils/macroLayout.js';
  import PropertyCell from '../properties/PropertyCell.svelte';
  import NumberCell from '../properties/NumberCell.svelte';
  import PropertySection from '../properties/PropertySection.svelte';
  import PropertyToggle from '../properties/PropertyToggle.svelte';

  import { componentListWithElement } from '../utils/componentElements.js';
  import SlidersHorizontal from 'lucide-svelte/icons/sliders-horizontal';
  import ListTree from 'lucide-svelte/icons/list-tree';
  import Palette from 'lucide-svelte/icons/palette';
  import Activity from 'lucide-svelte/icons/activity';
  import FieldList from '../properties/FieldList.svelte';
  import { MACRO_MOTION_FIELDS } from '../models/inspectorFieldSets.js';
  import SwatchCluster from '../properties/SwatchCluster.svelte';
  let { control = null } = $props();

  let core = $derived(getSection(control, 'Core'));
  let m = $derived(getSection(control, 'Macro'));
  let slots = $derived(Array.isArray(m?.slots) ? m.slots : []);

  function set(prop, value) {
    if (!core?.id) return;
    updateControlProperty(core.id, `Macro.${prop}`, value);
  }
  function num(v, f = 0) { const n = Number(v); return Number.isFinite(n) ? n : f; }

  function setSlots(next) { set('slots', next); }
  function updateSlot(i, key, value) {
    setSlots(slots.map((s, idx) => idx === i ? { ...s, [key]: value } : s));
  }
  // The template lives in componentElements.js so ce.components.macro.insert() adds the same
  // assignment this button does.
  function addSlot() { setSlots(componentListWithElement('Macro', 'slots', slots, m)); }
  function removeSlot(i) { setSlots(slots.filter((_, idx) => idx !== i)); }
  // Depth in percent (−100..100) ↔ −1..1.
  function depthPct(s) { return Math.round(num(s?.depth, 1) * 100); }
</script>

{#if m}
  <PropertySection title="Macro" icon={SlidersHorizontal}>
    <PropertyCell label="Position" span={1} compact hint="Knob value (0–1). Drag the knob in preview.">
      <NumberCell label="Pos" value={m.value ?? 0.5} min={0} max={1} step={0.01} defaultValue={0.5} onchange={(v) => set('value', Math.max(0, Math.min(1, num(v, 0.5))))} />
    </PropertyCell>
    <PropertyCell label="Editable" span={1} hint="Turn the knob in preview.">
      <PropertyToggle value={m.editable !== false} onchange={() => set('editable', !(m.editable !== false))} />
    </PropertyCell>
    <PropertyCell label="Lanes" span={1} hint="Show the assignment lanes beside the knob.">
      <PropertyToggle value={m.showLanes !== false} onchange={() => set('showLanes', !(m.showLanes !== false))} />
    </PropertyCell>
    <PropertyCell label="Label" span={3} hint="Caption above the knob.">
      <input class="val" type="text" value={m.label ?? ''} onchange={(e) => set('label', e.target.value)} />
    </PropertyCell>
    <PropertyCell label="Values" span={1} hint="Show live per-lane values.">
      <PropertyToggle value={m.showValues !== false} onchange={() => set('showValues', !(m.showValues !== false))} />
    </PropertyCell>
    <PropertyCell label="Divisions" span={1} hint="Draw value-scale ticks along each lane meter, using the same major/minor tick generator as the sliders.">
      <PropertyToggle value={m.showDivisions === true} onchange={() => set('showDivisions', !(m.showDivisions === true))} />
    </PropertyCell>
    {#if m.showDivisions === true}
      <PropertyCell label="Major" span={1} compact hint="Major tick count (same as a slider's Major Count).">
        <NumberCell label="Major" value={m.majorTickCount ?? 5} min={2} max={21} step={1} defaultValue={5} onchange={(v) => set('majorTickCount', Math.max(2, Math.min(21, Math.round(num(v, 5)))))} />
      </PropertyCell>
      <PropertyCell label="Minor / gap" span={1} compact hint="Minor ticks between each pair of majors (same as a slider's Minor / Gap).">
        <NumberCell label="Minor" value={m.minorTickCount ?? 0} min={0} max={8} step={1} defaultValue={0} onchange={(v) => set('minorTickCount', Math.max(0, Math.min(8, Math.round(num(v, 0)))))} />
      </PropertyCell>
    {/if}
  </PropertySection>

  <!-- Drawn in Preview and the player only, never a value sent (utils/macroMotion.js). -->
  <PropertySection title="Motion" icon={Activity}>
    <FieldList fields={MACRO_MOTION_FIELDS} values={m} set={(prop, value) => set(prop, value)} />
  </PropertySection>

  <PropertySection title="Appearance" icon={Palette}>
    <PropertyCell label="Knob" span={4} hint="Follow the panel's set, draw the set's knob as a Knob on this panel would be, or draw the Macro's own knob in the colours below. Graphite follows with the Macro's own.">
      <select class="val" value={m.knobDesign ?? ''} onchange={(e) => set('knobDesign', e.target.value)}>
        <option value="">Follow set</option>
        <option value="set">The set's knob</option>
        <option value="own">Macro's own</option>
      </select>
    </PropertyCell>
    <PropertyCell label="Colours" span={4} hint="Knob body, value arc and arc track (the Macro's own knob), and labels. An assignment's own colour is set on the assignment. Click a swatch to edit it in the Colors tab.">
      <SwatchCluster swatches={[
        { key: 'knobColour', label: 'Knob', value: m.knobColour ?? 'FF23232A', target: { type: 'control', controlId: core?.id, path: 'Macro.knobColour' } },
        { key: 'arcColour', label: 'Arc', value: m.arcColour ?? 'FF5B9BD5', target: { type: 'control', controlId: core?.id, path: 'Macro.arcColour' } },
        { key: 'trackColour', label: 'Track', value: m.trackColour ?? 'FF0E0E12', target: { type: 'control', controlId: core?.id, path: 'Macro.trackColour' } },
        { key: 'labelColour', label: 'Labels', value: m.labelColour ?? 'FFB9B9B9', target: { type: 'control', controlId: core?.id, path: 'Macro.labelColour' } },
      ]} />
    </PropertyCell>
  </PropertySection>

  <PropertySection title="Assignments" icon={ListTree}>
    <PropertyCell label="" span={4} hint="Each row maps the macro to one bound parameter: depth (−100…+100%), curve, and output range." compact>
      <div class="slots">
        {#if slots.length === 0}
          <div class="empty">No assignments yet. Add one, then bind its port in Device Bindings.</div>
        {/if}
        {#each slots as s, i (s.id ?? i)}
          <div class="slot" class:off={s.enabled === false}>
            <div class="srow">
              <input class="val name" type="text" value={s.label ?? ''} placeholder="Destination" onchange={(e) => updateSlot(i, 'label', e.target.value)} />
              <PropertyToggle compact label="On" value={s.enabled !== false} onchange={(next) => updateSlot(i, 'enabled', next)} ariaLabel={`Slot ${i + 1} enabled`} />
              <button type="button" class="action-btn danger" onclick={() => removeSlot(i)} title="Remove">✕</button>
            </div>
            <div class="srow2">
              <label class="fld"><span>Depth</span>
                <NumberCell value={depthPct(s)} min={-100} max={100} step={5} onchange={(v) => updateSlot(i, 'depth', Math.max(-1, Math.min(1, num(v, 100) / 100)))} />
              </label>
              <label class="fld"><span>Curve</span>
                <select class="val" value={s.curve ?? 'linear'} onchange={(e) => updateSlot(i, 'curve', e.target.value)}>
                  <option value="linear">Linear</option>
                  <option value="exp">Exp</option>
                  <option value="log">Log</option>
                  <option value="scurve">S-curve</option>
                </select>
              </label>
              <label class="fld"><span>Min</span>
                <NumberCell value={s.min ?? 0} min={0} max={1} step={0.05} defaultValue={0} onchange={(v) => updateSlot(i, 'min', Math.max(0, Math.min(1, num(v, 0))))} />
              </label>
              <label class="fld"><span>Max</span>
                <NumberCell value={s.max ?? 1} min={0} max={1} step={0.05} defaultValue={1} onchange={(v) => updateSlot(i, 'max', Math.max(0, Math.min(1, num(v, 1))))} />
              </label>
            </div>
          </div>
        {/each}
        <button type="button" class="action-btn" onclick={addSlot}>Add assignment</button>
      </div>
    </PropertyCell>
  </PropertySection>
{/if}

<style>
  .val { box-sizing: border-box; width: 100%; min-width: 0; height: var(--pp-field-height, 26px); padding: var(--pp-field-padding, 0 6px); background: var(--pp-field-bg, #1A1A1A); border: 1px solid var(--pp-field-border, #333); border-radius: var(--pp-field-radius, 3px); color: var(--pp-field-fg, #DDD); font-size: var(--pp-field-font, 11px); font-family: inherit; outline: none; }
  .val:focus { border-color: var(--pp-field-focus, #5B9BD5); }
  .slots { display: flex; flex-direction: column; gap: 8px; }
  .slot { border: 1px solid #303030; border-radius: 6px; background: #171717; padding: 8px; display: flex; flex-direction: column; gap: 7px; }
  .slot.off { opacity: 0.55; }
  .srow { display: flex; align-items: center; gap: 8px; }
  .srow .name { flex: 1 1 auto; }
  .srow2 { display: grid; grid-template-columns: repeat(4, minmax(0, 1fr)); gap: 6px; }
  .fld { display: flex; flex-direction: column; gap: 3px; }
  .fld > span { font-size: 10px; letter-spacing: .04em; text-transform: uppercase; color: #8a8a8a; }
  .empty { border: 1px dashed #3A3A3A; border-radius: 4px; color: #8A8A8A; font-size: 11px; padding: 8px; }
  .action-btn {
    background: #252525; border: 1px solid #3B3B3B; border-radius: 3px; color: #DDD;
    font-size: 11px; padding: 4px 8px; cursor: pointer; align-self: flex-start;
  }
  .action-btn:hover { border-color: #5B9BD5; }
  .action-btn.danger { flex: 0 0 auto; padding: 3px 7px; }
  .action-btn.danger:hover { border-color: #C96A6A; }
</style>
