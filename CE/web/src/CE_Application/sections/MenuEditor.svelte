<script>
  /**
   * Menu — the rows of a control's own menu, or the panel's (utils/menuModel.js).
   *
   * Shown at the foot of the Core tab, for a control and for the panel alike: the caller hands over
   * the menu and takes back the next one, so this file knows nothing about where it is stored.
   * The rows are MenuRowsEditor's cards, which a Menu Bar's rows share.
   */
  import PropertySection from '../properties/PropertySection.svelte';
  import PropertyCell from '../properties/PropertyCell.svelte';
  import PropertyToggle from '../properties/PropertyToggle.svelte';
  import NumberCell from '../properties/NumberCell.svelte';
  import Segmented from '../properties/Segmented.svelte';
  import MenuIcon from 'lucide-svelte/icons/menu';
  import MenuRowsEditor from './MenuRowsEditor.svelte';
  import { readMenu } from '../utils/menuModel.js';

  let { menu = null, onwrite = null, controlNames = [], actionNames = [], forPanel = false } = $props();

  let model = $derived(readMenu(menu));
  let rows = $derived(model.rows);

  function write(patch) {
    onwrite?.({ ...model, ...patch });
  }
</script>

<PropertySection title="Menu" icon={MenuIcon} defaultCollapsed>
  <PropertyCell label="Opens" span={4} hint={forPanel
    ? 'Off = no menu. Right-click = opens where no control has a menu of its own.'
    : 'Off = no menu. Right-click = a context menu. Click, press and hover make the control a menu button: press picks the row the pointer is let go over, hover opens when the pointer rests on it.'}>
    <Segmented
      ariaLabel="Menu opens"
      value={model.opens}
      options={forPanel
        ? [{ value: 'off', label: 'off' }, { value: 'right-click', label: 'right-click' }]
        : [{ value: 'off', label: 'off' }, { value: 'right-click', label: 'right-click' }, { value: 'click', label: 'click' }, { value: 'press', label: 'press' }, { value: 'hover', label: 'hover' }]}
      onchange={(value) => write({ opens: value })}
    />
  </PropertyCell>
  <PropertyCell label="Title" span={2} hint="A heading shown above the rows. Empty shows none.">
    <input class="val" type="text" aria-label="Menu title" value={model.title} onchange={(event) => write({ title: event.target.value })} />
  </PropertyCell>
  <PropertyCell label="Width" span={1} compact hint="Width in pixels. 0 fits the longest row.">
    <NumberCell label="W" value={model.width} defaultValue={0} step={10} min={0} onchange={(value) => write({ width: Math.max(0, Math.round(value)) })} />
  </PropertyCell>
  <PropertyCell label="Row height" span={4} hint="How tall the rows are: compact for a small panel, roomy for a touch screen.">
    <Segmented
      ariaLabel="Menu row height"
      value={model.density}
      options={[{ value: 'compact', label: 'compact' }, { value: 'normal', label: 'normal' }, { value: 'roomy', label: 'roomy' }]}
      onchange={(value) => write({ density: value })}
    />
  </PropertyCell>
  <PropertyCell label="Accent" span={2} hint="The colour of the lit row and of a tick. Empty keeps the menu's own blue.">
    <input type="color" class="swatch" aria-label="Menu accent colour" value={model.accent ? `#${model.accent.slice(-6).toLowerCase()}` : '#5b9bd5'}
      onchange={(event) => write({ accent: `FF${event.currentTarget.value.replace('#', '').toUpperCase()}` })} />
    <input class="val" type="text" aria-label="Menu accent" placeholder="AARRGGBB" spellcheck="false" value={model.accent}
      onchange={(event) => { const hex = event.currentTarget.value.trim().replace(/^#/, '').toUpperCase(); if (hex === '' || /^([0-9A-F]{6}|[0-9A-F]{8})$/.test(hex)) write({ accent: hex.length === 6 ? `FF${hex}` : hex }); else event.currentTarget.value = model.accent; }} />
  </PropertyCell>
  {#if !forPanel}
    <PropertyCell label="Reset row" span={1} hint="Adds a first row that puts the control back to its default value.">
      <PropertyToggle ariaLabel="Reset row" value={model.reset} onchange={(value) => write({ reset: value })} />
    </PropertyCell>
  {/if}
</PropertySection>

<MenuRowsEditor {rows} onwrite={(next) => write({ rows: next })} {controlNames} {actionNames}
  eventName={forPanel ? 'onPanelMenuPick' : 'onMenuPick'}
  targetPlaceholder={forPanel ? 'Control name' : 'Control (empty = this one)'} />

<style>
  .val { box-sizing: border-box; width: 100%; min-width: 0; height: var(--pp-field-height, 26px); padding: var(--pp-field-padding, 0 6px); background: var(--pp-field-bg, #1A1A1A); border: 1px solid var(--pp-field-border, #333); border-radius: var(--pp-field-radius, 3px); color: var(--pp-field-color, #DDD); font-size: var(--pp-field-font, 11px); font-family: inherit; outline: none; }
  .val:focus { border-color: var(--pp-field-focus, #5B9BD5); }
  .swatch { flex: 0 0 auto; width: 26px; height: var(--pp-field-height, 26px); padding: 0; border: 1px solid var(--pp-field-border, #333); border-radius: var(--pp-field-radius, 3px); background: none; cursor: pointer; }
</style>
