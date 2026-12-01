<!--
  SpinnerEditor.svelte — a Number's or a Range's own section: its motion (utils/spinnerMotion.js; the
  Components showcase's Number and Range), drawn over the spinner in Preview and the player only, never sent.
-->
<script>
  import { getSection, updateControlProperty } from '../stores/controls.js';
  import PropertySection from '../properties/PropertySection.svelte';
  import Activity from 'lucide-svelte/icons/activity';
  import FieldList from '../properties/FieldList.svelte';
  import { SPINNER_MOTION_FIELDS } from '../models/inspectorFieldSets.js';

  let { control = null } = $props();

  let core = $derived(getSection(control, 'Core'));
  let sp = $derived(getSection(control, 'Spinner'));

  function set(prop, value) {
    if (!core?.id) return;
    updateControlProperty(core.id, `Spinner.${prop}`, value);
  }
</script>

{#if sp}
  <!-- Drawn in Preview and the player only, never a message sent (utils/spinnerMotion.js). -->
  <PropertySection title="Motion" icon={Activity}>
    <FieldList fields={SPINNER_MOTION_FIELDS} values={sp} set={(prop, value) => set(prop, value)} />
  </PropertySection>
{/if}
