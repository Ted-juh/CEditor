<script>
  // Device Profile Designer V2 — the in-program GUI rebuilt to match dpd-mockup-v2.html.
  // Stage 1: shell (titlebar + nav rail + stage + footer) and the hero Parameters screen,
  // backed by the new-DPD data layer bundled into the app. Other screens are placeholders.
  import './dpd/dpdDesigner.css';
  import './dpd/dpdScreens.css';
  import DpdParametersScreen from './dpd/DpdParametersScreen.svelte';
  import DpdOverviewScreen from './dpd/DpdOverviewScreen.svelte';
  import DpdDeviceStructureScreen from './dpd/DpdDeviceStructureScreen.svelte';
  import DpdMessageShapesScreen from './dpd/DpdMessageShapesScreen.svelte';
  import DpdBulkDumpsScreen from './dpd/DpdBulkDumpsScreen.svelte';
  import DpdAdvancedScreen from './dpd/DpdAdvancedScreen.svelte';
  import DpdDiscoveryScreen from './dpd/DpdDiscoveryScreen.svelte';
  import DpdPresetsScreen from './dpd/DpdPresetsScreen.svelte';
  import DpdShareImpactScreen from './dpd/DpdShareImpactScreen.svelte';
  import DpdCaptureScreen from './dpd/DpdCaptureScreen.svelte';
  import DpdManualImportScreen from './dpd/DpdManualImportScreen.svelte';
  import dpdLibrary from '../generated/dpd/dpdLibrary.json';
  import dpdProfileMap from '../generated/dpdProfileMap.json';
  import { resolveParams, resolveModel } from '../generated/dpd/resolve.mjs';
  import { validateProfile } from '../generated/dpd/validate.mjs';
  import { buildLegacyProfile } from '../generated/dpd/emit-legacy-core.mjs';
  import { legacyToDpd } from '../generated/dpd/from-legacy-core.mjs';
  import { saveProfileSource, requestProfileSource, latestProfileSourceSave, profileSources, deviceProfiles } from '../stores/deviceProfiles.js';
  import { newProfileModel } from './dpd/dpdNewProfile.js';
  import { registerUnsavedEditor } from '../stores/unsavedEditors.js';
  import { familyLabel as familyLabelOf } from './dpd/dpdLabels.js';
  import { createDeviceProfileHistory, designerOwnsUndo } from './dpd/dpdHistory.js';
  import { untrack } from 'svelte';
  import { get } from 'svelte/store';

  import { modelToEmbed, preserveRecipeNames } from './dpd/saveEmbed.js';
  import { deepClone } from '../utils/deepClone.js';
  import { dumpSources, collectDump } from '../utils/captureDumpSource.js';
  import { isHostAvailable, triggerRawMidiAction } from '../bridge/bridge.js';
  import { deviceRoleMappings, latestMidiInputMessage } from '../stores/deviceProfiles.js';
  import { DEFAULT_DEVICE_ROLE } from '../stores/deviceConstants.js';
  import { cwarn } from '../stores/console.js';
  // `midiOut` sends one raw message ({ deviceRole, actionId, message, dryRun }) and is the app's
  // bridge unless a host page stands in for the synth (browser-checks/profileDesigner.entry.js).
  let { host, profileId = '', midiOut = null } = $props();

  // Map an engine profileId to a new-DPD model: direct id, or via the legacy->dpd backlink map.
  function resolveDpdId(pid) {
    if (!pid) return null;
    if (dpdLibrary[pid]) return pid;
    const backing = dpdProfileMap[pid];
    if (backing?.dpdSource && dpdLibrary[backing.dpdSource]) return backing.dpdSource;
    return null;
  }

  // Editable working copy of the model, reset whenever the target profile changes. Seeded from the
  // bundled library; if the engine's saved profile carries an embedded dpdModel (from a prior save),
  // that edited source is adopted instead (see the effect below).
  let model = $state(null);
  let loadedFor = '__none__';
  let appliedSavedFor = null;
  let openingModelJson = null;
  // Whether the model was converted from the profile on opening (dpd/saveEmbed.js).
  let convertedOpening = false;
  $effect(() => {
    const pid = profileId;
    if (pid === loadedFor) return;
    loadedFor = pid;
    appliedSavedFor = null;
    saveStatus = '';
    const id = resolveDpdId(pid);
    // A profile made with File → New Device Profile has no model in the library: it starts as one
    // of its own (dpd/dpdNewProfile.js). One made to discover a device opens on Detect devices.
    const draft = id ? null : untrack(() => get(deviceProfiles).find((entry) => String(entry?.id ?? '') === String(pid)));
    const opening = id ? deepClone(dpdLibrary[id])
      : (draft?.localDraft && !draft.discover ? newProfileModel(dpdLibrary, { id: pid, name: draft.name }) : null);
    openingModelJson = opening ? JSON.stringify(opening) : null;
    convertedOpening = false;
    model = opening;
    if (pid) requestProfileSource(pid); // ask the engine for the saved source (no-op without the bridge)
  });

  // When the engine returns a saved source that embeds a dpdModel, adopt it once (round-trips edits).
  // A profile with none, generated from its maker's document (tools/profiles), is converted into its
  // DPD model here (generated/dpd/from-legacy-core.mjs): emitting that model gives the profile back,
  // which CE/web/test/dpdConvertedModels.test.js proves for every one, so nothing converted is stored
  // and the profile stays the one source. The hand-made models' ids stay theirs.
  $effect(() => {
    const pid = profileId;
    const entry = $profileSources?.[pid];
    if (!entry?.source || appliedSavedFor === pid) return;
    appliedSavedFor = pid;
    // The bridge may answer well after the bundled model is already editable. Never replace a
    // draft the user has changed while that request was in flight.
    const currentJson = model ? JSON.stringify(untrack(() => plain)) : null;
    if (currentJson !== openingModelJson) return;
    try {
      const parsed = JSON.parse(entry.source);
      if (parsed?.dpdModel?.scopes) {
        // A different document arriving late, not an edit — see startsNewDocument().
        untrack(() => designerHistory?.startsNewDocument());
        model = deepClone(parsed.dpdModel);
        convertedOpening = false;
      } else if (!model && parsed?.parameters && !parsed.dpdSource) {
        const { model: converted } = legacyToDpd(parsed, { handMade: new Set(Object.keys(dpdLibrary)) });
        if (converted) {
          untrack(() => designerHistory?.startsNewDocument());
          openingModelJson = JSON.stringify(converted);
          convertedOpening = true;
          model = converted;
        }
      }
    } catch { /* keep the bundled model */ }
  });

  // --- Undo/redo ------------------------------------------------------------
  // Two of the five workspaces could not undo anything, this being one of them:
  // the screens edit `model` in place and stores/history.js only knew about
  // panels and components. The designer registers itself as a history context
  // instead — the decisions behind that live in dpd/dpdHistory.js, because a
  // .svelte file is compiled to its SSR form in the test run and no $effect in
  // here would ever run under `node --test`.

  let rootEl = $state(null);
  // Is the user's pointer or keyboard focus inside the designer? Only
  // load-bearing in the split shape (a panel tab with a designer companion),
  // where the panel keeps Ctrl+Z until the user reaches over. Deliberately a
  // plain `let` and not `$state`: nothing renders from it, and history calls
  // `isActive()` from inside other components' effects, where a reactive read
  // would hang a stray dependency on them.
  let focusWithin = false;
  let dirty = $state(false);
  // A designer opened with no profile can still adopt a discovered device, so it
  // needs a stack too — and a key of its own, or it would share one with
  // whichever profile opens next.
  let historyId = $derived(profileId || '(unassigned)');
  // $state so the observing effect below re-runs the moment this exists: on the
  // very first flush the registration would otherwise land after the first model
  // and the opening state would never reach history, costing the user their
  // first edit.
  let designerHistory = $state(null);

  $effect(() => {
    const id = historyId;
    // untrack, and this matters: registering re-baselines, which calls straight
    // back into the snapshot callback and reads the model. Left tracked, this
    // effect would depend on every field of the profile and re-run on every
    // keystroke — and re-registering DROPS the context's undo stack, so each
    // edit would wipe the history it had just made.
    const history = untrack(() => createDeviceProfileHistory({
      id,
      history: host.history,
      isActive: () => designerOwnsUndo({ activeTab: host.activeTab, profileId, focusWithin }),
      // History hands back the object it stored, and the screens edit what they
      // are given in place, so this has to be a copy or the next edit would
      // rewrite the undo entry it came from.
      applyModel: (snapshot) => { model = deepClone(snapshot); },
    }));
    designerHistory = history;
    return () => history.dispose();
  });

  $effect(() => {
    const history = designerHistory;
    // The deep read IS the subscription: `plain` walks every leaf, which is what
    // makes this effect run again when a screen edits one five levels down. It is
    // the one copy per edit that resolution and validation read too, and the one
    // history would have had to make anyway to compare two states.
    const snapshot = plain;
    if (!history) return;
    untrack(() => { dirty = history.observe(snapshot); });
  });

  $effect(() => {
    if (typeof document === 'undefined') return;
    // Capture phase, on the document: a click inside the designer has to be seen
    // even when the thing clicked stops the event, and a click anywhere else has
    // to hand undo back to the panel.
    const track = (event) => {
      const target = event.target;
      const nextFocusWithin = rootEl != null && target instanceof Node && rootEl.contains(target);
      if (nextFocusWithin === focusWithin) return;
      focusWithin = nextFocusWithin;
      designerHistory?.focusChanged();
    };
    document.addEventListener('pointerdown', track, true);
    document.addEventListener('focusin', track, true);
    return () => {
      document.removeEventListener('pointerdown', track, true);
      document.removeEventListener('focusin', track, true);
    };
  });

  // Unsaved changes here are not in any document store, so closing the tab and quitting the
  // program ask this editor (stores/unsavedEditors.js, stores/quitGuard.js).
  $effect(() => registerUnsavedEditor({
    kind: 'deviceProfile',
    get profileId() { return profileId; },
    name: () => model?.label ?? profileId ?? 'Device profile',
    isDirty: () => dirty,
    canSave: () => !!model && !!profileId,
    whyNot: () => (model ? 'no profile to save it to' : 'nothing to save yet'),
    save: () => save(),
  }));

  // One plain copy of the model per change, which everything below reads instead of the live proxy.
  // It is the deep read that makes them follow an edit five levels down. Not $state.snapshot: that
  // calls structuredClone on every string and number, and a KRONOS drum kit's model, copied three
  // times over on opening (history, resolution, the opening state), cost 2 of its 8 seconds; and
  // resolving through the proxy rather than a copy cost 1.3 more. Nothing may write to it: history
  // keeps it, and `merged` is it when the model inherits nothing.
  let plain = $derived(model ? deepClone(model) : null);
  let resolved = $derived(plain ? resolveParams(plain) : []);
  let validation = $derived(plain ? validateProfile(plain) : { ok: true, errors: [] });
  let merged = $derived(plain ? resolveModel(plain, dpdLibrary) : null);

  // --- Save: resolve the new-schema model -> legacy engine profile -> persist via the bridge. ---
  let saveStatus = $state('');
  let pendingSave = null;
  let saveSequence = 0;
  function save() {
    if (!model || !profileId) return;
    saveStatus = 'saving';
    try {
      // $state.snapshot -> a plain (non-proxy) deep copy; the resolver/clone can't handle the $state proxy.
      const plain = $state.snapshot(model);
      const merged = resolveModel(plain, dpdLibrary);
      const legacy = buildLegacyProfile(merged, { legacyId: profileId, embedDpdModel: modelToEmbed({ converted: convertedOpening, openingJson: openingModelJson, model: plain }) });
      const source = $profileSources?.[profileId]?.source;
      if (source) preserveRecipeNames(legacy, JSON.parse(source));
      const requestId = `profile_save_${profileId}_${++saveSequence}`;
      pendingSave = { requestId, model: deepClone(plain) };
      saveProfileSource(profileId, JSON.stringify(legacy, null, 2), requestId);
    } catch (e) {
      saveStatus = 'error: ' + (e?.message ?? 'build failed');
    }
  }
  $effect(() => {
    const s = $latestProfileSourceSave;
    if (!s || s.profileId !== profileId || !pendingSave || s.requestId !== pendingSave.requestId) return;
    saveStatus = s.running ? 'saving…' : s.ok ? 'Saved ✓' : ('error: ' + (s.error ?? 'save failed'));
    // The engine confirmed it, so this state is the one on disk: undoing back to
    // it must stop claiming unsaved changes.
    if (!s.running && s.ok) {
      const savedModel = pendingSave.model;
      pendingSave = null;
      untrack(() => designerHistory?.noteSaved(savedModel));
      dirty = untrack(() => designerHistory?.isDirty() ?? false);
    } else if (!s.running) {
      pendingSave = null;
    }
  });

  let activeScreen = $state('params');

  // --- Capture's dump source: the profile's own dumps, asked for on its device role's port. ---
  // The role is the one this profile is mapped to on the MIDI tab (its port, its device id); a
  // profile mapped to none asks on the main synth's. Worked out only while Capture is showing: a
  // FANTOM has 441 dumps and nobody else needs them.
  let sendRaw = $derived(midiOut ?? (isHostAvailable() ? triggerRawMidiAction : null));
  let captureRole = $derived(Object.entries($deviceRoleMappings ?? {})
    .find(([, mapping]) => mapping?.profileId === profileId)?.[0] ?? DEFAULT_DEVICE_ROLE);
  // The channel the role's synth is set to: a controller learned on it needs no channel of its own.
  let captureChannel = $derived(Number($deviceRoleMappings?.[captureRole]?.variables?.channel) || 1);
  // The device ID the role's synth is set to, when the MIDI tab gives it one.
  let captureDeviceId = $derived(Number.isInteger(Number($deviceRoleMappings?.[captureRole]?.variables?.deviceId)) && $deviceRoleMappings?.[captureRole]?.variables?.deviceId != null
    ? Number($deviceRoleMappings[captureRole].variables.deviceId) : null);
  let captureDumps = $derived(activeScreen === 'capture' && merged
    ? dumpSources(merged, { variables: $deviceRoleMappings?.[captureRole]?.variables }) : []);
  function sendCaptureRequest(hex) {
    // The bridge answers only when it could not send ({ status }), and says nothing when it did.
    const refused = sendRaw?.({ deviceRole: captureRole, actionId: 'capture_dump_request', message: hex, dryRun: false });
    return !!sendRaw && !refused?.status;
  }
  function requestCaptureDump(dumpId) {
    const source = captureDumps.find((d) => d.id === dumpId);
    if (!source) return Promise.resolve(null);
    return collectDump(source, { send: sendCaptureRequest, inbound: latestMidiInputMessage, role: captureRole, log: cwarn });
  }

  // Export the new-DPD model as a portable JSON file.
  function exportProfile() {
    if (!model) return;
    const blob = new Blob([JSON.stringify($state.snapshot(model), null, 2)], { type: 'application/json' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = `${model.id ?? 'profile'}.json`;
    document.body.appendChild(a);
    a.click();
    a.remove();
    URL.revokeObjectURL(url);
  }

  let paramCount = $derived(resolved.length);
  // The Parameters screen's rows: a repeated block's parameters once (685 for a JD-Xi's 6,199).
  let rowCount = $derived(resolved.filter((p) => p.instance === 0).length);
  let dumpCount = $derived(model?.dumps?.length ?? 0);
  let familyLabel = $derived(familyLabelOf(model));

  let nav = $derived([
    { group: 'Profile', items: [
      { id: 'detect', icon: '◉', label: 'Detect devices' },
      { id: 'manual', icon: '❏', label: 'From the manual' },
      { id: 'overview', icon: '◉', label: 'Overview' },
      { id: 'params', icon: '▦', label: 'Parameters', count: rowCount },
      { id: 'capture', icon: '◎', label: 'Capture' },
      { id: 'dumps', icon: '⬓', label: 'Bulk dumps', count: dumpCount || undefined },
      { id: 'device', icon: '⚙', label: 'Device structure' },
      { id: 'messages', icon: '⬡', label: 'Message shapes', count: merged?.messageShapes?.length || undefined },
      { id: 'packing', icon: '◆', label: 'Packing Studio' },
      { id: 'advanced', icon: '⌬', label: 'Advanced' },
    ] },
    { group: 'Library', items: [
      { id: 'share', icon: '↗', label: 'Share & impact' },
      { id: 'import', icon: '⇪', label: 'Import result' },
      { id: 'presets', icon: '◈', label: 'Presets' },
      { id: 'assign', icon: '⊞', label: 'Assignable list', count: paramCount },
    ] },
  ]);

  const realScreens = new Set(['detect', 'manual', 'params', 'overview', 'device', 'messages', 'dumps', 'advanced', 'presets', 'share', 'capture']);

  // Adopt a model discovered via MIDI-CI (or any source) into the editable working copy.
  // Deliberately NOT flagged as a new document: this replaces the contents of the
  // profile already open rather than opening another one, so it stays undoable —
  // picking the wrong device off a scan is exactly the mistake Ctrl+Z is for.
  // `stay`: keep the screen that adopted it (the manual importer shows what came through first).
  function adoptModel(m, { stay = false } = {}) {
    if (!m) return;
    model = m;
    appliedSavedFor = profileId; // don't let the saved-source effect clobber the adopted model
    if (!stay) activeScreen = 'params';
  }
</script>

<div class="dpd-app" bind:this={rootEl}>
  <!-- Plain header — this is a tab inside CONspire, not an app of its own.
       (The mockup's fake macOS traffic lights + wordmark shipped here once.) -->
  <div class="titlebar">
    <div class="crumb">Interrogator (device profiles) · <b>{model?.label ?? profileId ?? 'No profile'}</b></div>
    <div class="spacer"></div>
    {#if model}
      <div class="device-chip"><span class="led"></span>{model.label} · <b>v{model.version}</b></div>
    {/if}
  </div>

  <div class="body">
    <div class="side">
      <div class="profilecard">
        <div class="pn"><span class="led"></span>{model?.label ?? 'No profile selected'}</div>
        <div class="pm">{familyLabel} family · {paramCount} params · {dumpCount} dumps</div>
      </div>

      <!-- Only screens that exist are navigable — a nav item that answers
           "not built yet" is an advertisement for missing functionality. -->
      {#each nav as section (section.group)}
        <div class="treelbl">{section.group}</div>
        {#each section.items.filter((item) => realScreens.has(item.id)) as item (item.id)}
          <div
            class={['tnode', activeScreen === item.id && 'active']}
            data-tour="dpd-{item.id}"
            role="button" tabindex="0"
            onclick={() => activeScreen = item.id}
            onkeydown={(e) => (e.key === 'Enter' || e.key === ' ') && (activeScreen = item.id)}
          >
            <span class="ti">{item.icon}</span> {item.label}
            {#if item.count != null}<span class="ct">{item.count}</span>{/if}
          </div>
        {/each}
      {/each}

      <div class="addprofile">Drag any parameter onto a component to auto-assign it — enums fill comboboxes, ranges set min/max.</div>
    </div>

    <div class="stage">
      {#if !model}
        <!-- With no model yet, a profile starts from a device (Detect devices) or its manual. -->
        <div class={['screen', activeScreen !== 'manual' && 'active']}>
          <DpdDiscoveryScreen onPick={adoptModel} />
        </div>
      {:else}
        <!-- Real screens — always mounted; visibility via .active per project tab convention -->
        <div class={['screen', activeScreen === 'detect' && 'active']}>
          <DpdDiscoveryScreen onPick={adoptModel} />
        </div>
        <div class={['screen', activeScreen === 'params' && 'active']}>
          <DpdParametersScreen {model} {resolved} {validation} shown={activeScreen === 'params'} />
        </div>
        <div class={['screen', activeScreen === 'overview' && 'active']}>
          <DpdOverviewScreen {model} {merged} shown={activeScreen === 'overview'} />
        </div>
        <div class={['screen', activeScreen === 'device' && 'active']}>
          <DpdDeviceStructureScreen {model} {merged} shown={activeScreen === 'device'} />
        </div>
        <div class={['screen', activeScreen === 'messages' && 'active']}>
          <DpdMessageShapesScreen {merged} />
        </div>
        <div class={['screen', activeScreen === 'dumps' && 'active']}>
          <DpdBulkDumpsScreen {model} {merged} shown={activeScreen === 'dumps'} />
        </div>
        <div class={['screen', activeScreen === 'advanced' && 'active']}>
          <DpdAdvancedScreen {model} {profileId} active={activeScreen === 'advanced'} onApplyModel={(m) => { model = m; appliedSavedFor = profileId; }} />
        </div>
        <div class={['screen', activeScreen === 'presets' && 'active']}>
          <DpdPresetsScreen {model} {merged} {profileId} shown={activeScreen === 'presets'} />
        </div>
        <div class={['screen', activeScreen === 'share' && 'active']}>
          <DpdShareImpactScreen panels={host.panels ?? []} {model} {merged} {profileId} shown={activeScreen === 'share'} />
        </div>
        <div class={['screen', activeScreen === 'capture' && 'active']}>
          <DpdCaptureScreen {host} {model} {merged} {profileId} role={captureRole} deviceChannel={captureChannel}
            deviceId={captureDeviceId} sendRequest={sendRaw ? sendCaptureRequest : null}
            dumps={captureDumps} requestDump={requestCaptureDump}
            deviceDumps={!!sendRaw && captureDumps.length > 0} />
        </div>

      {/if}
      <!-- Outside the branch above: the manual under review stays open when it starts the model. -->
      <div class={['screen', activeScreen === 'manual' && 'active']}>
        <DpdManualImportScreen {model} {merged} shown={activeScreen === 'manual'} onAdopt={adoptModel} onVerify={() => (activeScreen = 'capture')} />
      </div>
    </div>
  </div>

  {#if model}
    <div class="stagefoot">
      <!-- The dirty mark is the visible half of the undo wiring: history knows
           which state was last saved, so undoing back to it clears this again
           instead of leaving it stuck on. -->
      <div class="ft">Editing the profile for <b>{model.id}</b>{#if dirty} · <b>unsaved changes</b>{/if}{#if saveStatus} · <b style="color:var(--accent)">{saveStatus}</b>{/if}</div>
      <button class="btn" data-tour="dpd-save" onclick={() => save()}>Save to engine</button>
      <button class="btn primary" onclick={() => exportProfile()}>Export portable profile ⇩</button>
    </div>
  {/if}
</div>
