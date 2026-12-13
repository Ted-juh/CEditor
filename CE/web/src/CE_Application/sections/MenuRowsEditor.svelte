<script>
  /**
   * The rows of an authored menu, as cards: a control's own menu and the panel's (MenuEditor.svelte)
   * and a Menu Bar's (MenuBarEditor.svelte). The caller hands over the rows and takes back the next
   * list, so this file knows nothing about where they are stored. A row in a submenu names the row
   * it is under; on a Menu Bar (`titles`) a row under nothing is a title on the bar, and the list
   * is one level taller (`levels`).
   */
  import PropertySection from '../properties/PropertySection.svelte';
  import PropertyCell from '../properties/PropertyCell.svelte';
  import PropertyToggle from '../properties/PropertyToggle.svelte';
  import ListIcon from 'lucide-svelte/icons/list';
  import ChevronUp from 'lucide-svelte/icons/chevron-up';
  import ChevronDown from 'lucide-svelte/icons/chevron-down';
  import { availableIcons } from '../stores/appSettings.js';
  import { menuShortcutText } from '../scripting/scriptKeys.js';
  import {
    MENU_LEVELS, newRow, newSeparator, addRowUnder, updateRow, removeRow, moveRow, parentChoices, rowLevel,
  } from '../utils/menuModel.js';

  let {
    rows = [], onwrite = null, controlNames = [], actionNames = [],
    levels = MENU_LEVELS, titles = false, collapsed = true,
    title = 'Menu rows', eventName = 'onMenuPick', targetPlaceholder = 'Control name',
    topLabel = '(top of the menu)', emptyText = 'No menu rows yet.',
    addHint = 'Add a row, or a line that separates two groups of rows.',
    itemsHint = 'Each row has a label, an id a script is told when it is picked, and what picking it does.',
  } = $props();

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

  const writeRows = (next) => { if (next !== rows) onwrite?.(next); };
  const patchRow = (index, patch) => writeRows(updateRow(rows, index, patch, levels));

  // A key that cannot be one is not stored: the field keeps what was typed and says why.
  let shortcutProblems = $state({});
  function setShortcut(index, field) {
    const id = rows[index]?.id;
    const { keys, problem } = menuShortcutText(field.value);
    const taken = !problem && keys ? rows.find((other, i) => i !== index && menuShortcutText(other.shortcut).keys === keys) : null;
    const why = problem ?? (taken ? `${keys} is already the key of "${taken.label || taken.id}".` : '');
    shortcutProblems = { ...shortcutProblems, [id]: why || undefined };
    if (why) return;
    field.value = keys;
    patchRow(index, { shortcut: keys });
  }

  function setIcon(index, assetId) {
    const asset = $availableIcons.find((option) => option.value === assetId) ?? null;
    patchRow(index, { icon: asset ? assetId : '', iconName: asset?.name ?? '' });
  }
</script>

<PropertySection {title} icon={ListIcon} defaultCollapsed={collapsed}>
  <PropertyCell label="Rows" span={4} hint={addHint}>
    <button type="button" class="action-btn" onclick={() => writeRows([...rows, { ...newRow(rows), ...(titles ? { label: 'Menu' } : {}) }])}>{titles ? 'Add title' : 'Add row'}</button>
    <button type="button" class="action-btn" onclick={() => writeRows([...rows, newSeparator(rows)])}>Add separator</button>
  </PropertyCell>
  <PropertyCell label="Items" span={4} hint={itemsHint}>
    <div class="rows-editor">
      {#if rows.length === 0}
        <div class="empty">{emptyText}</div>
      {/if}
      {#each rows as row, index (row.id ?? index)}
        {@const parents = parentChoices(rows, index, levels)}
        <div class="row-card" class:nested={rowLevel(rows, row) > 1} class:deep={rowLevel(rows, row) > 2} class:title={titles && rowLevel(rows, row) === 1} data-menu-row={row.id}>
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
              <input class="val" class:bad={shortcutProblems[row.id]} type="text" aria-label="Row shortcut" placeholder="Shortcut (Ctrl+N)" spellcheck="false"
                title={shortcutProblems[row.id] ?? 'A key that does what picking this row does, with the menu shut. Shown at the right of the row unless it has a hint.'}
                value={row.shortcut ?? ''} onchange={(event) => setShortcut(index, event.currentTarget)} />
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
                  placeholder={targetPlaceholder} value={row.target ?? ''}
                  onchange={(event) => patchRow(index, { target: event.target.value.trim() })} />
              {:else if row.action === 'script'}
                <input class="val" type="text" aria-label="Row action name" list="menu-editor-actions" placeholder="Action or function name"
                  value={row.run ?? ''} onchange={(event) => patchRow(index, { run: event.target.value.trim() })} />
              {:else}
                <span class="val quiet">Scripts hear {eventName}</span>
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
                  <option value="">{topLabel}</option>
                  {#each parents as parent (parent.id)}
                    <option value={parent.id}>{parent.label || parent.id}</option>
                  {/each}
                </select>
              </label>
            {/if}
            {#if titles && row.separator !== true && rowLevel(rows, row) < levels}
              <button type="button" class="action-btn" aria-label="Add a row under this one" onclick={() => writeRows(addRowUnder(rows, index))}>Add row under</button>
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
  .val.bad { border-color: #C96A6A; }
  .val.quiet { display: flex; align-items: center; color: #777; border-style: dashed; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .val.wide { grid-column: 1 / -1; }

  .rows-editor { display: flex; flex-direction: column; gap: 8px; width: 100%; }
  .row-card { border: 1px solid #303030; border-radius: 6px; background: #171717; padding: 8px; display: flex; flex-direction: column; gap: 8px; }
  .row-card.nested { margin-left: 14px; border-left-color: #5B9BD5; }
  .row-card.deep { margin-left: 28px; }
  .row-card.title { border-color: #46566A; background: #1B1F25; }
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
