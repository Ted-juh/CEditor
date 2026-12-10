<script>
  /**
   * Menu bar — the Menu Bar component's own tab (utils/menuBarModel.js): how its menus open, how
   * the titles are laid out and coloured, and its rows. The rows are the cards a control's own
   * menu has (MenuRowsEditor.svelte), one level taller: a row under nothing is a title.
   */
  import { getSection, updateControlProperty } from '../stores/controls.js';
  import { activePanel } from '../stores/panels.js';
  import { flatControls } from '../utils/containment.js';
  import { registeredActions } from '../scripting/panelRuntime.js';
  import { fontChoices, WEIGHT_OPTIONS } from '../stores/appSettings.js';
  import PropertySection from '../properties/PropertySection.svelte';
  import PropertyCell from '../properties/PropertyCell.svelte';
  import PropertyToggle from '../properties/PropertyToggle.svelte';
  import NumberCell from '../properties/NumberCell.svelte';
  import Segmented from '../properties/Segmented.svelte';
  import SwatchCluster from '../properties/SwatchCluster.svelte';
  import PanelTop from 'lucide-svelte/icons/panel-top';
  import Palette from 'lucide-svelte/icons/palette';
  import MenuRowsEditor from './MenuRowsEditor.svelte';
  import Activity from 'lucide-svelte/icons/activity';
  import FieldList from '../properties/FieldList.svelte';
  import { MENU_BAR_MOTION_FIELDS } from '../models/inspectorFieldSets.js';
  import { MENU_BAR_LEVELS, readMenuBar } from '../utils/menuBarModel.js';

  let { control = null } = $props();

  let core = $derived(getSection(control, 'Core'));
  let section = $derived(getSection(control, 'MenuBar'));
  let bar = $derived(readMenuBar(section));
  let targets = $derived(flatControls($activePanel?.controls ?? [])
    .map((other) => String(other?._children?.Core?.name ?? ''))
    .filter((name) => name && name !== core?.name));

  // The chosen font among those on offer, by the name it is stored under or the family it is.
  let fontChoice = $derived(bar.fontFamily
    ? ($fontChoices.find((option) => option.value === bar.fontFamily) ?? $fontChoices.find((option) => option.family === bar.fontFamily) ?? null)
    : null);

  function set(prop, value) {
    if (!core?.id) return;
    updateControlProperty(core.id, `MenuBar.${prop}`, value);
  }
  const colour = (key, label) => ({ key, label, value: bar[key], target: { type: 'control', controlId: core?.id, path: `MenuBar.${key}` } });
</script>

{#if section}
  <PropertySection title="Menu bar" icon={PanelTop}>
    <PropertyCell label="Opens" span={4} hint="Click = a click on a title drops its menu. Press = the menu drops as the title goes down, and letting go over a row picks it. Hover = it drops when the pointer rests on a title. With a menu open, moving to another title opens that one.">
      <Segmented ariaLabel="Menu bar opens" value={bar.opens}
        options={[{ value: 'click', label: 'click' }, { value: 'press', label: 'press' }, { value: 'hover', label: 'hover' }]}
        onchange={(value) => set('opens', value)} />
    </PropertyCell>
    <PropertyCell label="Row height" span={4} hint="How tall the rows of the menus are: compact for a small panel, roomy for a touch screen.">
      <Segmented ariaLabel="Menu bar row height" value={bar.density}
        options={[{ value: 'compact', label: 'compact' }, { value: 'normal', label: 'normal' }, { value: 'roomy', label: 'roomy' }]}
        onchange={(value) => set('density', value)} />
    </PropertyCell>
    <PropertyCell label="Menu width" span={1} hint="Width of the menus in pixels. 0 fits the longest row.">
      <NumberCell label="W" value={bar.menuWidth} defaultValue={0} step={10} min={0} onchange={(value) => set('menuWidth', Math.max(0, Math.round(value)))} />
    </PropertyCell>
  </PropertySection>

  <PropertySection title="Titles" icon={Palette}>
    <PropertyCell label="Align" span={4} hint="Where the titles sit on the bar.">
      <Segmented ariaLabel="Menu bar align" value={bar.align}
        options={[{ value: 'left', label: 'left' }, { value: 'center', label: 'centre' }, { value: 'right', label: 'right' }]}
        onchange={(value) => set('align', value)} />
    </PropertyCell>
    <PropertyCell label="Padding" span={1} hint="Space left and right of a title's text, in pixels.">
      <NumberCell label="P" value={bar.itemPadding} defaultValue={10} step={1} min={0} max={60} onchange={(value) => set('itemPadding', Math.round(value))} />
    </PropertyCell>
    <PropertyCell label="Gap" span={1} hint="Space between two titles, in pixels.">
      <NumberCell label="G" value={bar.gap} defaultValue={2} step={1} min={0} max={60} onchange={(value) => set('gap', Math.round(value))} />
    </PropertyCell>
    <PropertyCell label="Font size" span={1} hint="Size of the titles, in pixels.">
      <NumberCell label="S" value={bar.fontSize} defaultValue={12} step={1} min={6} max={48} onchange={(value) => set('fontSize', Math.round(value))} />
    </PropertyCell>
    <PropertyCell label="Bold" span={1} hint="Draw the titles bold.">
      <PropertyToggle ariaLabel="Bold titles" value={bar.bold} onchange={(value) => set('bold', value)} />
    </PropertyCell>
    <PropertyCell label="Lit title" span={4} hint="How the title that is lit is drawn: a filled box, a frame, a line under it, or a filled capsule.">
      <Segmented ariaLabel="Lit title style" value={bar.titleStyle}
        options={[{ value: 'fill', label: 'fill' }, { value: 'outline', label: 'outline' }, { value: 'underline', label: 'underline' }, { value: 'pill', label: 'pill' }]}
        onchange={(value) => set('titleStyle', value)} />
    </PropertyCell>
    <PropertyCell label="Corner" span={1} hint="How round the lit title's corners are, in pixels. A pill is always fully round.">
      <NumberCell label="R" value={bar.titleRadius} defaultValue={3} step={1} min={0} max={40} onchange={(value) => set('titleRadius', Math.round(value))} />
    </PropertyCell>
    <PropertyCell label="Font" span={2} hint="The titles' font, from the fonts the Text tab offers: the system's, the font library's and those the panel carries. The first entry keeps the panel's own lettering.">
      <select class="val" aria-label="Menu bar font" style={fontChoice ? `font-family:'${fontChoice.cssFamily ?? fontChoice.value}'` : null}
        value={fontChoice?.value ?? bar.fontFamily} onchange={(event) => set('fontFamily', event.currentTarget.value)}>
        <option value="">(the panel's own)</option>
        <!-- A font named by a control set or a script that this machine does not list still shows as chosen. -->
        {#if bar.fontFamily && !fontChoice}<option value={bar.fontFamily}>{bar.fontFamily} (not installed)</option>{/if}
        {#each $fontChoices as option}
          <option value={option.value} style={`font-family:'${option.cssFamily ?? option.value}'`}>{option.label}</option>
        {/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Weight" span={1} hint="The titles' weight, for a font that has a weight axis (marked [W] in the Font list). The first entry leaves it to Bold. Greyed for a font with one weight.">
      <select class="val" aria-label="Menu bar font weight" disabled={fontChoice?.supportsWeight !== true}
        value={String(fontChoice?.supportsWeight === true ? bar.fontWeight : 0)} onchange={(event) => set('fontWeight', Number(event.currentTarget.value) || 0)}>
        <option value="0">(Bold's)</option>
        {#each WEIGHT_OPTIONS as option}
          <option value={String(option.value)}>{option.label}</option>
        {/each}
      </select>
    </PropertyCell>
    <PropertyCell label="Colours" span={4} hint="A title's text, the lit title (its menu is open, or the pointer or keyboard is on it), and the lit title's text when it is filled. The bar itself is the Background tab. Click a swatch to edit it in the Colors tab.">
      <SwatchCluster swatches={[colour('textColour', 'Text'), colour('litColour', 'Lit'), colour('litTextColour', 'Lit text')]} />
    </PropertyCell>
    <PropertyCell label="Accent" span={2} hint="The colour of the lit row and of a tick in the menus, and of the line, flash and ring of its Motion. Empty keeps the menu's own blue, and the Motion takes the Lit colour.">
      <input type="color" class="swatch" aria-label="Menu bar accent colour" value={bar.accent ? `#${bar.accent.slice(-6).toLowerCase()}` : '#5b9bd5'}
        onchange={(event) => set('accent', `FF${event.currentTarget.value.replace('#', '').toUpperCase()}`)} />
      <input class="val" type="text" aria-label="Menu bar accent" placeholder="AARRGGBB" spellcheck="false" value={bar.accent}
        onchange={(event) => { const hex = event.currentTarget.value.trim().replace(/^#/, '').toUpperCase(); if (hex === '' || /^([0-9A-F]{6}|[0-9A-F]{8})$/.test(hex)) set('accent', hex.length === 6 ? `FF${hex}` : hex); else event.currentTarget.value = bar.accent; }} />
    </PropertyCell>
  </PropertySection>

  <!-- Drawn in Preview and the player only (utils/menuBarMotion.js); the Demo's titles are drawn lit, never opened. -->
  <PropertySection title="Motion" icon={Activity}>
    <FieldList fields={MENU_BAR_MOTION_FIELDS} values={section} set={(prop, value) => set(prop, value)} />
  </PropertySection>

  <MenuRowsEditor rows={bar.rows} onwrite={(next) => set('rows', next)} controlNames={targets} actionNames={registeredActions()}
    levels={MENU_BAR_LEVELS} titles collapsed={false}
    title="Titles and rows" topLabel="(a title on the bar)" emptyText="No titles yet."
    targetPlaceholder="Control name"
    addHint="Add a title to the bar, or a gap between two groups of titles."
    itemsHint="A row under nothing is a title on the bar; the rows under it are its menu. A title with no rows is a plain item, and picking it does what its own action says." />
{/if}

<style>
  .val { box-sizing: border-box; width: 100%; min-width: 0; height: var(--pp-field-height, 26px); padding: var(--pp-field-padding, 0 6px); background: var(--pp-field-bg, #1A1A1A); border: 1px solid var(--pp-field-border, #333); border-radius: var(--pp-field-radius, 3px); color: var(--pp-field-color, #DDD); font-size: var(--pp-field-font, 11px); font-family: inherit; outline: none; }
  .val:focus { border-color: var(--pp-field-focus, #5B9BD5); }
  .swatch { flex: 0 0 auto; width: 26px; height: var(--pp-field-height, 26px); padding: 0; border: 1px solid var(--pp-field-border, #333); border-radius: var(--pp-field-radius, 3px); background: none; cursor: pointer; }
</style>
