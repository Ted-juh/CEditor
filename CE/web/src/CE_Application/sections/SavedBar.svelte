<script>
  /**
   * SavedBar.svelte — what something is saved as, and New, Open, Save and Save as for it. One bar for
   * everything a person keeps: the rack, the show, a song, and the pieces inside them.
   *
   * `items` is what Open offers, [{ id, name, note?, fixed? }]; a fixed one cannot be deleted. Save on
   * something that has no name yet asks for one, and a name that is taken says that it replaces.
   */
  import FilePlus from 'lucide-svelte/icons/file-plus';
  import FolderOpen from 'lucide-svelte/icons/folder-open';
  import Save from 'lucide-svelte/icons/save';
  import SaveAll from 'lucide-svelte/icons/save-all';
  import Trash from 'lucide-svelte/icons/trash-2';
  import { floating } from '../utils/floatingUi.js';
  import HostConfirmButton from './HostConfirmButton.svelte';

  let { kind, name = '', changed = false, items = [], currentId = '', suggested = '', showName = true, testid = 'saved',
        disabled = '', nosave = '', onnew = null, onopen, onsave, ondelete = null, onlist = null } = $props();

  let open = $state('');        // '' | 'open' | 'as'
  let typed = $state('');
  let search = $state('');
  let bar = $state(null);
  let popup = $state(null);
  const lower = $derived(kind === kind.toUpperCase() ? kind : kind.toLowerCase());
  const shown = $derived(items.filter((item) => item.name.toLowerCase().includes(search.trim().toLowerCase())));
  const taken = $derived(items.find((item) => !item.fixed && (!item.kind || !item.note) && item.name.toLowerCase() === typed.trim().toLowerCase()));

  function show(what) {
    if (open === what) { open = ''; return; }
    search = '';
    typed = name || suggested;
    onlist?.();
    open = what;
  }
  function save() { if (name) onsave(''); else show('as'); }
  function saveAs(event) {
    event.preventDefault();
    if (!typed.trim()) return;
    onsave(typed.trim());
    open = '';
  }
  function focused(node) { node.focus(); node.select?.(); }
  function escape(event) {
    if (event.key !== 'Escape' || !open) return;
    event.stopPropagation();
    open = '';
  }
</script>

<svelte:window onpointerdown={(e) => { if (open && !popup?.contains(e.target) && !bar?.contains(e.target)) open = ''; }} />

<!-- svelte-ignore a11y_no_static_element_interactions -->
<div class="saved-bar" role="group" aria-label={`${kind}: open and save`} data-testid={testid} bind:this={bar} onkeydown={escape}>
  {#if showName}
    <span class="saved-name" class:none={!name} title={name ? `${kind}: ${name}${changed ? ' (changed since it was saved)' : ''}` : `This ${lower} is not saved yet`}>
      <b data-testid={`${testid}-name`}>{name || `New ${lower}`}</b>{#if changed}<i data-testid={`${testid}-changed`} aria-label="changed"></i>{/if}
    </span>
  {/if}
  {#if onnew}
    <button type="button" class="ghost" title={`New ${lower}`} aria-label={`New ${lower}`} disabled={!!disabled} data-testid={`${testid}-new`} onclick={() => { open = ''; onnew(); }}><FilePlus size={16} /></button>
  {/if}
  <button type="button" class="ghost" title={disabled || `Open ${lower}…`} aria-label={`Open ${lower}`} aria-expanded={open === 'open'} disabled={!!disabled} data-testid={`${testid}-open`} onclick={() => show('open')}><FolderOpen size={16} /></button>
  <button type="button" class="ghost" title={nosave || (name ? `Save ${lower} “${name}”${changed ? ' (changed since it was saved)' : ''}` : `Save ${lower}…`)} aria-label={`Save ${lower}`} disabled={!!nosave} data-testid={`${testid}-save`} onclick={save}><Save size={16} />{#if changed && !showName}<i class="dot" data-testid={`${testid}-changed`}></i>{/if}</button>
  <button type="button" class="ghost" title={nosave || `Save ${lower} as…`} disabled={!!nosave} aria-label={`Save ${lower} as`} aria-expanded={open === 'as'} data-testid={`${testid}-save-as`} onclick={() => show('as')}><SaveAll size={16} /></button>

  {#if open}
    <div class="popup" role="dialog" aria-label={open === 'as' ? `Save ${lower} as` : `Open ${lower}`} bind:this={popup} data-testid={`${testid}-popup`}
         use:floating={{ anchor: bar, placement: 'bottom-start', fallbackPlacements: ['bottom-end', 'top-start', 'top-end'] }}>
      {#if open === 'as'}
        <form onsubmit={saveAs}>
          <label>Save {lower} as<input type="text" maxlength="80" use:focused bind:value={typed} data-testid={`${testid}-as-name`} /></label>
          {#if taken && taken.id !== currentId}<p>There is a {lower} with this name. Saving replaces it.</p>{/if}
          <div class="row"><button type="button" onclick={() => (open = '')}>Cancel</button>
            <button type="submit" class="primary" disabled={!typed.trim()} data-testid={`${testid}-as-ok`}>{taken && taken.id !== currentId ? 'Replace' : 'Save'}</button></div>
        </form>
      {:else}
        {#if items.length > 8}<input type="search" placeholder="Search" aria-label="Search" use:focused bind:value={search} />{/if}
        {#if !items.length}<p>Nothing saved yet.</p>{/if}
        <ul>
          {#each shown as item (item.id)}
            <li class:current={item.id === currentId}>
              <button type="button" class="pick" data-testid={`${testid}-item`} onclick={() => { open = ''; onopen(item); }}><span>{item.name}</span>{#if item.note}<small>{item.note}</small>{/if}</button>
              {#if ondelete && !item.fixed}
                <HostConfirmButton identity={item.id} title={`Delete ${item.name}`} aria-label={`Delete ${item.name}`} onclick={() => ondelete(item)}><Trash size={14} /></HostConfirmButton>
              {/if}
            </li>
          {/each}
        </ul>
      {/if}
    </div>
  {/if}
</div>

<style>
  .saved-bar { display: inline-flex; align-items: center; gap: 2px; min-width: 0; }
  .saved-name { display: inline-flex; align-items: center; gap: 6px; min-width: 0; margin-right: 6px; font-size: 14px; }
  .saved-name b { max-width: 190px; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; font-weight: 600; }
  .saved-name.none b { font-weight: 400; color: var(--skin-label, #98a4ae); }
  .saved-bar > button { position: relative; }
  .dot { position: absolute; top: 4px; right: 4px; }
  .saved-name i, .dot { flex: none; width: 8px; height: 8px; border-radius: 50%; background: var(--host-warning, #e0a84c); }
  :global(.host-workspace.host-workspace.host-workspace) .saved-bar > button { display: inline-grid; place-items: center; width: 32px; height: 32px; min-height: 32px; padding: 0; }
  :global(.host-workspace.host-workspace.host-workspace) .saved-bar > button[aria-expanded='true'] { background: var(--host-accent-surface, #243746); }
  .popup { position: fixed; z-index: 400; width: 320px; max-height: 420px; overflow: auto; padding: 8px; background: var(--skin-card, #1a2128); color: var(--skin-text, #eef2f5);
           border: 1px solid #4a5864; border-radius: 6px; box-shadow: 0 10px 30px rgb(0 0 0 / .6); font-size: 14px; white-space: normal; }
  form, label { display: flex; flex-direction: column; gap: 8px; }
  input { box-sizing: border-box; width: 100%; height: 32px; font-size: 14px; }
  p { margin: 0; padding: 4px; font-size: 13px; color: var(--skin-label, #98a4ae); }
  form p { color: var(--host-warning, #e0a84c); padding: 0; }
  .row { display: flex; justify-content: flex-end; gap: 8px; }
  ul { margin: 0; padding: 0; list-style: none; }
  li { display: flex; align-items: center; gap: 4px; }
  :global(.host-workspace.host-workspace.host-workspace) .pick { flex: 1; min-width: 0; display: flex; justify-content: space-between; align-items: center; gap: 12px; height: 32px; padding: 0 10px; border: 0; background: none; font-size: 14px; text-align: left; }
  :global(.host-workspace.host-workspace.host-workspace) .pick:is(:hover, :focus-visible) { background: var(--host-accent-surface, #243746); outline: 0; }
  .pick span { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .pick small { flex: none; font-size: 12px; color: var(--skin-label, #98a4ae); }
  li.current .pick span::after { content: ' · open'; color: var(--skin-label, #98a4ae); }
</style>
