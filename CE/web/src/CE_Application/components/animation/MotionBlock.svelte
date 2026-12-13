<script>
  /**
   * A control's own motion, in the Animation tab beside its animations: the settings of its section that
   * move it (models/componentMotion.js), what of them is on in words, editable here with the same field
   * sets the inspector draws, and the presets whose settings it follows (SettingsLinkCard.svelte).
   *
   * A Tab container wearing Slide moves and has no animation: before this the tab said "No animations
   * yet" of it, and its motion was on the inspector's Pages tab, a different tab for every component.
   * The inspector's tab still edits it; the line under the heading says which, and goes there. What is
   * on is listed under reduced motion too: it is what the control does where motion is allowed.
   */
  import { setContext } from 'svelte';
  import { writable } from 'svelte/store';
  import Activity from 'lucide-svelte/icons/activity';
  import FieldList from '../../properties/FieldList.svelte';
  import PropertySection from '../../properties/PropertySection.svelte';
  import { activeControlSet, controlSetSources } from '../../stores/controlSets.js';
  import { drawnForInspector } from '../../models/controlSetFamilies.js';
  import { updateControlProperty } from '../../stores/controls.js';
  import { selectComponent } from '../../stores/panels.js';
  import { requestPropertiesTab } from '../../stores/propertiesTab.js';
  import { motionOf, motionOn, motionTabLabel } from '../../models/componentMotion.js';
  import { settingsLinks } from '../../utils/presetSettings.js';
  import SettingsLinkCard from './SettingsLinkCard.svelte';

  let { control = null, onreport = () => {} } = $props();

  // Sections here keep their own open and closed, and the inspector's search does not hide them.
  setContext('propertySectionScope', () => 'animation-tab:motion');
  setContext('propertyFilterStore', writable(''));

  let controlId = $derived(control?._children?.Core?.id ?? '');
  // Fields show what is drawn, as the inspector's do (SectionRenderer.svelte); writes go to the control.
  let drawn = $derived(control ? drawnForInspector(control, $activeControlSet, $controlSetSources) : null);
  let entries = $derived(control ? motionOf(control) : []);
  let links = $derived(Object.keys(settingsLinks(control)));

  function editElsewhere(entry) {
    selectComponent(controlId);
    requestPropertiesTab(entry.tab);
  }
</script>

<div class="motion" data-motion-block>
  {#each entries as entry (entry.section)}
    {@const on = motionOn(entry, control._children[entry.section])}
    <div class="msec" data-motion-section={entry.section}>
      <div class="summary">
        <span class="on" data-motion-on>{on.length ? on.map((item) => item.words).join(', ') : 'Nothing of it is on.'}</span>
        <button type="button" class="where" onclick={() => editElsewhere(entry)}
                title="The inspector edits the same settings">Also on its {motionTabLabel(entry, control)} tab</button>
      </div>
      {#each entry.groups as group (group.title)}
        <PropertySection title={entry.groups.length > 1 ? group.title : 'Motion'} icon={Activity}>
          <FieldList fields={group.fields.filter((field) => !field.slot)} values={drawn?._children?.[entry.section] ?? {}}
                     set={(key, value) => updateControlProperty(controlId, `${entry.section}.${key}`, value)} />
        </PropertySection>
      {/each}
    </div>
  {/each}
  {#if links.length}
    <div class="msec" data-settings-links>
      <div class="summary"><span class="on">From presets</span></div>
      {#each links as id (id)}
        <SettingsLinkCard {control} presetId={id} {onreport} />
      {/each}
    </div>
  {/if}
</div>

<style>
  .motion { display: flex; flex-direction: column; gap: 10px; min-width: 0; }
  .msec { display: flex; flex-direction: column; gap: 6px; min-width: 0; }
  .summary { display: flex; align-items: baseline; justify-content: space-between; gap: 10px; flex-wrap: wrap; font: 400 12px/1.4 'IBM Plex Sans', system-ui, sans-serif; }
  .on { color: #E8F4FF; font-weight: 600; min-width: 0; }
  .where { border: 0; padding: 0; background: none; color: #8FB4D3; font: inherit; text-decoration: underline; text-underline-offset: 2px; cursor: pointer; }
  .where:hover { color: #D6ECFF; }
</style>
