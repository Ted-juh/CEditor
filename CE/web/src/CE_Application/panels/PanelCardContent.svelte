<script>
  import { onDestroy } from 'svelte';
  import { panels, activePanel, updatePanel, buildActivePanelVst3, openSettingsTab } from '../stores/panels.js';
  import { createPanel, makeGuid } from '../stores/panelModel.js';
  import { shortcutFromEvent, panicShortcutWarnings } from '../utils/panicLayout.js';
  import { deriveIdentity } from '../utils/exportIdentity.js';
  import { activateColorTarget } from '../stores/colorTarget.js';
  import { browseImage, onImageBrowsed, requestFileInfo, onFileInfo } from '../bridge/bridge.js';
  import NumberCell from '../properties/NumberCell.svelte';
  import PropertyScrub from '../properties/PropertyScrub.svelte';
  import PropertyCell from '../properties/PropertyCell.svelte';
  import PropertySection from '../properties/PropertySection.svelte';
  import Repeat from 'lucide-svelte/icons/repeat';
  import { panelLoopSummary, panelLoopLines, showNextLoop } from '../stores/loopBudgetStore.js';
  import PropertyToggle from '../properties/PropertyToggle.svelte';
  import PropertyColor from '../properties/PropertyColor.svelte';
  import LayerEffectsSection from './LayerEffectsSection.svelte';
  import MenuEditor from '../sections/MenuEditor.svelte';
  import { flatControls } from '../utils/containment.js';
  import { registeredActions } from '../scripting/panelRuntime.js';
  import PaintBucket from 'lucide-svelte/icons/paint-bucket';
  import Blend from 'lucide-svelte/icons/blend';
  import Image from 'lucide-svelte/icons/image';
  import BrickWall from 'lucide-svelte/icons/brick-wall';
  import ChevronUp from 'lucide-svelte/icons/chevron-up';
  import ChevronDown from 'lucide-svelte/icons/chevron-down';
  import IdCard from 'lucide-svelte/icons/id-card';
  import Power from 'lucide-svelte/icons/power';
  import Scaling from 'lucide-svelte/icons/scaling';
  import Ruler from 'lucide-svelte/icons/ruler';
  import Wifi from 'lucide-svelte/icons/wifi';
  import Info from 'lucide-svelte/icons/info';
  import Layers from 'lucide-svelte/icons/layers';
  import ArrowUpDown from 'lucide-svelte/icons/arrow-up-down';
  import Grid3x3 from 'lucide-svelte/icons/grid-3x3';
  import Grid2x2 from 'lucide-svelte/icons/grid-2x2';
  import Crosshair from 'lucide-svelte/icons/crosshair';
  import Package from 'lucide-svelte/icons/package';
  import KeyRound from 'lucide-svelte/icons/key-round';
  import Puzzle from 'lucide-svelte/icons/puzzle';
  import Cpu from 'lucide-svelte/icons/cpu';
  import Hammer from 'lucide-svelte/icons/hammer';
  import Scale from 'lucide-svelte/icons/scale';
  import ListMusic from 'lucide-svelte/icons/list-music';
  import Palette from 'lucide-svelte/icons/palette';
  import { DEFAULT_CONTROL_SET_ID, controlSetOptionLabel, getControlSet } from '../models/controlSets.js';
  import { requestControlSetApply } from '../stores/controlSets.js';
  import { availableControlSets, controlSetLibrary } from '../stores/controlSetLibrary.js';
  import { gradientToCSS } from '../utils/gradientCSS.js';
  import { formatFileSize, formatDate } from '../utils/formatting.js';
  import { validateScriptId } from '../utils/scriptIdValidation.js';
  import { collectPanelExportScripts } from '../scripting/scriptPanelExport.js';
  import { activeRun, buildRunning, clearHistory, clearRun, exportHistory, exportIdentityPrompt }
    from '../stores/exportRuns.js';
  import { canRevealFiles, revealFile } from '../bridge/revealFile.js';
  import { LICENCE_NOTICE, SIGNING_NOTICE, webNoticeText } from '../utils/legalNotices.js';
  import { presetLibrary } from '../stores/presetLibrarian.js';
  import { bakeProgramBank, bakeReport, MAX_PROGRAMS } from '../utils/programBank.js';
  import { panelModules, allModules, isExtensionModule } from '../scripting/panelApiRuntime.js';
  import { panelModuleCost } from '../scripting/panelModuleCost.js';
  import { missingExtensionsFor } from '../scripting/extensionModules.js';
  import {
    scriptModules, scriptModuleProblems, browseForScriptModule,
    installScriptModuleManifest, removeScriptModuleById,
  } from '../stores/scriptModules.js';
  import { displayTabRequest } from '../stores/displayTab.js';
  import { sectionCollapse, setCollapsed } from '../stores/sectionCollapse.js';
  import {
    backgroundLayerClipboard,
    canPastePanelBackgroundLayer,
    copyPanelBackgroundLayer,
    getBackgroundLayerClipboard,
    panelBackgroundLayerPatch,
    panelBackgroundLayerPayload,
  } from '../stores/backgroundLayerClipboard.js';
  import { DEFAULT_PLUGIN_NAME } from '../product.js';

  let { tabId = '' } = $props();

  // Control-set creation and file management belong in Settings. The panel property is just the
  // value this panel uses, consistent with the rest of the property inspector.
  const SET_GROUP_LABELS = { document: 'In this panel', library: 'My library', 'built-in': 'Built in' };
  let setGroups = $derived(['document', 'library', 'built-in']
    .map((origin) => ({ origin, label: SET_GROUP_LABELS[origin], sets: $availableControlSets.filter((set) => set.origin === origin) }))
    .filter((group) => group.sets.length));

  let panel = $derived($activePanel);

  // Collapse state from persistent store
  let imageCollapsed = $derived($sectionCollapse['bg-image'] ?? true);
  let textureCollapsed = $derived($sectionCollapse['bg-texture'] ?? true);

  // --- File info for Info section ---
  let fileInfo = $state(null);
  let lastInfoPath = $state(null);

  const removeFileInfoListener = onFileInfo((result) => {
    if (result?.filePath === panel?.filePath) fileInfo = result;
  });

  $effect(() => {
    const path = panel?.filePath;
    if (path && path !== lastInfoPath) {
      lastInfoPath = path;
      fileInfo = null;
      requestFileInfo(path);
    }
    if (!path) {
      fileInfo = null;
      lastInfoPath = null;
    }
  });

  function handleSwatchClick(prop, currentColor) {
    activateColorTarget({ type: 'panel', prop }, currentColor);
  }

  // --- Export / plugin identity (Export tab) ---
  let exportSettings = $derived(panel?.exportSettings ?? {});
  // The host-visible plugin name: explicit override, else the panel name.
  let effectivePluginName = $derived((exportSettings.pluginName?.trim()) || panel?.name || DEFAULT_PLUGIN_NAME);
  // 'ask' | 'always' | 'never'. A panel saved before the key existed reads as 'ask', matching
  // Player/RestorePolicy.h's parse so the editor and the plugin cannot disagree about the default.
  let oscSettings = $derived({
    port: Number.isInteger(panel?.osc?.port) ? panel.osc.port : 8000,
    network: panel?.osc?.network === true,
    targets: typeof panel?.osc?.targets === 'string' ? panel.osc.targets : '',
  });
  function setOscSetting(key, value) {
    if (!panel) return;
    updatePanel(panel.id, { osc: { ...(panel.osc ?? {}), [key]: value } });
  }
  let spareDawParameters = $derived(Math.max(0, Math.min(32, Math.floor(Number(exportSettings.spareDawParameters) || 0))));
  let restoreHardwareMode = $derived(['ask', 'always', 'never'].includes(exportSettings.restoreHardware)
    ? exportSettings.restoreHardware : 'ask');

  // --- Total Recall S4: the program list the exported plugin shows a DAW ---
  // Banks come from the preset librarian, keyed by the profile this panel requires. A panel bound
  // to no profile has no banks to offer, which is the honest state rather than an empty dropdown.
  let requiredProfileId = $derived(String(panel?.requiredProfiles?.[0]?.profileId ?? ''));
  let availableBanks = $derived(requiredProfileId ? ($presetLibrary?.[requiredProfileId]?.banks ?? []) : []);
  let bakedBank = $derived(panel?.programBank ?? null);
  let bakedCount = $derived(bakedBank?.programs?.length ?? 0);

  function bakeBank(bankId) {
    const bank = availableBanks.find((candidate) => candidate.id === bankId);
    const report = bakeReport(bank);
    if (!report.ok) return;
    updatePanel(panel.id, { programBank: report.bank });
  }

  function clearBank() {
    updatePanel(panel.id, { programBank: null });
  }
  // Live preview of the derived codes — identical to what the exporter stamps into the build.
  let identity = $derived(
    deriveIdentity(
      panel?.panelGuid ?? '',
      effectivePluginName,
      exportSettings.vendor ?? '',
      exportSettings.manufacturerCode ?? '',
      exportSettings.version ?? '',
    )
  );

  // --- Python runtime embedding (Export tab) ---
  // Approximate size the native CPython runtime + full stdlib adds to the .vst3. The exporter
  // reports the REAL measured delta after a build; this is the pre-build estimate the toggle shows.
  const PYTHON_RUNTIME_MB = 56;
  // Does this panel actually contain any Python scripts? (drives the 'auto' decision + the hint)
  let panelHasPython = $derived(
    collectPanelExportScripts(panel).some((s) => s?.language === 'python')
  );
  // --- Scripting modules (Export tab) ---
  // A panel declares the modules its scripts use; the exporter bakes the resolved list into the
  // export and the shipped runtime gates everything else. Absent declaration = Auto = derived from
  // the sources, which is what keeps every panel written before this existed working unchanged.
  let moduleState = $derived(panelModules(panel));
  let moduleCost = $derived(panelModuleCost(panel));
  let gatedModules = $derived(
    // $scriptModules is read so the list re-derives when a module is installed or removed.
    ($scriptModules, allModules()).filter((m) => !m.global).map((m) => ({
      ...m,
      on: moduleState.enabled.includes(m.id),
      required: moduleState.added.includes(m.id),
      extension: isExtensionModule(m.id),
    }))
  );
  // Modules this panel asks for that this install does not have. Not fatal — the rest of the panel
  // works — but it has to be named, or a call that logs a notice looks like a bug in the script.
  let missingModules = $derived(($scriptModules, missingExtensionsFor(panel)));

  function installFromPanel(entry) {
    const result = installScriptModuleManifest(entry.manifest);
    if (!result.ok) window.alert?.(`Could not install ${entry.id}:\n\n${result.problems.join('\n')}`);
  }

  function removeModule(id) {
    const ok = window.confirm?.(`Remove ${id}?\n\nPanels that use it will report its members as `
      + 'unavailable until it is installed again. Exported plugins already carry their own copy '
      + 'and are unaffected.');
    if (ok) removeScriptModuleById(id);
  }
  // Auto is the absence of a list, so switching to Manual has to write the currently-resolved set
  // — anything else would silently change what the panel can do the moment the mode flips.
  function setModuleMode(mode) {
    if (!panel) return;
    const scripting = { ...(panel.scripting ?? {}) };
    if (mode === 'auto') delete scripting.modules;
    else scripting.modules = moduleState.enabled.filter((id) => id !== 'ce.core');
    updatePanel(panel.id, { scripting });
  }

  function toggleModule(id, on) {
    if (!panel) return;
    const current = new Set(moduleState.declared.filter((m) => m !== 'ce.core'));
    if (on) current.add(id); else current.delete(id);
    updatePanel(panel.id, { scripting: { ...(panel.scripting ?? {}), modules: [...current] } });
  }

  const formatKb = (bytes) => `${(bytes / 1024).toFixed(1)} KB`;

  let embedPythonMode = $derived(exportSettings.embedPython ?? 'auto');
  // What 'auto' / 'on' / 'off' actually resolves to for this panel right now.
  let pythonWillEmbed = $derived(
    embedPythonMode === 'on' || (embedPythonMode === 'auto' && panelHasPython)
  );

  // Default ON, so `!== false` rather than `?? true` on a possibly-absent key — a panel saved
  // before these settings existed exports every format, which is what "every reachable format
  // ships" means for the panels people already have.
  let exportClap = $derived(exportSettings.exportClap !== false);
  let exportLv2 = $derived(exportSettings.exportLv2 !== false);
  // What the build will actually leave in export-out/, so the note under the button cannot drift
  // from the toggles above it.
  let exportFormatSuffix = $derived(
    ['.vst3', ...(exportClap ? ['.clap'] : []), ...(exportLv2 ? ['.lv2'] : [])].join(' + ')
  );

  // The identity fork, asked only when it is a real question. `identityFor` returns 'ask' solely
  // for a GUID that belongs to a DIFFERENT panel — the copied-.conspire case — so a normal
  // re-export never sees this and never learns to click through it.
  let identityAsk = $derived($exportIdentityPrompt?.panelId === panel?.id
    ? $exportIdentityPrompt.decision : null);

  function runExport(choice = null) {
    buildActivePanelVst3(choice === null ? {} : { identityChoice: choice });
  }

  function setExportSetting(key, value) {
    if (!panel) return;
    updatePanel(panel.id, { exportSettings: { ...(panel.exportSettings ?? {}), [key]: value } });
  }

  function handleExportChange(key, e) {
    let value = e.target.value;
    // Manufacturer code is a fixed 4-char field (AudioUnit requirement).
    if (key === 'manufacturerCode') value = value.slice(0, 4);
    setExportSetting(key, value);
  }

  function regenerateGuid() {
    if (!panel) return;
    const ok = window.confirm?.(
      'Regenerate the plugin GUID?\n\n' +
      'This changes the exported plugin\'s identity (FUID). DAW projects that already use the ' +
      'current build will no longer recognise the rebuilt plugin and must re-add it.'
    );
    if (ok) updatePanel(panel.id, { panelGuid: makeGuid() });
  }

  const stringProps = new Set([
    'bgColour', 'gridColour', 'name', 'scriptId', 'author', 'version', 'description',
    'bgMode', 'bgImage', 'bgImageFit', 'bgImageAlign', 'bgImageBlend', 'bgImageTint',
    'bgTexture', 'bgTextureFit', 'bgTextureAlign', 'bgTextureBlend', 'bgTextureTint',
    'bgGradientName',
  ]);

  function handlePropChange(prop, e) {
    if (!panel) return;
    let value = e.target.value;
    if (!stringProps.has(prop)) {
      const num = Number(value);
      if (!isNaN(num) && value !== '') value = num;
    }
    updatePanel(panel.id, { [prop]: value });
  }

  // --- Image/Texture browse ---
  let pendingBackgroundBrowse = null;
  const removeImageBrowsedListener = onImageBrowsed((result) => {
    const pending = pendingBackgroundBrowse;
    if (!pending || result.requestId !== pending.requestId) return;
    pendingBackgroundBrowse = null;
    updatePanel(pending.panelId, { [pending.prop]: result.filePath });
  });

  onDestroy(() => {
    removeFileInfoListener?.();
    removeImageBrowsedListener?.();
  });

  function browsePanelBackground(prop) {
    if (!panel?.id) return;
    const requestId = `panelBackground:${prop}:${panel.id}:${Date.now()}`;
    pendingBackgroundBrowse = { requestId, panelId: panel.id, prop };
    browseImage(requestId);
  }

  function handleBrowseImage() {
    browsePanelBackground('bgImage');
  }

  function handleBrowseTexture() {
    browsePanelBackground('bgTexture');
  }

  // --- Z-Order ---
  const layerLabels = { solid: 'Solid', gradient: 'Gradient', image: 'Image', texture: 'Texture' };

  function layerOrder() {
    return panel?.bgLayerOrder ?? ['solid', 'gradient', 'image', 'texture'];
  }

  function moveLayer(layerId, dir) {
    if (!panel) return;
    const order = [...layerOrder()];
    const idx = order.indexOf(layerId);
    const newIdx = idx + dir;
    if (newIdx < 0 || newIdx >= order.length) return;
    [order[idx], order[newIdx]] = [order[newIdx], order[idx]];
    updatePanel(panel.id, { bgLayerOrder: order });
  }

  function isLayerEnabled(layerId) {
    if (!panel) return false;
    if (layerId === 'solid') return panel.bgSolid !== false;
    if (layerId === 'gradient') return panel.bgGradientEnabled === true;
    if (layerId === 'image') return panel.bgImageEnabled === true;
    if (layerId === 'texture') return panel.bgTextureEnabled === true;
    return false;
  }

  // --- Background layer copy / paste / reset ---
  // The panel background had none of these. The control background editor has had a layer
  // clipboard for a while, but it was its own private store, so a gradient could travel from one
  // control to another and never to the panel behind them — the two editors are separate
  // implementations over separate field names and there was no route between them.
  //
  // They share the clipboard now. stores/backgroundLayerClipboard.js owns the translation
  // (the panel's "texture" is the control's "overlay"; `bgImageTint` is `imageTint`), so copying
  // a control's Image layer and pasting it onto the panel — or the reverse — is one click each
  // way, and the R/C/P buttons the Image and Texture sections have always drawn finally do
  // something.
  function copyBgLayer(layerId) {
    if (panel) copyPanelBackgroundLayer(panel, layerId);
  }

  function canPasteBgLayer(layerId) {
    return canPastePanelBackgroundLayer($backgroundLayerClipboard, layerId);
  }

  function pasteBgLayer(layerId) {
    if (!panel) return;
    const patch = panelBackgroundLayerPatch(getBackgroundLayerClipboard(), layerId);
    if (patch) updatePanel(panel.id, patch);
  }

  // A pristine panel, made once and only if someone actually presses Reset. It burns one
  // in-memory panel id, which is why it is not built at module load — those ids are session-local
  // (see panelModel.makeGuid's note) but there is no reason to spend one on nobody's behalf.
  let pristinePanel = null;
  function panelDefaults() {
    if (!pristinePanel) pristinePanel = createPanel();
    return pristinePanel;
  }

  function resetBgLayer(layerId) {
    if (!panel) return;
    const defaults = panelDefaults();
    const patch = panelBackgroundLayerPatch(panelBackgroundLayerPayload(defaults, layerId), layerId);
    if (!patch) return;
    // Reset restores the defaults but must not switch a layer the author had turned off back on.
    delete patch.bgSolid;
    delete patch.bgGradientEnabled;
    delete patch.bgImageEnabled;
    delete patch.bgTextureEnabled;
    updatePanel(panel.id, patch);
  }

  // --- Panic shortcut capture ---------------------------------------------------
  // Typing "Ctrl+Shift+P" by hand is easy to get wrong, so the field records the
  // keys you actually press.
  let capturingShortcut = $state(false);
  // Advice, never a block — the author knows their rig. The point is that a bad
  // choice is a choice rather than a surprise.
  let shortcutNotes = $derived(panel ? panicShortcutWarnings(panel.panicShortcut) : []);
  function shortcutKeyDown(event) {
    if (!capturingShortcut || !panel) return;
    event.preventDefault();
    event.stopPropagation();
    if (event.key === 'Backspace' || event.key === 'Delete') {
      updatePanel(panel.id, { panicShortcut: '' });     // clear = switched off
      capturingShortcut = false;
      event.currentTarget?.blur?.();
      return;
    }
    const next = shortcutFromEvent(event);
    if (!next) return;                                  // a bare modifier: keep waiting
    updatePanel(panel.id, { panicShortcut: next });
    capturingShortcut = false;
    event.currentTarget?.blur?.();
  }

  function handleToggle(prop) {
    if (!panel) return;
    const updates = { [prop]: !panel[prop] };

    // When enabling Resizable, initialise min/max from current size
    if (prop === 'resizable' && !panel.resizable) {
      if (panel.minWidth === 0) updates.minWidth = panel.width;
      if (panel.minHeight === 0) updates.minHeight = panel.height;
      if (panel.maxWidth === 0) updates.maxWidth = panel.width;
      if (panel.maxHeight === 0) updates.maxHeight = panel.height;
    }

    updatePanel(panel.id, updates);
  }

  // --- Script ID validation ---
  // Stoplight: 'red' = error (blocks save), 'yellow' = warning, 'green' = valid
  let idEditing = $state(false);
  let idDraft = $state('');
  let idLevel = $state('green');
  let idMessage = $state('');

  function applyValidation(value) {
    const result = validateScriptId(value, $panels, panel.id);
    idLevel = result.level;
    idMessage = result.msg;
  }

  function onIdFocus(e) {
    idEditing = true;
    idDraft = panel.scriptId ?? '';
    applyValidation(idDraft);
    e.target.select();
  }

  function onIdInput(e) {
    idDraft = e.target.value;
    applyValidation(idDraft);
  }

  function onIdKeydown(e) {
    if (e.key === 'Enter') {
      e.target.blur();
    } else if (e.key === 'Escape') {
      idDraft = panel.scriptId ?? '';
      idEditing = false;
      e.target.blur();
    }
  }

  function onIdBlur() {
    if (idLevel !== 'red' && idDraft && idDraft !== panel.scriptId) {
      updatePanel(panel.id, { scriptId: idDraft });
    }
    idEditing = false;
    idMessage = '';
  }
</script>

{#if panel}
  {#if tabId === 'core'}
    <PropertySection title="Identity" icon={IdCard}>
      <PropertyCell label="Name" span={2} hint="Display name of the panel">
        <input class="val" type="text" value={panel.name}
               onchange={(e) => handlePropChange('name', e)} />
      </PropertyCell>
      <PropertyCell label="Id" span={2} hint="Unique script identifier. Use camelCase or snake_case.">
        <input class="val"
               class:val-error={idEditing && idLevel === 'red'}
               class:val-warn={idEditing && idLevel === 'yellow'}
               class:val-ok={idEditing && idLevel === 'green'}
               type="text"
               value={idEditing ? idDraft : (panel.scriptId ?? '')}
               onfocus={onIdFocus}
               oninput={onIdInput}
               onkeydown={onIdKeydown}
               onblur={onIdBlur} />
      </PropertyCell>
      {#if idEditing && idMessage}
        <div class="validation-row">
          <span class="validation-msg" class:msg-red={idLevel === 'red'} class:msg-yellow={idLevel === 'yellow'} class:msg-green={idLevel === 'green'}>{idMessage}</span>
        </div>
      {/if}
      <PropertyCell label="Author" span={2} hint="Author of this panel">
        <input class="val" type="text" value={panel.author ?? ''}
               placeholder="Author name"
               onchange={(e) => handlePropChange('author', e)} />
      </PropertyCell>
      <PropertyCell label="Version" span={2} hint="Version string, e.g. 1.0.0">
        <input class="val" type="text" value={panel.version ?? '1.0.0'}
               onchange={(e) => handlePropChange('version', e)} />
      </PropertyCell>
      <PropertyCell label="Description" span={4} hint="Optional description or notes about this panel">
        <textarea class="val val-textarea" rows="3"
                  value={panel.description ?? ''}
                  placeholder="Panel description..."
                  onchange={(e) => handlePropChange('description', e)}></textarea>
      </PropertyCell>
    </PropertySection>
    <PropertySection title="State" icon={Power}>
      <PropertyCell label="Enabled" span={2} hint="Enable or disable all interaction on this panel at runtime">
        <PropertyToggle value={panel.enabled}
                        onchange={() => handleToggle('enabled')} />
      </PropertyCell>
      <PropertyCell label="Locked" span={2} hint="Lock panel to prevent editing in the designer">
        <PropertyToggle value={panel.locked}
                        onchange={() => handleToggle('locked')} />
      </PropertyCell>
    </PropertySection>
    <PropertySection title="Size" icon={Scaling}>
      <PropertyCell label="Width" span={2} compact hint="Panel width in pixels">
        <NumberCell label="W" value={panel.width} step={1} min={1}
                    onchange={(v) => updatePanel(panel.id, { width: v })} />
      </PropertyCell>
      <PropertyCell label="Height" span={2} compact hint="Panel height in pixels">
        <NumberCell label="H" value={panel.height} step={1} min={1}
                    onchange={(v) => updatePanel(panel.id, { height: v })} />
      </PropertyCell>
    </PropertySection>
    <PropertySection title="Constraints" icon={Ruler} collapsed={$sectionCollapse['core-constraints'] ?? true} ontoggle={(v) => setCollapsed('core-constraints', v)}>
      <PropertyCell label="Lock Ratio" span={2} hint="Keep width/height ratio when resizing">
        <PropertyToggle value={panel.lockAspectRatio}
                        onchange={() => handleToggle('lockAspectRatio')} />
      </PropertyCell>
      <PropertyCell label="Resizable" span={2} hint="Allow end-user to resize at runtime. When Off, min/max are set to current size.">
        <PropertyToggle value={panel.resizable}
                        onchange={() => handleToggle('resizable')} />
      </PropertyCell>
      <PropertyCell label="Panic key" span={2} hint="Keyboard shortcut for panel panic — click, then press the keys. Backspace clears it.">
        <button class="shortcut" class:capturing={capturingShortcut} type="button"
                onclick={() => { capturingShortcut = true; }}
                onblur={() => { capturingShortcut = false; }}
                onkeydown={shortcutKeyDown}>
          {capturingShortcut ? 'Press keys…' : (panel.panicShortcut || 'Off')}
        </button>
      </PropertyCell>
      {#if shortcutNotes.length}
        <PropertyCell label="" span={4} hint="Avoid keys the host may take first, and keys that fire too easily.">
          <ul class="shortcut-notes">
            {#each shortcutNotes as note, i (i)}
              <li class={note.level}>{note.message}</li>
            {/each}
          </ul>
        </PropertyCell>
      {/if}
      <PropertyCell label="Min W" span={2} compact hint="Minimum width when resizable" disabled={!panel.resizable}>
        <NumberCell label="Min W" value={panel.resizable ? panel.minWidth : panel.width} step={1} min={0}
                    onchange={(v) => updatePanel(panel.id, { minWidth: v })} />
      </PropertyCell>
      <PropertyCell label="Min H" span={2} compact hint="Minimum height when resizable" disabled={!panel.resizable}>
        <NumberCell label="Min H" value={panel.resizable ? panel.minHeight : panel.height} step={1} min={0}
                    onchange={(v) => updatePanel(panel.id, { minHeight: v })} />
      </PropertyCell>
      <PropertyCell label="Max W" span={2} compact hint="Maximum width when resizable. 0 = no limit." disabled={!panel.resizable}>
        <NumberCell label="Max W" value={panel.resizable ? panel.maxWidth : panel.width} step={1} min={0}
                    onchange={(v) => updatePanel(panel.id, { maxWidth: v })} />
      </PropertyCell>
      <PropertyCell label="Max H" span={2} compact hint="Maximum height when resizable. 0 = no limit." disabled={!panel.resizable}>
        <NumberCell label="Max H" value={panel.resizable ? panel.maxHeight : panel.height} step={1} min={0}
                    onchange={(v) => updatePanel(panel.id, { maxHeight: v })} />
      </PropertyCell>
    </PropertySection>
    <!-- OSC learn (docs/design/ce-osc-module.md, "Panel side"): where a panel with OSC bindings
         listens, and the destinations its bindings and scripts send to by name. -->
    <PropertySection title="OSC" icon={Wifi} collapsed={$sectionCollapse['core-osc'] ?? true} ontoggle={(v) => setCollapsed('core-osc', v)}>
      <PropertyCell label="OSC port" span={2} hint="The port the panel listens on when a control has an OSC binding. A second copy of the panel takes the next free one.">
        <NumberCell label="OSC port" value={oscSettings.port} step={1} min={1024} max={65535}
                    onchange={(v) => setOscSetting('port', Math.max(1024, Math.min(65535, Math.round(Number(v) || 8000))))} />
      </PropertyCell>
      <PropertyCell label="From the network" span={2} hint="Receive from other computers, such as a tablet. The user is asked once, on each computer, before the network is used.">
        <PropertyToggle value={oscSettings.network} onchange={() => setOscSetting('network', !oscSettings.network)} />
      </PropertyCell>
      <PropertyCell label="Targets" span={4} hint="Named destinations, one per line, such as: tablet = 192.168.1.20:9000. A binding's Send to and a script's ce.osc.send() can use the names.">
        <textarea class="osc-targets" rows="3" value={oscSettings.targets}
                  placeholder="tablet = 192.168.1.20:9000"
                  onchange={(e) => setOscSetting('targets', e.target.value)}></textarea>
      </PropertyCell>
    </PropertySection>
    <PropertySection title="Info" icon={Info} collapsed={$sectionCollapse['core-info'] ?? true} ontoggle={(v) => setCollapsed('core-info', v)}>
      <div class="info-row">
        <span class="info-label">Panel ID</span>
        <span class="info-value">{panel.id}</span>
      </div>
      <div class="info-row">
        <span class="info-label">File</span>
        <span class="info-value" title={panel.filePath ?? ''}>{panel.filePath ?? 'Not saved'}</span>
      </div>
      <div class="info-row">
        <span class="info-label">Size</span>
        <span class="info-value">{fileInfo ? formatFileSize(fileInfo.size) : '—'}</span>
      </div>
      <div class="info-row">
        <span class="info-label">Created</span>
        <span class="info-value">{fileInfo ? formatDate(fileInfo.created) : '—'}</span>
      </div>
      <div class="info-row">
        <span class="info-label">Modified</span>
        <span class="info-value">{fileInfo ? formatDate(fileInfo.modified) : '—'}</span>
      </div>
    </PropertySection>

    <MenuEditor
      forPanel
      menu={panel.menu}
      onwrite={(next) => updatePanel(panel.id, { menu: next })}
      controlNames={flatControls(panel.controls ?? []).map((c) => String(c?._children?.Core?.name ?? '')).filter(Boolean)}
      actionNames={registeredActions()}
    />
  {:else if tabId === 'background'}
    <!-- The control set: one visual language every ready-made control draws from. Switching it
         restyles every control that has not been given a colour of its own — see
         docs/design/control-sets.md. -->
    {@const activeSetId = panel.controlSet?.id ?? DEFAULT_CONTROL_SET_ID}
    {@const activeSet = getControlSet(activeSetId, { document: panel.controlSets, library: $controlSetLibrary })}
    <PropertySection title="Control set" icon={Palette}>
      <PropertyCell label="Set" span={4} hint="One visual language every ready-made control draws from: colours, and for some sets the knob's body, the buttons' finish and the panel's material. Switching restyles every control that has not been given a value of its own.">
        <!-- Through the Apply window, which asks what should change; the dropdown shows the panel's set
             until it is applied. -->
        <select class="val" value={activeSetId} onchange={(e) => { const chosen = e.target.value; e.target.value = activeSetId; requestControlSetApply(chosen, panel.id); }}>
          {#each setGroups as group (group.origin)}
            <optgroup label={group.label}>
              {#each group.sets as set (set.id)}
                <option value={set.id}>{controlSetOptionLabel(set)}</option>
              {/each}
            </optgroup>
          {/each}
          {#if !activeSet}
            <option value={activeSetId}>{activeSetId} (not installed)</option>
          {/if}
        </select>
        <p class="set-note">
          {#if activeSet}{activeSet.description}{:else}This panel names a set that is not installed here; it renders with Graphite until that set is imported.{/if}
        </p>
        <button type="button" class="set-manage-link" onclick={() => openSettingsTab('controlSets')}>Manage control sets…</button>
      </PropertyCell>
    </PropertySection>
    <PropertySection title="Background" icon={Layers}>
      <div class="bg-layer-buttons">
        <button class="bg-layer-btn" class:active={panel.bgSolid !== false}
                title="Solid fill"
                onclick={() => updatePanel(panel.id, { bgSolid: panel.bgSolid === false ? true : false })}>
          <PaintBucket size={14} strokeWidth={1.5} />
          <span class="bg-layer-label">Solid</span>
        </button>
        <button class="bg-layer-btn" class:active={panel.bgGradientEnabled === true}
                title="Gradient overlay"
                onclick={() => updatePanel(panel.id, { bgGradientEnabled: !panel.bgGradientEnabled })}>
          <Blend size={14} strokeWidth={1.5} />
          <span class="bg-layer-label">Gradient</span>
        </button>
        <button class="bg-layer-btn" class:active={panel.bgImageEnabled === true}
                title="Image overlay"
                onclick={() => updatePanel(panel.id, { bgImageEnabled: !panel.bgImageEnabled })}>
          <Image size={14} strokeWidth={1.5} />
          <span class="bg-layer-label">Image</span>
        </button>
        <button class="bg-layer-btn" class:active={panel.bgTextureEnabled === true}
                title="Texture overlay"
                onclick={() => updatePanel(panel.id, { bgTextureEnabled: !panel.bgTextureEnabled })}>
          <BrickWall size={14} strokeWidth={1.5} />
          <span class="bg-layer-label">Texture</span>
        </button>
      </div>
    </PropertySection>

    <PropertySection title="Z-Order" icon={ArrowUpDown} collapsed={$sectionCollapse['bg-zorder'] ?? true} ontoggle={(v) => setCollapsed('bg-zorder', v)}>
      <div class="zorder-hint">Front</div>
      {#each [...layerOrder()].reverse() as layerId, i}
        {@const realIdx = layerOrder().length - 1 - i}
        <div class="zorder-row" class:enabled={isLayerEnabled(layerId)}>
          <span class="zorder-label">{layerLabels[layerId]}</span>
          <span class="zorder-status">{isLayerEnabled(layerId) ? 'on' : 'off'}</span>
          <button class="zorder-btn" disabled={realIdx === layerOrder().length - 1}
                  title="Move up (front)" onclick={() => moveLayer(layerId, 1)}>
            <ChevronUp size={12} strokeWidth={1.5} />
          </button>
          <button class="zorder-btn" disabled={realIdx === 0}
                  title="Move down (back)" onclick={() => moveLayer(layerId, -1)}>
            <ChevronDown size={12} strokeWidth={1.5} />
          </button>
        </div>
      {/each}
      <div class="zorder-hint">Back</div>
    </PropertySection>

    {#each [...layerOrder()].reverse() as layerId (layerId)}
      {#if layerId === 'solid' && panel.bgSolid !== false}
        <PropertySection title="Solid" icon={PaintBucket}>
          {#snippet tools()}
            <button class="layer-tool-btn" title="Reset layer" onclick={() => resetBgLayer('solid')}>R</button>
            <button class="layer-tool-btn" title="Copy layer settings" onclick={() => copyBgLayer('solid')}>C</button>
            <button class="layer-tool-btn" disabled={!canPasteBgLayer('solid')} title="Paste layer settings" onclick={() => pasteBgLayer('solid')}>P</button>
          {/snippet}
          <PropertyCell label="" span={2} hint="Background fill colour — click swatch to open colour picker">
            <button class="bg-swatch"
                    style="background:#{String(panel.bgColour ?? '333333').slice(-6)}"
                    title="Pick colour"
                    onclick={() => handleSwatchClick('bgColour', panel.bgColour)}></button>
          </PropertyCell>
          <PropertyCell label="" span={2} hint="Hex colour value — type to change">
            <input class="val"
                   type="text"
                   value={String(panel.bgColour ?? '333333')}
                   onfocus={(e) => e.target.select()}
                   onchange={(e) => updatePanel(panel.id, { bgColour: e.target.value })} />
          </PropertyCell>
        </PropertySection>

      {/if}
      {#if layerId === 'gradient' && panel.bgGradientEnabled === true}
        <PropertySection title="Gradient" icon={Blend}>
          {#snippet tools()}
            <button class="layer-tool-btn" title="Reset layer" onclick={() => resetBgLayer('gradient')}>R</button>
            <button class="layer-tool-btn" title="Copy layer settings" onclick={() => copyBgLayer('gradient')}>C</button>
            <button class="layer-tool-btn" disabled={!canPasteBgLayer('gradient')} title="Paste layer settings" onclick={() => pasteBgLayer('gradient')}>P</button>
          {/snippet}
          <PropertyCell label="" span={2} hint="Gradient preview — click to edit">
            <button class="bg-swatch"
                    style="background:{gradientToCSS(panel.bgGradient)}"
                    title="Edit gradient"
                    onclick={() => displayTabRequest.set({ tab: 'gradient' })}></button>
          </PropertyCell>
          <PropertyCell label="" span={2} hint="Gradient name">
            <input class="val"
                   type="text"
                   value={panel.bgGradientName ?? ''}
                   placeholder="Unnamed"
                   onfocus={(e) => e.target.select()}
                   onchange={(e) => updatePanel(panel.id, { bgGradientName: e.target.value })} />
          </PropertyCell>
          <PropertyCell label="Opacity" span={4} hint="Gradient layer opacity (0–100%)">
            <PropertyScrub value={panel.bgGradientOpacity ?? 100} step={1} min={0} max={100} defaultValue={100}
                           onchange={(v) => updatePanel(panel.id, { bgGradientOpacity: v })} />
          </PropertyCell>
        </PropertySection>

      {/if}
      {#if layerId === 'image' && panel.bgImageEnabled === true}
        <LayerEffectsSection
          {panel}
          prefix="Image"
          label="Image"
          defaultFit="fill"
          placeholder="No image selected"
          collapsed={imageCollapsed}
          canPaste={canPasteBgLayer('image')}
          onupdate={(patch) => updatePanel(panel.id, patch)}
          onbrowse={handleBrowseImage}
          oncollapsetoggle={(v) => setCollapsed('bg-image', v)}
          onswatchclick={handleSwatchClick}
          onreset={() => resetBgLayer('image')}
          oncopy={() => copyBgLayer('image')}
          onpaste={() => pasteBgLayer('image')}
        />
      {/if}
      {#if layerId === 'texture' && panel.bgTextureEnabled === true}
        <LayerEffectsSection
          {panel}
          prefix="Texture"
          label="Texture"
          defaultFit="tile"
          placeholder="No texture selected"
          collapsed={textureCollapsed}
          canPaste={canPasteBgLayer('texture')}
          onupdate={(patch) => updatePanel(panel.id, patch)}
          onbrowse={handleBrowseTexture}
          oncollapsetoggle={(v) => setCollapsed('bg-texture', v)}
          onswatchclick={handleSwatchClick}
          onreset={() => resetBgLayer('texture')}
          oncopy={() => copyBgLayer('texture')}
          onpaste={() => pasteBgLayer('texture')}
        />
      {/if}
    {/each}
  {:else if tabId === 'grid'}
    <PropertySection title="Grid" icon={Grid3x3}>
      <PropertyCell label="Show" span={2} hint="Show or hide the grid overlay">
        <PropertyToggle value={panel.gridEnabled}
                        onchange={() => handleToggle('gridEnabled')} />
      </PropertyCell>
      <PropertyCell label="Snap" span={2} hint="Snap components to grid when moving or resizing">
        <PropertyToggle value={panel.snapToGrid}
                        onchange={() => handleToggle('snapToGrid')} />
      </PropertyCell>
      <PropertyCell label="Size" span={2} compact hint="Grid cell size in pixels">
        <NumberCell label="Size" value={panel.gridSize} step={1} min={1}
                    onchange={(v) => updatePanel(panel.id, { gridSize: v })} />
      </PropertyCell>
      <PropertyCell label="Thickness" span={2} compact hint="Grid line thickness in pixels">
        <NumberCell label="Thick" value={panel.gridLineWidth ?? 1} defaultValue={1} step={1} min={1} max={10}
                    onchange={(v) => updatePanel(panel.id, { gridLineWidth: v })} />
      </PropertyCell>
      <PropertyCell label="Type" span={2} hint="Grid line style">
        <select class="val" value={panel.gridType ?? 'lines'}
                onchange={(e) => updatePanel(panel.id, { gridType: e.target.value })}>
          <option value="lines">Lines</option>
          <option value="dots">Dots</option>
          <option value="crosses">Crosses</option>
        </select>
      </PropertyCell>
      <PropertyCell label="Colour" span={2} hint="Grid line colour (AARRGGBB hex)">
        <PropertyColor value={panel.gridColour ?? '33FFFFFF'}
                       onchange={(v) => updatePanel(panel.id, { gridColour: v })}
                       onswatchclick={() => handleSwatchClick('gridColour', panel.gridColour ?? '33FFFFFF')} />
      </PropertyCell>
    </PropertySection>
    <PropertySection title="Subdivision" icon={Grid2x2} collapsed={$sectionCollapse['grid-subdivision'] ?? true} ontoggle={(v) => setCollapsed('grid-subdivision', v)}>
      <PropertyCell label="Divisions" span={2} compact hint="Group every Nth cell with a thicker border (1 = none)">
        <NumberCell label="Div" value={panel.gridSubdivision ?? 1} defaultValue={1} step={1} min={1} max={10}
                    onchange={(v) => updatePanel(panel.id, { gridSubdivision: v })} />
      </PropertyCell>
      <PropertyCell label="Colour" span={2} hint="Subdivision border colour (AARRGGBB hex)">
        <PropertyColor value={panel.gridSubColour ?? '55FFFFFF'}
                       onchange={(v) => updatePanel(panel.id, { gridSubColour: v })}
                       onswatchclick={() => handleSwatchClick('gridSubColour', panel.gridSubColour ?? '55FFFFFF')} />
      </PropertyCell>
    </PropertySection>
    <PropertySection title="Origin" icon={Crosshair} collapsed={$sectionCollapse['grid-origin'] ?? true} ontoggle={(v) => setCollapsed('grid-origin', v)}>
      <PropertyCell label="Centre" span={4} hint="Centre the grid on the panel — lines radiate from the middle">
        <PropertyToggle value={panel.gridCentered ?? false}
                        onchange={() => updatePanel(panel.id, { gridCentered: !panel.gridCentered })} />
      </PropertyCell>
      <PropertyCell label="Offset X" span={2} compact hint="Shift grid origin horizontally in pixels" disabled={panel.gridCentered}>
        <NumberCell label="X" value={panel.gridOriginX ?? 0} defaultValue={0} step={1}
                    onchange={(v) => updatePanel(panel.id, { gridOriginX: v })} />
      </PropertyCell>
      <PropertyCell label="Offset Y" span={2} compact hint="Shift grid origin vertically in pixels" disabled={panel.gridCentered}>
        <NumberCell label="Y" value={panel.gridOriginY ?? 0} defaultValue={0} step={1}
                    onchange={(v) => updatePanel(panel.id, { gridOriginY: v })} />
      </PropertyCell>
    </PropertySection>
  {:else if tabId === 'export'}
    <PropertySection title="Build" icon={Hammer}>
      <PropertyCell label="Output" span={4} hint="Builds every enabled format (see Formats above) from this panel into export-out/. The log below is this run only; the Console panel keeps the interleaved copy.">
        <div class="export-row">
          <button class="export-action" disabled={$buildRunning} onclick={() => runExport()}>
            {$buildRunning ? 'Building…' : 'Export Plugin'}
          </button>
          <span class="export-build-note">{effectivePluginName}{exportFormatSuffix}{pythonWillEmbed ? ` (+~${PYTHON_RUNTIME_MB} MB Python)` : ''}</span>
        </div>
      </PropertyCell>

      <!-- The identity fork (export plan D1). Shown only when it is a real question: a normal
           re-export of a panel's own plugin must not ask, or it becomes a dialog people click
           through without reading. -->
      {#if identityAsk}
        <PropertyCell label="Plugin identity" span={4} hint="This panel's plugin GUID already belongs to another panel — almost always the file this one was copied from. Updating replaces that plugin everywhere it is loaded; a new copy gets its own identity and can sit beside it in a DAW.">
          <div class="identity-fork">
            <p class="identity-why">{identityAsk.reason}.</p>
            <div class="export-row">
              <button class="export-action" onclick={() => runExport('update')}>Update that plugin</button>
              <button class="export-action primary" onclick={() => runExport('new')}>Export as a new plugin</button>
            </div>
          </div>
        </PropertyCell>
      {/if}

      {#if $activeRun}
        <PropertyCell label={$activeRun.status === 'running' ? 'Build log' : ($activeRun.status === 'ok' ? 'Built' : 'Failed')} span={4} hint="The head and tail of this run. The middle is dropped when a build is long — a configure error is in the first lines and a compile error in the last, so both ends are kept and the gap is counted rather than hidden.">
          <div class="build-log" class:ok={$activeRun.status === 'ok'} class:failed={$activeRun.status === 'failed'}>
            {#if $activeRun.status === 'ok'}
              <div class="build-result">
                <b>{$activeRun.productName}</b> → <code>{$activeRun.path || 'export-out/'}</code>
                {#if canRevealFiles() && $activeRun.path}
                  <button class="link" onclick={() => revealFile($activeRun.path)}>Reveal in folder</button>
                {/if}
                <button class="link" onclick={() => clearRun()}>Dismiss</button>
              </div>
            {:else if $activeRun.status === 'failed'}
              <div class="build-result bad">
                {$activeRun.message || 'Build failed'}
                <button class="link" onclick={() => clearRun()}>Dismiss</button>
              </div>
            {/if}
            <pre class="log-lines">{$activeRun.head.join('\n')}{$activeRun.elided ? `\n… ${$activeRun.elided} lines not shown …\n` : '\n'}{$activeRun.tail.join('\n')}</pre>
          </div>
        </PropertyCell>
      {/if}

      {#if $exportHistory.length}
        <PropertyCell label="History" span={4} hint="What this project has exported and where it went. Failed runs are kept too — the one you want to look at again is usually the one that did not work.">
          <ul class="export-history">
            {#each $exportHistory.slice(0, 12) as run (run.guid + run.at)}
              <li class:bad={!run.ok}>
                <span class="hist-mark">{run.ok ? '✓' : '✗'}</span>
                <span class="hist-name">{run.productName || run.panelName}</span>
                <span class="hist-fmt">{run.format}</span>
                {#if run.ok && run.path}
                  <code class="hist-path" title={run.path}>{run.path}</code>
                  {#if canRevealFiles()}
                    <button class="link" onclick={() => revealFile(run.path)}>Reveal</button>
                  {/if}
                {:else}
                  <span class="hist-path bad" title={run.message}>{run.message || 'failed'}</span>
                {/if}
              </li>
            {/each}
          </ul>
          <button class="link" onclick={() => clearHistory()}>Clear history</button>
        </PropertyCell>
      {/if}
    </PropertySection>

    <PropertySection title="Plugin" icon={Package}>
      <PropertyCell label="Plugin Name" span={2} hint="Host-visible plugin name and .vst3 filename. Blank = use the panel name.">
        <input class="val" type="text"
               value={panel.exportSettings?.pluginName ?? ''}
               placeholder={panel.name}
               onfocus={(e) => e.target.select()}
               onchange={(e) => handleExportChange('pluginName', e)} />
      </PropertyCell>
      <PropertyCell label="Version" span={2} hint="Plugin version, e.g. 1.0.0">
        <input class="val" type="text"
               value={panel.exportSettings?.version ?? '1.0.0'}
               onfocus={(e) => e.target.select()}
               onchange={(e) => handleExportChange('version', e)} />
      </PropertyCell>
      <PropertyCell label="Vendor" span={2} hint="Company / manufacturer name shown by the host">
        <input class="val" type="text"
               value={panel.exportSettings?.vendor ?? ''}
               placeholder="Vendor"
               onfocus={(e) => e.target.select()}
               onchange={(e) => handleExportChange('vendor', e)} />
      </PropertyCell>
      <PropertyCell label="Mfr Code" span={2} hint="Exactly 4 characters, at least one uppercase (AudioUnit requirement)">
        <input class="val val-mono" type="text" maxlength="4"
               value={panel.exportSettings?.manufacturerCode ?? ''}
               placeholder="MdOp"
               onfocus={(e) => e.target.select()}
               onchange={(e) => handleExportChange('manufacturerCode', e)} />
      </PropertyCell>
    </PropertySection>

    <PropertySection title="Identity" icon={KeyRound} defaultCollapsed>
      <PropertyCell label="Plugin GUID" span={4} hint="Stable per-panel id behind the plugin FUID. Change it and hosts treat a rebuild as a different plugin.">
        <div class="export-row">
          <input class="val val-mono" type="text" readonly value={panel.panelGuid ?? '(none)'} />
          <button class="export-regen" onclick={regenerateGuid} title="Generate a new GUID (changes the plugin identity)">Regenerate</button>
        </div>
      </PropertyCell>
      <PropertyCell label="Plugin Code" span={2} hint="Derived from the GUID — the VST3 plugin code (4 chars)">
        <input class="val val-mono" type="text" readonly value={identity.pluginCode} />
      </PropertyCell>
      <PropertyCell label="AU Subtype" span={2} hint="Derived from the GUID — the AudioUnit subtype (4 chars)">
        <input class="val val-mono" type="text" readonly value={identity.auSubtype} />
      </PropertyCell>
      <PropertyCell label="CLAP Id" span={4} hint="Derived reverse-DNS id for the CLAP format">
        <input class="val val-mono" type="text" readonly value={identity.clapId} />
      </PropertyCell>
    </PropertySection>

    <PropertySection title="Scripting Modules" icon={Puzzle} defaultCollapsed>
      <PropertyCell label="Modules" span={4}
                    hint="Which parts of the scripting API this panel's scripts can reach. Auto follows the scripts — it is the right answer almost always. Manual pins an explicit list; anything left off logs a notice naming the module instead of acting. ce.core (set/get/log/on/run) is always on.">
        <div class="export-row">
          <div class="seg">
            {#each [['auto', 'Auto'], ['manual', 'Manual']] as [mode, label] (mode)}
              <button class={['seg-btn', moduleState.mode === mode && 'seg-active']}
                      onclick={() => setModuleMode(mode)}>{label}</button>
            {/each}
          </div>
          <span class="export-cost cost-on">
            {moduleCost.modules.length} module{moduleCost.modules.length === 1 ? '' : 's'},
            {formatKb(moduleCost.total)}
          </span>
        </div>
      </PropertyCell>
      <PropertyCell label="" span={4}>
        <div class="module-list">
          {#each gatedModules as m (m.id)}
            <label class="module-row" class:module-off={!m.on}>
              <input type="checkbox" checked={m.on}
                     disabled={moduleState.mode === 'auto' || m.required}
                     onchange={(e) => toggleModule(m.id, e.target.checked)} />
              <span class="module-id">{m.id}</span>
              <span class="module-summary">{m.summary}</span>
              {#if m.extension}<span class="module-tag">installed · v{m.version}</span>{/if}
              {#if m.required}<span class="module-tag">required by another module</span>{/if}
              {#if m.runtime !== 'any'}<span class="module-tag">{m.runtime} only</span>{/if}
            </label>
          {/each}
        </div>
      </PropertyCell>

      {#if missingModules.length}
        <PropertyCell label="Missing" span={4}
                      hint="Modules this panel asks for that this install does not have. The rest of the panel is unaffected; calls into these log a notice naming the module instead of acting.">
          <div class="module-list">
            {#each missingModules as m (m.id)}
              <div class="module-row module-missing">
                <span class="module-id">{m.id}</span>
                <span class="module-summary">
                  not installed{m.version ? ` — the panel was built against v${m.version}` : ''}{m.author ? `, by ${m.author}` : ''}
                </span>
                {#if m.installable}
                  <button class="penable-btn" onclick={() => installFromPanel(m)}
                          title="This panel carries its own copy — install it from there">install from panel</button>
                {:else}
                  <span class="module-tag">no copy in this panel</span>
                {/if}
              </div>
            {/each}
          </div>
        </PropertyCell>
      {/if}

      <PropertyCell label="Extensions" span={4}
                    hint="Third-party modules (ce.ext.*) install into the APP, not into a panel — one copy, every panel can use it. An export always carries its own copy, so a shipped plugin never depends on what is installed here.">
        <div class="export-row">
          <button class="export-action" onclick={() => browseForScriptModule()}>Install module…</button>
          <span class="export-cost">
            {$scriptModules.length} installed{$scriptModuleProblems.length ? `, ${$scriptModuleProblems.length} rejected` : ''}
          </span>
        </div>
      </PropertyCell>
      {#if $scriptModules.length}
        <PropertyCell label="" span={4}>
          <div class="module-list">
            {#each $scriptModules as m (m.id)}
              <div class="module-row">
                <span class="module-id">{m.id}</span>
                <span class="module-summary">v{m.version}{m.author ? ` · ${m.author}` : ''} — {m.summary}</span>
                <button class="penable-btn" onclick={() => removeModule(m.id)}>remove</button>
              </div>
            {/each}
          </div>
        </PropertyCell>
      {/if}
      {#each $scriptModuleProblems as p (p.id)}
        <PropertyCell label="" span={4}>
          <span class="export-build-note module-rejected">
            ⚠ {p.id} was refused: {p.problems.join(' ')}
          </span>
        </PropertyCell>
      {/each}
      <PropertyCell label="" span={4}>
        <span class="export-build-note">
          {#if moduleState.unknown.length}
            ⚠ Unknown module{moduleState.unknown.length === 1 ? '' : 's'}: {moduleState.unknown.join(', ')} — ignored at export.
          {:else if moduleState.mode === 'auto'}
            Following the scripts: {moduleState.enabled.join(', ')}. The exporter bakes this list into the export.
          {:else}
            Pinned: {moduleState.enabled.join(', ')}. A call into any other module logs a notice instead of acting.
          {/if}
        </span>
      </PropertyCell>
      <PropertyCell label="" span={4}>
        <span class="export-build-note">
          Source size across {moduleCost.languages.join(', ')}, plus a {formatKb(moduleCost.shared)}
          baseline every panel pays. These are prelude bytes, not plugin megabytes — Lua and
          JavaScript are compiled in either way. The size lever is the Python runtime below.
        </span>
      </PropertyCell>
    </PropertySection>

    <!-- Total Recall S2. The plugin restores every value when a project reopens and — until this
         existed — told the hardware nothing, so the synth sat on whatever patch it was left on.
         The setting is here rather than buried because it decides whether an exported plugin sends
         SysEx unprompted, which is the panel author's call to make on their users' behalf. -->
    <PropertySection title="Hardware Restore" icon={Scale}>
      <PropertyCell label="On project reopen" span={4}
                    hint="Whether the exported plugin sends the restored session values to the synth. Ask = ask once per project and remember. Always = send without asking. Never = restore the panel only and leave the hardware alone.">
        <div class="export-row">
          <div class="seg">
            {#each [['ask', 'Ask'], ['always', 'Always'], ['never', 'Never']] as [mode, label] (mode)}
              <button class={['seg-btn', restoreHardwareMode === mode && 'seg-active']}
                      onclick={() => setExportSetting('restoreHardware', mode)}>{label}</button>
            {/each}
          </div>
        </div>
      </PropertyCell>
      <PropertyCell label="" span={4}>
        <span class="export-build-note">
          {#if restoreHardwareMode === 'always'}
            The plugin will push this panel's values to the synth as soon as the device is ready —
            with no prompt, including mid-session.
          {:else if restoreHardwareMode === 'never'}
            The panel restores; the synth is left on whatever patch it is on.
          {:else}
            The plugin asks once per project, with the device name in the question, and remembers
            the answer.
          {/if}
        </span>
      </PropertyCell>
    </PropertySection>

    <!-- ce.daw (docs/design/ce-daw-module.md). The list a DAW automates is fixed at export; spare
         parameters are places in it a script fills later (ce.daw.assign), added at the end so no
         parameter moves. -->
    <PropertySection title="DAW Parameters" icon={Scale}>
      <PropertyCell label="Spare parameters" span={4}
                    hint="Extra DAW parameters, Spare 1 onwards, that a script puts a control on with ce.daw.assign. For a panel with more controls than it gives the DAW, or one whose page decides what the knobs are. 0 to 32.">
        <NumberCell value={spareDawParameters} step={1} min={0} max={32}
                    onchange={(v) => setExportSetting('spareDawParameters', Math.max(0, Math.min(32, Math.floor(Number(v) || 0))))} />
      </PropertyCell>
    </PropertySection>

    <PropertySection title="Scripting Runtime" icon={Cpu}>
      <PropertyCell label="Python" span={4}
                    hint="Embed the CPython runtime so Python scripts run window-closed and offline. Auto = only when this panel uses Python.">
        <div class="export-row">
          <div class="seg">
            {#each [['auto', 'Auto'], ['on', 'On'], ['off', 'Off']] as [mode, label] (mode)}
              <button class={['seg-btn', embedPythonMode === mode && 'seg-active']}
                      onclick={() => setExportSetting('embedPython', mode)}>{label}</button>
            {/each}
          </div>
          <span class="export-cost" class:cost-on={pythonWillEmbed}>
            {pythonWillEmbed ? `+~${PYTHON_RUNTIME_MB} MB` : 'no size cost'}
          </span>
        </div>
      </PropertyCell>
      <PropertyCell label="" span={4}>
        <span class="export-build-note">
          {#if pythonWillEmbed}
            Python runtime will be bundled — Python scripts run window-closed + offline.
          {:else if panelHasPython && embedPythonMode === 'off'}
            ⚠ This panel has Python scripts but the runtime is Off — they will only run window-open (online).
          {:else if embedPythonMode === 'auto'}
            No Python scripts detected — runtime skipped automatically.
          {:else}
            Python runtime not bundled.
          {/if}
        </span>
      </PropertyCell>
    </PropertySection>

    <!-- What the panel keeps moving (utils/loopBudget.js), said here because it is the plug-in that pays
         for it, in every window that is open. The owner's budget is ten; above it this says so and the
         plug-in still builds. And the one setting that makes moving patterns lighter. -->
    <PropertySection title="Animation" icon={Repeat}>
      <PropertyCell label="Patterns at 30 fps" span={4}
                    hint="Moving patterns step 30 times a second in the plug-in instead of every frame the screen draws: about 40% less processor time, and most look the same. The editor's Preview always moves them every frame.">
        <PropertyToggle value={Number(exportSettings.patternFps) === 30}
                        ariaLabel="Moving patterns at 30 frames a second"
                        onchange={() => setExportSetting('patternFps', Number(exportSettings.patternFps) === 30 ? 0 : 30)} />
      </PropertyCell>
      <PropertyCell label="" span={4}>
        <span class="export-build-note" class:loop-over={$panelLoopSummary.over} data-loop-note title={$panelLoopLines.join('\n')}>
          {#if $panelLoopSummary.over}
            ⚠ This panel keeps {$panelLoopSummary.count} things moving; {$panelLoopSummary.budget} is the budget. Each open plug-in window uses more processor time than {$panelLoopSummary.budget} would. The plug-in still builds.
            <button type="button" class="loop-go" onclick={showNextLoop}>Go to them</button>
          {:else if $panelLoopSummary.count > 0}
            This panel keeps {$panelLoopSummary.count} {$panelLoopSummary.count === 1 ? 'thing' : 'things'} moving, within the budget of {$panelLoopSummary.budget}.
          {:else}
            Nothing on this panel loops.
          {/if}
        </span>
      </PropertyCell>
    </PropertySection>

    <PropertySection title="Formats" icon={Package}>
      <PropertyCell label="VST3" span={2} hint="Always built — the primary format." disabled>
        <PropertyToggle value={true} />
      </PropertyCell>
      <PropertyCell label="CLAP" span={2}
                    hint="Also build a .clap next to the .vst3. Requires export from a source checkout with a C++ build environment.">
        <PropertyToggle value={exportClap}
                        onchange={() => setExportSetting('exportClap', !exportClap)} />
      </PropertyCell>
      <PropertyCell label="LV2" span={2}
                    hint="Also build an .lv2 bundle. Requires export from a source checkout with a C++ build environment.">
        <PropertyToggle value={exportLv2}
                        onchange={() => setExportSetting('exportLv2', !exportLv2)} />
      </PropertyCell>
      <PropertyCell label="AU / AAX" span={2}
                    hint="AU needs a macOS build — its identity is already derived per panel, so it activates the day a Mac port exists. AAX needs Avid's SDK and PACE signing. VST2 licensing closed in 2018 — permanently out.">
        <span class="export-build-note">gated</span>
      </PropertyCell>
      <PropertyCell span={4}>
        <span class="export-build-note">The installed app exports VST3 with Lua, JavaScript and TypeScript. Additional formats and native script runtimes require the compiling exporter.</span>
      </PropertyCell>
    </PropertySection>

    <!-- Two things a person needs to know BEFORE they press Export, which is why this sits above
         the button rather than in a menu they would have to think to open. Both sentences come
         from utils/legalNotices.js, the same module the About dialog reads, because the release
         notes promise the program says them in both places. -->
    <!-- Total Recall S4. The plugin reported one nameless program, so a DAW's program menu was
         empty and there was no host-automatable way to change patch — while the librarian had
         banks, captured patches and recall sitting in the editor where the plugin never saw them.
         The bank is baked at export because a plugin should not scan an instrument's memory on
         every project load; the note below says which it is. -->
    <PropertySection title="Programs" icon={ListMusic} defaultCollapsed={!requiredProfileId}>
      {#if !requiredProfileId}
        <PropertyCell label="Bank" span={4}
                      hint="Programs come from a preset librarian bank for the device profile this panel requires. Bind a control to a profile parameter first.">
          <span class="export-build-note">This panel requires no device profile, so there are no banks to offer.</span>
        </PropertyCell>
      {:else if availableBanks.length === 0}
        <PropertyCell label="Bank" span={4}
                      hint="Capture or create a bank in the MIDI Workbench's preset librarian, then choose it here.">
          <span class="export-build-note">No librarian banks for {requiredProfileId} yet.</span>
        </PropertyCell>
      {:else}
        <PropertyCell label="Bank" span={4}
                      hint="Bakes this bank into the exported plugin as its host program list. Entries with captured patch data send that patch; name-only entries send the profile's recall action for the slot.">
          <div class="export-row">
            <select class="shortcut" style="width: auto" value={bakedBank?.sourceBankId ?? ''}
                    onchange={(e) => (e.currentTarget.value ? bakeBank(e.currentTarget.value) : clearBank())}>
              <option value="">— none —</option>
              {#each availableBanks as bank (bank.id)}
                <option value={bank.id}>
                  {bank.label} ({bank.entries.length})
                </option>
              {/each}
            </select>
            {#if bakedCount > 0}
              <span class="export-build-note">{bakedCount} program{bakedCount === 1 ? '' : 's'} baked</span>
            {/if}
          </div>
        </PropertyCell>
      {/if}
      <PropertyCell label="" span={4}>
        <span class="export-build-note">
          {#if bakedCount > 0}
            A panel-authored list, not a live view of the synth's memory — the DAW shows these names
            and can automate program changes between them. Re-bake after changing the bank.
            {#if bakedCount >= MAX_PROGRAMS}Capped at {MAX_PROGRAMS}.{/if}
          {:else}
            No bank baked: the plugin reports one unnamed program, as it always did.
          {/if}
        </span>
      </PropertyCell>
    </PropertySection>

    <PropertySection title="Licence &amp; signing" icon={Scale}>
      <PropertyCell label={LICENCE_NOTICE.title} span={4} hint={LICENCE_NOTICE.detail}>
        <span class="export-build-note">{LICENCE_NOTICE.short}</span>
      </PropertyCell>
      {#if webNoticeText('export-notices')}
        <PropertyCell label="Player licences" span={4}>
          <details><summary>Third-party software in the player</summary>
            <pre style="white-space: pre-wrap; overflow-wrap: anywhere; max-height: 16rem; overflow: auto">{webNoticeText('export-notices')}</pre>
          </details>
        </PropertyCell>
      {/if}
      <PropertyCell label={SIGNING_NOTICE.title} span={4} hint={SIGNING_NOTICE.detail}>
        <span class="export-build-note">{SIGNING_NOTICE.short}</span>
      </PropertyCell>
    </PropertySection>



  {:else}
    <div class="placeholder">Panel: {tabId}</div>
  {/if}
{/if}

<style>
  .export-build-note.loop-over { color: #F6D58A; }
  .loop-go { margin-left: 6px; height: 22px; padding: 0 8px; border: 1px solid #7A5C16; border-radius: 4px; background: #2A2312; color: #F6D58A; font: inherit; font-size: 11px; cursor: pointer; }
  .loop-go:hover { border-color: #E5A029; }
  .identity-fork { display: flex; flex-direction: column; gap: 6px; }
  .identity-why { color: #F2C94C; font-size: 11px; line-height: 1.45; margin: 0; }
  .export-action.primary { background: #3A5A80; border-color: #4A72A0; color: #FFF; }
  .export-action:disabled { opacity: 0.5; cursor: default; }

  .build-log { display: flex; flex-direction: column; gap: 5px; }
  .build-result { display: flex; align-items: center; gap: 8px; font-size: 11px; flex-wrap: wrap; }
  .build-result.bad { color: #E57373; }
  .build-result code { color: #AAA; font-size: 10.5px; }
  .log-lines {
    margin: 0; max-height: 220px; overflow: auto; background: #141414; border: 1px solid #2E2E2E;
    border-radius: 4px; padding: 6px 8px; color: #9A9A9A; font-size: 10.5px; line-height: 1.5;
    font-family: ui-monospace, Menlo, Consolas, monospace; white-space: pre-wrap; word-break: break-word;
  }
  .build-log.failed .log-lines { border-color: #4A2A2A; }
  .build-log.ok .log-lines { border-color: #2A4A38; }

  .export-history { list-style: none; margin: 0 0 6px; padding: 0; font-size: 11px; }
  .export-history li { display: flex; align-items: center; gap: 6px; padding: 2px 0; min-width: 0; }
  .export-history li.bad { color: #C08080; }
  .hist-mark { color: #39D98A; width: 10px; }
  .export-history li.bad .hist-mark { color: #E57373; }
  .hist-name { flex: 0 0 auto; max-width: 140px; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .hist-fmt { color: #777; font-size: 9.5px; text-transform: uppercase; letter-spacing: 0.4px; }
  .hist-path {
    flex: 1; min-width: 0; color: #777; font-size: 10px;
    overflow: hidden; text-overflow: ellipsis; white-space: nowrap; direction: rtl; text-align: left;
  }
  .hist-path.bad { color: #C08080; direction: ltr; }
  .link {
    background: none; border: none; color: #5B9BD5; font-family: inherit; font-size: 10.5px;
    padding: 0; cursor: pointer; white-space: nowrap;
  }
  .link:hover { color: #7BB3E5; text-decoration: underline; }

  .shortcut {
    width: 100%; box-sizing: border-box; background: #1A1A1A; border: 1px solid #333;
    color: #DDD; border-radius: 4px; padding: 3px 6px; font-size: 12px; cursor: pointer;
    text-align: left; font-family: inherit;
  }
  .shortcut:hover { border-color: #5B9BD5; }
  .shortcut.capturing { border-color: #F2C94C; color: #F2C94C; background: #241f10; }
  .shortcut-notes { margin: 0; padding-left: 14px; display: flex; flex-direction: column; gap: 3px; }
  .shortcut-notes li { font-size: 11px; line-height: 1.45; }
  .shortcut-notes li.warn { color: #E0A05C; }
  .shortcut-notes li.info { color: #8a8a94; }
  .val {
    color: #DDD;
    font-size: 11px;
    background: #1A1A1A;
    padding: 4px 6px;
    border-radius: 3px;
    border: 1px solid #333;
    flex: 1;
    min-width: 0;
    font-family: inherit;
    outline: none;
    height: 26px;
  }

  .val:focus {
    border-color: #5B9BD5;
  }

  .val-textarea {
    height: auto;
    resize: vertical;
    min-height: 54px;
    line-height: 1.4;
  }

  .val-error { border-color: #C45454 !important; }
  .val-warn  { border-color: #C4A854 !important; }
  .val-ok    { border-color: #5B9B5B !important; }

  /* --- Export tab --- */
  .val-mono { font-family: 'Consolas', 'Courier New', monospace; letter-spacing: 0.3px; }
  .val[readonly] { background: #161616; color: #9A9A9A; cursor: default; }
  .val[readonly]:focus { border-color: #333; }
  .export-row { display: flex; align-items: center; gap: 6px; width: 100%; min-width: 0; }
  .export-action {
    height: 28px; padding: 0 16px; border-radius: 3px; font-size: 11px; cursor: pointer;
    background: #2A6EBB; color: #FFF; border: 1px solid #3279C9; white-space: nowrap;
  }
  .export-action:hover { background: #3279C9; }
  .export-regen {
    height: 26px; padding: 0 10px; border-radius: 3px; font-size: 11px; cursor: pointer;
    background: #2A2A2A; color: #DDD; border: 1px solid #444; white-space: nowrap;
  }
  .export-regen:hover { background: #333; border-color: #666; }
  .export-build-note {
    font-size: 11px; color: #999; line-height: 1.4;
    white-space: normal; overflow-wrap: anywhere; min-width: 0;
  }

  /* Segmented Auto/On/Off toggle (no combobox for <5 options) */
  .seg { display: inline-flex; border: 1px solid #444; border-radius: 3px; overflow: hidden; }
  .seg-btn {
    height: 26px; padding: 0 12px; font-size: 11px; cursor: pointer;
    background: #222; color: #BBB; border: none; border-right: 1px solid #444;
  }
  .seg-btn:last-child { border-right: none; }
  .seg-btn:hover { background: #2C2C2C; color: #DDD; }
  .seg-active, .seg-active:hover { background: #2A6EBB; color: #FFF; }
  .export-cost {
    font-size: 11px; color: #777; font-family: 'Consolas', monospace; white-space: nowrap;
  }
  .export-cost.cost-on { color: #E0A23C; }

  /* Scripting modules — a checklist, disabled in Auto mode (the list follows the scripts there). */
  .module-list { display: flex; flex-direction: column; gap: 2px; width: 100%; }
  .module-row {
    display: flex; align-items: baseline; gap: 8px; font-size: 11px; color: #CCC;
    padding: 2px 4px; border-radius: 3px; cursor: pointer;
  }
  .module-row:hover { background: #222; }
  .module-row.module-off { color: #666; }
  .module-row input { margin: 0; flex: none; }
  .module-row input:disabled { cursor: default; }
  .module-id { font-family: 'Consolas', monospace; min-width: 148px; flex: none; }
  .module-summary { color: #888; flex: 1 1 auto; }
  .module-off .module-summary { color: #555; }
  .module-tag {
    flex: none; font-size: 10px; color: #8A7A4A; border: 1px solid #4A4230;
    border-radius: 3px; padding: 0 4px;
  }
  .module-row.module-missing { color: #C4A854; cursor: default; }
  .module-row.module-missing .module-summary { color: #8A7A4A; }
  .penable-btn {
    flex: none; font-size: 10px; padding: 1px 7px; border: 1px solid #444; border-radius: 4px;
    background: transparent; color: #BBB; cursor: pointer;
  }
  .penable-btn:hover { border-color: #5B9BD5; color: #5B9BD5; }
  .module-rejected { color: #C45454; }

  .validation-row {
    grid-column: span 4;
    padding: 0 2px;
  }

  .validation-msg {
    font-size: 13px;
    line-height: 1.3;
  }

  .msg-red    { color: #C45454; }
  .msg-yellow { color: #C4A854; }
  .msg-green  { color: #5B9B5B; }

  select.val {
    cursor: pointer;
    appearance: none;
    -webkit-appearance: none;
    padding-right: 20px;
    background-image: url("data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' width='10' height='6'%3E%3Cpath d='M0 0l5 6 5-6z' fill='%23888'/%3E%3C/svg%3E");
    background-repeat: no-repeat;
    background-position: right 6px center;
  }

  .info-row {
    grid-column: span 4;
    display: flex;
    gap: 6px;
    padding: 1px 2px;
    align-items: baseline;
  }

  .info-label {
    font-size: 9px;
    color: #5B9BD5;
    text-transform: uppercase;
    letter-spacing: 0.3px;
    flex-shrink: 0;
    min-width: 46px;
    user-select: none;
  }

  .info-value {
    font-size: 10px;
    color: #888;
    flex: 1;
    min-width: 0;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
    user-select: text;
  }

  .bg-layer-buttons {
    grid-column: span 4;
    display: flex;
    gap: 3px;
  }

  .bg-layer-btn {
    flex: 1;
    display: flex;
    flex-direction: column;
    align-items: center;
    gap: 3px;
    padding: 6px 0;
    background: #1A1A1A;
    border: 1px solid #333;
    border-radius: 3px;
    color: #666;
    cursor: pointer;
    font-family: inherit;
  }

  .bg-layer-btn:hover {
    border-color: #555;
    color: #AAA;
  }

  .bg-layer-btn.active {
    border-color: #5B9BD5;
    color: #5B9BD5;
    background: #0D2A3E;
  }

  .bg-layer-label {
    font-size: 8px;
    text-transform: uppercase;
    letter-spacing: 0.3px;
    line-height: 1;
  }

  .zorder-hint {
    grid-column: span 4;
    font-size: 8px;
    color: #5B9BD5;
    text-transform: uppercase;
    letter-spacing: 0.5px;
    text-align: center;
    user-select: none;
  }

  .zorder-row {
    grid-column: span 4;
    display: flex;
    align-items: center;
    gap: 4px;
    padding: 2px;
    border-radius: 3px;
    opacity: 0.4;
  }

  .zorder-row.enabled {
    opacity: 1;
  }

  .zorder-label {
    font-size: 10px;
    color: #DDD;
    flex: 1;
    min-width: 0;
  }

  .zorder-status {
    font-size: 9px;
    color: #555;
    text-transform: uppercase;
    letter-spacing: 0.3px;
    margin-right: 4px;
  }

  .zorder-row.enabled .zorder-status {
    color: #5B9BD5;
  }

  .zorder-btn {
    width: 20px;
    height: 20px;
    display: flex;
    align-items: center;
    justify-content: center;
    background: #252525;
    border: 1px solid #333;
    border-radius: 3px;
    color: #888;
    cursor: pointer;
    padding: 0;
    flex-shrink: 0;
  }

  .zorder-btn:hover {
    border-color: #5B9BD5;
    color: #DDD;
  }

  .zorder-btn:disabled {
    opacity: 0.2;
    pointer-events: none;
  }

  .bg-swatch {
    width: 100%;
    height: 26px;
    border-radius: 3px;
    border: 1px solid #555;
    cursor: pointer;
    padding: 0;
  }

  .bg-swatch:hover {
    border-color: #5B9BD5;
  }

  .placeholder {
    grid-column: span 4;
    display: flex;
    align-items: center;
    justify-content: center;
    padding: 20px;
    color: #444;
    font-size: 11px;
  }

  /* Same R/C/P chips LayerEffectsSection draws for the Image and Texture layers, so the Solid and
     Gradient sections' tools do not look like a different control. */
  .layer-tool-btn {
    width: 18px;
    height: 16px;
    background: #1A1A1A;
    border: 1px solid #333;
    border-radius: 3px;
    color: #777;
    font-size: 9px;
    font-family: inherit;
    cursor: pointer;
    flex-shrink: 0;
    padding: 0;
    line-height: 1;
  }

  .layer-tool-btn:hover {
    border-color: #5B9BD5;
    color: #DDD;
  }

  .layer-tool-btn:disabled {
    opacity: 0.3;
    pointer-events: none;
  }
  .set-note {
    margin: 4px 0 0;
    font-size: 10.5px;
    line-height: 1.35;
    color: var(--text-muted, #9a9a9a);
  }
  .set-manage-link {
    margin-top: 5px;
    font: inherit;
    font-size: 10.5px;
    padding: 0;
    border: 0;
    background: transparent;
    color: var(--accent, #5b9bd5);
    cursor: pointer;
  }
  .set-manage-link:hover { text-decoration: underline; }
  .osc-targets { box-sizing: border-box; width: 100%; min-height: 54px; padding: 4px 6px; background: var(--pp-field-bg, #1A1A1A); border: 1px solid var(--pp-field-border, #333); border-radius: var(--pp-field-radius, 3px); color: var(--pp-field-fg, #DDD); font: 11px ui-monospace, monospace; resize: vertical; }
</style>
