<script>
  import { getSection, updateControlProperty } from '../stores/controls.js';
  import PropertyCell from '../properties/PropertyCell.svelte';
  import PropertySection from '../properties/PropertySection.svelte';
  import SwatchCluster from '../properties/SwatchCluster.svelte';
  import FieldList from '../properties/FieldList.svelte';
  import { CROSSFADER_FIELDS, CROSSFADER_HANDLE_FIELDS, CROSSFADER_RETURN_FIELDS, CROSSFADER_MOTION_FIELDS } from '../models/inspectorFieldSets.js';
  import HeaderPill from '../properties/HeaderPill.svelte';
  import PropertyButton from '../properties/PropertyButton.svelte';
  import { selectedComponentIds } from '../stores/panels.js';
  import { applyCrossfaderAsParts, turnOffCrossfaderParts } from '../stores/controlSets.js';
  import { crossfaderDeviceDrawn } from '../models/crossfaderDeviceParts.js';
  import CrossfaderPartsEditor from './CrossfaderPartsEditor.svelte';
  import AttachedLabelsEditor from './AttachedLabelsEditor.svelte';
  import ArrowLeftRight from 'lucide-svelte/icons/arrow-left-right';
  import IterationCcw from 'lucide-svelte/icons/iteration-ccw';
  import Palette from 'lucide-svelte/icons/palette';
  import Activity from 'lucide-svelte/icons/activity';

  let { control = null } = $props();

  let core = $derived(getSection(control, 'Core'));
  let x = $derived(getSection(control, 'Crossfader'));

  function set(prop, value) {
    if (!core?.id) return;
    updateControlProperty(core.id, `Crossfader.${prop}`, value);
  }

  // Drawn with its own parts (models/crossfaderDeviceParts.js), the handle style, the groove's and
  // handle's sizes and the four colours below do nothing: the parts carry their own.
  let partsDrawn = $derived(crossfaderDeviceDrawn(control));
  const targets = () => ($selectedComponentIds.size > 1 ? [...$selectedComponentIds] : [core.id]);
</script>

{#if x}
  <!-- Ordinary fields are data (models/inspectorFieldSets.js); Labels & colours below stays hand-written. -->
  <PropertySection title="Handle design" icon={Palette}>
    {#if partsDrawn}
      <PropertyCell label="" span={4} compact hint="This crossfader is drawn with its own parts: the track, the two fills, the detent, the gain bars and the handle with what rides on it. The handle style and colours here do nothing while they are on.">
        <PropertyButton label="Turn Parts Off" title="Draw this crossfader from its handle style and colours again; its parts are kept, turned off." onclick={() => turnOffCrossfaderParts(targets())} />
      </PropertyCell>
    {:else}
      <FieldList fields={CROSSFADER_HANDLE_FIELDS} values={x} {set} />
      <PropertyCell label="" span={4} compact hint="Draw this handle style with the crossfader's own parts, every shape, size and colour of it a property. Convert writes them onto this control.">
        <PropertyButton label="Convert to Parts" title="Draw this handle style, groove and gain bars with the crossfader's own parts." onclick={() => applyCrossfaderAsParts(targets())} />
      </PropertyCell>
    {/if}
  </PropertySection>
  {#if partsDrawn}
    <!-- The parts, as the owner approved them in docs/design/crossfader-tab-mockups.html. -->
    <CrossfaderPartsEditor {control} />
  {/if}
  <PropertySection title="Crossfader" icon={ArrowLeftRight}>
    <!-- Drawn with its parts, the gain bars are parts of their own, turned on and off on the A Gain and
         B Gain chips above. -->
    <FieldList fields={partsDrawn ? CROSSFADER_FIELDS.filter((field) => field.key !== 'showGains') : CROSSFADER_FIELDS} values={x} {set} />
  </PropertySection>

  <PropertySection title="Return to rest" icon={IterationCcw}>
    <FieldList fields={CROSSFADER_RETURN_FIELDS} values={x} {set} />
  </PropertySection>

  <!-- Drawn in Preview and the player only, never sent (utils/crossfaderMotion.js). -->
  <PropertySection title="Motion" icon={Activity}>
    <FieldList fields={CROSSFADER_MOTION_FIELDS} values={x} {set} />
  </PropertySection>

  <!-- The crossfader draws no words. Its A and B words are shown by Labels attached to it, added here
       and styled on their own Text tab, as a knob's and a meter's text is. -->
  <AttachedLabelsEditor {control} />

  <PropertySection title="Words & colours" icon={Palette}>
    <PropertyCell label="A Word" span={2} path="Crossfader.labelA" hint="The word for the A end. A Label added with + A shows it. Scripts can change it with labelA.">
      <input class="val" type="text" aria-label="A word" value={x.labelA ?? 'A'} onchange={(e) => set('labelA', e.target.value)} />
    </PropertyCell>
    <PropertyCell label="B Word" span={2} path="Crossfader.labelB" hint="The word for the B end. A Label added with + B shows it. Scripts can change it with labelB.">
      <input class="val" type="text" aria-label="B word" value={x.labelB ?? 'B'} onchange={(e) => set('labelB', e.target.value)} />
    </PropertyCell>
    {#if !partsDrawn}
    <PropertyCell label="Colours" span={4} hint="A-side fill, B-side fill, handle, groove. Click a swatch to edit it in the Colors tab.">
      <SwatchCluster swatches={[
        { key: 'fillAColour', label: 'A', value: x.fillAColour, target: { type: 'control', controlId: core?.id, path: 'Crossfader.fillAColour' } },
        { key: 'fillBColour', label: 'B', value: x.fillBColour, target: { type: 'control', controlId: core?.id, path: 'Crossfader.fillBColour' } },
        { key: 'handleColour', label: 'Handle', value: x.handleColour, target: { type: 'control', controlId: core?.id, path: 'Crossfader.handleColour' } },
        { key: 'trackColour', label: 'Track', value: x.trackColour, target: { type: 'control', controlId: core?.id, path: 'Crossfader.trackColour' } },
      ]} />
    </PropertyCell>
    {/if}
  </PropertySection>
{/if}

<style>
  .val { box-sizing: border-box; width: 100%; min-width: 0; height: var(--pp-field-height, 26px); padding: var(--pp-field-padding, 0 6px); background: var(--pp-field-bg, #1A1A1A); border: 1px solid var(--pp-field-border, #333); border-radius: var(--pp-field-radius, 3px); color: var(--pp-field-fg, #DDD); font-size: var(--pp-field-font, 11px); font-family: inherit; outline: none; }
  .val:focus { border-color: var(--pp-field-focus, #5B9BD5); }
</style>
