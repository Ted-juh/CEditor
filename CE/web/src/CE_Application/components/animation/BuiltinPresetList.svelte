<script>
  /**
   * The components' built-in presets (stores/animationPresetLibrary.js COMPONENT_PRESETS), 955 of them
   * under 47 components: the list the Animation tab's library and the Animation Designer's both show.
   *
   * It opens on the control's own component, first and open, the rest closed under their names and
   * drawing no rows until opened; a search finds a preset by its name, how it plays, what it does, its
   * group or its component, in every component. Each row shown says whether the preset goes on the
   * control as its set draws it, and why not where it will not (animationPresetModel.js presetRefusal,
   * the reason Apply would give): dimmed, not hidden, since a refusal is often one setting away (add a
   * page, show the tab strip). A preset of settings alone has no effect to preview on a stand-in: its
   * ▶ shows it on the control itself, live, under its row (SettingsPreview.svelte). Apply is the caller's (`onapply`): each surface reports in its own
   * place and keeps its own undo.
   */
  import {
    COMPONENT_PRESETS, panelAnimationPresets, presetComponentOf, updatePanelPreset,
  } from '../../stores/animationPresetLibrary.js';
  import { presetRefusal } from '../../utils/animationPresetModel.js';
  import { activeControlSet, controlSetSources } from '../../stores/controlSets.js';
  import { resolveControlForSet } from '../../models/controlSetFamilies.js';
  import { effectFromPreset } from '../../utils/sceneModel.js';
  import EffectPreview from './EffectPreview.svelte';
  import SettingsPreview from './SettingsPreview.svelte';

  let {
    // The control the presets are judged against, and the one whose component opens.
    control = null,
    // What Apply puts a preset on.
    targets = [],
    onapply = () => {},
    onreport = () => {},
    // Narrow, as in the Animation Designer's library column: smaller previews.
    compact = false,
  } = $props();

  let controlId = $derived(control?._children?.Core?.id ?? '');
  const plural = (n, word) => `${n} ${word}${n === 1 ? '' : 's'}`;
  let panelById = $derived(new Map($panelAnimationPresets.map((preset) => [preset.id, preset])));
  // The row whose preview plays (EffectPreview.svelte): pointed at, or with focus inside it.
  let previewId = $state('');
  const previewOn = (id) => ({
    onpointerenter: () => { previewId = id; },
    onpointerleave: () => { if (previewId === id) previewId = ''; },
    onfocusin: () => { previewId = id; },
    onfocusout: () => { if (previewId === id) previewId = ''; },
  });

  // The preset of settings alone shown on the control, under its row: one at a time, for this control.
  let previewingFor = $state({ controlId: '', id: '' });
  let previewing = $derived(previewingFor.controlId === controlId ? previewingFor.id : '');
  const togglePreview = (id) => { previewingFor = { controlId, id: previewing === id ? '' : id }; };

  let ownComponent = $derived(presetComponentOf(control));
  let components = $derived(ownComponent
    ? [...COMPONENT_PRESETS.filter((entry) => entry.component === ownComponent), ...COMPONENT_PRESETS.filter((entry) => entry.component !== ownComponent)]
    : COMPONENT_PRESETS);
  // Opened or closed by hand, for the control they were opened on; another control starts afresh.
  let toggled = $state({ controlId: '', names: new Set() });
  let toggledHere = $derived(toggled.controlId === controlId ? toggled.names : new Set());
  const isOpen = (name) => (name === ownComponent) !== toggledHere.has(name);
  function toggleComponent(name) {
    const names = new Set(toggledHere);
    if (names.has(name)) names.delete(name); else names.add(name);
    toggled = { controlId, names };
  }
  let query = $state('');
  let words = $derived(query.trim().toLowerCase().split(/\s+/).filter(Boolean));
  const matches = (component, group, entry) => {
    const text = `${component} ${group.label} ${entry.name} ${entry.how} ${entry.what}`.toLowerCase();
    return words.every((word) => text.includes(word));
  };
  // What the search leaves of each component: its groups with the presets that match, or all of them.
  let listed = $derived(components.map((component) => ({
    ...component,
    count: component.groups.reduce((n, group) => n + group.entries.length, 0),
    groups: words.length
      ? component.groups.map((group) => ({ ...group, entries: group.entries.filter((entry) => matches(component.component, group, entry)) })).filter((group) => group.entries.length)
      : component.groups,
  })).filter((component) => !words.length || component.groups.length));
  let found = $derived(words.length ? listed.reduce((n, component) => n + component.groups.reduce((m, group) => m + group.entries.length, 0), 0) : 0);
  // The control as its set draws it, as Apply judges it (stores/animationPresetLibrary.js).
  let drawn = $derived(control ? resolveControlForSet(control, $activeControlSet, $controlSetSources) : null);
  const refusalOf = (preset) => (control ? presetRefusal(control, preset, { drawn }) : '');
  // Apply refused on the only control it would go on says so before it is pressed; with others
  // selected it may fit them, and the report says which it did not.
  let onlyThisControl = $derived(targets.length === 1 && targets[0] === controlId);
</script>

  <div class="sect search" data-builtin-search>
    <input class="txt" type="search" bind:value={query} placeholder="Search the built-in presets: glide, flash, demo…"
           aria-label="Search the built-in presets" />
    {#if words.length}<span class="found" data-found>{found ? plural(found, 'preset') : 'None found'}</span>{/if}
  </div>
  {#each listed as component (component.component)}
    {@const open = words.length > 0 || isOpen(component.component)}
    <div class="sect builtin" class:own={component.component === ownComponent} data-builtin-component={component.component}
         data-builtin-count={component.count} data-builtin-groups={component.groups.map((group) => group.label).join('|')}
         data-builtin-first={component.groups[0]?.entries[0] ? `${component.groups[0].entries[0].name} ${component.groups[0].entries[0].how}` : ''}>
      <button type="button" class="sh tog" aria-expanded={open} disabled={words.length > 0} onclick={() => toggleComponent(component.component)}>
        <span class="chev" aria-hidden="true">{open ? '▾' : '▸'}</span>
        <b>{component.component}</b>
        <span>{words.length ? plural(component.groups.reduce((n, group) => n + group.entries.length, 0), 'found') : plural(component.count, 'built-in preset')}{component.component === ownComponent ? ` · this control's` : ''}</span>
      </button>
      {#if open}
        {#each component.groups as group (group.id)}
          <div class="gh" data-builtin-group={group.id}><b>{group.label}</b> <span>{group.note}</span></div>
          {#each group.entries as entry (entry.id)}
            {@const carried = panelById.get(entry.id)}
            {@const shown = effectFromPreset(entry.preset)}
            {@const refused = refusalOf(entry.preset)}
          {@const settingsOnly = !shown && Object.keys(entry.preset.fields ?? {}).length > 0}
            <div class="row" class:compact class:refused={!!refused} data-builtin-preset={entry.id} {...previewOn(`builtin:${entry.id}`)}>
              {#if shown}<EffectPreview entry={shown} small={compact} active={previewId === `builtin:${entry.id}`} />
            {:else if settingsOnly && control && !refused}
              <button type="button" class="pvbtn" class:on={previewing === entry.id} aria-pressed={previewing === entry.id}
                      aria-label={`Show ${entry.name} on ${control?._children?.Core?.name ?? 'this control'}`} title="Show it on this control, moving"
                      data-settings-preview-toggle onclick={() => togglePreview(entry.id)}>{previewing === entry.id ? '■' : '▶'}</button>
            {:else}<span class="nopv" aria-hidden="true"></span>{/if}
              <span class="nm">{entry.name} <i>{entry.how}</i></span>
              {#if refused}
                <span class="meta why" data-refused title={refused}>{refused}</span>
              {:else}
                <span class="meta" title={entry.what}>{entry.on === 'label' ? `on its name Label: ${entry.what}` : entry.what}</span>
              {/if}
              <span class="btns">
                {#if carried && carried.revision < entry.preset.revision}
                  <button type="button" class="tb" title="Bring this panel's copy and what follows it up to this version" onclick={() => onreport(updatePanelPreset(entry.id).reason ?? `${entry.name} brought up to date here.`)}>Update panel</button>
                {/if}
                <button type="button" class="tb" disabled={!targets.length || (!!refused && onlyThisControl)} title={refused && onlyThisControl ? refused : ''} onclick={() => onapply(entry.preset)}>Apply</button>
              </span>
              {#if previewing === entry.id}
                <div class="live"><SettingsPreview {control} preset={entry.preset} width={compact ? 196 : 300} height={compact ? 112 : 160} /></div>
              {/if}
            </div>
          {/each}
        {/each}
      {/if}
    </div>
  {/each}

<style>
  .sect { display: flex; flex-direction: column; gap: 4px; }
  .sh { display: flex; align-items: center; gap: 6px; }
  .sh span { color: #8A96A3; font-size: 12px; }
  .txt { height: 28px; box-sizing: border-box; padding: 0 8px; border: 1px solid #3A434D; border-radius: 5px; background: #12161A; color: #E8EEF3; font: inherit; min-width: 0; }
  .txt:focus { outline: none; border-color: #14B8A6; }
  .search { flex-direction: row; align-items: center; gap: 8px; margin-top: 4px; }
  .search .txt { flex: 1 1 auto; }
  .found { flex: none; font-size: 12px; color: #8A96A3; }
  .tog { width: 100%; padding: 2px 0; border: 0; background: none; color: inherit; font: inherit; text-align: left; cursor: pointer; }
  .tog:disabled { cursor: default; }
  .tog b { font-weight: 600; }
  .chev { width: 10px; color: #8A96A3; font-size: 11px; }
  .own .tog b { color: #E8F4FF; }
  .gh { display: flex; align-items: baseline; gap: 6px; margin-top: 6px; padding: 0 2px; }
  .gh b { font-size: 12px; font-weight: 600; letter-spacing: 0.04em; text-transform: uppercase; color: #CCD3DA; }
  .gh span { font-size: 12px; color: #8A96A3; min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .row { display: grid; grid-template-columns: 46px minmax(0, 1fr) auto; grid-template-rows: auto auto; column-gap: 8px; padding: 5px 6px; border-radius: 5px; background: #1E2328; }
  .row > :global(.pv), .nopv { grid-column: 1; grid-row: 1 / span 2; align-self: center; }
  .nm { grid-column: 2; font-weight: 600; min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .nm i { font-style: normal; font-weight: 400; font-size: 12px; color: #7FC4B8; margin-left: 4px; }
  .meta { grid-column: 2; grid-row: 2; font-size: 12px; color: #8A96A3; min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .btns { grid-column: 3; grid-row: 1 / span 2; display: flex; align-items: center; gap: 4px; }
  .tb { height: 24px; padding: 0 8px; border: 1px solid #3A434D; border-radius: 5px; background: #1E2328; color: #E8EEF3; font: 400 12px/1 'IBM Plex Sans', system-ui, sans-serif; cursor: pointer; white-space: nowrap; }
  .tb:hover:not(:disabled) { border-color: #5B6670; }
  .tb:disabled { opacity: 0.4; cursor: default; }
  .pvbtn { grid-column: 1; grid-row: 1 / span 2; align-self: center; width: 46px; height: 32px; padding: 0; border: 1px solid #3A434D; border-radius: 5px; background: #12161A; color: #7FC4B8; font: 400 12px/1 'IBM Plex Sans', system-ui, sans-serif; cursor: pointer; }
  .pvbtn:hover, .pvbtn.on { border-color: #7FC4B8; }
  .compact .pvbtn { width: 26px; height: 22px; font-size: 10px; }
  .live { grid-column: 1 / -1; grid-row: 3; margin-top: 6px; }
  .row.compact { grid-template-columns: 26px minmax(0, 1fr) auto; column-gap: 6px; padding: 4px 5px; }
  .row.refused { opacity: 0.55; }
  .row.refused .why { color: #F0C27B; white-space: normal; }
</style>
