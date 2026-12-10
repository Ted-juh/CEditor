<!--
  ProgressEditor.svelte — a Progress bar's own section: its motion (utils/progressMotion.js; the Components
  showcase's Progress bar), drawn on the bar in Preview and the player only. A bar sends nothing.
-->
<script>
  import { getSection, updateControlProperty } from '../stores/controls.js';
  import PropertySection from '../properties/PropertySection.svelte';
  import Activity from 'lucide-svelte/icons/activity';
  import FieldList from '../properties/FieldList.svelte';
  import { PROGRESS_MOTION_FIELDS } from '../models/inspectorFieldSets.js';

  let { control = null } = $props();

  let core = $derived(getSection(control, 'Core'));
  let pg = $derived(getSection(control, 'Progress'));

  function set(prop, value) {
    if (!core?.id) return;
    updateControlProperty(core.id, `Progress.${prop}`, value);
  }
</script>

{#if pg}
  <!-- Drawn in Preview and the player only, never a message sent (utils/progressMotion.js). -->
  <PropertySection title="Motion" icon={Activity}>
    <FieldList fields={PROGRESS_MOTION_FIELDS} values={pg} set={(prop, value) => set(prop, value)} />
  </PropertySection>
{/if}
