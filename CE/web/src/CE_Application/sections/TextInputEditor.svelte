<!--
  TextInputEditor.svelte — a Text input's own section: its motion (utils/textInputMotion.js; the Components
  showcase's Text input), drawn round the field in Preview and the player only, never sent.
-->
<script>
  import { getSection, updateControlProperty } from '../stores/controls.js';
  import PropertyCell from '../properties/PropertyCell.svelte';
  import PropertySection from '../properties/PropertySection.svelte';
  import Activity from 'lucide-svelte/icons/activity';
  import FieldList from '../properties/FieldList.svelte';
  import { TEXT_INPUT_MOTION_FIELDS } from '../models/inspectorFieldSets.js';

  let { control = null } = $props();

  let core = $derived(getSection(control, 'Core'));
  let ti = $derived(getSection(control, 'TextInput'));

  function set(prop, value) {
    if (!core?.id) return;
    updateControlProperty(core.id, `TextInput.${prop}`, value);
  }
</script>

{#if ti}
  <!-- Drawn in Preview and the player only, never a message sent (utils/textInputMotion.js). -->
  <PropertySection title="Motion" icon={Activity}>
    <FieldList fields={TEXT_INPUT_MOTION_FIELDS} values={ti} set={(prop, value) => set(prop, value)} />
    {#if String(ti.demo ?? 'off') !== 'off'}
      <PropertyCell label="Demo words" span={4} hint="The words the Demo types, separated by commas. Empty: a few patch names.">
        <input class="val" type="text" value={ti.demoWords ?? ''} placeholder="Bright Pad, Bass 02, Glass Lead" onchange={(e) => set('demoWords', e.target.value)} />
      </PropertyCell>
    {/if}
  </PropertySection>
{/if}

<style>
  .val { box-sizing: border-box; width: 100%; min-width: 0; height: var(--pp-field-height, 26px); padding: var(--pp-field-padding, 0 6px); background: var(--pp-field-bg, #1A1A1A); border: 1px solid var(--pp-field-border, #333); border-radius: var(--pp-field-radius, 3px); color: var(--pp-field-fg, #DDD); font-size: var(--pp-field-font, 11px); font-family: inherit; outline: none; }
  .val:focus { border-color: var(--pp-field-focus, #5B9BD5); }
</style>
