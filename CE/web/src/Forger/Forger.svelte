<script>
  // Forger: one component, designed on the editor's own surface (Modus Operandi plan, step 11).
  //
  // The surface, its Display dock (with the Animation tab) and the properties panel are CONspire's,
  // given Forger's host (CE_Application/forgerHost.js): Forger's one document, its own undo history
  // and its file actions. What is not here stays in CONspire: panels and their selection, updating
  // other copies of a component, scene timelines and scripting.
  import { onMount } from 'svelte';
  import { get } from 'svelte/store';
  import CustomDesignSurfaceEditor from '../CE_Application/sections/CustomDesignSurfaceEditor.svelte';
  import PropertiesPanel from '../CE_Application/panels/PropertiesPanel.svelte';
  import ErrorBoundary from '../CE_Application/components/ErrorBoundary.svelte';
  import ScriptNotifications from '../CE_Application/layout/ScriptNotifications.svelte';
  import { createForgerHost, provideForgerHost } from '../CE_Application/forgerHost.js';
  import { initHistory, undo, redo, flushHistory } from '../CE_Application/stores/history.js';
  import { notify } from '../CE_Application/stores/scriptUi.js';
  import { CUSTOM_COMPONENT_STARTERS } from '../CE_Application/utils/customComponentFactory.js';
  import { loadComponentLibraryFolder } from '../CE_Application/stores/componentLibraryFolder.js';
  import { renderFilmstrip, savePictureFile } from '../CE_Application/stores/pictureExport.js';
  import { canvasPngBytes } from '../CE_Application/utils/domPicture.js';
  import { pngWithDensity } from '../CE_Application/utils/pngEncode.js';
  import { isTextEntryTarget } from '../CE_Application/utils/textEntry.js';
  import { MIN_PROPERTIES_PANEL_WIDTH } from '../CE_Application/utils/propertiesPanelWidth.js';
  import {
    componentFileName, componentFileText, componentPackage, forgerControl, forgerDocument, forgerFile,
    forgerModified, markSavedTo, newComponent, openComponentText, saveToLibrary,
  } from './forgerDocument.js';
  import {
    askDiscard, onCloseRequested, openComponentFile, saveComponentFile, saveComponentFileAs,
    saveComponentToLibraryFolder, setWindowTitle,
  } from './bridge.js';

  provideForgerHost(createForgerHost({ files: { exportComponent: () => saveLibrary() } }));
  initHistory();

  const BLANK = { id: 'starter.blankCanvas', label: 'Blank canvas', group: 'Start', summary: 'An empty artboard to draw on.' };
  const starters = [BLANK, ...CUSTOM_COMPONENT_STARTERS];

  let newMenuOpen = $state(false);
  let filmstripOpen = $state(false);
  let frames = $state(64);
  let orientation = $state('vertical');
  let busy = $state(false);
  // The name and version it is saved under: the component's own name until the person types one.
  let typedName = $state('');
  let name = $derived(typedName || $forgerDocument?.name || 'Custom Component');
  // The name field is not part of the document, so a changed name counts as unsaved on its own.
  let savedName = $state('');
  let modified = $derived($forgerModified || (typedName !== '' && typedName !== (savedName || $forgerDocument?.name || '')));

  $effect(() => {
    const where = $forgerFile.filePath ? ` (${$forgerFile.filePath.split(/[\\/]/).at(-1)})` : '';
    setWindowTitle(`${modified ? '* ' : ''}${name}${where} - Forger`);
  });

  async function mayReplace() {
    flushHistory();
    if (!modified) return true;
    return askDiscard(name);
  }

  async function makeNew(starterId) {
    newMenuOpen = false;
    if (!(await mayReplace())) return;
    newComponent(starterId);
    typedName = ''; savedName = '';
  }

  async function open() {
    if (!(await mayReplace())) return;
    const result = await openComponentFile();
    if (!result?.ok) {
      if (!result?.cancelled) notify(`That file could not be read${result?.filePath ? `: ${result.filePath}` : ''}.`, { kind: 'warn' });
      return;
    }
    const opened = openComponentText(result.text, result.filePath ?? '');
    if (!opened.ok) { notify(`That is not a component file. ${opened.error}`, { kind: 'warn' }); return; }
    typedName = ''; savedName = '';
    notify(`Opened ${opened.document.name}.`);
  }

  async function save({ as = false } = {}) {
    if (busy) return;   // one save at a time: the replies carry no request id
    flushHistory();
    const pkg = componentPackage({ name, version: $forgerFile.version });
    if (!pkg) return;
    const text = componentFileText(pkg.envelope);
    busy = true;
    try {
      const result = !as && $forgerFile.filePath
        ? await saveComponentFile($forgerFile.filePath, text)
        : await saveComponentFileAs(componentFileName(pkg.metadata), text);
      if (result?.ok) {
        markSavedTo(result.filePath, pkg.metadata.version);
        savedName = pkg.metadata.name;
        notify(result.downloaded ? `${pkg.metadata.name} downloaded.` : `Saved ${pkg.metadata.name} to ${result.filePath}.`);
      } else if (!result?.cancelled) {
        notify(`${pkg.metadata.name} could not be saved${result?.filePath ? ` to ${result.filePath}` : ''}.`, { kind: 'error', duration: 0 });
      }
    } finally {
      busy = false;
    }
  }

  async function saveLibrary() {
    if (busy) return;
    flushHistory();
    const saved = saveToLibrary({ name, version: $forgerFile.version });
    if (!saved.ok) { notify(saved.error, { kind: 'warn' }); return; }
    const written = await saveComponentToLibraryFolder(saved.fileName, componentFileText(saved.envelope));
    const version = saved.entry.version;
    const bumped = saved.bumped ? ` The library held that version already, so this is ${version}.` : '';
    notify(written?.ok
      ? `Saved ${saved.entry.name} ${version} to the component library. Panels that use it keep their copy until you update them in CONspire.${bumped}`
      : `Saved ${saved.entry.name} ${version} to Forger's library, but not to the library folder CONspire reads.${bumped}`,
    written?.ok ? undefined : { kind: 'warn', duration: 0 });
  }

  async function exportFilmstrip() {
    const control = get(forgerControl);
    if (!control) return;
    filmstripOpen = false;
    busy = true;
    try {
      const rendered = await renderFilmstrip(control, { frames: Math.max(2, Math.min(256, Math.round(Number(frames) || 64))), orientation });
      if (!rendered.ok) { notify(rendered.reason, { kind: 'warn' }); return; }
      const bytes = pngWithDensity(await canvasPngBytes(rendered.canvas), 1);
      const result = await savePictureFile(`${name} - ${rendered.frameCount} frames.png`, bytes);
      if (result?.ok) notify(`Filmstrip of ${rendered.frameCount} frames saved${result.downloaded ? '' : ` to ${result.filePath}`}.`);
      else if (!result?.cancelled) notify('The filmstrip could not be written.', { kind: 'error', duration: 0 });
    } finally {
      busy = false;
    }
  }

  function onKeyDown(event) {
    const mod = event.ctrlKey || event.metaKey;
    if (!mod) return;
    const key = event.key.toLowerCase();
    if (key === 's') { event.preventDefault(); if (event.shiftKey) save({ as: true }); else save(); return; }
    if (key === 'o') { event.preventDefault(); open(); return; }
    if (key === 'n') { event.preventDefault(); newMenuOpen = true; return; }
    if (isTextEntryTarget(event.target)) return;
    if (key === 'z' && !event.shiftKey) { event.preventDefault(); undo(); return; }
    if (key === 'y' || (key === 'z' && event.shiftKey)) { event.preventDefault(); redo(); }
  }

  onMount(() => {
    if (!get(forgerDocument)) newComponent('starter.blankCanvas');
    loadComponentLibraryFolder().then(({ added }) => {
      if (added) notify(`${added} component${added === 1 ? '' : 's'} from the library folder added to the library.`);
    });
    const offClose = onCloseRequested(async () => {
      flushHistory();
      return !modified || askDiscard(name);
    });
    // Every text field selects what it holds when it is clicked into, so typing replaces it.
    const selectOnFocus = (event) => {
      if (event.target?.tagName === 'INPUT' && (event.target.type === 'text' || event.target.type === 'number')) event.target.select();
    };
    document.addEventListener('focusin', selectOnFocus);
    return () => { offClose(); document.removeEventListener('focusin', selectOnFocus); };
  });
</script>

<svelte:window onkeydown={onKeyDown} />

<div class="forger">
  <header class="bar">
    <strong class="brand">Forger</strong>
    <div class="group">
      <div class="menu-anchor">
        <button type="button" onclick={() => { newMenuOpen = !newMenuOpen; filmstripOpen = false; }} title="A new component, from a starter (Ctrl+N)" data-forger="new">New</button>
        {#if newMenuOpen}
          <div class="menu" role="menu" data-forger="new-menu">
            {#each starters as starter (starter.id)}
              <button type="button" role="menuitem" onclick={() => makeNew(starter.id)} title={starter.summary} data-starter={starter.id}>
                <span>{starter.label}</span><em>{starter.group}</em>
              </button>
            {/each}
          </div>
        {/if}
      </div>
      <button type="button" onclick={open} title="Open a component file (Ctrl+O)" data-forger="open">Open…</button>
      <button type="button" onclick={() => save()} disabled={busy} title="Save to its file (Ctrl+S)" data-forger="save">Save</button>
      <button type="button" onclick={() => save({ as: true })} disabled={busy} title="Save to a new file (Ctrl+Shift+S)" data-forger="save-as">Save As…</button>
      <button type="button" onclick={saveLibrary} disabled={busy} title="Save into the component library that CONspire reads. Panels keep their copies until you update them there." data-forger="save-library">Save to library</button>
      <div class="menu-anchor">
        <button type="button" onclick={() => { filmstripOpen = !filmstripOpen; newMenuOpen = false; }} disabled={busy} title="Export a PNG filmstrip of the component's values" data-forger="filmstrip">Export filmstrip…</button>
        {#if filmstripOpen}
          <div class="menu filmstrip" data-forger="filmstrip-panel">
            <p>One frame for each value, from the lowest to the highest. <b>Only what the value draws is in it:</b> hover, loops and text effects are left out.</p>
            <label>Frames <input type="number" min="2" max="256" bind:value={frames} /></label>
            <div class="toggle" role="group" aria-label="Frames run">
              <button type="button" class:on={orientation === 'vertical'} onclick={() => { orientation = 'vertical'; }}>Top to bottom</button>
              <button type="button" class:on={orientation === 'horizontal'} onclick={() => { orientation = 'horizontal'; }}>Left to right</button>
            </div>
            <button type="button" class="go" onclick={exportFilmstrip}>Export PNG…</button>
          </div>
        {/if}
      </div>
    </div>
    <div class="group">
      <button type="button" onclick={() => undo()} title="Undo (Ctrl+Z)">Undo</button>
      <button type="button" onclick={() => redo()} title="Redo (Ctrl+Shift+Z)">Redo</button>
    </div>
    <div class="doc">
      <label>Name <input type="text" value={name} oninput={(event) => { typedName = event.currentTarget.value; }} data-forger="name" /></label>
      <label>Version <input type="text" class="version" value={$forgerFile.version} onchange={(event) => forgerFile.update((file) => ({ ...file, version: event.currentTarget.value.trim() || '1.0.0' }))} /></label>
      <span class="state" class:modified={modified} data-forger="state">{modified ? 'Unsaved changes' : ($forgerFile.filePath ? 'Saved' : 'Not saved to a file')}</span>
    </div>
  </header>

  <main class="body">
    <section class="surface" aria-label="The component">
      {#if $forgerControl}
        <ErrorBoundary label="The design surface">
          <CustomDesignSurfaceEditor control={$forgerControl} />
        </ErrorBoundary>
      {/if}
    </section>
    <aside class="properties">
      <ErrorBoundary label="The properties panel">
        <PropertiesPanel width={MIN_PROPERTIES_PANEL_WIDTH} />
      </ErrorBoundary>
    </aside>
  </main>
  <ScriptNotifications />
</div>

<style>
  .forger { display: flex; flex-direction: column; height: 100%; background: #1e1e1e; color: #e0e0e0; }
  .bar {
    display: flex; align-items: center; gap: 14px; padding: 6px 10px; min-height: 40px;
    background: #252526; border-bottom: 1px solid #333; flex-wrap: wrap;
  }
  .brand { font-size: 14px; letter-spacing: 0.04em; color: #f0a030; }
  .group { display: flex; gap: 4px; align-items: center; }
  button {
    background: #333; color: #ddd; border: 1px solid #444; border-radius: 4px; padding: 4px 10px;
    font: inherit; cursor: pointer;
  }
  button:hover:not(:disabled) { background: #3d3d3d; border-color: #555; }
  button:disabled { opacity: 0.5; cursor: default; }
  .menu-anchor { position: relative; }
  .menu {
    position: absolute; top: calc(100% + 4px); left: 0; z-index: 50; min-width: 240px; max-height: 70vh;
    overflow: auto; background: #2a2a2a; border: 1px solid #444; border-radius: 6px; padding: 4px;
    display: flex; flex-direction: column; gap: 2px; box-shadow: 0 8px 24px rgba(0, 0, 0, 0.5);
  }
  .menu button { display: flex; justify-content: space-between; gap: 12px; text-align: left; border: 0; background: transparent; }
  .menu button:hover { background: #094771; }
  .menu em { color: #888; font-style: normal; font-size: 11px; }
  .filmstrip { width: 300px; padding: 10px; gap: 8px; }
  .filmstrip p { font-size: 12px; line-height: 1.4; color: #bbb; }
  .filmstrip label { display: flex; align-items: center; gap: 8px; }
  .filmstrip input { width: 70px; }
  .toggle { display: flex; gap: 2px; }
  .toggle button { flex: 1; justify-content: center; background: #333; border: 1px solid #444; }
  .toggle button.on { background: #094771; border-color: #1a6fb0; }
  .filmstrip .go { justify-content: center; background: #0e639c; border: 1px solid #1177bb; }
  .doc { display: flex; align-items: center; gap: 10px; margin-left: auto; }
  .doc label { display: flex; align-items: center; gap: 6px; color: #aaa; }
  input {
    background: #1a1a1a; color: #ddd; border: 1px solid #3a3a3a; border-radius: 4px; padding: 3px 6px; font: inherit;
  }
  .doc input { width: 180px; }
  .doc input.version { width: 70px; }
  .state { color: #8a8; font-size: 12px; }
  .state.modified { color: #e5b84b; }
  .body { flex: 1; min-height: 0; display: grid; grid-template-columns: 1fr 420px; }
  .surface { position: relative; min-width: 0; min-height: 0; overflow: hidden; display: flex; flex-direction: column; }
  .surface > :global(*) { flex: 1; min-height: 0; }
  .properties { border-left: 1px solid #333; min-height: 0; overflow: hidden; display: flex; flex-direction: column; }
</style>
