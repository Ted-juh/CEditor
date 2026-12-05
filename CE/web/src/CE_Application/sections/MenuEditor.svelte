<script>
  /**
   * Menu — the rows of a control's own menu, or the panel's (utils/menuModel.js).
   *
   * Shown at the foot of the Core tab, for a control and for the panel alike: the caller hands over
   * the menu and takes back the next one, so this file knows nothing about where it is stored.
   * The rows are cards, as the Value tab's rows are; a row in a submenu names the row it is under.
   */
  import PropertySection from '../properties/PropertySection.svelte';
  import PropertyCell from '../properties/PropertyCell.svelte';
  import PropertyToggle from '../properties/PropertyToggle.svelte';
  import NumberCell from '../properties/NumberCell.svelte';
  import Segmented from '../properties/Segmented.svelte';
  import MenuIcon from 'lucide-svelte/icons/menu';
  import ListIcon from 'lucide-svelte/icons/list';
  import ChevronUp from 'lucide-svelte/icons/chevron-up';
  import ChevronDown from 'lucide-svelte/icons/chevron-down';
  import { availableIcons } from '../stores/appSettings.js';
  import {
    readMenu, newRow, newSeparator, updateRow, removeRow, moveRow, parentChoices, rowLevel,
  } from '../utils/menuModel.js';

  let { menu = null, onwrite = null, controlNames = [], actionNames = [], forPanel = false } = $props();

  let model = $derived(readMenu(menu));
  let rows = $derived(model.rows);

  const ACTIONS = [
    { value: 'none', label: 'Nothing' },
    { value: 'setValue', label: 'Set value' },
    { value: 'toggleValue', label: 'Toggle value' },
    { value: 'cycleValue', label: 'Cycle value' },
    { value: 'chooseValue', label: 'Choose value' },
    { value: 'learn', label: 'MIDI learn' },
    { value: 'script', label: 'Run action' },
  ];
  const usesTarget = (action) => ['setValue', 'toggleValue', 'cycleValue', 'chooseValue', 'learn'].includes(action);

  function write(patch) {
    onwrite?.({ ...model, ...patch });
  }
  const writeRows = (next) => { if (next !== rows) write({ rows: next }); };
  const patchRow = (index, patch) => writeRows(updateRow(rows, index, patch));

  function setIcon(index, assetId) {
    const asset = $availableIcons.find((option) => option.value === assetId) ?? null;
    patchRow(index, { icon: asset ? assetId : '', iconName: asset?.name ?? '' });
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

<PropertySection title="Menu rows" icon={ListIcon} defaultCollapsed>
  <PropertyCell label="Rows" span={4} hint="Add a row, or a line that separates two groups of rows.">
    <button type="button" class="action-btn" onclick={() => writeRows([...rows, newRow(rows)])}>Add row</button>
    <button type="button" class="action-btn" onclick={() => writeRows([...rows, newSeparator(rows)])}>Add separator</button>
  </PropertyCell>
  <PropertyCell label="Items" span={4} hint="Each row has a label, an id a script is told when it is picked, and what picking it does.">
    <div class="rows-editor">
      {#if rows.length === 0}
        <div class="empty">No menu rows yet.</div>
      {/if}
      {#each rows as row, index (row.id ?? index)}
        {@const parents = parentChoices(rows, index)}
        <div class="row-card" class:nested={rowLevel(rows, row) > 1} data-menu-row={row.id}>
          {#if row.separator === true}
            <div class="separator-line"><span>Separator</span></div>
          {:else}
            <div class="row-grid">
              <input class="val" type="text" aria-label="Row label" placeholder="Label" value={row.label ?? ''}
                onchange={(event) => patchRow(index, { label: event.target.value })} />
              <input class="val" type="text" aria-label="Row id" placeholder="Id" value={row.id ?? ''}
                onchange={(event) => { patchRow(index, { id: event.target.value }); event.target.value = rows[index]?.id ?? ''; }} />
              <input class="val" type="text" aria-label="Row hint" placeholder="Hint (shown at the right)" value={row.hint ?? ''}
                onchange={(event) => patchRow(index, { hint: event.target.value })} />
              <select class="val" aria-label="Row icon" value={row.icon ?? ''} onchange={(event) => setIcon(index, event.target.value)}>
                <option value="">No icon</option>
                {#each $availableIcons as option}
                  <option value={option.value}>{option.label}</option>
                {/each}
              </select>
              <select class="val" aria-label="Row action" value={row.action ?? 'none'} onchange={(event) => patchRow(index, { action: event.target.value })}>
                {#each ACTIONS as action}
                  <option value={action.value}>{action.label}</option>
                {/each}
              </select>
              {#if usesTarget(row.action)}
                <input class="val" type="text" aria-label="Row target" list="menu-editor-controls"
                  placeholder={forPanel ? 'Control name' : 'Control (empty = this one)'} value={row.target ?? ''}
                  onchange={(event) => patchRow(index, { target: event.target.value.trim() })} />
              {:else if row.action === 'script'}
                <input class="val" type="text" aria-label="Row action name" list="menu-editor-actions" placeholder="Action or function name"
                  value={row.run ?? ''} onchange={(event) => patchRow(index, { run: event.target.value.trim() })} />
              {:else}
                <span class="val quiet">Scripts hear {forPanel ? 'onPanelMenuPick' : 'onMenuPick'}</span>
              {/if}
              {#if row.action === 'setValue'}
                <input class="val wide" type="text" aria-label="Row value" placeholder="Value (empty = the default)" value={row.value ?? ''}
                  onchange={(event) => patchRow(index, { value: event.target.value })} />
              {/if}
            </div>
          {/if}
          <div class="row-actions">
            {#if parents.length || row.parent}
              <label class="under">
                <span>Under</span>
                <select class="val" aria-label="Row parent" value={row.parent ?? ''} onchange={(event) => patchRow(index, { parent: event.target.value })}>
                  <option value="">(top of the menu)</option>
                  {#each parents as parent (parent.id)}
                    <option value={parent.id}>{parent.label || parent.id}</option>
                  {/each}
                </select>
              </label>
            {/if}
            {#if row.separator !== true}
              <PropertyToggle compact label="Enabled" value={row.enabled !== false} onchange={(next) => patchRow(index, { enabled: next })} />
              <PropertyToggle compact label="Danger" value={row.danger === true} onchange={(next) => patchRow(index, { danger: next })} />
            {/if}
            <button type="button" class="action-btn icon" title="Move up" aria-label="Move row up" disabled={index === 0}
              onclick={() => writeRows(moveRow(rows, index, -1))}><ChevronUp size={12} /></button>
            <button type="button" class="action-btn icon" title="Move down" aria-label="Move row down" disabled={index === rows.length - 1}
              onclick={() => writeRows(moveRow(rows, index, 1))}><ChevronDown size={12} /></button>
            <button type="button" class="action-btn danger" onclick={() => writeRows(removeRow(rows, index))}>Remove</button>
          </div>
        </div>
      {/each}
    </div>
    <datalist id="menu-editor-controls">
      {#each controlNames as name}<option value={name}></option>{/each}
    </datalist>
    <datalist id="menu-editor-actions">
      {#each actionNames as name}<option value={name}></option>{/each}
    </datalist>
  </PropertyCell>
</PropertySection>

<style>
  .val { box-sizing: border-box; width: 100%; min-width: 0; height: var(--pp-field-height, 26px); padding: var(--pp-field-padding, 0 6px); background: var(--pp-field-bg, #1A1A1A); border: 1px solid var(--pp-field-border, #333); border-radius: var(--pp-field-radius, 3px); color: var(--pp-field-color, #DDD); font-size: var(--pp-field-font, 11px); font-family: inherit; outline: none; }
  .val:focus { border-color: var(--pp-field-focus, #5B9BD5); }
  .swatch { flex: 0 0 auto; width: 26px; height: var(--pp-field-height, 26px); padding: 0; border: 1px solid var(--pp-field-border, #333); border-radius: var(--pp-field-radius, 3px); background: none; cursor: pointer; }
  .val.quiet { display: flex; align-items: center; color: #777; border-style: dashed; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .val.wide { grid-column: 1 / -1; }

  .rows-editor { display: flex; flex-direction: column; gap: 8px; width: 100%; }
  .row-card { border: 1px solid #303030; border-radius: 6px; background: #171717; padding: 8px; display: flex; flex-direction: column; gap: 8px; }
  .row-card.nested { margin-left: 14px; border-left-color: #5B9BD5; }
  .row-grid { display: grid; grid-template-columns: repeat(2, minmax(0, 1fr)); gap: 6px; }
  .row-actions { display: flex; flex-wrap: wrap; align-items: center; gap: 8px; justify-content: flex-end; }
  .separator-line { display: flex; align-items: center; gap: 8px; color: #8A8A8A; font-size: 11px; }
  .separator-line::before, .separator-line::after { content: ''; flex: 1 1 auto; height: 1px; background: #3A3A3A; }

  .under { display: flex; align-items: center; gap: 6px; flex: 1 1 120px; min-width: 0; color: #B9B9B9; font-size: 11px; }
  .under span { flex: 0 0 auto; }

  .empty { border: 1px dashed #3A3A3A; border-radius: 4px; color: #8A8A8A; font-size: 11px; padding: 8px; }

  .action-btn { background: #252525; border: 1px solid #3B3B3B; border-radius: 3px; color: #DDD; font-size: 11px; padding: 4px 8px; cursor: pointer; font-family: inherit; }
  .action-btn:hover:not(:disabled) { border-color: #5B9BD5; }
  .action-btn:disabled { opacity: 0.4; cursor: default; }
  .action-btn.icon { display: inline-flex; align-items: center; padding: 4px 5px; }
  .action-btn.danger:hover { border-color: #C96A6A; }
</style>
