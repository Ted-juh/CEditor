<!--
  LabelEditor.svelte — a Label's own section: its motion (utils/labelMotion.js; the Components showcase's
  Label), drawn over its words in Preview and the player only, never sent.
-->
<script>
  import { getSection, updateControlProperty } from '../stores/controls.js';
  import PropertyCell from '../properties/PropertyCell.svelte';
  import PropertySection from '../properties/PropertySection.svelte';
  import SwatchCluster from '../properties/SwatchCluster.svelte';
  import Activity from 'lucide-svelte/icons/activity';
  import FieldList from '../properties/FieldList.svelte';
  import { LABEL_MOTION_FIELDS } from '../models/inspectorFieldSets.js';

  let { control = null } = $props();

  let core = $derived(getSection(control, 'Core'));
  let lb = $derived(getSection(control, 'Label'));

  function set(prop, value) {
    if (!core?.id) return;
    updateControlProperty(core.id, `Label.${prop}`, value);
  }
</script>

{#if lb}
  <!-- Drawn in Preview and the player only, never a message sent (utils/labelMotion.js). -->
  <PropertySection title="Motion" icon={Activity}>
    <FieldList fields={LABEL_MOTION_FIELDS} values={lb} set={(prop, value) => set(prop, value)} />
    {#if String(lb.demo ?? 'off') !== 'off'}
      <PropertyCell label="Demo words" span={4} hint="The words the Demo says after the label's own, separated by commas. Empty: a few of its own.">
        <input class="val" type="text" value={lb.demoWords ?? ''} placeholder="Cutoff, Resonance, Envelope, Drive" onchange={(e) => set('demoWords', e.target.value)} />
      </PropertyCell>
    {/if}
    {#if lb.marker === true}
      <PropertyCell label="Marker" span={4} hint="The marker's colour, laid through the words. Click the swatch to edit it in the Colors tab.">
        <SwatchCluster swatches={[
          { key: 'markerColour', label: 'Marker', value: lb.markerColour ?? 'FFFFD54A', target: { type: 'control', controlId: core?.id, path: 'Label.markerColour' } },
        ]} />
      </PropertyCell>
    {/if}
  </PropertySection>
{/if}

<style>
  .val { box-sizing: border-box; width: 100%; min-width: 0; height: var(--pp-field-height, 26px); padding: var(--pp-field-padding, 0 6px); background: var(--pp-field-bg, #1A1A1A); border: 1px solid var(--pp-field-border, #333); border-radius: var(--pp-field-radius, 3px); color: var(--pp-field-fg, #DDD); font-size: var(--pp-field-font, 11px); font-family: inherit; outline: none; }
  .val:focus { border-color: var(--pp-field-focus, #5B9BD5); }
</style>
