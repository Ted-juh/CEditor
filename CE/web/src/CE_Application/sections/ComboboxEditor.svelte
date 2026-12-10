<!--
  ComboboxEditor.svelte — a Combobox's own section: its motion (utils/comboboxMotion.js; the Components
  showcase's Combobox), drawn over the box and on its list in Preview and the player only, never sent.
-->
<script>
  import { getSection, updateControlProperty } from '../stores/controls.js';
  import PropertySection from '../properties/PropertySection.svelte';
  import Activity from 'lucide-svelte/icons/activity';
  import FieldList from '../properties/FieldList.svelte';
  import { COMBOBOX_MOTION_FIELDS } from '../models/inspectorFieldSets.js';

  let { control = null } = $props();

  let core = $derived(getSection(control, 'Core'));
  let cb = $derived(getSection(control, 'Combobox'));

  function set(prop, value) {
    if (!core?.id) return;
    updateControlProperty(core.id, `Combobox.${prop}`, value);
  }
</script>

{#if cb}
  <!-- Drawn in Preview and the player only, never a message sent (utils/comboboxMotion.js). -->
  <PropertySection title="Motion" icon={Activity}>
    <FieldList fields={COMBOBOX_MOTION_FIELDS} values={cb} set={(prop, value) => set(prop, value)} />
  </PropertySection>
{/if}
