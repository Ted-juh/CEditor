<script>
  import { getSection, updateControlProperty } from '../stores/controls.js';
  import PropertyCell from '../properties/PropertyCell.svelte';
  import NumberCell from '../properties/NumberCell.svelte';
  import PropertySection from '../properties/PropertySection.svelte';
  import PropertyToggle from '../properties/PropertyToggle.svelte';
  import TransportSyncCells from '../properties/TransportSyncCells.svelte';
  import SwatchCluster from '../properties/SwatchCluster.svelte';
  import OpenInDock from '../properties/OpenInDock.svelte';
  import { DIVISION_IDS, DIVISION_LABELS } from '../utils/transportLayout.js';
  import Dices from 'lucide-svelte/icons/dices';
  import LogOut from 'lucide-svelte/icons/log-out';
  import Palette from 'lucide-svelte/icons/palette';
  import Activity from 'lucide-svelte/icons/activity';
  import FieldList from '../properties/FieldList.svelte';
  import { TURING_MOTION_FIELDS } from '../models/inspectorFieldSets.js';

  let { control = null } = $props();

  let core = $derived(getSection(control, 'Core'));
  let tr = $derived(getSection(control, 'Turing'));

  function set(prop, value) {
    if (!core?.id) return;
    updateControlProperty(core.id, `Turing.${prop}`, value);
  }
  function num(v, f = 0) { const n = Number(v); return Number.isFinite(n) ? n : f; }
  function clamp01(n) { return n < 0 ? 0 : n > 1 ? 1 : n; }

  // Reseed / clear the register (a fresh random or a flat sequence).
  function reseed(random) {
    const len = Math.max(2, Math.min(64, Math.round(num(tr?.length, 8))));
    const steps = [];
    for (let i = 0; i < len; i += 1) steps.push(random ? Math.round(Math.random() * 100) / 100 : 0.5);
    set('steps', steps);
  }
  // Keep the stored register length in sync when the loop length changes.
  function setLength(len) {
    const n = Math.max(2, Math.min(64, Math.round(num(len, 8))));
    const cur = Array.isArray(tr?.steps) ? tr.steps : [];
    const steps = [];
    for (let i = 0; i < n; i += 1) steps.push(clamp01(num(cur[i], Math.round(Math.random() * 100) / 100)));
    set('length', n);
    set('steps', steps);
  }
  let rndPct = $derived(Math.round(clamp01(num(tr?.randomness, 0)) * 100));
</script>

<!--
  The way into the dock tab that covers this editor, in PropertySection's `tools` slot.
  Until this button existed the tab could not be reached from the properties panel at all —
  you had to find it in the dock strip yourself and press "Use selection".
  utils/dockOpeners.js has the reasoning and the registry.
-->
{#snippet openDesignerTab()}
  <OpenInDock tab="designer" controlId={core?.id ?? ''} what="this register" compact />
{/snippet}

{#if tr}
  <PropertySection title="Turing Modulator" icon={Dices} tools={openDesignerTab}>
    <PropertyCell label="Run" span={1} hint="Advance the sequence in preview / player.">
      <PropertyToggle value={tr.running !== false} onchange={() => set('running', !(tr.running !== false))} />
    </PropertyCell>
    <TransportSyncCells
      synced={tr.syncToTransport === true}
      onchange={(v) => set('syncToTransport', v)}
      span={1}
      hint="Clock the sequence off the panel's Transport."
    >
      {#snippet children()}
        <PropertyCell label="Division" span={2} hint="Step length in musical time.">
          <select class="val" value={String(tr.division ?? '1/8')} onchange={(e) => set('division', e.target.value)}>
            {#each DIVISION_IDS as d (d)}<option value={d}>{d} · {DIVISION_LABELS[d]}</option>{/each}
          </select>
        </PropertyCell>
      {/snippet}
    </TransportSyncCells>
    {#if tr.syncToTransport !== true}
      <PropertyCell label="Rate" span={1} compact hint="Steps per second.">
        <NumberCell label="Rate" value={tr.rate ?? 2} min={0.1} max={30} step={0.5} defaultValue={2} onchange={(v) => set('rate', Math.max(0.1, num(v, 2)))} />
      </PropertyCell>
    {/if}
    <PropertyCell label="Length" span={1} compact hint="Loop length in steps (2–64).">
      <NumberCell label="Len" value={tr.length ?? 8} min={2} max={64} step={1} defaultValue={8} onchange={(v) => setLength(v)} />
    </PropertyCell>
    <PropertyCell label="Randomness" span={4} hint="0% = a locked loop; 100% = a new value every step; in between, the sequence slowly evolves.">
      <div class="rangewrap">
        <input class="range" type="range" min="0" max="100" step="1" value={rndPct} oninput={(e) => set('randomness', num(e.target.value, 0) / 100)} />
        <span class="pctlbl">{rndPct === 0 ? 'locked' : rndPct === 100 ? 'chaos' : `${rndPct}%`}</span>
      </div>
    </PropertyCell>
    <PropertyCell label="Quantize" span={1} compact hint="Snap step values to N discrete levels (0 = continuous). Try 2 for on/off, 5 for a scale-like feel.">
      <NumberCell label="Quant" value={tr.quantizeLevels ?? 0} min={0} max={24} step={1} defaultValue={0} onchange={(v) => set('quantizeLevels', Math.max(0, Math.min(24, Math.round(num(v, 0)))))} />
    </PropertyCell>
    <PropertyCell label="Gate at" span={1} compact hint="The Gate port fires when a step's value is at/above this threshold.">
      <NumberCell label="Gate" value={tr.gateThreshold ?? 0.5} min={0} max={1} step={0.05} defaultValue={0.5} onchange={(v) => set('gateThreshold', clamp01(num(v, 0.5)))} />
    </PropertyCell>
    <PropertyCell label="Edit" span={1} hint="Drag the step bars in preview to seed the sequence.">
      <PropertyToggle value={tr.editable !== false} onchange={() => set('editable', !(tr.editable !== false))} />
    </PropertyCell>
    <PropertyCell label="Gate row" span={1} hint="Show the gate dots below the bars.">
      <PropertyToggle value={tr.showGate !== false} onchange={() => set('showGate', !(tr.showGate !== false))} />
    </PropertyCell>
    <PropertyCell label="Divisions" span={1} hint="Draw value-scale lines across the bars, using the same major/minor tick generator as the sliders.">
      <PropertyToggle value={tr.showDivisions === true} onchange={() => set('showDivisions', !(tr.showDivisions === true))} />
    </PropertyCell>
    {#if tr.showDivisions === true}
      <PropertyCell label="Major" span={1} compact hint="Major division lines across the value range (same as a slider's Major Count).">
        <NumberCell label="Major" value={tr.majorTickCount ?? 5} min={2} max={21} step={1} defaultValue={5} onchange={(v) => set('majorTickCount', Math.max(2, Math.min(21, Math.round(num(v, 5)))))} />
      </PropertyCell>
      <PropertyCell label="Minor / gap" span={1} compact hint="Minor lines inserted between each pair of majors (same as a slider's Minor / Gap).">
        <NumberCell label="Minor" value={tr.minorTickCount ?? 0} min={0} max={8} step={1} defaultValue={0} onchange={(v) => set('minorTickCount', Math.max(0, Math.min(8, Math.round(num(v, 0)))))} />
      </PropertyCell>
    {/if}
    <PropertyCell label="Seed" span={3} hint="Regenerate the step values. Drag the bars in preview for a hand-drawn sequence.">
      <div class="btns">
        <button type="button" class="action-btn" onclick={() => reseed(true)}>Randomize</button>
        <button type="button" class="action-btn" onclick={() => reseed(false)}>Flatten</button>
      </div>
    </PropertyCell>
  </PropertySection>

  <!-- Drawn in Preview and the player only, never a value sent (utils/turingMotion.js). -->
  <PropertySection title="Motion" icon={Activity}>
    <FieldList fields={TURING_MOTION_FIELDS} values={tr} set={(prop, value) => set(prop, value)} />
  </PropertySection>

  <PropertySection title="Appearance" icon={Palette}>
    <PropertyCell label="Colours" span={4} hint="Step bars, live head step, field background, labels. Click a swatch to edit it in the Colors tab.">
      <SwatchCluster swatches={[
        { key: 'barColour', label: 'Bars', value: tr.barColour ?? 'FF39D98A', target: { type: 'control', controlId: core?.id, path: 'Turing.barColour' } },
        { key: 'headColour', label: 'Head', value: tr.headColour ?? 'FFF2C94C', target: { type: 'control', controlId: core?.id, path: 'Turing.headColour' } },
        { key: 'fieldColour', label: 'Field', value: tr.fieldColour ?? 'FF0E0E13', target: { type: 'control', controlId: core?.id, path: 'Turing.fieldColour' } },
        { key: 'labelColour', label: 'Labels', value: tr.labelColour ?? 'FFB9B9B9', target: { type: 'control', controlId: core?.id, path: 'Turing.labelColour' } },
      ]} />
    </PropertyCell>
  </PropertySection>

  <PropertySection title="Outputs" icon={LogOut}>
    <PropertyCell label="" span={4} hint="Ports: Value = the current step's level; Gate = 1 above the threshold; Inverse = 1 − Value." compact>
      <div class="ports">
        <span class="chip"><i style="background:#39D98A"></i>Value</span>
        <span class="chip"><i style="background:#F2C94C"></i>Gate</span>
        <span class="chip"><i style="background:#9B8AFF"></i>Inverse</span>
      </div>
    </PropertyCell>
  </PropertySection>
{/if}

<style>
  .val { box-sizing: border-box; width: 100%; min-width: 0; height: var(--pp-field-height, 26px); padding: var(--pp-field-padding, 0 6px); background: var(--pp-field-bg, #1A1A1A); border: 1px solid var(--pp-field-border, #333); border-radius: var(--pp-field-radius, 3px); color: var(--pp-field-fg, #DDD); font-size: var(--pp-field-font, 11px); font-family: inherit; outline: none; }
  .val:focus { border-color: var(--pp-field-focus, #5B9BD5); }
  .rangewrap { display: flex; align-items: center; gap: 10px; }
  .range { flex: 1 1 auto; accent-color: #39D98A; }
  .pctlbl { font-size: 11px; color: #B9B9B9; min-width: 48px; text-align: right; font-variant-numeric: tabular-nums; }
  .btns { display: flex; gap: 8px; }
  .ports { display: flex; gap: 10px; flex-wrap: wrap; }
  .chip { display: inline-flex; align-items: center; gap: 6px; font-size: 11px; color: #C8C8CE; }
  .chip i { width: 10px; height: 10px; border-radius: 3px; display: inline-block; }
  .action-btn {
    background: #252525; border: 1px solid #3B3B3B; border-radius: 3px; color: #DDD;
    font-size: 11px; padding: 4px 10px; cursor: pointer;
  }
  .action-btn:hover { border-color: #5B9BD5; }
</style>
