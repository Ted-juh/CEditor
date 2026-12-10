<!--
  ImageEditor.svelte — an Image's own section: its motion (utils/imageMotion.js; the Components showcase's
  Image), drawn on the picture in Preview and the player only. An Image sends nothing.
-->
<script>
  import { getSection, updateControlProperty } from '../stores/controls.js';
  import PropertySection from '../properties/PropertySection.svelte';
  import Activity from 'lucide-svelte/icons/activity';
  import FieldList from '../properties/FieldList.svelte';
  import { IMAGE_MOTION_FIELDS } from '../models/inspectorFieldSets.js';

  let { control = null } = $props();

  let core = $derived(getSection(control, 'Core'));
  let im = $derived(getSection(control, 'Image'));

  function set(prop, value) {
    if (!core?.id) return;
    updateControlProperty(core.id, `Image.${prop}`, value);
  }
</script>

{#if im}
  <!-- Drawn in Preview and the player only, never a message sent (utils/imageMotion.js). -->
  <PropertySection title="Motion" icon={Activity}>
    <FieldList fields={IMAGE_MOTION_FIELDS} values={im} set={(prop, value) => set(prop, value)} />
  </PropertySection>
{/if}
