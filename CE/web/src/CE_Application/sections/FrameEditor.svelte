<!--
  FrameEditor.svelte — a Group's or a Container's own Frame section: its motion (utils/frameMotion.js; the
  Components showcase's Group and Container), drawn over the frame and what it holds in Preview and the player
  only. The accent is the light's, the brackets' and the glow's.
-->
<script>
  import { getSection, updateControlProperty } from '../stores/controls.js';
  import PropertySection from '../properties/PropertySection.svelte';
  import PropertyCell from '../properties/PropertyCell.svelte';
  import SwatchCluster from '../properties/SwatchCluster.svelte';
  import Activity from 'lucide-svelte/icons/activity';
  import FieldList from '../properties/FieldList.svelte';
  import { FRAME_MOTION_FIELDS } from '../models/inspectorFieldSets.js';

  let { control = null } = $props();

  let core = $derived(getSection(control, 'Core'));
  let fr = $derived(getSection(control, 'Frame'));

  function set(prop, value) {
    if (!core?.id) return;
    updateControlProperty(core.id, `Frame.${prop}`, value);
  }
</script>

{#if fr}
  <!-- Drawn in Preview and the player only, never a message sent (utils/frameMotion.js). -->
  <PropertySection title="Motion" icon={Activity}>
    <FieldList fields={FRAME_MOTION_FIELDS} values={fr} set={(prop, value) => set(prop, value)} />
    <PropertyCell label="" span={4} compact>
      <SwatchCluster swatches={[
        { key: 'accentColour', label: 'Accent', value: fr.accentColour ?? 'FF5B9BD5', target: { type: 'control', controlId: core?.id, path: 'Frame.accentColour' } },
      ]} />
    </PropertyCell>
  </PropertySection>
{/if}
