<script>
  // Interrogator: the Device Profile Designer as a program of its own (Modus Operandi plan, step 9),
  // with the MIDI monitor and the simulated synth, and no panel editor. The program behind it
  // (CE/interrogator/src/Main.cpp) answers the same device events as CONspire, and saves profiles in
  // the folder every program shares, so a profile saved here is listed by CONspire and INFOrmant.
  import { onMount } from 'svelte';
  import { get } from 'svelte/store';
  import DeviceProfileDesignerV2 from '../CE_Application/editor/DeviceProfileDesignerV2.svelte';
  import MidiMonitorTab from '../CE_Application/components/MidiMonitorTab.svelte';
  import * as historyService from '../CE_Application/stores/history.js';
  import { DPD_HISTORY_KIND } from '../CE_Application/editor/dpd/dpdHistory.js';
  import {
    deviceProfiles, midiInputs, midiDestinations, deviceRoleMappings, latestProfileSourceSave,
    refreshDeviceProfiles, createDeviceProfileDraft, importDeviceProfile, mapDeviceRole,
  } from '../CE_Application/stores/deviceProfiles.js';
  import { DEFAULT_DEVICE_ROLE } from '../CE_Application/stores/deviceConstants.js';
  import { hostBackend, hostInitialisationData, isHostAvailable } from '../shared/hostBridge.js';
  import { profileChoices, newProfileId } from './profileList.js';

  const role = DEFAULT_DEVICE_ROLE;
  const start = hostInitialisationData();
  const profilesFolder = String(start.profilesFolder ?? '');

  let profileId = $state('');
  let search = $state('');
  let view = $state('designer');
  let naming = $state(false);
  let newName = $state('');
  let inputId = $state('');
  let outputId = $state('simulatedDevice');
  let mapError = $state('');

  let choices = $derived(profileChoices($deviceProfiles, search));

  // The Designer asks its host for what the editor used to hand it: undo, which tab is in front, the
  // panels a change would touch (none here) and where captured messages are kept (nowhere here).
  const designerHost = {
    history: historyService,
    get activeTab() { return { type: DPD_HISTORY_KIND, id: profileId }; },
    panels: [],
    captureSource: null,
    saveCaptureSession() {},
  };

  function portOf(list, id) {
    return (list ?? []).find((port) => String(port?.id ?? '') === String(id ?? '')) ?? null;
  }

  // The synth on the role: the profile open, answered by the output and heard on the input chosen.
  // The simulated synth answers on its own, so it needs no input.
  function connect() {
    mapError = '';
    if (!profileId || !isHostAvailable()) return;
    const saved = ($deviceProfiles ?? []).some((entry) => entry?.id === profileId && !entry.localDraft);
    if (!saved) return; // a new profile reaches the synth once it is saved
    const midiDestination = portOf($midiDestinations, outputId) ?? { type: 'previewOnly', id: '', name: 'Preview only' };
    const midiInput = portOf($midiInputs, inputId) ?? { type: 'none', id: '', name: 'None' };
    mapDeviceRole(role, profileId, { midiDestination, midiInput });
  }

  function open(id) {
    profileId = id;
    connect();
  }

  function startNew() {
    naming = true;
    newName = '';
  }

  function createNew() {
    const name = newName.trim() || 'Untitled Device Profile';
    const id = newProfileId(name, ($deviceProfiles ?? []).map((entry) => entry?.id));
    createDeviceProfileDraft({ id, name });
    naming = false;
    profileId = id;
    view = 'designer';
  }

  function revealFolder() {
    if (isHostAvailable()) hostBackend().emitEvent('revealProfilesFolder', {});
  }

  // Once a profile is saved the service knows it, and the synth can be connected to it.
  $effect(() => {
    const save = $latestProfileSourceSave;
    if (save?.ok === true && String(save.profileId ?? '') === profileId) queueMicrotask(connect);
  });

  // The service's mapping errors come back on the role's mapping answer.
  onMount(() => {
    refreshDeviceProfiles();
    if (!isHostAvailable()) return undefined;
    const token = hostBackend().addEventListener('deviceRoleMappingSet', (payload) => {
      mapError = payload?.ok === false ? String(payload.error ?? 'could not connect') : '';
    });
    // Coming back to the window: a profile another program saved shows up.
    const refresh = () => { if (document.visibilityState === 'visible') refreshDeviceProfiles(); };
    document.addEventListener('visibilitychange', refresh);
    return () => {
      hostBackend().removeEventListener(token);
      document.removeEventListener('visibilitychange', refresh);
    };
  });

  function onKeydown(event) {
    const target = event.target;
    if (target?.closest?.('input, textarea, select, [contenteditable="true"]')) return;
    const mod = event.ctrlKey || event.metaKey;
    if (!mod) return;
    const key = event.key.toLowerCase();
    if (key === 'z' && !event.shiftKey) { event.preventDefault(); historyService.undo(); }
    else if (key === 'y' || (key === 'z' && event.shiftKey)) { event.preventDefault(); historyService.redo(); }
  }

  const selectAll = (event) => event.currentTarget.select();
</script>

<svelte:window onkeydown={onKeydown} />

<div class="interrogator">
  <aside class="side">
    <div class="brand">Interrogator</div>
    <div class="actions">
      <button onclick={startNew}>New profile</button>
      <button onclick={() => importDeviceProfile()} title="Copy a profile file into your profiles">Import…</button>
    </div>
    {#if naming}
      <form class="naming" onsubmit={(e) => { e.preventDefault(); createNew(); }}>
        <!-- svelte-ignore a11y_autofocus -->
        <input type="text" placeholder="Synth name" bind:value={newName} onfocus={selectAll} autofocus />
        <button type="submit">Create</button>
        <button type="button" onclick={() => (naming = false)}>Cancel</button>
      </form>
    {/if}
    <input class="search" type="text" placeholder="Search profiles" bind:value={search} onfocus={selectAll} />
    <div class="list" role="listbox" aria-label="Device profiles">
      {#each choices as entry (entry.id)}
        <button class={['row', entry.id === profileId && 'chosen']} role="option" aria-selected={entry.id === profileId}
                title={entry.id} onclick={() => open(entry.id)}>
          <span class="name">{entry.name}</span>
          <span class="maker">{entry.manufacturer}{entry.localDraft ? ' · not saved' : ''}</span>
        </button>
      {:else}
        <div class="empty">{search ? 'No profile matches.' : 'No profiles yet.'}</div>
      {/each}
    </div>
    <div class="folder">
      <span title={profilesFolder}>Saved in {profilesFolder || 'your profiles folder'}</span>
      <button class="link" onclick={revealFolder}>Show folder</button>
    </div>
  </aside>

  <main class="main">
    <header class="bar">
      <div class="tabs" role="tablist">
        <button role="tab" aria-selected={view === 'designer'} class:active={view === 'designer'} onclick={() => (view = 'designer')}>Designer</button>
        <button role="tab" aria-selected={view === 'monitor'} class:active={view === 'monitor'} onclick={() => (view = 'monitor')}>Monitor</button>
      </div>
      <label>Synth on
        <select bind:value={outputId} onchange={connect}>
          {#each $midiDestinations as port (port.id + port.type)}
            <option value={port.id}>{port.name}</option>
          {/each}
        </select>
      </label>
      <label>Hear from
        <select bind:value={inputId} onchange={connect}>
          {#each $midiInputs as port (port.id + port.type)}
            <option value={port.id}>{port.name}</option>
          {/each}
        </select>
      </label>
      {#if mapError}<span class="problem">{mapError}</span>{/if}
    </header>

    <!-- Both stay mounted; the one not shown is hidden, so neither loses its state. -->
    <section class="page" class:shown={view === 'designer'}>
      {#if profileId}
        {#key profileId}
          <DeviceProfileDesignerV2 host={designerHost} {profileId} />
        {/key}
      {:else}
        <div class="welcome">
          <h2>Choose a profile, or make a new one</h2>
          <p>Profiles are saved in the folder every program shares, so CONspire and INFOrmant see them.
             Choose <b>Simulated synth</b> to try a profile without the hardware.</p>
        </div>
      {/if}
    </section>
    <section class="page" class:shown={view === 'monitor'}>
      <MidiMonitorTab />
    </section>
  </main>
</div>

<style>
  :global(html), :global(body) { margin: 0; height: 100%; background: #0c0e12; color: #e8ebf0;
    font-family: system-ui, 'Segoe UI', sans-serif; font-size: 13px; }
  :global(#app) { height: 100%; }
  .interrogator { display: flex; height: 100%; min-height: 0; }
  .side { width: 260px; flex: 0 0 260px; display: flex; flex-direction: column; gap: 8px; padding: 10px;
    background: #13161c; border-right: 1px solid #272d38; box-sizing: border-box; min-height: 0; }
  .brand { font-weight: 700; font-size: 15px; letter-spacing: .02em; color: #4dd6a0; }
  .actions { display: flex; gap: 6px; }
  button { background: #1c2129; color: #e8ebf0; border: 1px solid #333b48; border-radius: 6px; padding: 4px 10px;
    font: inherit; cursor: pointer; }
  button:hover { border-color: #4dd6a0; }
  .naming { display: flex; flex-wrap: wrap; gap: 6px; }
  input[type='text'], select { background: #0c0e12; color: #e8ebf0; border: 1px solid #333b48; border-radius: 6px;
    padding: 4px 8px; font: inherit; }
  .naming input { flex: 1 1 100%; }
  .list { flex: 1; overflow: auto; display: flex; flex-direction: column; min-height: 0; }
  .row { display: flex; flex-direction: column; align-items: flex-start; text-align: left; border: 0;
    border-radius: 4px; background: transparent; padding: 4px 6px; }
  .row:hover { background: #1c2129; }
  .row.chosen { background: #2a6b54; }
  .row .maker { color: #9aa3b2; font-size: 11px; }
  .empty { color: #5b6473; padding: 8px 4px; }
  .folder { display: flex; flex-direction: column; gap: 2px; color: #9aa3b2; font-size: 11px; overflow-wrap: anywhere; }
  .link { border: 0; background: none; color: #5a9bf0; padding: 0; text-align: left; }
  .main { flex: 1; display: flex; flex-direction: column; min-width: 0; min-height: 0; }
  .bar { display: flex; align-items: center; gap: 14px; padding: 6px 10px; border-bottom: 1px solid #272d38; background: #13161c; }
  .bar label { display: flex; align-items: center; gap: 6px; color: #9aa3b2; }
  .tabs { display: flex; gap: 4px; margin-right: 10px; }
  .tabs button.active { background: #2a6b54; border-color: #4dd6a0; }
  .problem { color: #e0635a; }
  .page { display: none; flex: 1; min-height: 0; }
  .page.shown { display: flex; flex-direction: column; }
  .page > :global(*) { flex: 1; min-height: 0; }
  .welcome { padding: 48px; color: #9aa3b2; max-width: 640px; }
  .welcome h2 { color: #e8ebf0; font-weight: 600; }
</style>
