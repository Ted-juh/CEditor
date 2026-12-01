<script>
  /**
   * The animation preset library (stores/animationPresetLibrary.js), and the form that saves one.
   *
   * Library: Mine (your library, on this machine) and This panel (what the panel carries, which is
   * what its linked animations follow), each preset with Apply, Export and Remove; Import a .ceanim;
   * and, when the panel carries presets you lack — a panel someone sent you — the offer to add them.
   * Then each component's built-in presets (stores/animationPresetLibrary.js COMPONENT_PRESETS), under
   * its name and by group: Knob › Numbers, Ticks, Touch… Each says what plays it and what it does,
   * and applies linked, as yours do. The older built-ins stay the buttons on the strip.
   *
   * There are 955 of them, so the list opens on the control's own component, first and open, the rest
   * closed under their names; a search finds a preset by its name, how it plays, what it does or its
   * group, in every component. Each row shown says whether it goes on the control as its set draws it,
   * and why not where it will not (animationPresetModel.js presetRefusal, the reason Apply would give):
   * dimmed, not hidden, since a refusal is often one setting away (add a page, show the tab strip).
   *
   * Save: a name, a category and tags; this animation or all of the control's (a recipe); your
   * library or this panel only; its colours, or the control's. It says what the preset needs and
   * which kinds of control it goes on before it is saved.
   */
  import X from 'lucide-svelte/icons/x';
  import { activePanel } from '../../stores/panels.js';
  import {
    animationPresetLibrary, panelAnimationPresets, presetsToAdopt, adoptPanelPresets, applyAnimationPreset, COMPONENT_PRESETS,
    importPresetText, removeFromLibrary, removeFromPanel, saveAnimationPreset, updatePanelPreset,
  } from '../../stores/animationPresetLibrary.js';
  import { buildPreset, presetFileText, presetFitsTypes, presetFollowerCounts, presetNeeds, presetRefusal } from '../../utils/animationPresetModel.js';
  import { presetComponentOf } from '../../stores/animationPresetLibrary.js';
  import { activeControlSet, controlSetSources } from '../../stores/controlSets.js';
  import { resolveControlForSet } from '../../models/controlSetFamilies.js';
  import { flatControls } from '../../utils/containment.js';
  import { COMPONENT_TYPES, createControl } from '../../models/componentTypes.js';
  import { openTypedDocument, saveTypedDocumentAs } from '../../stores/typedDocuments.js';
  import { effectFromPreset } from '../../utils/sceneModel.js';
  import EffectPreview from './EffectPreview.svelte';

  let {
    mode = 'library',
    control = null,
    selectedName = '',
    // The controls Apply puts a preset on: the selection, or the control the tab is on.
    targets = [],
    onclose = () => {},
    onreport = () => {},
  } = $props();

  let controlId = $derived(control?._children?.Core?.id ?? '');
  // What follows each preset here: its animations, and the controls whose settings it set.
  let followers = $derived(presetFollowerCounts(flatControls($activePanel?.controls ?? [])));
  let mineIds = $derived(new Set($animationPresetLibrary.map((preset) => preset.id)));

  // --- The built-ins: the control's own first and open, a search, and each row's fit ----------------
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
  // The row whose preview plays (EffectPreview.svelte): pointed at, or with focus inside it. A preset
  // of transitions has none: what it eases is a state change, which a stand-in does not have.
  let previewId = $state('');
  const previewOn = (id) => ({
    onpointerenter: () => { previewId = id; },
    onpointerleave: () => { if (previewId === id) previewId = ''; },
    onfocusin: () => { previewId = id; },
    onfocusout: () => { if (previewId === id) previewId = ''; },
  });
  let panelById = $derived(new Map($panelAnimationPresets.map((preset) => [preset.id, preset])));

  const sizeWord = (preset) => (preset.size === 'recipe' ? `recipe of ${Object.keys(preset.animations).length}` : preset.size === 'settings' ? 'settings' : 'effect');
  const plural = (n, word) => `${n} ${word}${n === 1 ? '' : 's'}`;

  function apply(preset) {
    const { applied, refused } = applyAnimationPreset(targets, preset.id);
    const parts = [];
    // Linked whether it adds animations or only sets settings (utils/presetSettings.js).
    if (applied.length) parts.push(`${preset.name} on ${plural(applied.length, 'control')}, linked`);
    if (refused.length) parts.push(`not on ${refused.length}: ${refused[0].reason}`);
    onreport(parts.join('; ') || 'Nothing to put it on.');
  }

  async function exportPreset(preset) {
    const result = await saveTypedDocumentAs('animationPreset', preset.name, presetFileText(preset));
    if (result.ok) onreport(`${preset.name} saved as ${result.name || 'a .ceanim file'}.`);
    else if (!result.cancelled) onreport(`${preset.name} could not be saved.`);
  }

  async function importPreset() {
    const result = await openTypedDocument('animationPreset');
    if (!result.ok) { if (!result.cancelled) onreport('That file could not be read.'); return; }
    const imported = importPresetText(result.data);
    onreport(imported.error ?? `${imported.preset.name} ${imported.replaced ? 'updated' : 'added'} in your library.`);
  }

  function adopt() {
    const added = adoptPanelPresets();
    onreport(`${plural(added.length, 'preset')} added to your library.`);
  }

  function removeHere(preset) {
    const result = removeFromPanel(preset.id);
    onreport(result.reason ?? `${preset.name} is no longer carried by this panel.`);
  }

  // --- Save ----------------------------------------------------------------------------------------
  let animationNames = $derived(Object.keys(control?._children?.Animations?._children ?? {}));
  let saveName = $state('');
  let category = $state('');
  let tagText = $state('');
  let what = $state('one');
  let where = $state('mine');
  let colours = $state('keep');
  $effect(() => { if (mode === 'save' && !saveName) saveName = selectedName ? selectedName.replace(/([a-z0-9])([A-Z])/g, '$1 $2').replace(/^./, (c) => c.toUpperCase()) : ''; });

  let names = $derived(what === 'all' ? animationNames : (selectedName ? [selectedName] : []));
  let draft = $derived(mode === 'save' && control ? buildPreset(control, names, { colours }).preset : null);
  let needs = $derived(draft ? presetNeeds(draft) : null);
  let fits = $derived.by(() => {
    if (!draft) return [];
    return presetFitsTypes(draft, Object.keys(COMPONENT_TYPES), createControl).map((type) => COMPONENT_TYPES[type]?.label ?? type);
  });

  function save() {
    const tags = tagText.split(',').map((tag) => tag.trim()).filter(Boolean);
    const { preset, reason } = saveAnimationPreset(controlId, names, { name: saveName.trim(), category: category.trim(), tags, colours, where });
    if (!preset) { onreport(reason); return; }
    onreport(`${preset.name} saved${where === 'mine' ? ' to your library' : ' in this panel'}; ${plural(Object.keys(preset.animations).length, 'animation')} follow${Object.keys(preset.animations).length === 1 ? 's' : ''} it.`);
    onclose();
  }
</script>

<div class="lib" role="dialog" aria-label={mode === 'save' ? 'Save as animation preset' : 'Animation preset library'} data-preset-library={mode}>
  <div class="top">
    <b>{mode === 'save' ? 'Save as animation preset' : 'Animation presets'}</b>
    <button type="button" class="x" aria-label="Close" onclick={onclose}><X size={14} /></button>
  </div>

  {#if mode === 'save'}
    <div class="form">
      <label class="f"><span>Name</span><input class="txt" type="text" bind:value={saveName} aria-label="Preset name" /></label>
      <label class="f"><span>Category</span><input class="txt" type="text" bind:value={category} placeholder="Hover, Text, Paint…" aria-label="Preset category" /></label>
      <label class="f"><span>Tags</span><input class="txt" type="text" bind:value={tagText} placeholder="comma, separated" aria-label="Preset tags" /></label>
      <div class="f"><span>Saves</span>
        <div class="seg">
          <button type="button" class:on={what === 'one'} aria-pressed={what === 'one'} disabled={!selectedName} onclick={() => { what = 'one'; }}>This animation</button>
          <button type="button" class:on={what === 'all'} aria-pressed={what === 'all'} disabled={animationNames.length < 2} onclick={() => { what = 'all'; }}>All {animationNames.length} (a recipe)</button>
        </div>
      </div>
      <div class="f"><span>Keep it in</span>
        <div class="seg">
          <button type="button" class:on={where === 'mine'} aria-pressed={where === 'mine'} onclick={() => { where = 'mine'; }}>My library</button>
          <button type="button" class:on={where === 'panel'} aria-pressed={where === 'panel'} onclick={() => { where = 'panel'; }}>This panel only</button>
        </div>
      </div>
      <div class="f"><span>Colours</span>
        <div class="seg">
          <button type="button" class:on={colours === 'keep'} aria-pressed={colours === 'keep'} onclick={() => { colours = 'keep'; }}>Keep its colours</button>
          <button type="button" class:on={colours === 'control'} aria-pressed={colours === 'control'} onclick={() => { colours = 'control'; }}>Leave colour to the control</button>
        </div>
      </div>
      {#if needs}
        <p class="needs" data-needs>
          {#if needs.parts.length || needs.states.length || needs.sections.length > 1}
            Needs {[
              ...(needs.states.length ? [`the state${needs.states.length > 1 ? 's' : ''} ${needs.states.join(', ')}`] : []),
              ...(needs.parts.length ? [`the part${needs.parts.length > 1 ? 's' : ''} ${needs.parts.join(', ')}`] : []),
              ...needs.sections.filter((section) => section !== 'Animations').map((section) => `a ${section}`),
            ].join(' and ')}.
          {:else}
            Needs nothing but the control.
          {/if}
          Goes on {fits.length ? `${fits.length} kind${fits.length === 1 ? '' : 's'} of control: ${fits.slice(0, 8).join(', ')}${fits.length > 8 ? '…' : ''}` : 'no built-in kind of control: a custom component with the same parts'}.
          The animation{names.length > 1 ? 's' : ''} you save will follow it.
        </p>
      {/if}
      <div class="acts">
        <button type="button" class="go" disabled={!names.length || !saveName.trim()} onclick={save}>Save</button>
        <button type="button" class="tb" onclick={onclose}>Cancel</button>
      </div>
    </div>
  {:else}
    {#if $presetsToAdopt.length}
      <div class="adopt" data-adopt>
        This panel carries {plural($presetsToAdopt.length, 'preset')} you do not have.
        <button type="button" class="tb" onclick={adopt}>Add to my library</button>
      </div>
    {/if}
    <div class="sect">
      <div class="sh"><b>Mine</b> <span>{$animationPresetLibrary.length}</span>
        <button type="button" class="tb imp" onclick={importPreset}>Import…</button>
      </div>
      {#each $animationPresetLibrary as preset (preset.id)}
        {@const carried = panelById.get(preset.id)}
        {@const shown = effectFromPreset(preset)}
        <div class="row" data-preset={preset.id} {...previewOn(`mine:${preset.id}`)}>
          {#if shown}<EffectPreview entry={shown} active={previewId === `mine:${preset.id}`} />{:else}<span class="nopv" aria-hidden="true"></span>{/if}
          <span class="nm" title={[preset.category, ...preset.tags].filter(Boolean).join(' · ')}>{preset.name}</span>
          <span class="meta">{preset.category ? `${preset.category} · ` : ''}{sizeWord(preset)} · v{preset.revision}</span>
          <span class="btns">
            {#if carried && carried.revision < preset.revision}
              <button type="button" class="tb" title="Bring this panel's copy and what follows it up to this version" onclick={() => onreport(updatePanelPreset(preset.id).reason ?? `${preset.name} brought up to date here.`)}>Update panel</button>
            {/if}
            <button type="button" class="tb" disabled={!targets.length} onclick={() => apply(preset)}>Apply</button>
            <button type="button" class="tb" onclick={() => exportPreset(preset)}>Export…</button>
            <button type="button" class="tb" title="Take it out of your library; panels that use it keep their copy" onclick={() => { removeFromLibrary(preset.id); onreport(`${preset.name} taken out of your library.`); }}>Remove</button>
          </span>
        </div>
      {:else}
        <p class="none">None yet. Save one from an animation, or import a .ceanim file.</p>
      {/each}
    </div>
    <div class="sect">
      <div class="sh"><b>This panel</b> <span>{$panelAnimationPresets.length}</span></div>
      {#each $panelAnimationPresets as preset (preset.id)}
        {@const shown = effectFromPreset(preset)}
        <div class="row" data-panel-preset={preset.id} {...previewOn(`panel:${preset.id}`)}>
          {#if shown}<EffectPreview entry={shown} active={previewId === `panel:${preset.id}`} />{:else}<span class="nopv" aria-hidden="true"></span>{/if}
          <span class="nm">{preset.name}</span>
          <span class="meta">{plural(followers.get(preset.id) ?? 0, 'follower')} · {mineIds.has(preset.id) ? 'in your library' : 'only here'}</span>
          <span class="btns">
            <button type="button" class="tb" disabled={!targets.length} onclick={() => apply(preset)}>Apply</button>
            <button type="button" class="tb" onclick={() => exportPreset(preset)}>Export…</button>
            <button type="button" class="tb" disabled={(followers.get(preset.id) ?? 0) > 0} title={(followers.get(preset.id) ?? 0) > 0 ? 'Animations or settings follow it here: detach them first' : 'Stop carrying it in this panel'} onclick={() => removeHere(preset)}>Remove</button>
          </span>
        </div>
      {:else}
        <p class="none">This panel uses none.</p>
      {/each}
    </div>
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
              <div class="row" class:refused={!!refused} data-builtin-preset={entry.id} {...previewOn(`builtin:${entry.id}`)}>
                {#if shown}<EffectPreview entry={shown} active={previewId === `builtin:${entry.id}`} />{:else}<span class="nopv" aria-hidden="true"></span>{/if}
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
                  <button type="button" class="tb" disabled={!targets.length || (!!refused && onlyThisControl)} title={refused && onlyThisControl ? refused : ''} onclick={() => apply(entry.preset)}>Apply</button>
                </span>
              </div>
            {/each}
          {/each}
        {/if}
      </div>
    {/each}
  {/if}
</div>

<style>
  .lib {
    position: absolute; right: 12px; bottom: 84px; z-index: 30; width: min(520px, calc(100% - 24px)); max-height: calc(100% - 100px);
    box-sizing: border-box; display: flex; flex-direction: column; gap: 8px; padding: 10px 12px; overflow: auto;
    border: 1px solid #3A434D; border-radius: 8px; background: #181D22; box-shadow: 0 10px 30px rgba(0, 0, 0, 0.45);
    font: 400 13px/1.35 'IBM Plex Sans', system-ui, sans-serif; color: #E8EEF3;
  }
  .top { display: flex; align-items: center; justify-content: space-between; }
  .top b { font-size: 14px; font-weight: 600; }
  .x { width: 24px; height: 24px; display: inline-flex; align-items: center; justify-content: center; padding: 0; border: 1px solid transparent; border-radius: 5px; background: transparent; color: #AEB9C4; cursor: pointer; }
  .x:hover { border-color: #3A434D; color: #E8EEF3; }
  .form { display: flex; flex-direction: column; gap: 7px; }
  .f { display: grid; grid-template-columns: 82px minmax(0, 1fr); align-items: center; gap: 8px; }
  .f > span { color: #AEB9C4; }
  .txt { height: 28px; box-sizing: border-box; padding: 0 8px; border: 1px solid #3A434D; border-radius: 5px; background: #12161A; color: #E8EEF3; font: inherit; min-width: 0; }
  .txt:focus { outline: none; border-color: #14B8A6; }
  .seg { display: flex; flex-wrap: wrap; gap: 4px; }
  .seg button { height: 26px; padding: 0 9px; border: 1px solid #3A434D; border-radius: 5px; background: #1E2328; color: #CCD3DA; font: inherit; font-size: 12px; cursor: pointer; }
  .seg button.on { border-color: #5AA9E6; background: #173A5A; color: #E8F4FF; }
  .seg button:disabled { opacity: 0.4; cursor: default; }
  .needs { margin: 0; padding: 6px 8px; border-radius: 5px; background: #12161A; color: #AEB9C4; font-size: 12px; }
  .acts { display: flex; gap: 6px; justify-content: flex-end; }
  .go { height: 28px; padding: 0 14px; border: 1px solid #2E7D6B; border-radius: 6px; background: #10362F; color: #BFF3E6; font: 500 13px/1 'IBM Plex Sans', system-ui, sans-serif; cursor: pointer; }
  .go:disabled { opacity: 0.45; cursor: default; }
  .tb { height: 24px; padding: 0 8px; border: 1px solid #3A434D; border-radius: 5px; background: #1E2328; color: #E8EEF3; font: 400 12px/1 'IBM Plex Sans', system-ui, sans-serif; cursor: pointer; white-space: nowrap; }
  .tb:hover:not(:disabled) { border-color: #5B6670; }
  .tb:disabled { opacity: 0.4; cursor: default; }
  .adopt { display: flex; align-items: center; justify-content: space-between; gap: 8px; padding: 6px 8px; border: 1px solid #7A5C16; border-radius: 5px; background: #2A2312; color: #F6D58A; font-size: 12px; }
  .sect { display: flex; flex-direction: column; gap: 4px; }
  .sh { display: flex; align-items: center; gap: 6px; }
  .sh span { color: #8A96A3; font-size: 12px; }
  .sh .imp { margin-left: auto; }
  .row { display: grid; grid-template-columns: 46px minmax(0, 1fr) auto; grid-template-rows: auto auto; column-gap: 8px; padding: 5px 6px; border-radius: 5px; background: #1E2328; }
  .row > :global(.pv), .nopv { grid-column: 1; grid-row: 1 / span 2; align-self: center; }
  .nm { grid-column: 2; font-weight: 600; min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .meta { grid-column: 2; grid-row: 2; font-size: 12px; color: #8A96A3; }
  .btns { grid-column: 3; grid-row: 1 / span 2; display: flex; align-items: center; gap: 4px; }
  .none { margin: 0; font-size: 12px; color: #8A96A3; }
  .search { flex-direction: row; align-items: center; gap: 8px; margin-top: 4px; }
  .search .txt { flex: 1 1 auto; }
  .found { flex: none; font-size: 12px; color: #8A96A3; }
  .tog { width: 100%; padding: 2px 0; border: 0; background: none; color: inherit; font: inherit; text-align: left; cursor: pointer; }
  .tog:disabled { cursor: default; }
  .tog b { font-weight: 600; }
  .chev { width: 10px; color: #8A96A3; font-size: 11px; }
  .own .tog b { color: #E8F4FF; }
  .row.refused { opacity: 0.55; }
  .row.refused .why { color: #F0C27B; white-space: normal; }
  .gh { display: flex; align-items: baseline; gap: 6px; margin-top: 6px; padding: 0 2px; }
  .gh b { font-size: 12px; font-weight: 600; letter-spacing: 0.04em; text-transform: uppercase; color: #CCD3DA; }
  .gh span { font-size: 12px; color: #8A96A3; min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .nm i { font-style: normal; font-weight: 400; font-size: 12px; color: #7FC4B8; margin-left: 4px; }
  .meta { min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
</style>
