<script>
  import { hostInitialisationData } from '../../shared/hostBridge.js';
  import {setRehearsalLoop,takeOverBandRig,setBandFollow,setTabletRemote,hardwareOffer,readHardwareControls,importHardwarePanel, importPanelProfile, openHardwarePanel} from "../stores/instrumentHost.js";
  let bandLink=$state("");
  import {setTalkbackInput, hasPro} from '../stores/instrumentHost.js';
  import PluginSwapReview from "./PluginSwapReview.svelte";
  import { isHostAvailable } from '../bridge/bridge.js';
  import { rangeCommand, startMacroLearn, finishMacroLearn, cancelMacroLearn } from '../stores/instrumentHost.js';
  import SoundMark from './SoundMark.svelte';
  import ModulationSources from './ModulationSources.svelte';
  import ModulationTarget from './ModulationTarget.svelte';
  import MasterEq from './MasterEq.svelte';
  import { hostNativeDock, setNativeDockVisible, nativeDockHoverFlyOut, setNativeDockHoverFlyOut } from './hostNativeDock.js';
  const nativeDockSupported = !!hostInitialisationData()?.hostDockLayout?.[0];
  let nativeDockVisible = $state(true);
  let nativeDockHover = $state(nativeDockHoverFlyOut());
  import HostConfirmButton from './HostConfirmButton.svelte';
  import HostPickupIndicator from './HostPickupIndicator.svelte';
  import HostPartIssueIcons from './HostPartIssueIcons.svelte';
  import { hostRackIssues } from '../stores/hostPartIssues.js';
  import '../styles/hostage-theme.css';
  import HostageLogo from '../components/HostageLogo.svelte';
  /**
   * InstrumentHostView.svelte — the Hostage workspace.
   *
   * Left column: the rack — parts in order, click to focus, per-part mixer and the focused
   * part's MIDI zone. Right column: the instrument browser over the native catalogue, the
   * scan controls and the quarantine list. Everything here renders the latest
   * `instrumentHostState` push and sends commands; the native side stays authoritative
   * (a control that "didn't take" reverts on the next push instead of lying).
   *
   * The native plug-in editor pane is the NEXT increment — loading works from here already,
   * the vendor UI does not show yet.
   */
  import { onDestroy, tick, untrack } from 'svelte';
  import {
    hostState,
    undoHostEdit, redoHostEdit, jumpHostHistory,
    hostMidiActivity, hostSurface, hostScanLog, hostLastError, hostProOffer, hostSaveNotice, hostAudioDevices, initInstrumentHostBridge,
    filterInstruments, filterEffects, pollPluginFolders, scanNoticedModules, dismissPluginNotice, scanForInstruments, addScanPath, browseScanPath, removeScanPath, clearQuarantine,
    addRackPart, addLiveInput, mapNamedInput, configureLiveInput, muteInputs, editSelectedParts, removeRackPart, moveRackPart, focusRackPart, setKnobsFollow, loadInstrument, unloadInstrument,
    setPartMixer, setPartMidiRules, hostPanic, openEditor, closeEditor, floatEditor, closeEditorWindow,
    requestAudioDevices, setTempoSync, setMidiClockOutput, setAudioDevice, measureRoundTrip, cancelRoundTrip, setOutputLevel, setOutputPairs, setMidiInputEnabled, setMackieSection,
    hostProject, hostBuild, requestHostProject, setHostProject, buildHostProduct, setTryAsPlayer,
    creatorCanBuild, installCreatorLicence, removeCreatorLicence,
    adoptLegacyData, declineLegacyData,
    hostParameters, emptyHostParameters, filterParameters, requestParameters,
    parameterControlKind, setParameterText, groupParameters, assignedParameterIds, parameterPlaces, isBipolarParameter, quickLearnParameter,
    setParameter, resetParameter, beginParameterGesture, endParameterGesture,
    addControlPage, removeControlPage, renameControlPage, assignControlSlot, clearControlSlot, setControlSlotValue,
    hostMidiLearn, learnControlSlotMidi, cancelMidiLearn, clearControlSlotMidi,
    hostParamLearn, learnControlSlotParameter, cancelLearnControlSlotParameter,
    toggleParameterFavourite, parameterShortlist,
    hostArpStep,
    hostCanvasDrag, transferChainBlock, loadLibraryRecord, loadPartFile, importShowDocument,
    hostChordLearn, learnKeyChord, cancelKeyChordLearn, clearKeyChord,
    walkPartPreset,
    setPresetAudition,
    generateControlPages,

    saveUserPreset, saveRackToLibrary, saveChainToLibrary,

    addEffect, removeEffect, moveEffect, setInsertLane, setEffectMix, setEffectFailSilent, setEffectBypassed, openEffectEditor,
    reorderIndexForDrop, setPluginArtwork, clearPluginArtwork, customArtworkIds,
    hostParamDrag,
    addMacro, removeMacro, renameMacro, setMacroValue, addMacroTarget, removeMacroTarget, setMacroTargetOptions,
    addReturn, removeReturn, renameReturn, setReturnLevel, setSendLevel, showSurfaceStagePage,
    setExtraOut, removeExtraOut, setHardwareConfig, clearHardware, sendHardwareProgram, setPluginMidiOutput,
    setPartMidiSource, hostKeyboardMode, showPartRange, showKeyboardPlay, partColor, midiSourceWouldLoop,
    captureHardwarePatch, cancelHardwarePatchCapture, finishHardwarePatchCapture,
    clearHardwarePatch, sendHardwarePatch, setHardwareRestorePolicy, setHardwareHandshake,
    hostPatchCapture, hostPatchSends, hostPatchPrompt,
    hostPatchCompare, compareHardwarePatch, clearPatchCompare, hostLibrary as hostLibraryStore,
    transportPlay, transportContinue, transportStop, setTransportPosition,
    setTempo, setTimeSignature, setExternalClock,
    setPartArp, setPartMidiFx,
    midiSlotTypes, midiSlotLabels,
    addMidiSlot, removeMidiSlot, moveMidiSlot, setMidiSlotBypassed, setMidiSlotOptions,
    setStageLock, beginStageUnlock, cancelStageUnlock,
    surfaceStatusText,
  } from '../stores/instrumentHost.js';
  const surfaceStatus = $derived(surfaceStatusText($hostSurface));
  import PropertyToggle from '../properties/PropertyToggle.svelte';
  import { selectAllOnFocus } from '../utils/selectOnFocus.js';
  import ScrubValue from '../components/controls/ScrubValue.svelte';
  import ParamBar from '../components/controls/ParamBar.svelte';
  import {effectMeasurements} from '../stores/hostMeters.js';
  import LiveInputTools from "./LiveInputTools.svelte";
  import EffectReading from './EffectReading.svelte';
  import Knob from '../components/controls/Knob.svelte';
  import HostAppearance from './HostAppearance.svelte';
  import { skinStyle, palettes } from '../utils/hostageSkin.js';
  import { readStoredJson, writeStoredJson } from '../utils/localStorageState.js';
  import { setControlScreenSkin } from '../stores/instrumentHost.js';
  const appearance = readStoredJson('hostage.appearance', {}) || {};
  let programSkin = $state(palettes[appearance.program] ? appearance.program : 0);
  let stageSkin = $state(palettes[appearance.stage] ? appearance.stage : -1);
  function chooseSkin(area, id) {
    if (area === 'controller') { setControlScreenSkin(id); return; }
    if (area === 'program') programSkin = id;
    if (area === 'stage') stageSkin = id;
    writeStoredJson('hostage.appearance', {program:programSkin, stage:stageSkin});
  }
  import HostCommandPalette from './HostCommandPalette.svelte';
  let commandPaletteOpen = $state(false);
  import HostZoneEditor from './HostZoneEditor.svelte';
  import MacroTargetBand from './MacroTargetBand.svelte';
  import PerformancePanel from './PerformancePanel.svelte';
  import HostMixerPanel from './HostMixerPanel.svelte';
  import LayerGroupsPanel from './LayerGroupsPanel.svelte';
  import BuildPatternHead from './performance/BuildPatternHead.svelte';
  import MidiChainPanel from './MidiChainPanel.svelte';
  import HostRackCanvas from './HostRackCanvas.svelte';
  import PluginTile from './PluginTile.svelte';
  import HostPartCost from './HostPartCost.svelte';
  import HostPartIdentity from './HostPartIdentity.svelte';
  import HostPartPicker from './HostPartPicker.svelte';
  import { hostPartTitle as partTitle, hostPartLabel, hostEffectTargets,
    hostTargetContext } from '../utils/hostTargetContext.js';
  import ChevronUp from 'lucide-svelte/icons/chevron-up';
  import ChevronDown from 'lucide-svelte/icons/chevron-down';
  import AppWindow from 'lucide-svelte/icons/app-window';
  import PictureInPicture2 from 'lucide-svelte/icons/picture-in-picture-2';
  import Unplug from 'lucide-svelte/icons/unplug';
  import Trash2 from 'lucide-svelte/icons/trash-2';
  import KeyboardMusic from 'lucide-svelte/icons/keyboard-music';
  import Crosshair from 'lucide-svelte/icons/crosshair';
  import SoundBrowser from './SoundBrowser.svelte';
  import { sounds } from './sounds/soundsBrowser.svelte.js';
  import HostLibraryPanel from './HostLibraryPanel.svelte';
  import HostSurfacePanel from './HostSurfacePanel.svelte';
  import Ctrl49ScreenCard from './Ctrl49ScreenCard.svelte';
  import ProductPanel from './ProductPanel.svelte';
  import HostShowsPanel from './HostShowsPanel.svelte';
  import ReliabilityPanel from './ReliabilityPanel.svelte';
  import LicencePanel from './LicencePanel.svelte';
  import HostProOffer from './HostProOffer.svelte';
  import HostKeyboard from './HostKeyboard.svelte';
  import StageView from './StageView.svelte';
  import RehearsePanel from './RehearsePanel.svelte';
  import { hardwareKeyboardNotes, hostMeters } from '../stores/hostMeters.js';
  import { evenLevel } from '../utils/rackLevel.js';
  import { rackNoteStatus } from '../utils/rackNote.js';
  import HostLineCheck from './HostLineCheck.svelte';
  import HostMidiMapping from './HostMidiMapping.svelte';
  import HostOscOutputs from './HostOscOutputs.svelte';
  import HostOutputMapping from './HostOutputMapping.svelte';
  import HostInputMapping from './HostInputMapping.svelte';
  import PracticePanel from './PracticePanel.svelte';
  import { noteName } from '../utils/pianoGeometry.js';
  import {
    restoreHostNavigation,
    storeHostNavigation,
    toggleHostUtility,
  } from '../utils/hostNavigation.js';
  import {
    clampDockHeight,
    preferredDockHeight,
    restoreDockHeights,
    storeDockHeights,
  } from '../utils/hostDockSizing.js';

  initInstrumentHostBridge();

  let search = $state('');
  let newScanPath = $state('');
  let paramSearch = $state('');
  let paramDiagnostics = $state(false);
  // Persisted with the Performance: the native side waits for the actual preset commit and
  // plays the configured phrase into that part alone. This view only edits the recipe.
  let audition = $derived($hostState.rack.presetAudition);
  let soundBrowser = $state(null);
  let hostMode = $state('build');
  let routingEditDisabled = $derived($hostState.stageLocked || !hasPro($hostState.licence.edition));
  let observePluginFolders = $derived(hostMode === 'build' && !$hostState.stageLocked);
  $effect(() => {
    if (!observePluginFolders || !isHostAvailable()) return;
    const timer = window.setInterval(pollPluginFolders, 15000);
    pollPluginFolders();
    return () => window.clearInterval(timer);
  });
  let buildHold = $state(false);
  let unlockRequested = $state(false);
  let buildHoldTimer;
  let pendingDestructive = $state('');
  let destructiveTimer;
  let activeParameterGesture = null;
  const restoredNavigation = restoreHostNavigation();
  let buildWorkspace = $state(restoredNavigation.workspace);
  let activeUtility = $state(restoredNavigation.utility);
  let requiredInputs = $derived(parts.filter(p=>p.liveInput || (p.hardware && (p.inputConnection || p.audioReturnChannel >= 0))));
  let showInputMap = $state(false);
  function openInputMap() { activeUtility = 'devices'; showInputMap = true; }

  // The drawer down the right of the workspace: the Library opened beside the rack is a column of
  // the rack instead (the drawer's own condition, below).
  const utilityDrawerOpen = $derived(!!activeUtility && (activeUtility !== 'library' || buildWorkspace !== 'rack'));

  const buildWorkspaces = [
    { id: 'rack', label: 'Rack' },
    { id: 'sounds', label: 'Sounds' },
    { id: 'performance', label: 'Performance' },
    { id: 'practice', label: 'Practice' },
    { id: 'mixer', label: 'Mixer' },
    { id: 'layers', label: 'Layers' },
    { id: 'controller', label: 'Controller' },
  ];
  // Which program this is (docs/design/hostage-creator-editor-player.md). A player — installed
  // as one, or the editor trying its show — makes no screens or pages and does not build; the
  // host refuses those commands, and these hide the buttons that would only be refused.
  let player = $derived($hostState.player === true);
  // Build product is the creator's (HoSTage itself), not a product's or a player's: those make players.
  let creator = $derived($hostState.creator);
  let creatorLicenceText = $state('');
  let legacyData = $derived($hostState.product.data);
  const legacyAsking = $derived(legacyData.legacy === 'offered' || legacyData.legacy === 'pending');
  // The answer the earlier-rig question was folded on: a new one ("Bring it over" makes it
  // "pending") opens it again.
  let legacyFoldedOn = $state(null);
  const legacyFolded = $derived(legacyFoldedOn !== null && legacyFoldedOn === legacyData.legacy);
  let playerInstalled = $derived($hostState.playerInstalled === true);
  const hostUtilities = [
    { id: 'shows', label: 'Shows' },
    { id: 'library', label: 'Library' },
    { id: 'devices', label: 'Audio & MIDI' },
    { id: 'appearance', label: 'Appearance' },
    { id: 'project', label: 'Project' },
    { id: 'product', label: 'Product' },
    { id: 'health', label: 'Health' },
    { id: 'licence', label: 'Edition' },
  ];

  $effect(() => storeHostNavigation({ workspace: buildWorkspace, utility: activeUtility }));
  $effect(() => {
    const lockError = $hostLastError;
    if ($hostState.stageLocked) {
      hostMode = 'stage';
      if (unlockRequested && lockError.includes('Hold Build')) unlockRequested = false;
    }
    else if (unlockRequested) {
      unlockRequested = false;
      buildHold = false;
      hostMode = 'build';
    }
  });

  let historyOpen = $state(false);
  function enterStage() {
    if (hostMode === 'stage') return;
    hostLastError.set('');
    hostMode = 'stage';
    setStageLock(true);
  }

  function beginBuildHold(event) {
    if (hostMode !== 'stage' || buildHold) return;
    if (event?.type === 'keydown' && event.key !== 'Enter' && event.key !== ' ') return;
    event?.preventDefault();
    hostLastError.set('');
    unlockRequested = false;
    buildHold = true;
    beginStageUnlock();
    clearTimeout(buildHoldTimer);
    buildHoldTimer = setTimeout(() => {
      if (!buildHold) return;
      buildHold = false;
      unlockRequested = true;
      setStageLock(false);
    }, 1000);
  }

  function cancelBuildHold(event) {
    if (event?.type === 'keyup' && event.key !== 'Enter' && event.key !== ' ') return;
    if (!buildHold) return;
    clearTimeout(buildHoldTimer);
    buildHold = false;
    cancelStageUnlock();
  }

  function cancelBuildHoldWhenHidden() {
    if (document.visibilityState !== 'hidden') return;
    cancelBuildHold();
    finishParameterGesture();
  }

  function startParameterGesture(partId, id) {
    if (activeParameterGesture?.partId === partId && activeParameterGesture?.id === id) return;
    finishParameterGesture();
    activeParameterGesture = { partId, id };
    beginParameterGesture(partId, id);
  }

  function finishParameterGesture() {
    if (!activeParameterGesture) return;
    const { partId, id } = activeParameterGesture;
    activeParameterGesture = null;
    endParameterGesture(partId, id);
  }

  function cancelTransientInput() {
    cancelBuildHold();
    finishParameterGesture();
  }

  function guardedAction(key, action) {
    if (pendingDestructive === key) {
      clearTimeout(destructiveTimer);
      pendingDestructive = '';
      action();
      return;
    }
    pendingDestructive = key;
    clearTimeout(destructiveTimer);
    destructiveTimer = setTimeout(() => (pendingDestructive = ''), 5000);
  }

  onDestroy(() => {
    clearTimeout(buildHoldTimer);
    clearTimeout(destructiveTimer);
    if (buildHold) cancelStageUnlock();
    finishParameterGesture();
  });
  let preparedUtility = '';
  $effect(() => {
    const utility = activeUtility;
    if (!utility) { preparedUtility = ''; return; }
    if (utility === preparedUtility) return;
    preparedUtility = utility;
    if (utility === 'devices') requestAudioDevices();
    else if (utility === 'project') requestHostProject();
  });

  // The rack column has two readings of the same thing: the list you edit from, and the
  // picture of where the sound goes. A toggle rather than a replacement — the list is
  // keyboard-navigable and carries the per-part mixer, the canvas does neither, so neither
  // one gets to be the only way in.
  let rackView = $state('list');

  // --- the dock ---------------------------------------------------------------------------
  // One strip along the bottom showing whatever you selected, instead of every editor stacked
  // down the rack column. The tab list is derived, not fixed: with no part focused only the
  // rack-wide chains apply, and the parameter view appears once something is inspectable.
  let dockOpen = $state(true);
  let dockTab = $state('sounds');
  let chainSection = $state('midi');
  let chainSlot = $state('');
  let chainEffect = $state('');
  let dockExpanded = $state(false);
  let soundCatalogueOpen = $state(false);
  let soundsDockActive = $derived(dockOpen && dockTab === 'sounds');
  // What the patch being captured will be called. Typed while the capture is running, so it
  // is asked for at the moment the player knows the answer rather than afterwards.
  let patchName = $state('');
  // Hand-written handshake patterns: several per field, separated by semicolons, because a
  // pattern is itself bytes separated by spaces.
  const splitPatterns = (text) => String(text ?? '').split(/[;\n]/).map((t) => t.trim()).filter(Boolean);
  const joinPatterns = (list) => (Array.isArray(list) ? list : []).join('; ');
  function updateCustomHandshake(part, changes) {
    const current = part.hardwareHandshake ?? {};
    setHardwareHandshake(part.partId, { ...current, mode: 'custom', ...changes });
  }
  function handshakeSummary(send) {
    const parts = [];
    if (send.acknowledged) parts.push(`${send.acknowledged} acknowledged`);
    if (send.refusals) parts.push(`${send.refusals} refused`);
    if (send.unanswered) parts.push(`${send.unanswered} unanswered`);
    return parts.join(', ');
  }

  /** Bytes as something a person reads. A patch is a few hundred; a bank is tens of
      thousands, and "38912" says less than "38 KB" about whether the whole thing arrived. */
  const patchSize = (bytes) => (bytes >= 1024 ? `${Math.round(bytes / 1024)} KB` : `${bytes} bytes`);
  /** A byte the way a synth manual writes it; a byte that is not there reads as absent. */
  const hex = (b) => (b < 0 ? '—' : b.toString(16).toUpperCase().padStart(2, '0') + 'h');
  // Which saved patch to compare the part's against.
  let compareRecordId = $state('');
  const restoredDockHeights = restoreDockHeights();
  let dockHeights = $state(restoredDockHeights);
  let dockHeight = $state(preferredDockHeight('sounds'));
  let buildContentHeight = $state(0);
  let dockContentElement = $state(null);
  let dockFitRequest = 0;
  let gripping = $state(false);
  let gripStartY = 0;
  let gripStartHeight = 0;

  function gripDown(event) {
    dockExpanded = false;
    gripping = true;
    gripStartY = event.clientY;
    gripStartHeight = dockHeight;
    event.currentTarget.setPointerCapture?.(event.pointerId);
  }
  function gripMove(event) {
    if (!gripping) return;
    // Dragging up grows the dock, which is why the delta is inverted.
    dockHeight = clampDockHeight(gripStartHeight + (gripStartY - event.clientY), buildContentHeight);
  }
  function gripUp() {
    if (!gripping) return;
    gripping = false;
    dockHeights = { ...dockHeights, [dockTab]: dockHeight };
  }

  async function fitDock(tab = dockTab, forgetManualHeight = false) {
    if (forgetManualHeight && dockHeights[tab] !== undefined) {
      const next = { ...dockHeights };
      delete next[tab];
      dockHeights = next;
    }
    const request = ++dockFitRequest;
    await tick();
    if (request !== dockFitRequest || tab !== dockTab || !dockOpen) return;
    const remembered = dockHeights[tab];
    const preferred = preferredDockHeight(tab, dockContentElement?.scrollHeight ?? 0, buildContentHeight);
    dockHeight = dockExpanded
      ? Math.max(140, buildContentHeight - 180)
      : clampDockHeight(remembered ?? preferred, buildContentHeight);
  }

  function resetDockHeight() { void fitDock(dockTab, true); }

  function toggleDockExpanded() {
    dockExpanded = !dockExpanded;
    dockOpen = true;
    void fitDock();
  }

  $effect(() => storeDockHeights(dockHeights));

  function selectDockTab(id) {
    // Clicking the tab you are on collapses the dock — the same gesture that opened it.
    if (dockOpen && dockTab === id) { dockOpen = false; return; }
    dockTab = id;
    dockExpanded = false;
    dockOpen = true;
  }


  async function showSounds(text = '') {
    // The Sounds page, when it is open, is where a search lands; otherwise the dock's tab.
    if (buildWorkspace !== 'sounds') {
      buildWorkspace = 'rack';
      dockTab = 'sounds';
      dockOpen = true;
      await tick();
    }
    sounds.search(text);
  }

  function chooseUtility(id) {
    activeUtility = toggleHostUtility(activeUtility, id);
  }

  async function inspectPartIssue(partId, issue) {
    focusBuildPart(partId, { followEditor: false });
    if (issue.target === 'health' || issue.target === 'devices') {
      activeUtility = issue.target;
      await tick();
      document.querySelector('[data-testid="host-utility-drawer"] button')?.focus();
    } else if (issue.target === 'mixer') {
      activeUtility = '';
      buildWorkspace = 'mixer';
      await tick();
      document.querySelector(`[data-part-id="${CSS.escape(partId)}"] .fader`)?.focus();
    } else if (issue.target === 'part') {
      activeUtility = '';
      buildWorkspace = 'rack';
      rackView = 'list';
      await tick();
      document.querySelector(`[data-rack-part-id="${CSS.escape(partId)}"] [data-testid="part-active"]`)?.focus();
    } else {
      activeUtility = '';
      buildWorkspace = 'rack';
      dockTab = issue.target;
      dockOpen = true;
      if (issue.target === 'routing') requestAudioDevices();
      await tick();
      document.querySelector(issue.target === 'zone' ? '[data-testid="zone-channel"]' : '.hw-config select')?.focus();
    }
  }

  let instruments = $derived(filterInstruments($hostState.instruments, search));
  let effects = $derived(filterEffects($hostState.effectClasses, search));

  let assignedIds = $derived(assignedParameterIds($hostState, paramTargetId));
  let places = $derived(parameterPlaces($hostState, paramTargetId));
  const focusOnMount = (node) => { node.focus(); node.select(); };
  let paramAssignedOnly = $state(false);
  let visibleParameters = $derived(
    filterParameters($hostParameters.parameters, paramSearch)
      .filter((p) => !paramAssignedOnly || assignedIds.has(p.id)));
  // The plug-in's own hierarchy, folded: groups collapse so four hundred parameters read as
  // a dozen headings. A search or an active filter opens everything — hiding a match inside
  // a closed group is worse than a long list — and a single-group registry never collapses,
  // because a closed list with one heading is just an empty panel with extra steps.
  let parameterGroups = $derived(groupParameters(visibleParameters));
  let shortlist = $derived(parameterShortlist($hostParameters.parameters,
                                              $hostParameters.favourites,
                                              $hostParameters.touched));
  let openGroups = $state({});
  let groupsForcedOpen = $derived(
    paramSearch.trim() !== '' || paramAssignedOnly || parameterGroups.length <= 1);
  // The parameter the armed learn slot points at, so its ⚡ can show as listening.
  let armedParameterId = $derived.by(() => {
    if (!$hostMidiLearn.armed) return '';
    const slot = $hostState.rack.pages.find((p) => p.pageId === $hostMidiLearn.pageId)
      ?.slots.find((sl) => sl.slotId === $hostMidiLearn.slotId);
    return slot && slot.partId === paramTargetId ? slot.parameterId : '';
  });

  // The parameter view's target: the focused part by default, or an effect the user asked
  // to inspect (its "P" button). Only a focus CHANGE or the target vanishing resets it —
  // every state push re-derives the part objects, and resetting on mere identity churn
  // would knock an effect inspection back to the part on any unrelated mutation. Since
  // Stage 5 every part answers — an empty or hardware part still has its mixer addresses.
  let paramTargetId = $state('');
  let lastFocusedPartId = $state('');
  let effectTargets = $derived(hostEffectTargets($hostState.rack));
  let allEffects = $derived(effectTargets.map(target => target.effect));
  let paramContext = $derived(hostTargetContext($hostState.rack, paramTargetId));
  let ownerEffects = $derived(effectTargets.filter(target => target.ownerId === paramContext?.ownerId));
  $effect(() => {
    const focusedTarget = focusedPart ? focusedPart.partId : '';
    const targetStillExists = paramTargetId
      && (paramTargetId === focusedTarget
          || allEffects.some((e) => e.effectId === paramTargetId && e.hasProcessor));
    if (focusedPartId !== lastFocusedPartId || !targetStillExists) {
      lastFocusedPartId = focusedPartId;
      paramTargetId = (focusedPart?.liveInput && focusedPart.effects.find(e => e.hasProcessor)?.effectId) || focusedTarget;
    }
  });
  // The hardware config needs the MIDI-output list, and so does a plug-in that sends MIDI;
  // enumeration stays on demand.
  $effect(() => {
    if (focusedPart?.hardware || focusedPart?.liveInput || focusedPart?.producesMidi || focusedPart?.pluginMidiOutputId)
      requestAudioDevices();
  });
  // Re-request on target change AND when the returns roster changes — each return adds a
  // send address to every part's registry, and a stale list would hide it until a refocus.
  let nativeHeldSound = $derived(isHostAvailable() ? $hostState.heldSoundPart : '');
  let returnsStamp = $derived($hostState.rack.returns.map((r) => r.returnId).join(','));
  $effect(() => {
    returnsStamp;
    nativeHeldSound;
    // Controller uses the same parameter store for its instrument source. Reclaim the
    // selected insert's registry when returning to Rack, and don't compete while away.
    if (buildWorkspace !== 'rack') return;
    if (paramTargetId) requestParameters(paramTargetId);
    else hostParameters.set(emptyHostParameters());
  });
  let paramTargetName = $derived.by(() => {
    if (!paramTargetId) return '';
    if (focusedPart?.partId === paramTargetId) return partTitle(focusedPart);
    return allEffects.find((e) => e.effectId === paramTargetId)?.pluginName ?? '';
  });

  let selectedMacroId = $state('');
  let selectedMacro = $derived(
    $hostState.rack.macros.find((m) => m.macroId === selectedMacroId) ?? $hostState.rack.macros[0] ?? null);

  // Typed entry: double-click the value, type what the plug-in itself would print.
  let editingParamId = $state(null);
  let editingParamText = $state('');
  function beginParamEdit(parameter) {
    editingParamId = parameter.id;
    editingParamText = parameter.text;
  }
  function commitParamEdit(parameter) {
    if (editingParamId !== parameter.id) return;
    setParameterText(paramTargetId, parameter.id, editingParamText);
    editingParamId = null;
  }
  function stepIndexOf(parameter) {
    return Math.round(parameter.value * Math.max(1, parameter.numSteps - 1));
  }
  function nudgeParameterStep(parameter, delta) {
    const steps = parameter.numSteps;
    const index = Math.max(0, Math.min(steps - 1, stepIndexOf(parameter) + delta));
    setParameter(paramTargetId, parameter.id, steps > 1 ? index / (steps - 1) : 0);
  }

  // Neutral control pages: one is selected for viewing and for the parameter view's assign
  // action. Selection follows the list — a removed page falls back to the first remaining.
  let selectedPageId = $state('');
  let pages = $derived($hostState.rack.pages);
  let selectedPage = $derived(pages.find((p) => p.pageId === selectedPageId) ?? pages[0] ?? null);
  let firstEmptySlot = $derived(selectedPage?.slots.find((s) => !s.assigned) ?? null);

  function assignToSelectedPage(parameter) {
    if (!selectedPage || !firstEmptySlot || !paramTargetId) return;
    assignControlSlot(selectedPage.pageId, firstEmptySlot.slotId, paramTargetId, parameter.id);
  }
  let parts = $derived($hostState.rack.parts);
  // Part levels are linear 0..2 underneath (1 = unity); the rows read and write them in dB.
  const volumeDb = (v) => (v <= 0.001 ? -60 : Math.max(-60, Math.min(6, Math.round(20 * Math.log10(v) * 10) / 10)));
  const volumeFromDb = (db) => (db <= -60 ? 0 : Math.min(2, Math.pow(10, db / 20)));
  let transport = $derived($hostState.performance.transport);

  // Tap tempo: the average gap of the last four taps, if they came within two and a half
  // seconds of each other. One tap alone changes nothing.
  let taps = [];
  function tapTempo() {
    const now = performance.now();
    taps = [...taps.filter((t) => now - t < 2500), now].slice(-4);
    if (taps.length < 2) return;
    const gap = (taps.at(-1) - taps[0]) / (taps.length - 1);
    setTempo(Math.max(20, Math.min(300, Math.round(600000 / gap) / 10)));
  }
  let scales = $derived($hostState.performance.scales);
  let focusedPartId = $derived($hostState.rack.focusedPartId);
  let focusedPart = $derived(parts.find((p) => p.partId === focusedPartId) ?? null);
  // The focused hardware part's handshake, and what it comes to on its port.
  let hs = $derived(focusedPart?.hardwareHandshake ?? { mode: 'auto', ack: [], refuse: [], timeoutMs: 1000,
                                                         onTimeout: 'continue', onRefuse: 'stop', retries: 0 });
  let hsResolved = $derived(focusedPart?.hardwareHandshakeResolved ?? { active: false, id: '', name: '', source: 'none' });
  let lastScanLine = $derived($hostScanLog.at(-1) ?? '');
  let audioLine = $derived(
    $hostState.audio.running
      ? `${$hostState.audio.deviceName} · ${Math.round($hostState.audio.sampleRate / 100) / 10} kHz · ${$hostState.audio.bufferSize}`
        + ` · CPU ${Math.round($hostState.audio.cpu * 100)}%`
        + ($hostState.audio.xruns > 0 ? ` · ${$hostState.audio.xruns} xruns` : '')
      : $hostState.audio.enabled
        ? 'No audio device'
        : 'Audio off (browser preview)'
  );

  const latencySuffix = (ms) => (ms >= 0.05 ? ` · ${ms.toFixed(1)} ms` : '');

  // Tabs a part actually has. Routing stays offered whenever a part is focused — hardware,
  // sends and extra outs all live there and any of them can appear at any moment — but the
  // parameter view only exists once something is inspectable, so it comes and goes.
  let dockTabs = $derived([
    { id: 'sounds', label: 'Sounds' },
    ...(focusedPart
          ? [...(focusedPart.liveInput ? [] : [{ id: 'zone', label: 'Zone' }]), { id: 'chain', label: 'Chain' }, { id: 'routing', label: 'Routing' }]
          : []),
    ...(paramTargetId ? [{ id: 'params', label: 'Params' }] : []),
    { id: 'rack', label: 'Rack' },
  ]);

  // What the dock is editing, on the tab bar, so the answer is in one fixed place however far
  // the body has been scrolled.
  let dockSubject = $derived(dockTab === 'rack' ? 'Master, returns and macros'
                             : dockTab === 'params' ? (paramTargetName || 'Parameters')
                             : focusedPart ? partTitle(focusedPart) : 'Nothing focused');

  // A tab that stops applying must not leave the dock showing nothing — unloading the part
  // whose parameters you were reading is the ordinary way to get here.
  $effect(() => {
    if (!dockTabs.some((tab) => tab.id === dockTab))
      dockTab = dockTabs[0]?.id ?? 'rack';
  });

  $effect(() => {
    if (!dockOpen) return;
    // These are the changes that materially alter a tab's natural height. Transport pushes do
    // not belong here: measuring the dock on every beat would turn layout into a metronome.
    const contentStamp = [
      dockTab, buildContentHeight, focusedPartId, paramTargetId,
      focusedPart?.midiSlots?.length ?? 0,
      focusedPart?.effects?.length ?? 0,
      visibleParameters.length,
      $hostState.rack.returns.length,
      $hostState.rack.macros.length,
    ].join(':');
    contentStamp;
    // Not while the grip is held: a state push mid-drag would re-fit the dock and snap it back
    // to the height it had when the drag began.
    if (untrack(() => gripping)) return;
    void fitDock(dockTab);
  });

  const floatingOnly = (id) => $hostState.floatingOnlyEditorIds?.includes(id);
  const editorIsOpen = (id) => (floatingOnly(id) ? $hostState.floatingEditorPartIds : $hostState.editorOpenPartIds).includes(id);
  const floatingHint = 'This editor opens in its own window and cannot be docked.';
  function toggleEditor(part) {
    if (floatingOnly(part.partId)) return toggleFloating(part.partId);
    if ($hostState.editorOpenPartIds.includes(part.partId)) closeEditor(part.partId);
    else openEditor(part.partId);
  }

  function toggleFloating(id) {
    return $hostState.floatingEditorPartIds.includes(id) ? closeEditorWindow(id) : floatEditor(id);
  }

  function toggleEffectEditor(effectId) {
    if (floatingOnly(effectId)) return toggleFloating(effectId);
    if ($hostState.editorOpenPartIds.includes(effectId)) closeEditor(effectId);
    else openEffectEditor(effectId);
  }

  /** L20 / C / R35 — how a pan reads on a desk, not -0.2. */
  function panLabel(pan) {
    const amount = Math.round(Math.abs(pan) * 100);
    return amount === 0 ? 'C' : `${pan < 0 ? 'L' : 'R'}${amount}`;
  }

  function soundTargetTitle(part) {
    return hostPartLabel(part, parts.findIndex(candidate => candidate.partId === part.partId));
  }

  function submitScanPath() {
    const path = newScanPath.trim();
    if (!path) return;
    addScanPath(path);
    newScanPath = '';
  }

  // --- dragging an insert to reorder the chain ---------------------------------------------
  //
  // The chain's order IS the signal's order, and until now there was no way to change it at
  // all: no arrows, no drag, nothing. The only fix for putting the compressor after the
  // reverb was to delete both and add them back the other way round.
  //
  let selectedIds = $state([]);
  let selectionAnchor = '';
  let selectedParts = $derived(parts.filter(part => selectedIds.includes(part.partId)));
  const sharedField = key => selectedParts.every(p => p[key] === selectedParts[0]?.[key]) ? selectedParts[0]?.[key] : '';
  function selectRow(event, partId, toggle = false) {
    if (event.shiftKey && selectionAnchor && parts.some(part => part.partId === selectionAnchor)) {
      const indices = [selectionAnchor, partId].map(id => parts.findIndex(part => part.partId === id)).sort((a,b) => a-b);
      selectedIds = parts.slice(indices[0], indices[1]+1).map(part => part.partId);
    } else if (toggle || event.ctrlKey || event.metaKey) {
      selectedIds = selectedIds.includes(partId) ? selectedIds.filter(id => id !== partId) : [...selectedIds, partId];
      selectionAnchor = partId;
    } else {
      selectedIds = [];
      selectionAnchor = partId;
      focusBuildPart(partId);
    }
  }
  function changeSelection(field, value) {
    editSelectedParts(selectedParts.map(part => part.partId), field, value);
    if (field === 'remove') selectedIds = [];
  }
  let lastRackNote = $state(null);
  function focusBuildPart(partId, fields = {}) {
    focusRackPart(partId, { ...fields, followKnobs: hostMode === 'build' });
  }
  let pinDock = $state(false);
  let soloActive = $derived(parts.some(part => part.solo));
  $effect(() => {
    if (!lastRackNote || $hardwareKeyboardNotes.includes(lastRackNote.note)) return;
    const timer = setTimeout(() => lastRackNote = null, 4000);
    return () => clearTimeout(timer);
  });
  $effect(() => {
    const hit = $hostMidiActivity.attack;
    if (!hit) return;
    untrack(() => {
      if (hostMode !== 'build' || buildWorkspace !== 'rack') return;
      lastRackNote = hit;
      const first = parts.find(part => rackNoteStatus(part, hit, soloActive) === 'Sounding');
      if (!pinDock && first && first.partId !== focusedPartId)
        focusBuildPart(first.partId, { followEditor: false });
    });
  });
  let hoveredPart = $state('');
  const rowDrops = { instrument: 'Replace instrument', sound: 'Load sound', effect: 'Add insert', effectPreset: 'Add effect preset', rackPart: 'Move part here', insert: 'Move insert · Ctrl copies', module: 'Move MIDI module · Ctrl copies' };
  const draggingFile = event => event.dataTransfer?.types.includes('Files');
  async function dropFile(event, partId = '') {
    const file = event.dataTransfer?.files[0];
    if (!file) return;
    event.preventDefault();
    event.stopPropagation();
    hoveredPart = '';
    if ($hostState.stageLocked) return;
    try {
      if (/\.hostageshow$/i.test(file.name)) importShowDocument(await file.text(), file.name);
      else if (partId && /\.(syx|vstpreset)$/i.test(file.name)) {
        const reader = new FileReader();
        reader.onload = () => loadPartFile(partId, file.name, String(reader.result).split(',')[1]);
        reader.onerror = () => hostLastError.set('Could not read ' + file.name);
        reader.readAsDataURL(file);
      } else hostLastError.set('Drop a show on the window, or a preset on its rack part.');
    } catch (error) { hostLastError.set(error.message); }
  }
  let canInsertPart = $derived(!$hostState.stageLocked && ['instrument','sound'].includes($hostCanvasDrag.kind));
  function insertBetween(event, beforePartId) {
    if (!canInsertPart) return;
    event.preventDefault();
    event.stopPropagation();
    const drag = $hostCanvasDrag;
    const plan = beforePartId ? {beforePartId} : undefined;
    if (drag.kind === 'instrument') loadInstrument('', drag.id, plan);
    else loadLibraryRecord(drag.id, 'add', '', plan);
    hostCanvasDrag.set({kind:'',id:'',label:''});
  }
  function allowPartDrop(event, partId) {
    if (draggingFile(event) && !$hostState.stageLocked) {
      event.preventDefault(); hoveredPart = partId; return;
    }
    const drag = $hostCanvasDrag;
    if (!rowDrops[drag.kind] || drag.id === partId || $hostState.stageLocked) return;
    event.preventDefault();
    event.dataTransfer.dropEffect = drag.kind === 'rackPart' || (['insert','module'].includes(drag.kind) && !event.ctrlKey) ? 'move' : 'copy';
    hoveredPart = partId;
  }
  function dropOnPart(event, partId, index) {
    if (draggingFile(event)) { void dropFile(event, partId); return; }
    const { kind, id } = $hostCanvasDrag;
    if (!rowDrops[kind] || $hostState.stageLocked) return;
    event.preventDefault();
    hoveredPart = '';
    if (kind === 'insert' || kind === 'module') transferChainBlock($hostCanvasDrag, partId, event.ctrlKey);
    else if (kind === 'rackPart') moveRackPart(id, index);
    else if (kind === 'instrument') loadInstrument(partId, id);
    else if (kind === 'effect') addEffect(partId, id);
    else loadLibraryRecord(id, 'focused', partId);
    hostCanvasDrag.set({ kind: '', id: '', label: '' });
  }
  // The grip is what is draggable, not the whole row: a row full of buttons that also drags
  // makes every button press feel like it might do something else. reorderIndexForDrop owns
  // the one piece of arithmetic worth a test — the off-by-one when a row travels downwards.
  let fxDrag = $state({ id: '', overId: '', after: false });

  function fxDragStart(event, effectId, source, label) {
    hostCanvasDrag.set({kind:'insert',id:effectId,source,label});
    fxDrag = { id: effectId, overId: '', after: false };
    event.dataTransfer?.setData('text/plain', effectId);
    if (event.dataTransfer) event.dataTransfer.effectAllowed = 'copyMove';
  }

  function fxDragEnd() { hostCanvasDrag.set({kind:'',id:'',label:''}); fxDrag = { id: '', overId: '', after: false }; }

  /** Which half of the row the pointer is in — the difference between "before this" and
      "after this", which is the whole vocabulary of a reorder. */
  const inLowerHalf = (event) => {
    const box = event.currentTarget.getBoundingClientRect();
    return event.clientY > box.top + box.height / 2;
  };

  function fxDragOver(event, chain, overId) {
    if ($hostCanvasDrag.kind === 'effect') {
      event.preventDefault();
      event.dataTransfer.dropEffect = 'copy';
      fxDrag = {...fxDrag, overId, after:inLowerHalf(event)};
      return;
    }
    if (!fxDrag.id || !chain.some((e) => e.effectId === fxDrag.id)) return;   // not this chain
    event.preventDefault();
    // Must match the source's effectAllowed or the browser cancels the drop in silence.
    if (event.dataTransfer) event.dataTransfer.dropEffect = 'move';
    fxDrag = { ...fxDrag, overId, after: inLowerHalf(event) };
  }

  function fxDrop(event, chain, overId, chainId) {
    if ($hostCanvasDrag.kind === 'effect') {
      event.preventDefault(); event.stopPropagation();
      const index = chain.findIndex(effect => effect.effectId === overId) + (inLowerHalf(event) ? 1 : 0);
      addEffect(chainId,$hostCanvasDrag.id,index);
      fxDragEnd();
      return;
    }
    if (!fxDrag.id || !chain.some((e) => e.effectId === fxDrag.id)) return;
    event.preventDefault();
    const index = reorderIndexForDrop(chain.findIndex((e) => e.effectId === fxDrag.id),
                                      chain.findIndex((e) => e.effectId === overId),
                                      inLowerHalf(event));
    if (index >= 0) moveEffect(fxDrag.id, index);
    fxDragEnd();
  }

</script>

<svelte:window onkeydown={(event) => {
  if (!commandPaletteOpen && (event.ctrlKey || event.metaKey) && !event.altKey && event.key.toLowerCase() === 'k') {
    event.preventDefault();
    commandPaletteOpen = true;
    return;
  }
  if (commandPaletteOpen) return;
  if (event.key === 'Escape') { selectedIds = []; clearTimeout(destructiveTimer); pendingDestructive = ''; }
  if (hostMode !== 'build' || !(event.ctrlKey || event.metaKey) || event.altKey
      || !event.target?.closest?.('[data-testid="instrument-host-workspace"]')
      || event.target?.closest?.('input, textarea, [contenteditable="true"], .cm-editor')) return;
  const key = event.key.toLowerCase();
  if (key !== 'z' && key !== 'y') return;
  event.preventDefault();
  event.stopImmediatePropagation();
  const redo = key === 'y' || event.shiftKey;
  if (redo ? $hostState.editHistory.canRedo : $hostState.editHistory.canUndo)
    (redo ? redoHostEdit : undoHostEdit)();
}} onblur={cancelTransientInput} />
<svelte:document onvisibilitychange={cancelBuildHoldWhenHidden} />

<!-- svelte-ignore a11y_no_static_element_interactions -->
<div class="host-workspace" style={skinStyle(programSkin)} data-skin={programSkin} ondragover={e => { if (draggingFile(e)) e.preventDefault(); }}
     ondrop={e => { if (draggingFile(e)) void dropFile(e); }} data-testid="instrument-host-workspace" use:selectAllOnFocus use:hostNativeDock={(layout) => nativeDockVisible = layout.visible}>
  {#if commandPaletteOpen}<HostCommandPalette onclose={() => commandPaletteOpen = false} />{/if}
  {#if $hostProOffer}
    <HostProOffer onclose={() => hostProOffer.set(false)} onenterkey={() => (activeUtility = 'licence')} />
  {/if}
  <header class="host-header">
    <div class="host-brand">
      <span class="host-logo-frame">
        <HostageLogo />
      </span>
      <span class="host-purpose">{player ? 'PLAYER · LIVE STAGE' : 'PLUG-IN HOST · LIVE STAGE'}</span>
      <span class="host-audio-status" class:on={$hostState.audio.running} title={audioLine}>
        <span class="host-status-dot"></span>{audioLine}
      </span>
    </div>

    <div class="host-mode" role="group" aria-label="Workspace mode">
      <button type="button" class="mode-button" class:on={hostMode === 'build'} class:holding={buildHold}
              title={hostMode === 'stage' ? 'Hold for one second to leave Stage Lock' : 'Build workspace'}
              aria-label={hostMode === 'stage' ? 'Hold for one second to leave Stage Lock' : 'Build workspace'}
              onpointerdown={beginBuildHold} onpointerup={cancelBuildHold}
              onpointerleave={cancelBuildHold} onpointercancel={cancelBuildHold}
              onkeydown={beginBuildHold} onkeyup={cancelBuildHold}
              onclick={() => { if (hostMode === 'rehearse') setRehearsalLoop(''); if (hostMode !== 'stage') hostMode = 'build'; }}
              data-testid="host-mode-build">{buildHold ? 'Hold…' : 'Build'}</button>
      <button type="button" class="mode-button" class:on={hostMode==='rehearse'} disabled={hostMode==='stage'}
              onclick={()=>hostMode='rehearse'}>Rehearse</button>
      <button type="button" class="mode-button" class:on={hostMode === 'stage'}
              onclick={enterStage} data-testid="host-mode-stage">Stage</button>
    </div>

    {#if hostMode === 'build'}
      <div class="host-command-area">
        <div class="host-edit-actions" role="group" aria-label="Edit history">
          <button type="button" data-testid="host-undo" disabled={!$hostState.editHistory.canUndo}
            title={$hostState.editHistory.blockedReason || ($hostState.editHistory.undoLabel ? `Undo: ${$hostState.editHistory.undoLabel} (Ctrl+Z)` : 'No Build edits to undo')}
            onclick={undoHostEdit}>Undo</button>
          <button type="button" data-testid="host-redo" disabled={!$hostState.editHistory.canRedo}
            title={$hostState.editHistory.blockedReason || ($hostState.editHistory.redoLabel ? `Redo: ${$hostState.editHistory.redoLabel} (Ctrl+Shift+Z)` : 'No Build edits to redo')}
            onclick={redoHostEdit}>Redo</button>
          <button type="button" aria-expanded={historyOpen} onclick={()=>historyOpen=!historyOpen}>History</button>
          {#if historyOpen}
            <section class="edit-history-list" aria-label="Rack edit history">
              {#each $hostState.editHistory.redoSteps.slice().reverse() as label,i}
                <button disabled={!$hostState.editHistory.canRedo} onclick={()=>jumpHostHistory(true,$hostState.editHistory.redoSteps.length-i)}>Redo · {label}</button>
              {/each}
              {#each $hostState.editHistory.undoSteps as label,i}
                <button disabled={!$hostState.editHistory.canUndo} onclick={()=>jumpHostHistory(false,i+1)}>Undo · {label}</button>
              {/each}
              {#if !$hostState.editHistory.undoSteps.length && !$hostState.editHistory.redoSteps.length}<span>No rack edits yet</span>{/if}
            </section>
          {/if}
        </div>
      <!-- The transport is always visible: it is the one clock everything else follows,
           and a player needs to see whether it is running without opening a panel. -->
        <div class="host-transport-group">
          <span class="header-group-label">Transport</span>
          <span class="transport" data-testid="host-transport">
            <button type="button" class="toggle" class:on={transport.playing}
                    title={transport.playing ? 'Stop' : 'Play from the beginning'}
                    onclick={() => (transport.playing ? transportStop() : transportPlay())}
                    data-testid="host-transport-play">{transport.playing ? '■' : '▶'}</button>
            <button type="button" class="ghost transport-action" disabled={transport.playing}
                    title="Continue from the current position" aria-label="Continue playback"
                    onclick={() => transportContinue()}>▷</button>
            <button type="button" class="ghost transport-action"
                    title="Return to the beginning" aria-label="Return transport to start"
                    onclick={() => setTransportPosition(0)}>↤</button>
            <span class="transport-position" title="Bar and beat">{transport.bar}.{transport.beat}</span>
            <!-- Where the bar is, at a glance: one dot per beat, the current one lit while it runs. -->
            <span class="beat-dots" aria-hidden="true" data-testid="host-beat-dots">
              {#each Array(Math.min(16, transport.numerator)) as _, i (i)}
                <i class:on={transport.playing && transport.beat === i + 1}></i>
              {/each}
            </span>
            <ScrubValue value={transport.tempo} min={20} max={300} step={1} fineStep={0.1} label="Tempo"
                        testid="host-tempo" format={(v) => (Number.isInteger(v) ? String(v) : v.toFixed(1))}
                        title="Tempo: drag up or down (Shift for tenths), or click to type"
                        onchange={(v) => setTempo(v)} />
            <button type="button" class="ghost transport-action tap" data-testid="host-tap-tempo"
                    title="Tap on the beat: the tempo follows your last four taps" onclick={tapTempo}>tap</button>
            <ScrubValue value={transport.numerator} min={1} max={32} label="Beats per bar" testid="host-ts-numerator" compact
                        pixelsPerStep={8} onchange={(v) => setTimeSignature(v, transport.denominator)} />
            <span class="ts-slash">/</span>
            <!-- The beat unit is a value like the beats: four toggles do not fit a full header. -->
            <ScrubValue value={transport.denominator} choices={[[2, '2'], [4, '4'], [8, '8'], [16, '16']]} pixelsPerStep={10} compact
                        label="Beat unit" testid="host-ts-denominator"
                        onchange={(v) => setTimeSignature(transport.numerator, v)} />
            <button type="button" class="toggle" class:on={transport.externalClock}
                    class:warn={transport.clockLost}
                    title={transport.clockLost
                             ? 'External clock selected, but nothing is sending one'
                             : 'Follow an external MIDI clock'}
                    onclick={() => setExternalClock(!transport.externalClock)}>EXT</button>
          </span>
        </div>
        <div class="host-global-actions">
          {#if $hostState.scanning}
            <span class="scan-status" role="status">Scanning plug-ins… {lastScanLine}</span>
          {:else if lastScanLine}
            <span class="scan-status">{lastScanLine}</span>
          {/if}
          <button type="button" class="panic" title="All notes off, every part" onclick={() => hostPanic()}>
            Panic
          </button>
          {#if parts.some(part => part.liveInput)}
            <button type="button" class="panic" onclick={muteInputs}>Mute inputs</button>
          {/if}
        </div>
      </div>
    {:else if hostMode==='stage'}
      <div class="stage-header-actions">
        <span class="stage-header-hint">
          {$hostState.stageLocked ? 'Stage Lock active · hold Build to edit' : 'Engaging Stage Lock…'}
        </span>
      </div>
    {/if}
  </header>

  {#if hostMode === 'stage'}
    <StageView skin={stageSkin < 0 ? programSkin : stageSkin} />
  {:else if hostMode==='rehearse'}
    <RehearsePanel />
  {:else}
  {#each $hostState.discoveredHardware ?? [] as synth (synth.output)}
    <aside class="folder-notice" aria-label="Connected hardware">
      <strong>{synth.name}</strong><span>{synth.port} · Channel {synth.channel}</span>
      <button type="button" onclick={()=>hardwareOffer(synth.output,'add')}>Make a part</button>
      <button type="button" onclick={()=>hardwareOffer(synth.output,'later')}>Not now</button>
      <button type="button" onclick={()=>hardwareOffer(synth.output,'never')}>Never for this synth</button>
    </aside>
  {/each}
  {#if $hostState.noticedModules?.length && !$hostState.stageLocked}
    <aside class="folder-notice" aria-label="Plug-in folders changed">
      <strong>{$hostState.noticedModules.length} new or updated plug-in{$hostState.noticedModules.length === 1 ? '' : 's'}</strong>
      <span>{$hostState.noticedModules.join(', ')}</span>
      <button type="button" disabled={$hostState.scanning} onclick={scanNoticedModules}>Scan them</button>
      <button type="button" onclick={dismissPluginNotice}>Not now</button>
    </aside>
  {/if}
  {#if $hostState.pageCopyReview && !$hostState.stageLocked}
    {#key $hostState.pageCopyReview.token}<PluginSwapReview review={$hostState.pageCopyReview} copying />{/key}
  {/if}
  {#if $hostState.swapReview && !$hostState.stageLocked}
    {#key $hostState.swapReview.token}
      <PluginSwapReview review={$hostState.swapReview} />
    {/key}
  {/if}
  <nav class="build-navigation" aria-label="Build navigation">
    <div class="workspace-tabs" role="group" aria-label="Primary workspace">
      {#each buildWorkspaces as workspace (workspace.id)}
        <button type="button" class="navigation-tab" class:on={buildWorkspace === workspace.id}
                aria-current={buildWorkspace === workspace.id ? 'page' : undefined}
                data-testid={`host-workspace-${workspace.id}`}
                onclick={() => (buildWorkspace = workspace.id)}>{workspace.label}</button>
      {/each}
    </div>
    {#if $hostState.rangeCapture}
      {@const range = $hostState.rangeCapture}
      <div class="show-range" role="group" aria-label="Show the range">
        <span>{range.name} · {range.bottom == null ? 'Move to the bottom' : 'Bottom '+Math.round(range.bottom*100)+'% · Move to the top'}</span>
        {#if range.bottom == null}
          <button type="button" onclick={() => rangeCommand('nextRangeCapture')}>Next</button>
        {:else}
          <button type="button" onclick={() => rangeCommand('finishRangeCapture')}>Done</button>
        {/if}
        <button type="button" onclick={() => rangeCommand('cancelRangeCapture')}>Cancel</button>
      </div>
    {/if}
    <div class="utility-tabs" role="group" aria-label="Utilities">
      <span class="navigation-label">Utilities</span>
      {#each hostUtilities.filter((u) => !(u.id === 'project' && (player || !creator.available))) as utility (utility.id)}
        <button type="button" class="utility-tab" class:on={activeUtility === utility.id}
                class:warn={utility.id === 'health'
                            && ($hostState.reliability.recovery.interrupted
                                || $hostState.reliability.safeMode.level !== 'normal'
                                || $hostState.reliability.midi.issues.some((issue) => issue.kind !== 'heldNote'))}
                data-testid={`host-utility-${utility.id}`}
                onclick={() => chooseUtility(utility.id)}>{utility.label}</button>
      {/each}
    </div>
    <!-- The editor tries its show as the player will run it, before it creates one; a program
         installed as a player says so instead and has no way back. -->
    {#if playerInstalled}
      <span class="role-badge" data-testid="host-role-player"
            title="This HoSTage is a player: it plays the show it was given. Screens and control pages are made in the HoSTage editor.">PLAYER</span>
    {:else}
      <button type="button" class="role-try" class:on={player} aria-pressed={player}
              data-testid="host-try-player" disabled={$hostState.stageLocked}
              title={player ? 'Back to the editor: make screens and control pages again'
                            : 'Try the show as the player will run it — screens and control pages cannot be changed'}
              onclick={() => setTryAsPlayer(!player)}>{player ? 'Back to editor' : 'Try as player'}</button>
    {/if}
  </nav>

  <div class="build-content" bind:clientHeight={buildContentHeight}>
  {#if activeUtility && (activeUtility !== 'library' || buildWorkspace !== 'rack')}
  <aside class="utility-drawer" data-testid="host-utility-drawer"
         aria-label={`${hostUtilities.find((utility) => utility.id === activeUtility)?.label ?? 'Utility'} drawer`}>
    <div class="utility-drawer-head">
      <strong>{hostUtilities.find((utility) => utility.id === activeUtility)?.label}</strong>
      <button type="button" class="ghost utility-close" aria-label="Close utility drawer"
              data-testid="host-utility-close" onclick={() => (activeUtility = '')}>×</button>
    </div>
    <div class="utility-drawer-body">
  {#if activeUtility === 'appearance'}
    <HostAppearance controller={$hostState.surfacePages.skin} program={programSkin} stage={stageSkin} onchange={chooseSkin} />
  {:else if activeUtility === 'devices'}
    <div class="device-panel" aria-label="Audio and MIDI devices">
      {#if $hostAudioDevices.deviceTypes.length}
        <label class="device-output">Driver
          <select aria-label="Audio driver" value={$hostAudioDevices.deviceType} onchange={e => setAudioDevice({deviceType:e.currentTarget.value})}>
            {#each $hostAudioDevices.deviceTypes as driver}
              <option value={driver}>{{'Windows Audio':'Shared', 'Windows Audio (Low Latency Mode)':'Low latency',
                'Windows Audio (Exclusive Mode)':'This program only'}[driver] ?? driver}</option>
            {/each}
          </select>
        </label>
      {/if}
      {#if $hostAudioDevices.deviceType}
        {@const description = {'Windows Audio':'Shared audio allows other programs to use this device.',
          'Windows Audio (Low Latency Mode)':'Shared audio with a shorter buffer where the driver supports it.',
          'Windows Audio (Exclusive Mode)':'HoSTage takes exclusive use of this device.',
          ASIO:'Uses the interface manufacturer’s low-latency driver.', ALSA:'Connects directly through the Linux audio driver.',
          JACK:'Connects HoSTage to the JACK audio server.'}[$hostAudioDevices.deviceType]}
        {#if description}<small>{description}</small>{/if}
      {/if}
      <label class="device-output">Output
        <select value={$hostAudioDevices.current}
                onchange={(e) => setAudioDevice(e.currentTarget.value)}>
          {#if !$hostAudioDevices.outputs.includes($hostAudioDevices.current) && $hostAudioDevices.current}
            <option value={$hostAudioDevices.current}>{$hostAudioDevices.current}</option>
          {/if}
          {#each $hostAudioDevices.outputs as output (output)}
            <option value={output}>{output}</option>
          {/each}
        </select>
      </label>
      {#if $hostAudioDevices.availableOutputPairs > 0}
        <fieldset><legend>Output levels</legend>
          <label>Rack output pairs
            <select value={$hostState.product.daw.outputPairs} onchange={e=>setOutputPairs(Number(e.currentTarget.value))}>
              {#each Array.from({length:Math.max($hostState.product.daw.outputPairs,$hostAudioDevices.availableOutputPairs)},(_,i)=>i+1) as count}
                <option value={count} disabled={count > $hostAudioDevices.availableOutputPairs}>{count}</option>
              {/each}
            </select>
          </label>
          {#each Array.from({length:Math.min($hostAudioDevices.availableOutputPairs,Math.max($hostState.product.daw.outputPairs,1+($hostAudioDevices.listenPair??-1),1+($hostAudioDevices.clickPair??-1)))},(_,i)=>i) as pair}
            {@const reading = $hostMeters.channels['@output:'+pair]}
            <label>Out {pair*2+1}/{pair*2+2}
              <input aria-label={'Output trim '+(pair+1)} type="range" min="0" max="2" step="0.01"
                value={$hostState.product.daw.outputLevels?.[pair] ?? 1} oninput={e=>setOutputLevel(pair,Number(e.currentTarget.value))}/>
              <meter aria-label="Peak dBFS" min="-60" max="0" value={Math.max(-60,...(reading?.current || []))}></meter>
              <span>Limiter {(reading?.reductionDb ?? 0).toFixed(1)} dB GR</span>
            </label>
          {/each}
        </fieldset>
      {/if}
      {#if transport.linkAvailable}
        <label>Tempo sync
          <button type="button" disabled={transport.externalClock}
            aria-pressed={transport.linkPeers >= 0} onclick={() => setTempoSync(transport.linkPeers < 0)}>
            {transport.linkPeers < 0 ? 'Join local network' : 'Leave session'}
          </button>
          {#if transport.linkPeers >= 0}<span>{transport.linkPeers} {transport.linkPeers === 1 ? 'peer' : 'peers'}</span>{/if}
        </label>
      {/if}
      <label>Tablet remote
        <button type="button" aria-pressed={!!$hostState.tabletRemoteUrl}
          onclick={()=>setTabletRemote(!$hostState.tabletRemoteUrl)}>
          {$hostState.tabletRemoteUrl?'Stop sharing':'Share on local network'}
        </button>
      </label>
      {#if $hostState.tabletRemoteUrl}
        <label>Open on the tablet <input readonly value={$hostState.tabletRemoteUrl} onfocus={e=>e.currentTarget.select()}/></label>
      {/if}
      {#if $hostState.bandStandby}
        <div role="status">Spare rig · outputs muted
          <button type="button" onclick={takeOverBandRig}>Take over and enable outputs</button>
        </div>
      {/if}
      {#if !$hostState.tabletRemoteUrl}
        <label>Band leader
          {#if $hostState.bandLeader}
            <span>{$hostState.bandLeader} · {$hostState.bandStatus}</span>
            <button type="button" onclick={()=>setBandFollow("")}>Leave</button>
          {:else}
            <input type="password" bind:value={bandLink} placeholder="Paste the leader’s join link" autocomplete="off"/>
            <button type="button" disabled={!bandLink.trim()} onclick={()=>{setBandFollow(bandLink);bandLink="";}}>Follow setlist</button>
            <button type="button" disabled={!bandLink.trim()} onclick={()=>{setBandFollow(bandLink,true);bandLink="";}}>Join as muted spare</button>
          {/if}
        </label>
      {/if}
      <HostOscOutputs />
      <label>MIDI clock out
        <select value={$hostAudioDevices.clockOutput ?? ''} onchange={e => setMidiClockOutput(e.currentTarget.value)}>
          <option value="">Off</option>
          {#if $hostAudioDevices.clockOutput && !$hostAudioDevices.midiOutputs.some(p => p.id === $hostAudioDevices.clockOutput)}
            <option value={$hostAudioDevices.clockOutput}>Disconnected · {$hostAudioDevices.clockOutput}</option>
          {/if}
          {#each $hostAudioDevices.midiOutputs as port (port.id)}
            <option value={port.id}>{port.name}</option>
          {/each}
        </select>
        {#if $hostAudioDevices.clockOutput}
          {#if !$hostAudioDevices.clockOutputReady}<span>Waiting for MIDI output</span>
          {:else if transport.externalClock}<span>Paused while following external MIDI clock</span>{/if}
        {/if}
      </label>
      <HostLineCheck openMap={openInputMap}/>
      <fieldset><legend>Show connections</legend>
        <span>{requiredInputs.filter(p=>p.audioReturnChannel >= 0).length} of {requiredInputs.length} inputs mapped</span>
        <button type="button" aria-expanded={showInputMap} onclick={()=>showInputMap=!showInputMap}>Map connections…</button>
        {#if showInputMap}
          {#each parts as part,index (part.partId)}
            {#if part.liveInput || part.hardware}<HostInputMapping {part} {index} />{/if}
            {#if part.hardware}<HostMidiMapping {part}/>{/if}
          {/each}
          {#each Array.from({length:$hostState.product.daw.outputPairs},(_,i)=>i) as slot}
            <HostOutputMapping {slot} route={$hostState.product.daw.outputRoutes?.[slot]}/>
          {/each}
        {/if}
      </fieldset>
      <label class="device-output">Count-in output
        <select value={$hostAudioDevices.clickPair ?? -1} onchange={e => setAudioDevice({clickPair:Number(e.currentTarget.value)})}>
          <option value={-1}>Visual only</option>
          {#each Array.from({length: Math.max(0, ($hostAudioDevices.availableOutputPairs || 0) - 1)}, (_, i) => i + 1) as pair}
            <option value={pair} disabled={pair===($hostState.product.daw.outputRoutes?.[0]?.physical ?? 0)}>Outputs {2 * pair + 1}/{2 * pair + 2}</option>
          {/each}
        </select>
      </label>
      <label class="device-output">Talkback microphone
        <select value={$hostAudioDevices.talkbackInput ?? -1} onchange={e=>setTalkbackInput(Number(e.currentTarget.value))}>
          <option value={-1}>Unassigned</option>
          {#each Array.from({length:$hostAudioDevices.availableInputs},(_,i)=>i) as input}
            <option value={input}>Input {input+1}</option>
          {/each}
        </select>
      </label>
      <label class="device-output">Headphone Listen output
        <select value={$hostAudioDevices.listenDevice ? 'device:'+$hostAudioDevices.listenDevice : ($hostAudioDevices.listenPair ?? -1)}
          onchange={e => {
            const choice=e.currentTarget.value;
            setAudioDevice(choice.startsWith('device:') ? {listenDevice:choice.slice(7)} :
              choice==='-1' && $hostAudioDevices.listenDevice ? {listenDevice:''} : {listenPair:Number(choice)});
          }}>
          <option value={-1}>Unassigned</option>
          {#each Array.from({length: Math.max(0, ($hostAudioDevices.availableOutputPairs || 0) - 1)}, (_, i) => i + 1) as pair}
            <option value={pair} disabled={pair===($hostState.product.daw.outputRoutes?.[0]?.physical ?? 0)}>Outputs {2 * pair + 1}/{2 * pair + 2}</option>
          {/each}
          {#if $hostAudioDevices.listenDevice && !$hostAudioDevices.listenDevices.some(d=>d.name===$hostAudioDevices.listenDevice)}
            <option value={'device:'+$hostAudioDevices.listenDevice}>Disconnected · {$hostAudioDevices.listenDevice}</option>
          {/if}
          {#each $hostAudioDevices.listenDevices as device}
            <option value={'device:'+device.name}>{device.label}</option>
          {/each}
        </select>
        {#if $hostAudioDevices.listenDevice}
          <span>{$hostAudioDevices.listenReady ? 'Headphone output connected' : 'Waiting for headphone output'}</span>
        {/if}
      </label>
      {#if $hostAudioDevices.inputs.length}
        <label class="device-output">Input
          <select value={$hostAudioDevices.inputName} onchange={e => setAudioDevice({inputName:e.currentTarget.value})}>
            {#each $hostAudioDevices.inputs as name}<option value={name}>{name}</option>{/each}
          </select>
        </label>
      {/if}
      {#if $hostAudioDevices.sampleRates.length}
        <label class="device-output">Sample rate
          <select value={$hostAudioDevices.sampleRate} onchange={e => setAudioDevice({sampleRate:Number(e.currentTarget.value)})}>
            {#each $hostAudioDevices.sampleRates as rate}<option value={rate}>{rate / 1000} kHz</option>{/each}
          </select>
        </label>
      {/if}
      {#if $hostAudioDevices.bufferSizes.length}
        <label class="device-output">Buffer
          <select value={$hostAudioDevices.bufferSize} onchange={e => setAudioDevice({bufferSize:Number(e.currentTarget.value)})}>
            {#each $hostAudioDevices.bufferSizes as size}
              <option value={size}>{size} samples{#if $hostAudioDevices.sampleRate > 0} · {(1000 * size / $hostAudioDevices.sampleRate).toFixed(1)} ms{/if}</option>
            {/each}
          </select>
        </label>
      {/if}

      {#if $hostAudioDevices.availableInputs > 0 || $hostAudioDevices.probeActive}
        <fieldset>
          <legend>Round-trip latency</legend>
          <span>Connect line output 1 to line input 1. Measuring plays a quiet click and briefly interrupts the rack.</span>
          {#if $hostAudioDevices.probeActive}
            <button type="button" onclick={cancelRoundTrip}>Cancel measurement</button>
          {:else}
            <button type="button" onclick={measureRoundTrip}>Measure round trip</button>
          {/if}
          <output>{$hostAudioDevices.probeStatus}{#if $hostAudioDevices.roundTripMs >= 0} · {$hostAudioDevices.roundTripMs.toFixed(2)} ms{/if}</output>
        </fieldset>
      {/if}
      <div class="device-midi">
        <span class="device-midi-title">MIDI inputs
          <!-- The "is it even plugged in" answer: the latest message from any enabled input,
               flashing on arrival. Keyed on seq so two identical notes still both flash. -->
          {#if $hostMidiActivity.seq > 0}
            {#key $hostMidiActivity.seq}
              <span class="midi-activity" data-testid="host-midi-activity">
                <span class="midi-dot"></span>
                {$hostMidiActivity.text}{$hostMidiActivity.device ? ` · ${$hostMidiActivity.device}` : ''}
              </span>
            {/key}
          {:else}
            <span class="midi-activity quiet">play a key to test — the last message shows here</span>
          {/if}
        </span>
        {#if $hostAudioDevices.midiInputs.length === 0}
          <span class="device-midi-empty">None found.</span>
        {/if}
        {#each $hostAudioDevices.midiInputs as input (input.id)}
          <span class="device-midi-row">
            <PropertyToggle compact value={input.enabled} ariaLabel={input.name}
                            onchange={(enabled) => setMidiInputEnabled(input.id, enabled)} />
            {input.name}
            {#if !input.enabled && input.disabledAt}<small>Off since {new Date(input.disabledAt).toLocaleString()}</small>{/if}
          </span>
        {/each}
      </div>
      <div class="device-midi">
        <span class="device-midi-title">Control surface</span>
        <span class="device-midi-row surface-row" data-testid="host-surface-status">
          <span class="surface-dot {$hostSurface.state}"></span>
          <span title={surfaceStatus.detail}>{surfaceStatus.short}{surfaceStatus.hint ? ` — ${surfaceStatus.hint}` : ''}</span>
          {#if surfaceStatus.detail}<span class="surface-detail" data-testid="host-surface-detail">{surfaceStatus.detail}</span>{/if}
        </span>
        <!-- The Mackie section: read as controls (faders, B1-B8, Bank, transport), or passed to
             the instruments as plain MIDI — where fader 1 bends the pitch of channel 1. -->
        <span class="device-midi-row" data-testid="host-mackie-section">
          <PropertyToggle compact value={$hostAudioDevices.mackieSection}
                          ariaLabel="HoSTage uses the Mackie section"
                          onchange={(enabled) => setMackieSection(enabled)} />
          HoSTage uses the Mackie section
        </span>
        <span class="device-midi-empty">
          {#if $hostAudioDevices.mackiePorts.length === 0}
            No Mackie/HUI port connected.
          {:else if $hostAudioDevices.mackieSection}
            {$hostAudioDevices.mackiePorts.join(', ')}: faders, B1–B8, Bank ◀ ▶ and transport drive
            HoSTage, and never reach the instruments. Turn off to hand the section to a DAW.
          {:else}
            {$hostAudioDevices.mackiePorts.join(', ')} is passed to the instruments as plain MIDI.
          {/if}
        </span>
      </div>
    </div>
  {/if}

  {#if activeUtility === 'shows'}
    <HostShowsPanel />
  {/if}

  {#if activeUtility === 'product'}
    <ProductPanel />
  {/if}

  {#if activeUtility === 'health'}
    <ReliabilityPanel onInspectPart={inspectPartIssue} />
  {/if}

  {#if activeUtility === 'licence'}
    <LicencePanel />
  {/if}

  {#if activeUtility === 'library'}
    <HostLibraryPanel onShowSounds={showSounds} />
  {/if}

  {#if activeUtility === 'project' && !player && !creator.available}
    <p class="project-note project-elsewhere" data-testid="host-build-elsewhere">
      Products are built in HoSTage itself, the program you installed. This one is a product or a
      player, and makes players instead: Shows, Make a player.
    </p>
  {/if}

  {#if activeUtility === 'project' && !player && creator.available}
    <div class="project-panel" aria-label="Host Project">
      <!-- Said before the button, not after it fails (ProductBuilder.h): what a build makes, from
           what, and the one part that needs more than HoSTage, Inno Setup for the installer. -->
      <p class="project-note" data-testid="host-build-needs">
        Build product makes this rack a product of its own: HoSTage's programs under the product's
        name, as a standalone and a VST3, with the show you are running. It goes in a folder you
        choose{#if creator.installer}, with its installer{/if}.
        {#if !creator.standalone && !creator.vst3}
          <span data-testid="host-build-nothing">This HoSTage has no programs to build from. An installed
          HoSTage builds from itself; in a source checkout, build CEHostStandalone and CEHostVST3
          first.</span>
        {:else if !creator.helpers}
          <span data-testid="host-build-helpers">The plug-in scanner or the live plug-in worker is missing
          beside HoSTage, and every product needs both.</span>
        {:else if !creator.installer}
          <span data-testid="host-build-no-installer">Inno Setup 6 was not found, so a build is the folder
          without an installer. Install Inno Setup 6 (free, from jrsoftware.org) for one; the folder
          runs either way.</span>
        {/if}
      </p>
      {#if creator.licence.required}
        <!-- The Creator licence: asked for only by a build with the vendor's key compiled in. -->
        <div class="project-licence" data-testid="creator-licence">
          {#if creator.licence.licensed}
            <span class="project-note">Creator licence: {creator.licence.detail}</span>
            <button type="button" data-testid="creator-licence-remove"
                    onclick={() => removeCreatorLicence()}>Remove licence</button>
          {:else}
            <span class="project-note">Building a product needs a Creator licence. {creator.licence.detail}</span>
            <textarea bind:value={creatorLicenceText} rows="3" spellcheck="false"
                      data-testid="creator-licence-text"
                      placeholder="Paste the contents of your Creator .celicence file"></textarea>
            <button type="button" data-testid="creator-licence-install" disabled={!creatorLicenceText.trim()}
                    onclick={() => { installCreatorLicence(creatorLicenceText); creatorLicenceText = ''; }}>
              Install licence
            </button>
          {/if}
        </div>
      {/if}
      <div class="project-fields">
        <label class="project-field">Product name
          <input type="text" value={$hostProject.productName}
                 onchange={(e) => setHostProject({ productName: e.currentTarget.value })} />
        </label>
        <label class="project-field">Version
          <input type="text" value={$hostProject.version}
                 onchange={(e) => setHostProject({ version: e.currentTarget.value })} />
        </label>
        <label class="project-field">Publisher
          <input type="text" value={$hostProject.publisher}
                 onchange={(e) => setHostProject({ publisher: e.currentTarget.value })} />
        </label>
        <span class="project-target">
          <PropertyToggle compact label="Standalone" value={$hostProject.includeStandalone}
                          onchange={(v) => setHostProject({ includeStandalone: v })} />
          <PropertyToggle compact label="VST3" value={$hostProject.includeVst3}
                          onchange={(v) => setHostProject({ includeVst3: v })} />
          <!-- The show ships inside the product, and a setlist item's notes are the one piece of
               personal prose in it — "what the player needs to read on stage". Off unless asked
               for: a build that published them cannot be taken back. -->
          <PropertyToggle compact label="Stage notes" value={$hostProject.includeStageNotes}
                          ariaLabel="Include my setlist stage notes in the built product"
                          onchange={(v) => setHostProject({ includeStageNotes: v })} />
        </span>
        <button type="button" class="project-build" data-testid="host-build"
                disabled={!creatorCanBuild(creator)} onclick={() => buildHostProduct()}>
          {creator.busy ? 'Building…' : 'Build product…'}
        </button>
      </div>
      <!-- Identity is minted, not authored — shown so support can match an installer to a
           project, never editable (a changed AppId splits upgrades into a second install). -->
      <span class="project-appid">Installer identity: {$hostProject.appId || '(minted on first save)'}</span>
      {#if $hostBuild.lines.length > 0}
        <pre class="project-build-log" data-testid="host-build-log"
             class:failed={$hostBuild.done && !$hostBuild.ok}>{$hostBuild.lines.join('\n')}</pre>
      {/if}
    </div>
  {/if}
    </div>
  </aside>
  {/if}

  <!-- What HoSTage has to say floats over the top of the workspace, left of a utility drawer when
       one is open: the two questions it asks once (the earlier rig, the captured patches), then an
       error and the five-second "Saved…". Each was a row above the keyboard, so the keyboard and
       the rack dropped by its height when it came and came back up when it went: five seconds
       after every save, under whatever the pointer was on, and when a question was answered. The
       questions come first, so the two that come and go do it below them. -->
  {#if legacyAsking || $hostPatchPrompt.length > 0 || $hostLastError || $hostSaveNotice}
    <div class="host-notices" class:beside-drawer={utilityDrawerOpen} data-testid="host-notices">
      <!-- The rig an earlier build kept in the folder every product shared. Nothing there says
           which product it belonged to, so a product now in a folder of its own asks rather than
           guesses: an upgrade wants its rig back, and a product installed beside another must not
           inherit that one's. "Bring it over" then waits for a restart, for the whole session,
           so its × folds it to a chip, which opens it again; a change of answer opens it too. -->
      {#if legacyAsking && legacyFolded}
        <button type="button" class="host-notice-chip" data-testid="host-legacy-chip"
                title="Show the question about the earlier HoSTage rig" onclick={() => (legacyFoldedOn = null)}>
          {legacyData.legacy === 'offered' ? 'Earlier rig: bring it over?' : 'Earlier rig: restart to finish'}
        </button>
      {:else if legacyAsking}
        <div class="patch-prompt long" data-testid="host-legacy-prompt">
          <button type="button" class="ghost notice-fold" data-testid="host-legacy-fold" aria-label="Hide the earlier-rig question"
                  title="Hide this. The chip it leaves opens it again." onclick={() => (legacyFoldedOn = legacyData.legacy)}>×</button>
          {#if legacyData.legacy === 'offered'}
            <span class="patch-prompt-text" title={legacyData.legacyFolder}>
              This product now keeps its data in a folder of its own. An earlier HoSTage build left a
              rig, a plug-in list and a sound library in the folder every product shared. Bring them
              over? They replace what this product has, the next time it starts.
            </span>
            <button type="button" data-testid="host-legacy-adopt" onclick={() => adoptLegacyData()}>Bring it over</button>
            <button type="button" class="ghost" data-testid="host-legacy-decline" onclick={() => declineLegacyData()}>Start fresh</button>
          {:else}
            <span class="patch-prompt-text">The earlier rig comes over the next time HoSTage starts. Restart it to finish.</span>
            <button type="button" class="ghost" data-testid="host-legacy-decline" onclick={() => declineLegacyData()}>Don't bring it over</button>
          {/if}
        </div>
      {/if}
      <!-- Total recall's one question, asked once when a session opens holding patches set to
           "ask". Nothing has been transmitted at this point and nothing will be until somebody
           presses a button here: the thing on the other end of that cable may not be the thing
           that was there when the patch was captured, and a dump sent at it uninvited overwrites
           an edit buffer somebody may be standing in front of. "Not now" puts it away. -->
      {#if $hostPatchPrompt.length > 0}
        <div class="patch-prompt" data-testid="host-patch-prompt">
          <span class="patch-prompt-text">
            Restore {$hostPatchPrompt.length === 1 ? 'a captured patch' : `${$hostPatchPrompt.length} captured patches`}
            to your hardware? ({$hostPatchPrompt.map((p) => p.patchName).join(', ')})
          </span>
          <button type="button" onclick={() => {
            for (const p of $hostPatchPrompt) sendHardwarePatch(p.partId);
            hostPatchPrompt.set([]);
          }}>Send {$hostPatchPrompt.length === 1 ? 'it' : 'them'}</button>
          <button type="button" class="ghost" onclick={() => hostPatchPrompt.set([])}>Not now</button>
        </div>
      {/if}
      {#if $hostLastError}
        <div class="host-error" role="alert">
          <span>{$hostLastError}</span>
          <button type="button" aria-label="Dismiss the error" onclick={() => hostLastError.set('')}>×</button>
        </div>
      {/if}
      {#if $hostSaveNotice}
        <div class="host-save-notice" role="status" data-testid="host-save-notice">{$hostSaveNotice}</div>
      {/if}
    </div>
  {/if}

  {#if buildWorkspace === 'rack' || buildWorkspace === 'mixer' || buildWorkspace === 'layers' || buildWorkspace === 'sounds'}
    <HostKeyboard />
  {/if}

  {#snippet soundSaveActions()}
    <div class="sound-save-actions">
      <!-- A hardware part saves the patch it captured. The library is where a sound lives
           whichever box makes it, so "warm pad" finds the Serum preset and the Juno patch
           in one list. -->
      <button type="button"
              disabled={!(focusedPart?.hasInstrument
                          || (focusedPart?.hardware && focusedPart?.hardwarePatchBytes > 0))}
              title={focusedPart?.hasInstrument ? `Save ${partTitle(focusedPart)}'s current instrument settings as a preset in the library`
                     : focusedPart?.hardware
                       ? (focusedPart.hardwarePatchBytes > 0
                            ? `Save ${partTitle(focusedPart)}'s captured patch to the library`
                            : 'Capture a patch from the synth first (Routing tab)')
                       : 'Focus a part with an instrument first'}
              onclick={() => saveUserPreset(focusedPart.partId)}
              data-testid="host-save-preset">{focusedPart?.hardware ? 'Save patch' : 'Save preset'}</button>
      <button type="button"  disabled={!focusedPart?.hasInstrument}
              title={focusedPart?.hasInstrument
                     ? `Save ${partTitle(focusedPart)} with its instrument settings, MIDI modules and insert effects to the library`
                     : 'Focus a part with an instrument first'}
              onclick={() => saveChainToLibrary(focusedPart.partId)}
              data-testid="host-save-chain">Save chain</button>
      <button type="button"  onclick={() => saveRackToLibrary()}
              title="Save the complete HoSTage rack and performance settings to the library"
              data-testid="host-save-rack">Save rack</button>
    </div>
  {/snippet}

  {#if buildWorkspace === 'sounds'}
    <!-- The library with the whole screen. The part it loads into is named at the top, and Esc
         (or Rack) goes back to the rack with the new sound playing. -->
    <main class="primary-workspace sounds-workspace" data-testid="host-primary-sounds">
      <div class="sounds-page-bar">
        <button type="button" class="ghost" data-testid="sounds-back-to-rack" title="Back to the rack (Esc)"
                onclick={() => (buildWorkspace = 'rack')}>◂ Rack</button>
        <HostPartPicker {parts} partId={focusedPartId || ''} label="LOADING INTO" ariaLabel="Sounds target part"
                        onchange={(id) => focusBuildPart(id, { followEditor: false })} />
        {@render soundSaveActions()}
        <span class="sounds-page-spacer"></span>
        <button type="button" class="manage-library" data-testid="sounds-page-manage-library"
                aria-expanded={activeUtility === 'library'} onclick={() => activeUtility = 'library'}>Manage library</button>
      </div>
      <SoundBrowser layout="page" {focusedPart} partTitle={soundTargetTitle}
                    onManageLibrary={() => activeUtility = 'library'}
                    onBack={() => (buildWorkspace = 'rack')}
                    auditionOn={audition.enabled}
                    onToggleAudition={() => setPresetAudition({ enabled: !audition.enabled })} />
    </main>
  {:else if buildWorkspace === 'practice'}
    <main class="primary-workspace" data-testid="host-primary-practice"><PracticePanel /></main>
  {:else if buildWorkspace === 'performance'}
    <main class="primary-workspace" data-testid="host-primary-performance">
      <PerformancePanel onShowMixer={() => buildWorkspace = 'mixer'} />
    </main>
  {:else if buildWorkspace === 'mixer'}
    <main class="primary-workspace" data-testid="host-primary-mixer">
      <HostMixerPanel />
    </main>
  {:else if buildWorkspace === 'layers'}
    <main class="primary-workspace" data-testid="host-primary-layers">
      <LayerGroupsPanel />
    </main>
  {:else if buildWorkspace === 'controller'}
    <main class="primary-workspace controller-workspace" data-testid="host-primary-controller">
      <HostSurfacePanel />
    </main>
  {:else}
  <div class="rack-workspace">
  <div class="host-columns" class:sounds-rack={soundsDockActive} class:catalogue-open={soundCatalogueOpen}>
    <section class="rack-column" aria-label="Instrument rack">
      <div class="column-head">
        <strong>Rack</strong>
        <button type="button" class="toggle" class:on={pinDock} aria-pressed={pinDock}
          title="Keep the dock on this part while playing" onclick={() => pinDock = !pinDock}>Pin dock</button>
        <button type="button" class="toggle" disabled={!hasPro($hostState.licence.edition)} class:on={hasPro($hostState.licence.edition) && $hostState.surfacePages.knobsFollow}
          aria-pressed={$hostState.surfacePages.knobsFollow} onclick={() => setKnobsFollow(!$hostState.surfacePages.knobsFollow)}>Knobs follow</button>
        {#if lastRackNote}<span>{noteName(lastRackNote.note)} · vel {lastRackNote.velocity} · ch {lastRackNote.channel} · {lastRackNote.device}</span>{/if}
          <button type="button" class="toggle" class:on={soundCatalogueOpen} aria-expanded={soundCatalogueOpen}
                  data-testid="sounds-show-plugins" onclick={() => (soundCatalogueOpen = !soundCatalogueOpen)}>Plug-ins</button>
        {#if nativeDockSupported}
          <button type="button" class="toggle" class:on={nativeDockVisible} aria-expanded={nativeDockVisible}
                  title="Show or hide all native plug-in editors without closing them"
                  data-testid="host-native-pane-toggle" onclick={() => setNativeDockVisible(!nativeDockVisible)}>VST3 pane</button>
          <button type="button" class="toggle" class:on={nativeDockHover} aria-pressed={nativeDockHover}
                  title="A plug-in editor wider than the pane slides out over the page while the pointer is on it"
                  data-testid="host-native-pane-hover" onclick={() => { nativeDockHover = !nativeDockHover; setNativeDockHoverFlyOut(nativeDockHover); }}>Fly out on hover</button>
        {/if}
        <span class="view-switch">
          {#each [['list', 'List'], ['canvas', 'Canvas']] as [value, label] (value)}
            <button type="button" class="toggle" class:on={rackView === value}
                    data-testid={`rack-view-${value}`}
                    onclick={() => (rackView = value)}>{label}</button>
          {/each}
        </span>
        <button type="button" onclick={() => addRackPart()} data-testid="host-add-part">+ Add part</button>
        <button type="button" onclick={() => { addLiveInput(); dockTab = 'routing'; dockOpen = true; }}>+ Audio input</button>
      </div>

      {#if parts.length === 0}
        <div class="empty-hint">No parts yet. Add one, then load an instrument from the right.</div>
      {/if}

      {#if rackView === 'canvas'}
        <HostRackCanvas onInspectPart={inspectPartIssue} />
      {/if}

      {#if selectedParts.length && rackView === 'list'}
        <div class="selection-tools" role="group" aria-label="Selected parts">
          <strong>{selectedParts.length} selected</strong>
          <label>Channel <select value={sharedField('channel')} onchange={e => changeSelection('channel', Number(e.currentTarget.value))}>
            <option value="" disabled>—</option><option value={0}>All</option>
            {#each Array(16) as _, i}<option value={i+1}>{i+1}</option>{/each}
          </select></label>
          <label>Transpose <input type="number" min="-60" max="60" placeholder="—" value={sharedField('transpose')}
            onchange={e => { if(e.currentTarget.value && e.currentTarget.validity.valid) changeSelection('transpose', Number(e.currentTarget.value)); }} /></label>
          {#if $hostState.product.daw.outputPairs > 1 || sharedField('outputPair') >= $hostState.product.daw.outputPairs}
            <label>Output <select value={sharedField('outputPair')} onchange={e => changeSelection('output', Number(e.currentTarget.value))}>
              <option value="" disabled>—</option>
              {#if sharedField('outputPair') >= $hostState.product.daw.outputPairs}<option value={sharedField('outputPair')} disabled>Not mapped</option>{/if}
              {#each Array($hostState.product.daw.outputPairs) as _, i}<option value={i}>{i*2+1}/{i*2+2}</option>{/each}
            </select></label>
          {/if}
          <select aria-label="Add effect to selected parts" value="" onchange={e => {
            if(e.currentTarget.value) changeSelection('effect',e.currentTarget.value);
            e.currentTarget.value = '';
          }}>
            <option value="" disabled>+ Effect</option>
            {#each $hostState.effectClasses as effect (effect.ceId)}<option value={effect.ceId}>{effect.name}</option>{/each}
          </select>
          <button type="button" onclick={() => changeSelection('duplicate', 0)}>Duplicate</button>
          <button type="button" onclick={() => guardedAction('selection:' + selectedIds.join(','), () => changeSelection('remove', 0))}>
            {pendingDestructive === 'selection:' + selectedIds.join(',') ? 'Confirm removal' : 'Remove'}</button>
        </div>
      {/if}
      {#snippet insertionGap(beforePartId)}
        {#if canInsertPart}
          <button type="button" class="insertion-gap" ondragover={e => e.preventDefault()}
            ondrop={e => insertBetween(e,beforePartId)}>Add {$hostCanvasDrag.label} here</button>
        {/if}
      {/snippet}
      {#each rackView === 'list' ? parts : [] as part, partIndex (part.partId)}
        {@const levelMatch = evenLevel(part, parts)}
        {@render insertionGap(part.partId)}
        <!-- svelte-ignore a11y_no_static_element_interactions -->
        <div class="part" class:drop-ready={!!rowDrops[$hostCanvasDrag.kind] && $hostCanvasDrag.id !== part.partId}
             class:drop-here={hoveredPart === part.partId}
             ondragover={(e) => allowPartDrop(e, part.partId)}
             ondragleave={(e) => { if (!e.currentTarget.contains(e.relatedTarget)) hoveredPart = ''; }}
             ondrop={(e) => dropOnPart(e, part.partId, partIndex)}
             class:focused={part.partId === focusedPartId} class:disabled={!part.enabled}
             data-rack-part-id={part.partId}
             data-testid={soundsDockActive ? 'sounds-rack-part' : undefined}>
          <!-- The plug-in's face fills the row's whole height on the left, beside everything
               rather than above it. A snapshot is a picture of a window, and a 24px square of
               one was a smudge; at the row's height it is recognisable from across the desk,
               which is the point of having it. -->
          {#if part.hasInstrument || part.unresolved}
            <button type="button" class="part-art" title={part.pluginName || 'Focus this part'}
                    data-testid="part-art"
                    onclick={() => focusBuildPart(part.partId)}>
              <PluginTile ceId={part.pluginCeId} name={part.pluginName} vendor={part.pluginVendor} fill />
            </button>
          {/if}
          <div class="part-body">
          {#if hoveredPart === part.partId && rowDrops[$hostCanvasDrag.kind]}
            <span class="drop-hint">{rowDrops[$hostCanvasDrag.kind]} · {$hostCanvasDrag.label}</span>
          {/if}
          <div class="part-head">
            <input type="checkbox" checked={selectedIds.includes(part.partId)} aria-label={'Select ' + partTitle(part)}
                   onclick={e => selectRow(e, part.partId, true)} />
            <button type="button" class="part-main" onclick={e => selectRow(e, part.partId)}>
              <span class="part-name"><HostPartIdentity {part} index={partIndex} thumbnail={false} /></span>
              <span class="part-vendor">{part.pluginVendor || (part.liveInput ? 'Live audio input' : part.hardware ? part.midiOutputName : 'Ready for an instrument')}</span>
            </button>
            <span class="part-states" aria-label="Part state">
              {#if lastRackNote && !part.liveInput}
                {@const reason = rackNoteStatus(part, lastRackNote, soloActive)}
                <button type="button" class="ghost" onclick={() => {
                  focusBuildPart(part.partId, { followEditor:false });
                  if (['Outside key range','Too soft','Too hard','Other channel'].includes(reason)) {
                    dockTab = 'zone'; dockOpen = true;
                  } else if (['Muted','Another part is solo','Off'].includes(reason)) buildWorkspace = 'mixer';
                }}>{reason}</button>
              {/if}
              <HostPartCost {part} />
              {#if levelMatch}
                <button type="button" class="ghost" title={`Adjust gain by ${levelMatch.db.toFixed(1)} dB using the measured preset peaks`}
                        onclick={() => setPartMixer(part.partId, {volume:levelMatch.gain})}>Even it</button>
              {/if}
              {#if part.unresolved}<span class="part-state problem">Missing</span>{/if}
              {#if !part.enabled}<span class="part-state off">Off</span>{/if}
              {#if part.mute}<span class="part-state muted">Muted</span>{/if}
              {#if part.solo}<span class="part-state soloed">Solo</span>{/if}
            </span>
            <HostPartIssueIcons issues={$hostRackIssues[part.partId]}
                                onInspect={(issue) => inspectPartIssue(part.partId, issue)} />
            <!-- The part's actions, in the open. These were a ••• menu: six things behind
                 one button, including the two you reach for most — the plug-in's own
                 interface, here or in its own window — and the one that must never be a
                 surprise, remove. A menu is the right shape for actions that are rare; these
                 are not, and the row has the width. Icons, at the same place on every row.
                 Every word survives in the tooltip and the aria-label, and the two
                 destructive ones keep their click-again-to-confirm: the icon turns red and
                 the tooltip says so, for five seconds, exactly as the menu did.

                 A part with no instrument still draws all six, three of them disabled: a
                 strip whose width depends on the row is a strip you have to find again on
                 the next one. -->
            <div class="part-actions" data-testid="part-actions" role="group"
                 aria-label={`Actions for ${partTitle(part)}`}>
              <button type="button" class="ghost icon" data-testid="part-duplicate"
                      title="Duplicate part with its sound, zone and chain" aria-label={'Duplicate ' + partTitle(part)}
                      onclick={() => editSelectedParts([part.partId], 'duplicate')}>⧉</button>
              <button type="button" class="ghost icon" data-testid="part-reorder" draggable="true" aria-label={'Reorder ' + partTitle(part)}
                      title="Drag to reorder · Alt + Up or Down"
                      onkeydown={(e) => { if (e.altKey && ['ArrowUp','ArrowDown'].includes(e.key)) {
                        e.preventDefault(); moveRackPart(part.partId, Math.min(parts.length - 1, Math.max(0, partIndex + (e.key === 'ArrowUp' ? -1 : 1)))); } }}
                      ondragstart={(e) => { hostCanvasDrag.set({kind:'rackPart', id:part.partId, label:partTitle(part)});
                        e.dataTransfer.setData('text/plain', partTitle(part)); e.dataTransfer.effectAllowed = 'move'; }}
                      ondragend={() => { hoveredPart = ''; hostCanvasDrag.set({kind:'', id:'', label:''}); }}>⠿</button>
              <span class="action-sep" aria-hidden="true"></span>
              <button type="button" class="toggle icon" disabled={!part.hasInstrument}
                      class:on={editorIsOpen(part.partId)}
                      data-testid="part-open-editor"
                      aria-label={floatingOnly(part.partId) ? floatingHint : `Show ${partTitle(part)}'s own interface in the host`}
                      title={floatingOnly(part.partId) ? floatingHint : "Show the plug-in's own interface in the native pane"}
                      onclick={() => toggleEditor(part)}><AppWindow size={19} strokeWidth={1.75} /></button>
              <button type="button" class="toggle icon" disabled={!part.hasInstrument}
                      class:on={$hostState.floatingEditorPartIds.includes(part.partId)}
                      data-testid="part-float-editor"
                      aria-label={`Pop ${partTitle(part)}'s interface out into its own window`}
                      title={floatingOnly(part.partId) ? floatingHint : "Pop the plug-in's interface out into its own window"}
                      onclick={() => ($hostState.floatingEditorPartIds.includes(part.partId)
                                        ? closeEditorWindow(part.partId)
                                        : floatEditor(part.partId))}><PictureInPicture2 size={19} strokeWidth={1.75} /></button>
              <button type="button" class="ghost icon" disabled={!part.hasInstrument}
                      class:confirming={pendingDestructive === `unload:${part.partId}`}
                      data-testid="part-unload"
                      aria-label={pendingDestructive === `unload:${part.partId}`
                        ? `Click again to unload ${partTitle(part)}'s instrument`
                        : `Unload ${partTitle(part)}'s instrument, keep the part`}
                      title={pendingDestructive === `unload:${part.partId}`
                        ? 'Click again to confirm unload' : 'Unload the instrument, keep the part'}
                      onclick={() => guardedAction(`unload:${part.partId}`,
                        () => unloadInstrument(part.partId))}><Unplug size={19} strokeWidth={1.75} /></button>
              <span class="action-sep" aria-hidden="true"></span>
              <button type="button" class="ghost icon danger"
                      class:confirming={pendingDestructive === `part:${part.partId}`}
                      data-testid="part-remove"
                      aria-label={pendingDestructive === `part:${part.partId}`
                        ? `Click again to remove ${partTitle(part)}`
                        : `Remove ${partTitle(part)} from the rack`}
                      title={pendingDestructive === `part:${part.partId}`
                        ? 'Click again to confirm removal' : 'Remove this part'}
                      onclick={() => guardedAction(`part:${part.partId}`,
                        () => removeRackPart(part.partId))}><Trash2 size={19} strokeWidth={1.75} /></button>
            </div>
          </div>
          <div class="part-performance">
            {#if (part.hasInstrument && !part.hardware) || part.hardware}
              <!-- Preset walking stays in the performance layer: it changes the sound, but not
                   the rack structure. Its fixed centre prevents a long preset name from
                   pushing Mute, Solo or the faders away. -->
              <span class="preset-walk" data-testid="part-preset-walk">
                <button type="button" class="ghost" title={part.hardware ? 'Previous patch' : 'Previous preset'}
                        onclick={() => walkPartPreset(part.partId, -1)}>‹</button>
                <span class="preset-name" title={part.presetName
                        ? `Loaded ${part.hardware ? 'patch' : 'preset'}: ${part.presetName}`
                        : part.hardware
                          ? 'No library patch loaded yet — capture one, save it, then walk'
                          : 'No preset loaded yet — walk or pick one from the library'}>
                  {part.presetName || (part.hardware ? '— no patch —' : '— no preset —')}
                </span>
                <button type="button" class="ghost" title={part.hardware ? 'Next patch' : 'Next preset'}
                        onclick={() => walkPartPreset(part.partId, 1)}>›</button>
              </span>
            {/if}
            <div class="part-controls">
            {#if !part.liveInput}
            <button type="button" class="toggle range-button"
                    class:on={$hostKeyboardMode.mode === 'range' && $hostKeyboardMode.partId === part.partId}
                    style={`--part-color:${partColor(partIndex)}`}
                    data-testid="part-range"
                    title="Show this part's key range on the keyboard above — drag its edges to set the split"
                    onclick={() => ($hostKeyboardMode.mode === 'range' && $hostKeyboardMode.partId === part.partId
                                      ? showKeyboardPlay() : showPartRange(part.partId))}>
              {noteName(part.keyLow)}–{noteName(part.keyHigh)}
            </button>
            {/if}
            <button type="button" class="toggle" class:on={part.enabled} title="Part enabled (off panics its notes)"
                    data-testid="part-active"
                    onclick={() => setPartMixer(part.partId, { enabled: !part.enabled })}>Active</button>
            <button type="button" class="toggle" class:on={part.mute} title="Mute (audio only; notes keep running)"
                    onclick={() => setPartMixer(part.partId, { mute: !part.mute })}>Mute</button>
            <button type="button" class="toggle" class:on={part.solo} title="Solo"
                    onclick={() => setPartMixer(part.partId, { solo: !part.solo })}>Solo</button>
            <!-- The level as a value you read, drag or type, in dB (0 is unity, -∞ is off);
                 the pan as a knob that a double-click centres. -->
            <span class="mini">
              <span class="mini-label">Vol</span>
              <ScrubValue value={volumeDb(part.volume)} min={-60} max={6} step={0.5} fineStep={0.1} label="Volume"
                          testid="part-volume" format={(v) => (v <= -60 ? '-∞' : `${v > 0 ? '+' : ''}${v.toFixed(1)}`)}
                          unit="dB" title="Level: drag up or down (Shift for fine), click to type"
                          onchange={(v) => setPartMixer(part.partId, { volume: volumeFromDb(v) })} />
            </span>
            {#each part.pinnedControls ?? [] as pin (pin.id)}
              <span class="mini" title={pin.name}>
                <span class="mini-label">{pin.name}</span>
                <Knob value={pin.value} min={0} max={1} reset={pin.defaultValue} step={0.001} size={26}
                      label={pin.name} onchange={v => setParameter(part.partId,pin.id,v)} />
              </span>
            {/each}
            <span class="mini">
              <span class="mini-label">Pan</span>
              <Knob value={part.pan} min={-1} max={1} reset={0} size={26} label="Pan" testid="part-pan"
                    format={panLabel} onchange={(v) => setPartMixer(part.partId, { pan: v })} />
            </span>
            </div>
          </div>
          </div>
        </div>
      {/each}

      <!-- Splits and layers as a picture live on the keyboard at the top now — press Range on
           a part and it grows to all 128 keys with every range drawn beneath. One keyboard,
           one geometry, instead of a second strip down here that never lined up with it. -->

      {#if rackView === 'list'}{@render insertionGap('')}{/if}
    </section>

    <section class="browser-column" aria-label="Instrument browser">
      <div class="column-head">
        <strong>Instruments</strong>
        <input type="search" placeholder="Search name or vendor…" bind:value={search}
               data-testid="host-search" />
      </div>

      {#if instruments.length === 0}
        <div class="empty-hint">
          {$hostState.instruments.length === 0
            ? 'Nothing in the catalogue yet — run a scan.'
            : 'Nothing matches the search.'}
        </div>
      {/if}

      <div class="instrument-list">
        {#each instruments as instrument (instrument.ceId)}
          <!-- svelte-ignore a11y_no_static_element_interactions -->
          <div class="instrument" draggable="true"
               ondragstart={(e) => {
                 hostCanvasDrag.set({ kind: 'instrument', id: instrument.ceId, label: instrument.name });
                 e.dataTransfer?.setData('text/plain', instrument.name);
                 if (e.dataTransfer) e.dataTransfer.effectAllowed = 'copy';
               }}
               ondragend={() => hostCanvasDrag.set({ kind: '', id: '', label: '' })}>
            <!-- The tile is the button: clicking a plug-in's picture to change it is where
                 anyone would look first, and it costs the row no width. The revert appears
                 only for a class that is showing a picture somebody chose. -->
            <button type="button" class="tile-button"
                    title={$customArtworkIds.has(instrument.ceId)
                             ? `Choose a different picture for ${instrument.name}`
                             : `Choose your own picture for ${instrument.name}`}
                    onclick={() => setPluginArtwork(instrument.ceId)}>
              <PluginTile ceId={instrument.ceId} name={instrument.name} vendor={instrument.vendor} size={30} />
            </button>
            {#if $customArtworkIds.has(instrument.ceId)}
              <HostConfirmButton identity={JSON.stringify([instrument.ceId])} type="button" class="ghost tile-revert"
                      title={`Use ${instrument.name}'s own picture again`}
                      onclick={() => clearPluginArtwork(instrument.ceId)}>↺</HostConfirmButton>
            {/if}
            <div class="instrument-id">
              <span class="instrument-name">{instrument.name}</span>
              <span class="instrument-vendor">{instrument.vendor} {instrument.version}</span>
            </div>
            <button type="button" disabled={!focusedPart}
                    title={focusedPart
                             ? `Load into ${partTitle(focusedPart)} — or drag it onto a part in the rack canvas`
                             : 'Focus a rack part first, or drag this onto one in the rack canvas'}
                    onclick={() => loadInstrument(focusedPart?.partId ?? '', instrument.ceId)}>
              Load
            </button>
          </div>
        {/each}
      </div>

      <!-- Effects, which had no browser at all until now: the only way to reach one was a
           dropdown on whichever chain you happened to be looking at. They are first-class
           everywhere else, so they get the same list, the same tile and the same drag. -->
      <div class="column-head">
        <strong>Effects</strong>
        <span class="dim">{effects.length} of {$hostState.effectClasses.length}</span>
      </div>
      {#if $hostState.effectClasses.length === 0}
        <div class="empty-hint">No effects catalogued yet — scan for plug-ins.</div>
      {:else if effects.length === 0}
        <div class="empty-hint">No effect matches the search.</div>
      {/if}
      <div class="instrument-list">
        {#each effects as effect (effect.ceId)}
          <!-- svelte-ignore a11y_no_static_element_interactions -->
          <div class="instrument" draggable="true"
               ondragstart={(e) => {
                 hostCanvasDrag.set({ kind: 'effect', id: effect.ceId, label: effect.name });
                 e.dataTransfer?.setData('text/plain', effect.name);
                 if (e.dataTransfer) e.dataTransfer.effectAllowed = 'copy';
               }}
               ondragend={() => hostCanvasDrag.set({ kind: '', id: '', label: '' })}>
            <!-- The tile is the button: clicking a plug-in's picture to change it is where
                 anyone would look first, and it costs the row no width. The revert appears
                 only for a class that is showing a picture somebody chose. -->
            <button type="button" class="tile-button"
                    title={$customArtworkIds.has(effect.ceId)
                             ? `Choose a different picture for ${effect.name}`
                             : `Choose your own picture for ${effect.name}`}
                    onclick={() => setPluginArtwork(effect.ceId)}>
              <PluginTile ceId={effect.ceId} name={effect.name} vendor={effect.vendor} size={30} />
            </button>
            {#if $customArtworkIds.has(effect.ceId)}
              <HostConfirmButton identity={JSON.stringify([effect.ceId])} type="button" class="ghost tile-revert"
                      title={`Use ${effect.name}'s own picture again`}
                      onclick={() => clearPluginArtwork(effect.ceId)}>↺</HostConfirmButton>
            {/if}
            <div class="instrument-id">
              <span class="instrument-name">{effect.name}</span>
              <span class="instrument-vendor">{effect.vendor} {effect.version}</span>
            </div>
            <button type="button" disabled={!focusedPart}
                    title={focusedPart
                             ? `Insert into ${partTitle(focusedPart)} — or drag it onto any box in the rack canvas`
                             : 'Focus a rack part first, or drag this onto a box in the rack canvas'}
                    onclick={() => addEffect(focusedPart?.partId ?? '', effect.ceId)}>
              Insert
            </button>
          </div>
        {/each}
      </div>

      <div class="scan-paths">
        <strong>Extra scan folders</strong>
        <div class="scan-path-add">
          <button type="button" onclick={() => browseScanPath()} data-testid="host-browse">Browse…</button>
          <input type="text" placeholder="or type a path: D:\\More VST3s" bind:value={newScanPath}
                 onkeydown={(e) => e.key === 'Enter' && submitScanPath()} />
          <button type="button" onclick={submitScanPath}>Add</button>
        </div>
        {#each $hostState.scanPaths as path (path)}
          <div class="scan-path">
            <span>{path}</span>
              <button type="button" class="ghost danger" class:confirming={pendingDestructive === `scan-path:${path}`}
                      title={pendingDestructive === `scan-path:${path}` ? 'Click again to confirm' : 'Remove this scan folder'}
                      onclick={() => guardedAction(`scan-path:${path}`, () => removeScanPath(path))}>
                {pendingDestructive === `scan-path:${path}` ? 'Confirm' : '×'}
              </button>
          </div>
        {/each}
      </div>

      <!-- Neutral control pages (Stage 2): named slots over parameter addresses, authored
           before any hardware exists. The sliders drive the same range/inversion mapping a
           physical control will; an unresolved slot warns instead of moving anything. -->
      <div class="pages" data-testid="host-pages">
        <div class="pages-head">
          <strong>Control pages</strong>
          {#if selectedPage}<span class="pages-count">{selectedPage.slots.filter(s => s.assigned).length} / {selectedPage.slots.length} assigned</span>{/if}
          {#if !player}
          <span class="pages-actions">
            <button type="button" disabled={!(focusedPart?.hasInstrument || focusedPart?.panelProfileName)}
                    title={focusedPart?.hasInstrument || focusedPart?.panelProfileName
                             ? `Generate pages from ${partTitle(focusedPart)}'s parameters (replaces its earlier auto pages)`
                             : 'Focus a part with an instrument first'}
                    onclick={() => generateControlPages(focusedPart.partId)}
                    data-testid="host-auto-pages">Auto pages</button>
            <button type="button" onclick={() => addControlPage()} data-testid="host-add-page">+ Page</button>
          </span>
          {/if}
        </div>
        {#if pages.length > 0}
          <div class="page-tabs">
            {#each pages as page (page.pageId)}
              <span class="page-tab" class:on={selectedPage?.pageId === page.pageId}>
                <input type="text" class="page-name" value={page.name} readonly={player}
                       aria-label="Control page name"
                       title={player ? page.name : page.generated ? 'Generated — regenerating replaces this page' : 'Rename control page'}
                       onfocus={() => (selectedPageId = page.pageId)}
                       onclick={() => (selectedPageId = page.pageId)}
                       onchange={(e) => { if (!player) renameControlPage(page.pageId, e.currentTarget.value); }} />
                {#if page.generated}<span class="page-auto">auto</span>{/if}
                {#if !player}
                <button type="button" class="ghost danger" class:confirming={pendingDestructive === `page:${page.pageId}`}
                        aria-label={`Remove ${page.name}`}
                        title={pendingDestructive === `page:${page.pageId}` ? 'Click again to confirm' : 'Remove this page'}
                        onclick={() => guardedAction(`page:${page.pageId}`, () => removeControlPage(page.pageId))}>
                  {pendingDestructive === `page:${page.pageId}` ? 'Confirm' : '×'}
                </button>
                {/if}
              </span>
            {/each}
          </div>
          {#if selectedPage}
            <div class="slot-columns" aria-hidden="true">
              <span>Slot</span><span>Parameter / instrument</span><span class="slot-value-title">Value</span>
              <span class="slot-midi-title">MIDI binding</span><span>Actions</span>
            </div>
            <div class="slot-list">
              {#each selectedPage.slots as slot, slotIndex (slot.slotId)}
                {@const midiArmed = $hostMidiLearn.armed && $hostMidiLearn.pageId === selectedPage.pageId && $hostMidiLearn.slotId === slot.slotId}
                {@const paramArmed = $hostParamLearn.armed && $hostParamLearn.pageId === selectedPage.pageId && $hostParamLearn.slotId === slot.slotId}
                {@const context = hostTargetContext($hostState.rack, slot.partId)}
                {@const owner = context ? `${context.ownerLabel}${context.effect ? ` › ${context.label}` : ''}` : slot.partName || 'Missing target'}
                {@const artwork = context?.part ?? context?.effect}
                <div class="slot-row" class:unresolved={slot.assigned && !slot.resolved}
                     class:armed={midiArmed || paramArmed} data-testid="control-slot" data-slot-id={slot.slotId}>
                  <span class="slot-id" title={slot.slotId}>{String(slotIndex + 1).padStart(2, '0')}</span>
                  <div class="slot-assignment">
                    <div class="slot-assignment-text">
                      <span class="slot-name" class:slot-empty={!slot.assigned} title={slot.assigned ? `${slot.parameterId} · ${slot.partId}` : 'Assign from the parameter list or pick a plug-in control'}>
                        {slot.assigned ? slot.displayName || slot.label || slot.parameterId : 'Unassigned'}
                      </span>
                      {#if slot.assigned}
                        <span class="slot-owner" title={owner}>
                          {#if artwork}
                            <span class="slot-thumbnail" style={`--slot-color:${context.partIndex >= 0 ? partColor(context.partIndex) : 'var(--host-line-soft)'}`}>
                              <PluginTile ceId={artwork.pluginCeId || artwork.deviceProfileId || ''}
                                name={artwork.pluginName || slot.partName} vendor={artwork.pluginVendor || ''} fill />
                            </span>
                          {/if}
                          <span>{owner}</span>
                        </span>
                        {#if !slot.resolved}<span class="slot-warning">Assignment unavailable</span>{/if}
                      {/if}
                      {#if midiArmed}<span class="slot-listening" role="status">Move a MIDI control…</span>{/if}
                      {#if paramArmed}<span class="slot-listening" role="status">Move a plug-in control…</span>{/if}
                    </div>
                    {#if !player}
                    <button type="button" class="slot-clear ghost danger" disabled={!slot.assigned}
                      aria-label={`Clear slot ${slotIndex + 1}`} class:confirming={pendingDestructive === `slot:${selectedPage.pageId}:${slot.slotId}`}
                      title={pendingDestructive === `slot:${selectedPage.pageId}:${slot.slotId}` ? 'Click again to clear assignment' : 'Clear parameter assignment'}
                      onclick={() => guardedAction(`slot:${selectedPage.pageId}:${slot.slotId}`, () => clearControlSlot(selectedPage.pageId, slot.slotId))}>
                      ×
                    </button>
                    {/if}
                  </div>
                  <div class="slot-value">
                    {#if slot.assigned && slot.resolved}
                      <input type="range" min="0" max="1" step="0.001" value={slot.value}
                        aria-label={`Value of ${slot.displayName || slot.parameterId}`} title={slot.valueText || 'Control position'}
                        oninput={(e) => setControlSlotValue(selectedPage.pageId, slot.slotId, Number(e.currentTarget.value))} />
                      <output>{Math.round(slot.value * 100)}% <HostPickupIndicator direction={slot.pickupDirection} /></output>
                    {:else}<span class="slot-dash">—</span>{/if}
                  </div>
                  <div class="slot-midi">
                    {#if slot.midiCc >= 0}
                      <span><strong>CC {slot.midiCc}</strong>
                        <span>{slot.midiChannel ? `Channel ${slot.midiChannel}` : 'Any channel'}</span></span>
                      <button type="button" class="slot-clear ghost danger" aria-label={`Clear MIDI binding for slot ${slotIndex + 1}`}
                        class:confirming={pendingDestructive === `midi-slot:${selectedPage.pageId}:${slot.slotId}`}
                        title={pendingDestructive === `midi-slot:${selectedPage.pageId}:${slot.slotId}` ? 'Click again to clear MIDI binding' : 'Clear MIDI binding'}
                        onclick={() => guardedAction(`midi-slot:${selectedPage.pageId}:${slot.slotId}`, () => clearControlSlotMidi(selectedPage.pageId, slot.slotId))}>
                        ×
                      </button>
                    {:else}<span>Unbound</span>{/if}
                  </div>
                  <div class="slot-actions">
                    <button type="button" class:armed={midiArmed} aria-pressed={midiArmed}
                      data-testid={midiArmed ? 'midi-learn-armed' : 'midi-learn'}
                      aria-label={`${midiArmed ? 'Cancel MIDI' : 'Learn MIDI'} for slot ${slotIndex + 1}`}
                      title={midiArmed ? 'Cancel MIDI learn' : 'Learn MIDI — move a hardware control'}
                      onclick={() => midiArmed ? cancelMidiLearn() : learnControlSlotMidi(selectedPage.pageId, slot.slotId)}>
                      <KeyboardMusic size={16} strokeWidth={1.75} aria-hidden="true" />
                    </button>
                    {#if !player}
                    <button type="button" class:armed={paramArmed} aria-pressed={paramArmed}
                      data-testid={paramArmed ? 'param-learn-armed' : 'param-learn'}
                      aria-label={`${paramArmed ? 'Cancel pick' : 'Pick parameter'} for slot ${slotIndex + 1}`}
                      title={paramArmed ? 'Cancel parameter pick' : 'Pick parameter — move a plug-in control'}
                      onclick={() => paramArmed ? cancelLearnControlSlotParameter() : learnControlSlotParameter(selectedPage.pageId, slot.slotId)}>
                      <Crosshair size={16} strokeWidth={1.75} aria-hidden="true" />
                    </button>
                    {/if}
                  </div>
                </div>
              {/each}
            </div>
            <div class="pages-footer">{selectedPage.name}</div>
          {/if}
        {:else}
          <div class="empty-hint">{player ? 'This show has no control pages.'
            : 'No pages yet — a page holds eight control slots for hardware and macros.'}</div>
        {/if}
      </div>

      <!-- The pages above, as the keyboard's screen draws them — with or without the keyboard. -->
      <Ctrl49ScreenCard />

      <!-- Nothing about scanned modules here. What the scanner did is a Health question, and
           the browser is for browsing. -->
    </section>
  </div>

  {#if activeUtility === 'library'}
    <aside class="rack-library" data-testid="host-library-sidebar" aria-label="Library">
      <div class="utility-drawer-head"><strong>Library</strong>
        <button type="button" class="ghost utility-close" aria-label="Close Library"
          data-testid="host-library-close" onclick={() => activeUtility = ''}>×</button>
      </div>
      <div class="utility-drawer-body"><HostLibraryPanel onShowSounds={showSounds} /></div>
    </aside>
  {/if}
  </div>

  <!-- The dock. Everything that edits ONE THING lives here rather than stacked down the
       rack column: the part's zone, its MIDI modules, its inserts, its routing, the
       parameter view, and the rack-wide chains. The column above is a list of parts you
       pick from; this is what you picked. Tabs, not scrolling, is the whole point. -->
  <div class="host-dock" class:comparing={!!$hostState.heldSoundPart} class:collapsed={!dockOpen} class:sounds-dock={dockTab === 'sounds'} data-testid="host-dock"
       style={dockOpen ? `height:${dockHeight}px` : null} aria-label="Editor dock">
    {#if dockOpen}
      <!-- svelte-ignore a11y_no_static_element_interactions -->
      <div class="dock-grip" role="separator" aria-label="Resize the dock" aria-orientation="horizontal"
           title="Drag to resize · double-click to fit this tab"
           onpointerdown={gripDown} onpointermove={gripMove}
           onpointerup={gripUp} onpointercancel={gripUp}
           ondblclick={resetDockHeight}></div>
    {/if}

    <div class="dock-tabs">
      {#each dockTabs as tab (tab.id)}
        <button type="button" class="dock-tab" class:on={dockOpen && dockTab === tab.id}
                data-testid={`dock-tab-${tab.id}`}
                onclick={() => selectDockTab(tab.id)}>{tab.label}</button>
      {/each}
      {#if !dockOpen || dockTab === 'rack'}
        <span class="dock-subject">{dockSubject}</span>
      {/if}
      {#if dockTab === 'sounds'}
        <button type="button" class="ghost" data-testid="sounds-open-page"
                title="The library with the whole screen: a rail, sortable columns, a map and several sounds at once"
                onclick={() => (buildWorkspace = 'sounds')}>⤢ Full page</button>
        <button type="button" class="manage-library" data-testid="sounds-manage-library"
          aria-expanded={activeUtility === 'library'} onclick={() => activeUtility = 'library'}>Manage library</button>
      {/if}
      {#if focusedPart?.hasInstrument && !$hostState.stageLocked}
        <SoundMark partId={focusedPart.partId} />
      {/if}
      <button type="button" class="ghost dock-expand" data-testid="dock-expand"
              aria-label={dockExpanded ? 'Restore dock height' : 'Expand dock'} aria-pressed={dockExpanded}
              onclick={toggleDockExpanded}>{dockExpanded ? '↙' : '↗'}</button>
      <button type="button" class="ghost dock-collapse" data-testid="dock-collapse"
              title={dockOpen ? 'Collapse the dock' : 'Open the dock'}
              onclick={() => (dockOpen = !dockOpen)}>{dockOpen ? '▾' : '▴'}</button>
    </div>

    {#if $hostState.macroLearning}
      <div class="macro-learning" role="group" aria-label="Learning macro">
        <strong>Learning macro</strong>
        {#each $hostState.macroLearnRows as row ([row.targetId,row.parameterId].join('/'))}
          {@const index = parts.findIndex(p => p.partId === row.targetId)}
          <span>{index >= 0 ? hostPartLabel(parts[index],index) : allEffects.find(e => e.effectId === row.targetId)?.pluginName || 'Insert'} ·
            {row.name} {Math.round(row.from*100)}% → {Math.round(row.to*100)}%</span>
        {:else}<span>Move the controls to their ending values.</span>{/each}
        <button type="button" disabled={!$hostState.macroLearnRows.length} onclick={finishMacroLearn}>Done</button>
        <button type="button" onclick={cancelMacroLearn}>Cancel</button>
      </div>
    {/if}
    {#if $hostState.heldSoundPart}
      <div class="sound-differences" role="status">
        <strong>Changed since Mark</strong>
        {#each $hostState.heldSoundDifferences as row (row.id)}
          <span>{row.name} <s>{row.working}</s> {row.marked}</span>
        {:else}<span>No parameter changes</span>{/each}
      </div>
    {/if}
    {#if dockOpen}
      {#if dockTab !== 'rack'}
        <div class="dock-target-context" data-testid="dock-target-context">
          {#if dockTab === 'params' && paramContext && !paramContext.part}
            <span class="target-owner" data-testid="target-owner">{paramContext.ownerLabel}</span>
            {#if focusedPart}<button type="button" class="ghost" onclick={() => paramTargetId = focusedPart.partId}>Back to part</button>{/if}
          {:else}
            <HostPartPicker {parts} partId={focusedPartId || ''}
              label={dockTab === 'sounds' ? 'DESTINATION' : 'EDITING'}
              ariaLabel={dockTab === 'sounds' ? 'Sounds target part' : 'Editing part'}
              onchange={(id) => focusBuildPart(id, { followEditor: false })} />
          {/if}
          {#if dockTab === 'sounds'}
            {@render soundSaveActions()}
          {/if}
          {#if dockTab === 'params' && paramContext}
            <span class="target-separator" aria-hidden="true">›</span>
            {#if paramContext.effect}
              <PluginTile ceId={paramContext.effect.pluginCeId} name={paramContext.effect.pluginName}
                vendor={paramContext.effect.pluginVendor} size={28} />
            {/if}
            <select class="parameter-target" aria-label="Parameter target" value={paramTargetId}
              onchange={(event) => paramTargetId = event.currentTarget.value}>
              {#if paramContext.part}<option value={paramContext.part.partId}>{paramContext.part.hardware ? 'Hardware / mixer' : paramContext.part.hasInstrument ? 'Instrument' : 'Part mixer'}</option>{/if}
              {#each ownerEffects as target (target.effect.effectId)}
                <option value={target.effect.effectId} disabled={!target.effect.hasProcessor}>{target.label}{!target.effect.hasProcessor ? ' (unavailable)' : ''}</option>
              {/each}
            </select>
            <span class="target-context-path" data-testid="target-context-path">{paramContext.ownerLabel}{paramContext.effect ? ` › ${paramContext.label}` : ''}</span>
            <button type="button" title={floatingOnly(paramTargetId) ? floatingHint : undefined} class="ghost target-open-editor" disabled={paramContext.effect ? !paramContext.effect.hasProcessor : !paramContext.part?.hasInstrument}
              onclick={() => paramContext.effect ? toggleEffectEditor(paramTargetId) : toggleEditor(paramContext.part)}>{editorIsOpen(paramTargetId) ? "Close editor" : floatingOnly(paramTargetId) ? "Open floating editor" : "Open editor"}</button>
          {:else if dockTab === 'chain'}
            <span class="target-context-path">Signal chain</span>
          {/if}
        </div>
      {/if}
      <div class="dock-body" data-testid="dock-body">
        <div class="dock-body-content" bind:this={dockContentElement}>
        <!-- Declared before anything renders it: the insert chain is drawn three times
             here (a part, the master, each return) and it is one shape. -->
          {#snippet effectChain(chain, chainId, title, testId)}
            {@const ownerPart = $hostState.rack.parts.find(p => p.partId === chainId)}
            <!-- svelte-ignore a11y_no_static_element_interactions -->
            <div class="fx-chain" class:drop-ready={$hostCanvasDrag.kind === 'effect'}
                 ondragover={e => { if ($hostCanvasDrag.kind === 'effect') e.preventDefault(); }}
                 ondrop={e => { if ($hostCanvasDrag.kind === 'effect') {
                   e.preventDefault(); addEffect(chainId,$hostCanvasDrag.id); fxDragEnd(); } }}
                 data-testid={testId ?? (chainId === 'master' ? 'host-master-fx' : 'host-part-fx')}>
              <div class="fx-head">
                <strong>{title}</strong>
                <select value="" aria-label={`Add an effect to ${title}`}
                        onchange={(e) => { if (e.currentTarget.value) addEffect(chainId, e.currentTarget.value); e.currentTarget.value = ''; }}>
                  <option value="" disabled>+ Add effect…</option>
                  {#each $hostState.effectClasses as effectClass (effectClass.ceId)}
                    <option value={effectClass.ceId}>{effectClass.name} — {effectClass.vendor}</option>
                  {/each}
                </select>
              </div>
              {#if ownerPart && $hostState.rack.parts.length > 1}
                <label>Duck under
                  <select disabled={routingEditDisabled} value={ownerPart.duckSourcePartId || ''} aria-label={`Ducking source for ${soundTargetTitle(ownerPart)}`}
                    onchange={e => setPartMixer(chainId,{duckSourcePartId:e.currentTarget.value})}>
                    <option value="">Off</option>
                    {#each $hostState.rack.parts.filter(p => p.partId !== chainId) as keyPart}
                      <option value={keyPart.partId}>{soundTargetTitle(keyPart)}</option>
                    {/each}
                  </select>
                </label>
                {#if ownerPart.duckSourcePartId}
                  <label>Maximum cut · {ownerPart.duckDepthDb ?? 12} dB
                    <input type="range" disabled={routingEditDisabled} min="0" max="36" value={ownerPart.duckDepthDb ?? 12}
                      onchange={e => setPartMixer(chainId,{duckDepthDb:Number(e.currentTarget.value)})} />
                  </label>
                {/if}
              {/if}
              {#if ownerPart && chain.some(fx => fx.laneB)}
                <label>Parallel blend · {Math.round((ownerPart.insertBlend ?? 0.5) * 100)}% B
                  <input type="range" disabled={routingEditDisabled} min="0" max="100" value={(ownerPart.insertBlend ?? 0.5) * 100}
                    aria-label="Parallel insert blend from A to B"
                    onchange={e => setPartMixer(chainId,{insertBlend:Number(e.currentTarget.value)/100})} />
                </label>
              {/if}
              {#each chain as effect, index (effect.effectId)}
                <!-- Controls first, name after. The buttons are what you came to press and
                     they are in the same place on every row, so the mouse travels a fixed
                     short distance instead of chasing however long a plug-in's name is. -->
                <div class="fx-row" class:bypassed={effect.bypassed} class:unresolved={effect.unresolved}
                     class:drop-before={fxDrag.overId === effect.effectId && !fxDrag.after}
                     class:drop-after={fxDrag.overId === effect.effectId && fxDrag.after}
                     class:lifted={fxDrag.id === effect.effectId}
                     data-testid="fx-row"
                     role="presentation"
                     ondragover={(e) => fxDragOver(e, chain, effect.effectId)}
                     ondrop={(e) => fxDrop(e, chain, effect.effectId, chainId)}>
                  <!-- The order of an insert chain is the order of the signal, and until now
                       it could only be set by removing everything after the mistake and
                       adding it again. Drag the grip, or use the arrows — the arrows are not
                       a leftover, they are the keyboard's version of the same move. -->
                  <span class="fx-grip" draggable="true" title="Drag to reorder" aria-hidden="true"
                        ondragstart={(e) => fxDragStart(e, effect.effectId, chainId, effect.pluginName)}
                        ondragend={fxDragEnd}>⠿</span>
                  <button type="button" class="ghost" disabled={index === 0}
                          aria-label={`Move ${effect.pluginName} earlier in the chain`}
                          title="Move earlier in the chain"
                          onclick={() => moveEffect(effect.effectId, index - 1)}>▲</button>
                  <button type="button" class="ghost" disabled={index === chain.length - 1}
                          aria-label={`Move ${effect.pluginName} later in the chain`}
                          title="Move later in the chain"
                          onclick={() => moveEffect(effect.effectId, index + 1)}>▼</button>
                  <button type="button" title="Show this insert on the controller"
                    onclick={() => showSurfaceStagePage('chain',{partId:chainId,slotId:effect.effectId})}>CTRL49</button>
                  {#if $effectMeasurements[effect.effectId]}
                    <EffectReading reading={$effectMeasurements[effect.effectId]} />
                  {/if}
                  <label>Mix
                    <input type="range" min="0" max="100" value={Math.round(effect.mix * 100)}
                      aria-label={`Wet mix for ${effect.pluginName}`}
                      onchange={e => setEffectMix(effect.effectId, Number(e.currentTarget.value) / 100)} />
                    {Math.round(effect.mix * 100)}%
                  </label>
                  {#if ownerPart}
                    <button type="button" disabled={routingEditDisabled || $hostState.player} title="Press a momentary footswitch to learn insert bypass"
                      onclick={() => quickLearnParameter(chainId,'@bypass:'+effect.effectId,'stomp')}>Learn stomp</button>
                    <button type="button" disabled={routingEditDisabled || $hostState.player} title="Move an expression pedal to learn dry/wet"
                      onclick={() => quickLearnParameter(chainId,'@wet:'+effect.effectId)}>Learn expression</button>
                    <label>Lane
                      <select disabled={routingEditDisabled} value={effect.laneB ? 'B' : 'A'} aria-label={`Insert lane for ${effect.pluginName}`}
                        onchange={e => setInsertLane(effect.effectId,e.currentTarget.value === 'B')}>
                        <option>A</option><option>B</option>
                      </select>
                    </label>
                  {/if}
                  <label>On failure
                    <select value={effect.failSilent ? 'silent' : 'dry'}
                      onchange={e => setEffectFailSilent(effect.effectId, e.currentTarget.value === 'silent')}>
                      <option value="dry">Pass dry</option><option value="silent">Silence</option>
                    </select>
                  </label>
                  <PropertyToggle compact label="Byp" value={effect.bypassed} ariaLabel={`Bypass ${effect.pluginName}`}
                                  onchange={(on) => setEffectBypassed(effect.effectId, on)} />
                  <button type="button" class="toggle" disabled={!effect.hasProcessor}
                          class:on={editorIsOpen(effect.effectId)}
                          title={floatingOnly(effect.effectId) ? floatingHint : "Show the effect's own interface"}
                          onclick={() => toggleEffectEditor(effect.effectId)}>Editor</button>
                  <button type="button" class="toggle"
                          class:on={$hostState.floatingEditorPartIds.includes(effect.effectId)}
                          disabled={!effect.hasProcessor}
                          title={floatingOnly(effect.effectId) ? floatingHint : "Pop this effect's interface out into its own window"}
                          onclick={() => ($hostState.floatingEditorPartIds.includes(effect.effectId)
                                            ? closeEditorWindow(effect.effectId)
                                            : floatEditor(effect.effectId))}>⧉</button>
                  <button type="button" class="toggle" disabled={!effect.hasProcessor}
                          class:on={paramTargetId === effect.effectId}
                          aria-label={`Inspect insert ${index + 1} ${effect.pluginName} parameters`}
                          title="Inspect this effect's parameters"
                          onclick={() => { paramTargetId = effect.effectId; selectDockTab('params'); }}>P</button>
                  <button type="button" class="ghost danger" class:confirming={pendingDestructive === `effect:${effect.effectId}`}
                          title={pendingDestructive === `effect:${effect.effectId}` ? 'Click again to confirm' : 'Remove this effect'}
                          onclick={() => guardedAction(`effect:${effect.effectId}`, () => removeEffect(effect.effectId))}>
                    {pendingDestructive === `effect:${effect.effectId}` ? 'Confirm' : '×'}
                  </button>
                  <span class="fx-name" title={effect.pluginVendor}>
                    <PluginTile ceId={effect.pluginCeId} name={effect.pluginName} vendor={effect.pluginVendor} size={24} />
                    <span>{String(index + 1).padStart(2, '0')} · {effect.pluginName || 'Loading…'}{#if effect.unresolved} (missing){/if}</span>
                  </span>
                </div>
              {/each}
            </div>
          {/snippet}

        {#if !focusedPart && dockTab !== 'rack' && dockTab !== 'surface' && dockTab !== 'sounds'}
          <div class="empty-hint">Focus a rack part to edit it.</div>
        {/if}

        {#if dockTab === 'sounds'}
          <SoundBrowser bind:this={soundBrowser} {focusedPart} partTitle={soundTargetTitle}
                        onManageLibrary={() => activeUtility = 'library'}
                        auditionOn={audition.enabled}
                        onToggleAudition={() => setPresetAudition({ enabled: !audition.enabled })} />
        {:else if dockTab === 'zone'}
        {#if focusedPart && !focusedPart.liveInput}
          <HostZoneEditor part={focusedPart} activity={$hostMidiActivity}
                          others={$hostState.rack.parts.filter((p) => p.partId !== focusedPart.partId)
                                    .map((p) => ({ partId: p.partId, name: partTitle(p), keyLow: p.keyLow, keyHigh: p.keyHigh }))}
                          onset={(fields) => setPartMidiRules(focusedPart.partId, fields)} />
        {/if}
        {:else if dockTab === 'chain'}
        {#if focusedPart}
          <nav class="signal-chain" aria-label="Part signal chain">
            {#if focusedPart.liveInput}
              <div><small>Input</small><button type="button" onclick={() => dockTab = 'routing'}>{partTitle(focusedPart)}</button>
                <button type="button" onclick={() => showSurfaceStagePage('chain',{partId:focusedPart.partId,slotId:'@input'})}>CTRL49</button></div>
              <div><small>Insert MIDI</small><button type="button" onclick={() => chainSection = 'midi'}>MIDI from</button></div>
            {:else}
            <div><small>MIDI</small><div>
              {#each focusedPart.midiChain as slot (slot.slotId)}
                <button type="button" class:on={chainSection === 'midi' && chainSlot === slot.slotId}
                  aria-pressed={chainSection === 'midi' && chainSlot === slot.slotId}
                  onclick={() => { chainSection = 'midi'; chainSlot = slot.slotId; }}>
                  {midiSlotLabels[slot.type]}{slot.bypassed ? ' · bypassed' : ''}</button>
              {/each}
              <button type="button" title="Add a MIDI module" onclick={() => { chainSection = 'midi'; chainSlot = ''; }}>＋</button>
            </div></div>
            <div><small>Instrument</small><div>
              <button type="button" class:on={chainSection === 'instrument'} onclick={() => chainSection = 'instrument'}>
                {focusedPart.pluginName || (focusedPart.hardware ? 'Hardware' : 'Empty')}</button>
            </div></div>
            {/if}
            <div><small>Audio</small><div>
              {#each focusedPart.effects as effect (effect.effectId)}
                <button type="button" class:on={chainSection === 'audio' && effect.effectId === chainEffect}
                  onclick={() => { chainSection = 'audio'; chainEffect = effect.effectId; }}>
                  {effect.pluginName || 'Insert'} · {Math.round(effect.mix*100)}%{effect.bypassed ? ' · bypassed' : ''}</button>
              {/each}
              <button type="button" title="Add an audio insert" onclick={() => { chainSection = 'audio'; chainEffect = ''; }}>＋</button>
            </div></div>
            <div><small>Out</small><div><button type="button" class:on={chainSection === 'output'}
              onclick={() => chainSection = 'output'}>Fader &amp; sends</button></div></div>
          </nav>
          {#if chainSection === 'midi'}
          <!-- Where the part's MIDI comes from. The keyboard, or another part's chain output
               — after that part's zone, its arpeggiator, its echo — so an arp on one part can
               play the synth on another, and the source keeps playing its own instrument
               too. What arrives then goes through THIS part's zone and chain like keyboard
               notes would. Loops are refused before they are offered. -->
          <div class="midi-source" data-testid="host-midi-source">
            <label>MIDI from
              <select value={focusedPart.midiSourcePartId}
                      onchange={(e) => setPartMidiSource(focusedPart.partId, e.currentTarget.value)}>
                <option value="">{focusedPart.liveInput ? 'None' : 'Keyboard'}</option>
                {#each parts.filter((p) => (!p.liveInput || !focusedPart.liveInput) && p.partId !== focusedPart.partId) as source (source.partId)}
                  <option value={source.partId}
                          disabled={midiSourceWouldLoop($hostState.rack, focusedPart.partId, source.partId)}>
                    {partTitle(source)}{source.liveInput ? ' · insert MIDI out' : ''}{midiSourceWouldLoop($hostState.rack, focusedPart.partId, source.partId) ? ' (would loop)' : ''}
                  </option>
                {/each}
              </select>
            </label>
            {#if focusedPart.midiSourcePartId && !focusedPart.liveInput}
              <span class="dim">{parts.find(p=>p.partId===focusedPart.midiSourcePartId)?.liveInput
                ? 'From the last active input insert with MIDI output'
                : "After the source part’s chain"} · through this part’s key zone</span>
            {/if}
          </div>
          <!-- The part's Stage 6 event chain: what shapes what arrives, and what replays it.
               Both are modes over the shared transport, which is why they live beside the zone
               rules rather than in a panel of their own. -->
          <!-- The part's MIDI inserts. What used to be a fixed row of note-shaping fields
               plus one arpeggiator is a chain you compose — see MidiChainPanel. -->
          {#if !focusedPart.liveInput && hostMode==='build' && !$hostState.stageLocked}{#key focusedPart.partId}<BuildPatternHead part={focusedPart}/>{/key}{/if}
          {#if !focusedPart.liveInput}<MidiChainPanel part={focusedPart} bind:openSlotId={chainSlot} />{/if}
          {:else if chainSection === 'audio'}
          {@render effectChain(focusedPart.effects, focusedPart.partId,
                               `Inserts — ${partTitle(focusedPart)}${latencySuffix(focusedPart.latencyMs)}`)}
          {:else if chainSection === 'instrument'}
            <button type="button" onclick={() => showSurfaceStagePage('chain',{partId:focusedPart.partId,slotId:'@instrument'})}>Show on CTRL49</button>
            <button type="button" disabled={!focusedPart.hasInstrument} onclick={() => toggleEditor(focusedPart)}>Plug-in editor</button>
            <button type="button" onclick={() => { paramTargetId = focusedPart.partId; dockTab = 'params'; }}>Parameters</button>
          {:else}
            <button type="button" onclick={() => showSurfaceStagePage('chain',{partId:focusedPart.partId,slotId:'@out'})}>Show strip on CTRL49</button>
            <ModulationSources />
            <ModulationTarget targetId={focusedPart.partId} parameterId="@gain" label="Level">
            <label>Level <input type="range" min="0" max="2" step="0.01" value={focusedPart.volume}
              oninput={e => setPartMixer(focusedPart.partId,{volume:Number(e.currentTarget.value)})} /></label>
            </ModulationTarget>
            {#each $hostState.rack.returns as ret (ret.returnId)}
              <ModulationTarget targetId={focusedPart.partId} parameterId={'@send:' + ret.returnId} label={ret.name}>
              <label>{ret.name} <input type="range" min="0" max="1" step="0.01"
                value={focusedPart.sends.find(send => send.returnId === ret.returnId)?.level ?? 0}
                oninput={e => setSendLevel(focusedPart.partId,ret.returnId,Number(e.currentTarget.value))} /></label>
              </ModulationTarget>
              <button type="button" disabled={routingEditDisabled || $hostState.player} title="Learn a momentary pad or pedal. Hold for a unity send and release to close the send."
                onclick={() => quickLearnParameter(focusedPart.partId,'@send:'+ret.returnId,'throw')}>Learn throw</button>
            {/each}
          {/if}
        {/if}
        {:else if dockTab === 'routing'}
        {#if focusedPart?.liveInput}
          {#key focusedPart.partId}<LiveInputTools partId={focusedPart.partId} />{/key}
          <div class="zone-grid">
            <button type="button" onclick={openInputMap}>Map inputs…</button>
            <label>{focusedPart.inputConnection || 'Input channel'}
              <select value={focusedPart.audioReturnChannel}
                onchange={e => focusedPart.inputConnection ? mapNamedInput(focusedPart.partId,focusedPart.inputConnection,Number(e.currentTarget.value)) : configureLiveInput(focusedPart.partId, {channel:Number(e.currentTarget.value)})}>
                {#if focusedPart.inputConnection}<option value={-1}>Not mapped</option>{/if}
                {#each Array.from({length: Math.max(focusedPart.audioReturnChannel + 1,
                  ($hostAudioDevices.availableInputs || 1) - (focusedPart.audioReturnStereo ? 1 : 0))}, (_,i) => i) as ch}
                  <option value={ch}>{focusedPart.audioReturnStereo ? `Inputs ${ch+1}/${ch+2}` : `Input ${ch+1}`}</option>
                {/each}
              </select>
            </label>
            <label><input type="checkbox" checked={focusedPart.audioReturnStereo}
              disabled={!focusedPart.audioReturnStereo && focusedPart.audioReturnChannel + 2 > $hostAudioDevices.availableInputs}
              onchange={e => configureLiveInput(focusedPart.partId, {stereo:e.currentTarget.checked})} /> Stereo pair</label>
            <span>{#if $hostAudioDevices.roundTripMs >= 0}Input latency {($hostAudioDevices.roundTripMs+(focusedPart.latencyMs||0)).toFixed(1)} ms
              {:else}Inserts {(focusedPart.latencyMs||0).toFixed(1)} ms · interface round trip unmeasured{/if}</span>
            <label>Input trim (dB)
              <input type="number" min="-24" max="24" step="0.5" value={focusedPart.inputTrimDb}
                onchange={e => configureLiveInput(focusedPart.partId, {trimDb:Number(e.currentTarget.value)})} />
            </label>
            <button type="button" class="toggle" class:on={focusedPart.mute}
              onclick={() => setPartMixer(focusedPart.partId, {mute:!focusedPart.mute})}>{focusedPart.mute ? 'Unmute input' : 'Mute input'}</button>
          </div>
        {:else if focusedPart?.hardware}
          <!-- Hardware-instrument parts (Stage 5): the part reaches an external synth over
               MIDI and can return audio through the interface — same zones, fader, inserts
               and sends as any part. A gone port is a diagnostic, never silence. -->
          <div class="hw-config" data-testid="host-hardware">
            <div class="fx-head">
              <strong>External hardware — {partTitle(focusedPart)}</strong>
              <HostConfirmButton identity={JSON.stringify([focusedPart.partId])} type="button" class="ghost" title="Back to a software part (identity and zones stay)"
                      onclick={() => clearHardware(focusedPart.partId)}>Make software part</HostConfirmButton>
            </div>
            <div class="fx-head">
              {#if !$hostState.player && !$hostState.stageLocked}
                <button type="button" onclick={()=>importHardwarePanel(focusedPart.partId)}>Import panel…</button>
                <button type="button" onclick={()=>importPanelProfile(focusedPart.partId)}>Import device profile…</button>
              {/if}
              {#if focusedPart.panelName}
                <button type="button" onclick={()=>openHardwarePanel(focusedPart.partId)}>Open {focusedPart.panelName}</button>
              {/if}
              {#if focusedPart.panelProfileName}<span>{focusedPart.panelProfileName}</span>{/if}
            </div>
            {#if focusedPart.readableDumps?.length && !$hostState.stageLocked && !$hostState.player}
              {#key focusedPart.partId}
                <form class="fx-head" onsubmit={e=>{
                  e.preventDefault();
                  const fields=new FormData(e.currentTarget);
                  readHardwareControls(focusedPart.partId,fields.get('input'),fields.get('dump'));
                }}>
                  <label>MIDI return <select name="input" required>
                    <option value="">Choose input</option>
                    {#each $hostAudioDevices.midiInputs.filter(p=>p.enabled) as input}
                      <option value={input.id}>{input.name}</option>
                    {/each}
                  </select></label>
                  <label>Read settings <select name="dump">
                    {#each focusedPart.readableDumps as dump}<option value={dump}>{dump}</option>{/each}
                  </select></label>
                  <button type="submit">Read from synth</button>
                  <span role="status">{focusedPart.profileReadStatus}</span>
                </form>
              {/key}
            {/if}
            {#if focusedPart.midiOutError}
              <div class="hw-error" role="alert">{focusedPart.midiOutError}</div>
            {/if}
            <div class="zone-grid">
              <label>MIDI output
                <select value={focusedPart.activeMidiOutputId || focusedPart.midiOutputId}
                        onchange={(e) => {
                          const id = e.currentTarget.value;
                          const name = $hostAudioDevices.midiOutputs.find((m) => m.id === id)?.name ?? '';
                          setHardwareConfig(focusedPart.partId, { midiOutputId: id, midiOutputName: name });
                        }}>
                  <option value="">(no port)</option>
                  {#if !focusedPart.activeMidiOutputId && focusedPart.midiOutputId
                       && !$hostAudioDevices.midiOutputs.some((m) => m.id === focusedPart.midiOutputId)}
                    <option value={focusedPart.midiOutputId}>{focusedPart.midiOutputName || focusedPart.midiOutputId} (gone)</option>
                  {/if}
                  {#each $hostAudioDevices.midiOutputs as out (out.id)}
                    <option value={out.id}>{out.name}</option>
                  {/each}
                </select>
              </label>
              <label>Channel
                <select value={focusedPart.midiOutChannel}
                        onchange={(e) => setHardwareConfig(focusedPart.partId, { midiOutChannel: Number(e.currentTarget.value) })}>
                  {#each Array.from({ length: 16 }, (_, i) => i + 1) as ch}
                    <option value={ch}>{ch}</option>
                  {/each}
                </select>
              </label>
              <label>Audio return
                <select value={focusedPart.audioReturnChannel}
                        onchange={e => focusedPart.inputConnection ? mapNamedInput(focusedPart.partId,focusedPart.inputConnection,Number(e.currentTarget.value)) : setHardwareConfig(focusedPart.partId, {audioReturnChannel:Number(e.currentTarget.value)})}>
                  <option value={-1}>None</option>
                  {#each Array.from({ length: Math.max($hostAudioDevices.inputChannels, 8) / 2 }, (_, i) => i * 2) as ch}
                    <option value={ch}>Inputs {ch + 1}/{ch + 2}</option>
                  {/each}
                </select>
              </label>
              <label>Bank (-1 = none)
                <input type="number" min="-1" max="16383" value={focusedPart.programBank}
                       onchange={(e) => setHardwareConfig(focusedPart.partId, { programBank: Number(e.currentTarget.value) })} />
              </label>
              <label>Program (-1 = none)
                <input type="number" min="-1" max="127" value={focusedPart.programNumber}
                       onchange={(e) => setHardwareConfig(focusedPart.partId, { programNumber: Number(e.currentTarget.value) })} />
              </label>
              <span class="hw-send">
                <button type="button" disabled={focusedPart.programBank < 0 && focusedPart.programNumber < 0}
                        title="Send the bank select / program change now"
                        onclick={() => sendHardwareProgram(focusedPart.partId)}>Send program</button>
              </span>
            </div>

            <!-- Total recall. A program number names a slot; it does not name a sound — the
                 sound moved the moment somebody edited it, or the moment the synth was
                 handed to somebody else. So the patch itself is kept: whatever the synth
                 dumps, byte for byte, sent home when the session opens.

                 Capture is armed rather than automatic, and that is not caution for its own
                 sake — a patch dump looks exactly like every other system-exclusive message
                 on the wire, so the window is the only thing that says which one you meant. -->
            <div class="hw-recall" data-testid="host-hardware-recall">
              <div class="hw-recall-head">
                <strong>Patch</strong>
                {#if focusedPart.hardwarePatchBytes > 0}
                  <span class="hw-patch-name">{focusedPart.hardwarePatchName}</span>
                  <span class="hw-patch-size">{patchSize(focusedPart.hardwarePatchBytes)}</span>
                {:else}
                  <span class="hw-patch-none">None captured</span>
                {/if}
              </div>

              {#if $hostPatchCapture.armed && $hostPatchCapture.partId === focusedPart.partId}
                <div class="hw-capturing" data-testid="host-patch-capturing">
                  <span class="hw-listen">
                    {#if $hostPatchCapture.complete}
                      Got the whole patch — name it and keep it.
                    {:else if $hostPatchCapture.requested}
                      Asked the synth for its patch…
                    {:else}
                      Listening — send a patch dump from the synth.
                    {/if}
                  </span>
                  <span class="hw-heard">{$hostPatchCapture.messages} message{$hostPatchCapture.messages === 1 ? '' : 's'},
                    {patchSize($hostPatchCapture.bytes)}</span>
                  <input type="text" placeholder="Patch name" bind:value={patchName}
                         aria-label="Patch name" />
                  <button type="button" disabled={$hostPatchCapture.bytes === 0}
                          onclick={() => { finishHardwarePatchCapture(focusedPart.partId, patchName); patchName = ''; }}>Keep it</button>
                  <button type="button" class="ghost"
                          onclick={() => cancelHardwarePatchCapture()}>Cancel</button>
                </div>
              {:else}
                <div class="hw-recall-row">
                  <button type="button" title="Arm, then send a patch dump from the synth"
                          onclick={() => captureHardwarePatch(focusedPart.partId)}>Capture patch…</button>
                  <button type="button" disabled={focusedPart.hardwarePatchBytes === 0}
                          title="Send the captured patch to the synth now"
                          onclick={() => sendHardwarePatch(focusedPart.partId)}>Send patch</button>
                  <HostConfirmButton identity={JSON.stringify([focusedPart.partId])} type="button" class="ghost" disabled={focusedPart.hardwarePatchBytes === 0}
                          title="Forget the captured patch (the part stays hardware)"
                          onclick={() => clearHardwarePatch(focusedPart.partId)}>Forget</HostConfirmButton>
                  <label class="hw-policy">On session open
                    <select value={focusedPart.hardwareRestore}
                            onchange={(e) => setHardwareRestorePolicy(focusedPart.partId, e.currentTarget.value)}>
                      <option value="ask">Ask first</option>
                      <option value="always">Send it</option>
                      <option value="never">Do nothing</option>
                    </select>
                  </label>
                </div>
              {/if}

              <!-- How the synth answers what it is sent. Most synths say nothing and get the
                   patch one message per tick; some acknowledge every message and want the
                   next held until they have (the AMYboard), or answer a dump with "loaded" or
                   "error" (Korg). Auto waits only for a synth its port name gives away. -->
              <div class="hw-handshake" data-testid="host-hardware-handshake">
                <label>Synth answers
                  <select value={hs.mode}
                          onchange={(e) => setHardwareHandshake(focusedPart.partId,
                            e.currentTarget.value === 'custom'
                              ? { ...hs, mode: 'custom', ack: hs.ack?.length ? hs.ack : ['F0 7D 01 F7'] }
                              : { mode: e.currentTarget.value })}>
                    <option value="auto">Auto{hs.mode === 'auto' ? ` — ${hsResolved.active ? hsResolved.name : 'nothing to wait for'}` : ''}</option>
                    <option value="none">Never — send without waiting</option>
                    {#each $hostState.hardwareHandshakes as preset (preset.id)}
                      <option value={preset.id} title={preset.note}>{preset.name}</option>
                    {/each}
                    <option value="custom">Custom…</option>
                  </select>
                </label>
                {#if hsResolved.active && hs.mode !== 'custom'}
                  <span class="hw-handshake-note">
                    {$hostState.hardwareHandshakes.find((p) => p.id === hsResolved.id)?.note ?? ''}
                  </span>
                {/if}
              </div>
              {#if hs.mode === 'custom'}
                <div class="hw-handshake-custom" data-testid="host-hardware-handshake-custom">
                  <label>Ack
                    <input type="text" spellcheck="false" placeholder="F0 7D 01 F7"
                           value={joinPatterns(hs.ack)}
                           onchange={(e) => updateCustomHandshake(focusedPart, { ack: splitPatterns(e.currentTarget.value) })} />
                  </label>
                  <label>Refusal
                    <input type="text" spellcheck="false" placeholder="F0 7D 0? F7"
                           value={joinPatterns(hs.refuse)}
                           onchange={(e) => updateCustomHandshake(focusedPart, { refuse: splitPatterns(e.currentTarget.value) })} />
                  </label>
                  <label>Wait (ms)
                    <input type="number" min="10" max="60000" value={hs.timeoutMs}
                           onchange={(e) => updateCustomHandshake(focusedPart, { timeoutMs: Number(e.currentTarget.value) })} />
                  </label>
                  <label>No answer
                    <select value={hs.onTimeout}
                            onchange={(e) => updateCustomHandshake(focusedPart, { onTimeout: e.currentTarget.value })}>
                      <option value="continue">Send the next</option>
                      <option value="stop">Stop</option>
                    </select>
                  </label>
                  <label>Refused
                    <select value={hs.onRefuse}
                            onchange={(e) => updateCustomHandshake(focusedPart, { onRefuse: e.currentTarget.value })}>
                      <option value="stop">Stop</option>
                      <option value="continue">Send the next</option>
                    </select>
                  </label>
                  <label>Retries
                    <input type="number" min="0" max="10" value={hs.retries}
                           onchange={(e) => updateCustomHandshake(focusedPart, { retries: Number(e.currentTarget.value) })} />
                  </label>
                  <label>Ask for patch
                    <input type="text" spellcheck="false" placeholder="F0 41 10 … F7 (optional)"
                           value={hs.dumpRequest ?? ''}
                           onchange={(e) => updateCustomHandshake(focusedPart, { dumpRequest: e.currentTarget.value })} />
                  </label>
                  <small>Hex bytes; ?? is any byte, 3? any low digit, * any run. Several: separate with ;
                    "Ask for patch" is sent as written when you press Capture patch.</small>
                </div>
              {/if}

              {#if $hostPatchSends[focusedPart.partId]}
                {@const ps = $hostPatchSends[focusedPart.partId]}
                {#if ps.done}
                  <div class={ps.error ? 'hw-error' : 'hw-sending'} role={ps.error ? 'alert' : undefined}
                       data-testid="host-patch-send-result">
                    {#if ps.error}
                      {ps.error} {ps.sent} of {ps.total} sent.
                    {:else}
                      Sent {ps.total} message{ps.total === 1 ? '' : 's'}{ps.converted ? ' (the dump, converted to what loads it)' : ''}{handshakeSummary(ps) ? ` — ${handshakeSummary(ps)}` : ''}.
                    {/if}
                    {#if ps.stoppedWaiting}
                      The synth never answered, so the rest went out without waiting; it may not use {ps.handshake}'s handshake.
                    {/if}
                  </div>
                {:else}
                  <div class="hw-sending" data-testid="host-patch-sending">
                    Sending… {ps.sent} of {ps.total}{ps.handshake ? ` — waiting for ${ps.handshake} to answer each` : ''}
                  </div>
                {/if}
              {/if}

              <!-- Patch compare. The one thing that can be said about the bytes without
                   reading them: where two dumps of the same synth differ. "Is what's on the
                   part what I saved?" and "what did I change since?" — offsets a person who
                   knows the synth can read against its manual. -->
              {#if focusedPart.hardwarePatchBytes > 0}
                {@const candidates = $hostLibraryStore.records.filter((r) =>
                  r.sourceType === 'hardwarePatch'
                  && (!focusedPart.hardwarePatchTarget || r.targetCeId === focusedPart.hardwarePatchTarget))}
                {#if candidates.length > 0}
                  <div class="hw-compare-row" data-testid="host-patch-compare">
                    <label>Compare with
                      <select bind:value={compareRecordId}>
                        <option value="">(choose a saved patch)</option>
                        {#each candidates as r (r.recordId)}
                          <option value={r.recordId}>{r.name}</option>
                        {/each}
                      </select>
                    </label>
                    <button type="button" disabled={!compareRecordId}
                            onclick={() => compareHardwarePatch(focusedPart.partId, compareRecordId)}>Compare</button>
                  </div>
                {/if}
              {/if}
              {#if $hostPatchCompare && $hostPatchCompare.partId === focusedPart.partId}
                {@const c = $hostPatchCompare}
                <div class="hw-compare" data-testid="host-patch-compare-result">
                  <div class="hw-compare-head">
                    {#if c.identical}
                      <strong>Identical</strong> — {c.nameA} is byte for byte {c.nameB}
                    {:else}
                      <strong>{c.totalDifferences} byte{c.totalDifferences === 1 ? '' : 's'} differ</strong>
                      — {c.nameA} vs {c.nameB}
                      ({c.messagesA} message{c.messagesA === 1 ? '' : 's'}, {patchSize(c.bytesA)}
                      {#if c.messagesA !== c.messagesB || c.bytesA !== c.bytesB} vs {c.messagesB}, {patchSize(c.bytesB)}{/if})
                    {/if}
                    <button type="button" class="ghost" onclick={() => clearPatchCompare()}>×</button>
                  </div>
                  {#if !c.identical}
                    <div class="hw-compare-list">
                      {#each c.differences.slice(0, 48) as d, i (i)}
                        <span class="hw-diff">
                          <span class="hw-diff-where">msg {d.message} · {d.offset}</span>
                          <span class="hw-diff-bytes">{hex(d.before)} → {hex(d.after)}</span>
                        </span>
                      {/each}
                      {#if c.differences.length > 48 || c.truncated}
                        <span class="dim">… and more</span>
                      {/if}
                    </div>
                  {/if}
                </div>
              {/if}
            </div>
          </div>
        {:else if focusedPart && !focusedPart.hasInstrument && !focusedPart.unresolved}
          <div class="hw-config" data-testid="host-hardware-offer">
            <button type="button" title="Use this part for an external synth: MIDI out, optional audio return"
                    onclick={() => setHardwareConfig(focusedPart.partId, {})}>Use external hardware…</button>
          </div>
        {:else if focusedPart && focusedPart.hasInstrument && (focusedPart.producesMidi || focusedPart.pluginMidiOutputId)}
          <!-- The plug-in's own MIDI out (an editor panel that talks to a synth, say): off until
               a port is chosen; what the part feeds the plug-in never comes back out here. -->
          <div class="hw-config" data-testid="host-plugin-midi-out">
            {#if focusedPart.pluginMidiOutError}
              <div class="hw-error" role="alert">{focusedPart.pluginMidiOutError}</div>
            {/if}
            <div class="zone-grid">
              <label title="Where the MIDI this plug-in sends goes, as it sends it">Plug-in MIDI output
                <select value={focusedPart.activePluginMidiOutputId || focusedPart.pluginMidiOutputId}
                        onchange={(e) => {
                          const id = e.currentTarget.value;
                          const name = $hostAudioDevices.midiOutputs.find((m) => m.id === id)?.name ?? '';
                          setPluginMidiOutput(focusedPart.partId, id, name);
                        }}>
                  <option value="">(off)</option>
                  {#if !focusedPart.activePluginMidiOutputId && focusedPart.pluginMidiOutputId
                       && !$hostAudioDevices.midiOutputs.some((m) => m.id === focusedPart.pluginMidiOutputId)}
                    <option value={focusedPart.pluginMidiOutputId}>{focusedPart.pluginMidiOutputName || focusedPart.pluginMidiOutputId} (gone)</option>
                  {/if}
                  {#each $hostAudioDevices.midiOutputs as out (out.id)}
                    <option value={out.id}>{out.name}</option>
                  {/each}
                </select>
              </label>
              {#if !focusedPart.producesMidi}
                <span class="dim">This plug-in sends no MIDI.</span>
              {/if}
            </div>
          </div>
        {/if}
        {#if focusedPart && $hostState.rack.returns.length > 0}
          <div class="sends" data-testid="host-sends">
            <strong>Sends — {partTitle(focusedPart)}</strong>
            {#each $hostState.rack.returns as ret (ret.returnId)}
              <div class="send-row">
                <span class="send-name">{ret.name}</span>
                <input type="range" min="0" max="2" step="0.01"
                       value={focusedPart.sends.find((s) => s.returnId === ret.returnId)?.level ?? 0}
                       aria-label={`Send to ${ret.name}`}
                       oninput={(e) => setSendLevel(focusedPart.partId, ret.returnId, Number(e.currentTarget.value))} />
              </div>
            {/each}
          </div>
        {/if}
        {#if focusedPart && !focusedPart.hardware && focusedPart.outputChannels > 2}
          <!-- Explicit multi-output routing: extra pairs to the mix at their own gain; the
               main pair 1/2 keeps the inserts and the fader. -->
          <div class="outputs" data-testid="host-outputs">
            <strong>Outputs — {partTitle(focusedPart)}</strong>
            {#each Array.from({ length: Math.floor(focusedPart.outputChannels / 2) - 1 }, (_, i) => i + 1) as pairIndex (pairIndex)}
              {@const route = focusedPart.extraOuts.find((o) => o.pairIndex === pairIndex)}
              <div class="send-row">
                <PropertyToggle compact label={`${pairIndex * 2 + 1}/${pairIndex * 2 + 2}`} value={!!route}
                                ariaLabel={`Route output pair ${pairIndex * 2 + 1}/${pairIndex * 2 + 2}`}
                                onchange={(on) => on ? setExtraOut(focusedPart.partId, pairIndex, 1)
                                                     : removeExtraOut(focusedPart.partId, pairIndex)} />
                {#if route}
                  <input aria-label="Drum output name" placeholder="Drum name" value={route.label} onchange={e=>setExtraOut(focusedPart.partId,pairIndex,route.gain,{label:e.currentTarget.value})}/>
                  <label>Pan <input type="range" min="-1" max="1" step=".01" value={route.pan} oninput={e=>setExtraOut(focusedPart.partId,pairIndex,route.gain,{pan:Number(e.currentTarget.value)})}/></label>
                  <label>Send <select value={route.sendReturn} onchange={e=>setExtraOut(focusedPart.partId,pairIndex,route.gain,{sendReturn:e.currentTarget.value})}><option value="">Off</option>{#each $hostState.rack.returns as ret}<option value={ret.returnId}>{ret.name}</option>{/each}</select></label>
                  {#if route.sendReturn}<input aria-label="Output send level" type="range" min="0" max="2" step=".01" value={route.sendLevel} oninput={e=>setExtraOut(focusedPart.partId,pairIndex,route.gain,{sendLevel:Number(e.currentTarget.value)})}/>{/if}
                  <input type="range" min="0" max="2" step="0.01" value={route.gain}
                         aria-label={`Pair ${pairIndex * 2 + 1}/${pairIndex * 2 + 2} gain`}
                         oninput={(e) => setExtraOut(focusedPart.partId, pairIndex, Number(e.currentTarget.value))} />
                {:else}
                  <span class="slot-empty">not routed</span>
                {/if}
              </div>
            {/each}
          </div>
        {/if}
          {#if focusedPart && !focusedPart.hardware && $hostState.rack.returns.length === 0
               && focusedPart.outputChannels <= 2}
            <div class="empty-hint">
              Nothing to route yet — add a return for sends, or use a multi-output instrument
              for extra pairs. Group buses live in the Mixer.
            </div>
          {/if}
        {:else if dockTab === 'params'}
        <!-- The Stage 2 generic parameter view: the common, inspectable control surface the
             vendor editor is not — and the same registry hardware pages and macros will use. -->
        {#if paramTargetId && $hostParameters.partId === paramTargetId}
          <div class="param-view" data-testid="host-parameters">
            <div class="param-head">
              <strong>Parameters</strong>
              {#if !$hostState.macroLearning}
                <button type="button" disabled={$hostState.stageLocked} onclick={startMacroLearn}>Learn macro</button>
              {/if}
              <input type="search" placeholder="Search parameters…" bind:value={paramSearch} />
              <button type="button" class="toggle" class:on={paramAssignedOnly}
                      title="Only parameters already on a knob slot or macro"
                      data-testid="param-assigned-filter"
                      onclick={() => (paramAssignedOnly = !paramAssignedOnly)}>assigned</button>
              <button type="button" class="toggle" class:on={paramDiagnostics}
                      title="Show native IDs and indices"
                      onclick={() => (paramDiagnostics = !paramDiagnostics)}>ID</button>
            </div>
            <ModulationSources />
            {#each $hostParameters.warnings as warning (warning)}
              <div class="param-warning">{warning}</div>
            {/each}
            {#if visibleParameters.length === 0}
              <div class="empty-hint">
                {$hostParameters.parameters.length === 0
                  ? 'This instrument exposes no host-visible parameters.'
                  : 'Nothing matches the search.'}
              </div>
            {/if}
            {#snippet paramRow(parameter)}
                <!-- Draggable onto the controller drawing in the Surface tab: assigning
                     hardware is spatial work, and "this knob" is a position rather than a row
                     in a list. The row keeps working exactly as it did for everything else. -->
                <ModulationTarget targetId={paramTargetId} parameterId={parameter.id} label={parameter.name} enabled={parameter.automatable}>
                <div class="param-row" class:learned={$hostState.macroLearnRows.some(row => row.targetId === paramTargetId && row.parameterId === parameter.id)} class:assigned={assignedIds.has(parameter.id)}
                     role="group" aria-label={`${parameter.name} parameter`}
                     draggable="true"
                     ondragstart={(e) => {
                       hostParamDrag.set({ partId: paramTargetId, parameterId: parameter.id,
                                           name: parameter.name });
                       e.dataTransfer?.setData('text/plain', parameter.name);
                       if (e.dataTransfer) e.dataTransfer.effectAllowed = 'copy';
                     }}
                     ondragend={() => hostParamDrag.set({ partId: '', parameterId: '', name: '' })}>
                  <span class="param-name" title={`${parameter.name} — drag onto a knob in the Surface tab`}>{parameter.name}</span>
                  {#if $hostState.heldSoundPart === paramTargetId}
                    {@const change = $hostState.heldSoundDifferences.find(row => row.id === parameter.id)}
                    {#if change}<s title="Working value">{change.working}</s>{/if}
                  {/if}
                  {#if parameterControlKind(parameter) === 'toggle'}
                    <PropertyToggle compact value={parameter.value >= 0.5} ariaLabel={parameter.name}
                                    onchange={(on) => setParameter(paramTargetId, parameter.id, on ? 1 : 0)} />
                  {:else if parameterControlKind(parameter) === 'segments'}
                    <!-- Every value is one button — no slider travel, no dead zones. -->
                    <span class="param-segments" role="group" aria-label={parameter.name}>
                      {#each parameter.valueTexts as choice, i (i)}
                        <button type="button" class:on={stepIndexOf(parameter) === i} title={choice}
                                onclick={() => setParameter(paramTargetId, parameter.id,
                                                            i / (parameter.numSteps - 1))}>{choice}</button>
                      {/each}
                    </span>
                  {:else if parameterControlKind(parameter) === 'stepper'}
                    <!-- A countable set steps exactly; the value text between the arrows IS
                         the control, so what you read is what is selected. -->
                    <span class="param-stepper">
                      <button type="button" aria-label={`${parameter.name} previous value`}
                              disabled={stepIndexOf(parameter) <= 0}
                              onclick={() => nudgeParameterStep(parameter, -1)}>‹</button>
                      <button type="button" aria-label={`${parameter.name} next value`}
                              disabled={stepIndexOf(parameter) >= parameter.numSteps - 1}
                              onclick={() => nudgeParameterStep(parameter, 1)}>›</button>
                    </span>
                  {:else}
                    <!-- One bar: drag sideways, click the number to type, double-click to reset. -->
                    <ParamBar value={parameter.value} text={parameter.text} unit={parameter.label} label={parameter.name}
                              bipolar={isBipolarParameter(parameter)} steps={parameter.numSteps}
                              testid="param-bar"
                              onstart={() => startParameterGesture(paramTargetId, parameter.id)}
                              onchange={(v) => setParameter(paramTargetId, parameter.id, v)}
                              onend={finishParameterGesture}
                              ontype={(t) => setParameterText(paramTargetId, parameter.id, t)}
                              onreset={() => resetParameter(paramTargetId, parameter.id)} />
                  {/if}
                  {#if parameterControlKind(parameter) !== 'slider'}
                    {#if editingParamId === parameter.id}
                      <input class="param-edit" type="text" bind:value={editingParamText} use:focusOnMount
                             aria-label={`Type a value for ${parameter.name}`}
                             onkeydown={(e) => {
                               if (e.key === 'Enter') commitParamEdit(parameter);
                               if (e.key === 'Escape') editingParamId = null;
                             }}
                             onblur={() => (editingParamId = null)} />
                    {:else}
                      <button type="button" class="ctl param-value" title="Click to type a value"
                              onclick={() => beginParamEdit(parameter)}>
                        {parameter.text}{parameter.label ? ` ${parameter.label}` : ''}</button>
                    {/if}
                  {/if}
                  {#if places.get(parameter.id)}
                    <span class="param-place" data-testid="param-place" title={places.get(parameter.id).join(', ')}>
                      {places.get(parameter.id)[0]}{places.get(parameter.id).length > 1 ? ` +${places.get(parameter.id).length - 1}` : ''}</span>
                  {/if}
                  <button type="button" class="ghost" title="Reset to the plug-in's default"
                          onclick={() => resetParameter(paramTargetId, parameter.id)}>↺</button>
                  {#if !player}
                  <button type="button" class="ghost" disabled={!selectedPage || !firstEmptySlot}
                          title={selectedPage
                                   ? (firstEmptySlot ? `Assign to ${selectedPage.name}, slot ${firstEmptySlot.slotId}`
                                                     : 'The selected page has no empty slot')
                                   : 'Create a control page first'}
                          onclick={() => assignToSelectedPage(parameter)}>→</button>
                  {/if}
                  <button type="button" class="ghost" disabled={!selectedMacro}
                          title={selectedMacro ? `Add to macro ${selectedMacro.name}` : 'Create a macro first'}
                          onclick={() => selectedMacro && addMacroTarget(selectedMacro.macroId, paramTargetId, parameter.id)}>M+</button>
                  {#if !player}
                  <button type="button" class="ghost quick-learn"
                          class:armed={armedParameterId === parameter.id}
                          data-testid="param-quick-learn"
                          title="Put this on a knob: click, then move a control on your MIDI keyboard"
                          onclick={() => quickLearnParameter(paramTargetId, parameter.id)}>⚡</button>
                  {/if}
                  <!-- Pinned per plug-in CLASS, not per part: you reach for the same dozen on
                       the same synth whichever rack it is in today. -->
                  <button type="button" class="ghost param-pin"
                          class:on={$hostParameters.favourites.includes(parameter.id)}
                          data-testid="param-pin"
                          title={$hostParameters.favourites.includes(parameter.id)
                                   ? 'Unpin — stop keeping this at the top for this plug-in'
                                   : 'Pin to the top for this plug-in, in every session'}
                          onclick={() => toggleParameterFavourite(paramTargetId, parameter.id)}
                          >{$hostParameters.favourites.includes(parameter.id) ? '★' : '☆'}</button>
                </div>
                </ModulationTarget>
                {#if paramDiagnostics}
                  <div class="param-diag">{parameter.id} · index {parameter.index}{parameter.automatable ? '' : ' · not automatable'}{parameter.meta ? ' · meta' : ''}</div>
                {/if}
            {/snippet}

            <div class="param-list">
              <!-- Two short lists before the four hundred rows. Pinned is what you said you
                   use on this plug-in; Recent is what you last reached for in its own window,
                   which the host notices without being asked. Hidden while searching: you are
                   already telling it what you want. -->
              {#if !paramSearch.trim() && !paramAssignedOnly}
                {#each [['Pinned', shortlist.pinned], ['Recent', shortlist.recent]] as [heading, rows] (heading)}
                  {#if rows.length > 0}
                    <div class="param-shortlist" data-testid={`param-${heading.toLowerCase()}`}>
                      <span class="param-shortlist-head">{heading}</span>
                      {#each rows as parameter (parameter.id)}
                        {@render paramRow(parameter)}
                      {/each}
                    </div>
                  {/if}
                {/each}
              {/if}
              {#each parameterGroups as group (group.name)}
                {#if parameterGroups.length > 1}
                  <button type="button" class="param-group"
                          aria-expanded={groupsForcedOpen || openGroups[group.name] === true}
                          onclick={() => (openGroups[group.name] = !openGroups[group.name])}>
                    <span class="param-group-arrow">{groupsForcedOpen || openGroups[group.name] ? '▾' : '▸'}</span>
                    {group.name}
                    <span class="param-group-count">{group.parameters.length}{
                      group.parameters.some((p) => assignedIds.has(p.id)) ? ' · assigned' : ''}</span>
                  </button>
                {/if}
                {#if groupsForcedOpen || openGroups[group.name] || parameterGroups.length <= 1}
                {#each group.parameters as parameter (parameter.id)}
                {@render paramRow(parameter)}
                {/each}
                {/if}
              {/each}
            </div>
          </div>
        {/if}
        {:else if dockTab === 'rack'}
        <MasterEq />
        {@render effectChain($hostState.rack.masterEffects, 'master',
                             `Master effects${latencySuffix($hostState.rack.masterLatencyMs)}`)}
        <!-- Shared send/return buses (Stage 5): each return is one more effect chain, fed by
             the per-part send sliders above, rejoining ahead of the master inserts. -->
        <div class="returns" data-testid="host-returns">
          <div class="fx-head">
            <strong>Returns</strong>
            <button type="button" onclick={() => addReturn()} data-testid="host-add-return">+ Return</button>
          </div>
          {#each $hostState.rack.returns as ret (ret.returnId)}
            <div class="return-block">
              <div class="fx-head">
                <input type="text" class="send-name editable-name" value={ret.name}
                       aria-label="Return name" title="Rename return"
                       onchange={(e) => renameReturn(ret.returnId, e.currentTarget.value)} />
                <span class="return-level" title="Return level: drag up or down, double-click for 0 dB">
                  <Knob value={ret.level} min={0} max={2} reset={1} size={28} label={`${ret.name} level`}
                        testid="return-level" format={(v) => (v <= 0.001 ? '-∞ dB' : `${(20 * Math.log10(v)).toFixed(1)} dB`)}
                        onchange={(v) => setReturnLevel(ret.returnId, v)} />
                  <small>{ret.level <= 0.001 ? '-∞' : (20 * Math.log10(ret.level)).toFixed(1)} dB</small>
                </span>
                <button type="button" class="ghost danger" class:confirming={pendingDestructive === `return:${ret.returnId}`}
                        title={pendingDestructive === `return:${ret.returnId}` ? 'Click again to confirm' : 'Remove this return (its sends go with it)'}
                        onclick={() => guardedAction(`return:${ret.returnId}`, () => removeReturn(ret.returnId))}>
                  {pendingDestructive === `return:${ret.returnId}` ? 'Confirm' : '×'}
                </button>
              </div>
              {@render effectChain(ret.effects, ret.returnId, `${ret.name} effects`, 'host-return-fx')}
            </div>
          {/each}
        </div>
        <!-- Group buses: each one an effect chain that the parts routed into it pass through.
             Effects reach a bus by being dropped on it in the canvas, and this is the one place
             they can be reordered, bypassed and removed — the mixer strip only counts them. -->
        {#if $hostState.rack.buses.length > 0}
          <div class="returns" data-testid="host-buses">
            <div class="fx-head"><strong>Buses</strong></div>
            {#each $hostState.rack.buses as bus (bus.busId)}
              <div class="return-block">
                {@render effectChain(bus.effects, bus.busId,
                                     `${bus.name} effects${latencySuffix(bus.latencyMs)}`, 'host-bus-fx')}
              </div>
            {/each}
          </div>
        {/if}
        <!-- Stage 5 macros: one value fanning across parts and effects, always through the
             central parameter path. Select a macro, then add targets from the parameter view. -->
        <div class="macros" data-testid="host-macros">
          <div class="fx-head">
            <strong>Macros</strong>
            <button type="button" onclick={() => addMacro()} data-testid="host-add-macro">+ Macro</button>
          </div>
          {#each $hostState.rack.macros as macro (macro.macroId)}
            <div class="macro-row" class:on={selectedMacro?.macroId === macro.macroId}>
              <input type="text" class="macro-name" value={macro.name}
                     aria-label="Macro name" title="Select or rename this macro"
                     onfocus={() => (selectedMacroId = macro.macroId)}
                     onclick={() => (selectedMacroId = macro.macroId)}
                     onchange={(e) => renameMacro(macro.macroId, e.currentTarget.value)} />
              <!-- The macro's value: a knob that sends as you turn and settles once you let go. -->
              <Knob value={macro.value} min={0} max={1} reset={0} step={0.001} size={30} label={macro.name}
                    testid="macro-knob" format={(v) => `${Math.round(v * 100)}%`}
                    onchange={(v) => setMacroValue(macro.macroId, v)}
                    oncommit={(v) => setMacroValue(macro.macroId, v, true)} />
              <span class="macro-value">{Math.round(macro.value * 100)}%</span>
              <button type="button" class="ghost danger" class:confirming={pendingDestructive === `macro:${macro.macroId}`}
                      title={pendingDestructive === `macro:${macro.macroId}` ? 'Click again to confirm' : 'Remove this macro'}
                      onclick={() => guardedAction(`macro:${macro.macroId}`, () => removeMacro(macro.macroId))}>
                {pendingDestructive === `macro:${macro.macroId}` ? 'Confirm' : '×'}
              </button>
            </div>
            {#if macro.targets.length > 0}
              <div class="macro-targets">
                {#each macro.targets as target (target.targetId + target.parameterId)}
                  <span class="macro-target" class:unresolved={!target.resolved}
                        title={target.resolved ? `${target.displayName} on ${target.targetName}`
                                               : 'unresolved — the target no longer carries this plug-in'}>
                    <span class="macro-target-name">
                      {target.displayName} — {target.targetName || 'missing'}
                    </span>
                    <!-- The range as a band: drag its ends, past each other to reverse it. -->
                    <button type="button" disabled={!target.resolved} onclick={() => rangeCommand('startRangeCapture',{macroId:macro.macroId,targetId:target.targetId,parameterId:target.parameterId})}>Show the range</button>
                    <MacroTargetBand {target} position={macro.value}
                                     onset={(fields) => setMacroTargetOptions(
                                       macro.macroId, target.targetId, target.parameterId, fields)} />
                    <button type="button" class="ghost danger"
                            class:confirming={pendingDestructive === `macro-target:${macro.macroId}:${target.targetId}:${target.parameterId}`}
                            title={pendingDestructive === `macro-target:${macro.macroId}:${target.targetId}:${target.parameterId}`
                              ? 'Click again to confirm' : 'Remove this macro target'}
                            onclick={() => guardedAction(`macro-target:${macro.macroId}:${target.targetId}:${target.parameterId}`,
                              () => removeMacroTarget(macro.macroId, target.targetId, target.parameterId))}>
                      {pendingDestructive === `macro-target:${macro.macroId}:${target.targetId}:${target.parameterId}` ? 'Confirm' : '×'}
                    </button>
                  </span>
                {/each}
              </div>
            {/if}
          {/each}
        </div>
        {/if}
        </div>
      </div>
    {/if}
  </div>
  {/if}
  </div>
  {/if}
</div>

<style>
  .folder-notice { display:flex; gap:8px; align-items:center; flex-wrap:wrap; padding:6px 10px; }
  .folder-notice span { overflow-wrap:anywhere; }
  .part.drop-ready { outline:1px dashed var(--skin-primary, #67849a); outline-offset:-2px; }
  .part.drop-here { background:var(--skin-raised, #223746); outline:2px solid var(--skin-primary, #78badb); }
  .signal-chain { display:flex; align-items:stretch; gap:.75rem; overflow-x:auto; padding:.35rem 0 .65rem; }
  .signal-chain > div { display:grid; gap:.25rem; flex:none; }
  .signal-chain > div > div { display:flex; gap:.25rem; }
  .signal-chain small { color:var(--host-muted); }
  .signal-chain button.on { border-color:var(--host-accent,#68b9ef); }
  .selection-tools { display:flex; gap:.6rem; padding:.4rem; align-items:center; flex-wrap:wrap; }
  .selection-tools input { width:4rem; }
  .insertion-gap { width:100%; min-height:1.4rem; border:1px dashed var(--skin-primary, #67849a); }
  .drop-hint { color:var(--skin-text, #b2e6ff); }

  .host-edit-actions { position:relative; }
  .edit-history-list { position:absolute; z-index:20; top:100%; left:0; display:grid; min-width:14rem; max-height:18rem; overflow:auto; background:var(--host-surface,#19222a); padding:.4rem; border:1px solid var(--host-line,#44515c); }
  .edit-history-list button { text-align:left; }

  .rack-workspace, .primary-workspace, .host-dock { margin-right: var(--native-dock-width, 0%); }
  .host-workspace {
    display: flex;
    flex-direction: column;
    height: 100%;
    min-height: 0;
    position: relative;
    overflow: hidden;
    background: var(--host-bg);
    color: var(--host-text);
    font-size: 13px;
    line-height: 1.35;
  }

  .host-header {
    flex: none;
    display: grid;
    grid-template-columns: minmax(260px, 1fr) auto minmax(430px, 1.35fr);
    align-items: center;
    gap: 14px;
    min-height: 60px;
    padding: 8px 14px;
    box-sizing: border-box;
    border-bottom: 1px solid var(--host-line);
    background: var(--host-surface);
  }

  .host-brand {
    min-width: 0;
    display: grid;
    grid-template-columns: 174px minmax(0, 1fr);
    grid-template-rows: auto auto;
    column-gap: 10px;
    align-items: center;
  }
  .host-logo-frame {
    grid-row: 1 / 3;
    display: block;
    width: 174px;
    height: 36px;
  }
  .host-purpose {
    color: var(--host-text-dim);
    font-size: 9px;
    font-weight: 600;
    letter-spacing: 0.11em;
    white-space: nowrap;
  }
  .host-audio-status {
    grid-column: 2;
    min-width: 0;
    display: flex;
    align-items: center;
    gap: 5px;
    color: var(--host-text-soft);
    font-family: var(--host-font-mono);
    font-size: 10px;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }
  .host-status-dot { flex: none; width: 6px; height: 6px; background: var(--host-text-dim); }
  .host-audio-status.on .host-status-dot { background: #58a879; box-shadow: 0 0 7px #58a87999; }
  .host-mode { display: inline-flex; align-items: center; padding: 2px; border: 1px solid var(--skin-gridS, #35424d); border-radius: 6px; background: var(--skin-bg, #111519); }
  .mode-button { min-width: 58px; border: none; border-radius: 4px; background: transparent; color: var(--skin-label, #929da7); padding: 5px 10px; font-size: 12px; cursor: pointer; }
  .mode-button.on { background: var(--skin-raised, #2b5270); color: var(--skin-text, #f0f6fa); }
  .mode-button.holding {
    color: var(--skin-text, #f0f6fa);
    animation: build-unlock-hold 1s linear forwards;
  }
  @keyframes build-unlock-hold {
    from { box-shadow: inset 0 0 #4a7b5e; }
    to { box-shadow: inset 72px 0 #4a7b5e; }
  }
  button.confirming {
    border-color: #c57575;
    background: #51282c;
    color: #ffd8d8;
  }
  .host-command-area { min-width: 0; display: flex; align-items: center; justify-content: flex-end; gap: 14px; }
  .host-transport-group { display: flex; align-items: center; gap: 7px; }
  .header-group-label {
    color: var(--host-text-dim);
    font-size: 9px;
    font-weight: 600;
    letter-spacing: 0.1em;
    text-transform: uppercase;
  }
  .host-global-actions { min-width: 0; display: flex; align-items: center; justify-content: flex-end; gap: 8px; }
  .host-global-actions .panic { flex: none; }
  .stage-header-actions { justify-self: end; display: flex; align-items: center; gap: 12px; }
  .stage-header-hint { color: var(--skin-label, #8b99a4); font-size: 12px; }
  .scan-status { color: var(--skin-label, #96a2ad); font-size: 11px; max-width: 180px; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }

  /* Below this the command area, aligned to the end, runs left under Build and Stage rather
     than past the window's edge — which a scroll-width check does not see. Measured: it starts
     to overlap at about 1270 px. */
  @media (max-width: 1400px) {
    .host-header { grid-template-columns: minmax(260px, 1fr) auto; }
    .host-command-area {
      grid-column: 1 / -1;
      justify-content: space-between;
      padding-top: 7px;
      border-top: 1px solid var(--host-line-soft);
    }
    .stage-header-actions { grid-column: 1 / -1; justify-self: stretch; justify-content: flex-end; }
  }

  @media (max-width: 720px) {
    .host-header { gap: 9px; padding-inline: 10px; }
    .host-purpose, .header-group-label, .scan-status { display: none; }
    .host-command-area { overflow-x: auto; }
    .host-global-actions { margin-left: auto; }
  }

  .build-navigation {
    flex: none;
    min-height: 42px;
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 18px;
    padding: 6px 14px;
    box-sizing: border-box;
    border-bottom: 1px solid var(--host-line-soft);
    background: var(--host-bg-deep);
    overflow-x: auto;
  }
  .workspace-tabs, .utility-tabs { display: flex; align-items: center; gap: 4px; white-space: nowrap; }
  .utility-tabs { margin-left: auto; }
  .navigation-label {
    margin-right: 3px;
    color: var(--skin-label, #8795a0);
    font-size: 11px;
    letter-spacing: 0.08em;
    text-transform: uppercase;
  }
  button.navigation-tab, button.utility-tab {
    padding: 4px 10px;
    border-color: transparent;
    background: transparent;
    color: var(--skin-label, #9aa6b0);
    font-size: 12px;
  }
  button.navigation-tab:hover:not(:disabled), button.utility-tab:hover:not(:disabled) {
    border-color: var(--skin-gridS, #3b4652);
    color: var(--skin-text, #d6dbe0);
  }
  button.navigation-tab.on {
    border-color: var(--skin-primary, #456b89);
    background: var(--skin-raised, #21394b);
    color: var(--skin-text, #edf5fa);
  }
  button.utility-tab.on {
    border-color: var(--skin-gridS, #4b5966);
    background: var(--skin-raised, #242b31);
    color: var(--skin-text, #dce4ea);
  }
  button.utility-tab.warn { color: var(--host-danger, #e4b3b3); }
  /* Seven utilities and the role switch: below this the row's own label is what gives way. */
  @media (max-width: 1200px) {
    .utility-tabs .navigation-label { display: none; }
  }
  /* Which program this is, at the end of the row: the header has no width to spare below 1400 px. */
  button.role-try, .role-badge { flex: none; margin-left: -6px; position: relative; white-space: nowrap; }
  button.role-try::before, .role-badge::before {
    content: ''; position: absolute; left: -7px; top: 3px; bottom: 3px; border-left: 1px solid var(--host-line);
  }
  button.role-try { padding: 4px 10px; font-size: 12px; }
  button.role-try.on { border-color: var(--host-accent); background: var(--host-accent-surface); color: var(--skin-text, #edf5fa); }
  .role-badge { padding: 3px 8px; border: 1px solid var(--host-accent); border-radius: 4px;
    color: var(--host-accent); font-size: 11px; font-weight: 700; letter-spacing: .08em; }

  .build-content {
    flex: 1;
    min-height: 0;
    position: relative;
    display: flex;
    flex-direction: column;
    overflow: hidden;
  }
  .primary-workspace {
    flex: 1;
    min-width: 0;
    min-height: 0;
    padding: 12px 14px;
    box-sizing: border-box;
    overflow: auto;
  }
  .primary-workspace :global(.perf-panel) {
    min-height: 100%;
    max-height: none;
    margin: 0;
    box-sizing: border-box;
  }
  .primary-workspace :global(.mixer) { min-height: 100%; box-sizing: border-box; }
  .controller-workspace { display: flex; overflow: hidden; }
  .sounds-workspace { display: flex; flex-direction: column; padding: 0; overflow: hidden; }
  .sounds-page-bar { display: flex; align-items: center; gap: 10px; flex-wrap: wrap; flex: none; padding: 6px 12px;
                     border-bottom: 1px solid var(--host-line); background: var(--host-surface-raised); }
  .sounds-page-spacer { flex: 1; }

  .utility-drawer {
    position: absolute;
    z-index: 20;
    top: 0;
    right: 0;
    bottom: 0;
    width: clamp(380px, 40vw, 560px);
    display: flex;
    flex-direction: column;
    border-left: 1px solid var(--host-line);
    background: var(--host-surface);
    box-shadow: -14px 0 28px #080a0c99;
  }
  .utility-drawer-head {
    flex: none;
    min-height: 42px;
    display: flex;
    align-items: center;
    gap: 8px;
    padding: 7px 10px 7px 14px;
    box-sizing: border-box;
    border-bottom: 1px solid var(--host-line-soft);
    background: var(--host-bg-deep);
  }
  .utility-drawer-head strong { flex: 1; font-size: 13px; }
  button.utility-close { padding: 2px 7px; font-size: 18px; line-height: 1; }
  .utility-drawer-body { flex: 1; min-height: 0; overflow: auto; padding: 12px; }
  .utility-drawer .device-panel,
  .utility-drawer .project-panel {
    margin: 0;
    max-height: none;
    box-sizing: border-box;
  }
  .utility-drawer .device-panel { flex-direction: column; gap: 16px; }
  .utility-drawer .device-output { min-width: 0; width: 100%; }
  .utility-drawer :global(.product-panel),
  .utility-drawer :global(.reliability-panel),
  .utility-drawer :global(.licence-panel) {
    margin: 0;
    max-height: none;
    box-sizing: border-box;
  }
  .utility-drawer :global(.product-grid),
  .utility-drawer :global(.reliability-grid),
  .utility-drawer :global(.licence-grid) { grid-template-columns: 1fr; }
  .utility-drawer :global(.note),
  .utility-drawer :global(.label),
  .utility-drawer :global(.field),
  .utility-drawer :global(.check),
  .utility-drawer :global(.detail),
  .utility-drawer :global(.never) { font-size: 12px; }
  .utility-drawer :global(.matrix-row),
  .utility-drawer :global(.readout) { min-height: 26px; line-height: 1.45; }

  .device-panel {
    display: flex;
    align-items: flex-start;
    gap: 24px;
    margin: 8px 14px 0;
    padding: 10px;
    border: 1px solid var(--skin-gridS, #3b4652);
    border-radius: 6px;
    background: var(--skin-card, #171a1d);
    flex-wrap: wrap;
  }
  .device-output { display: flex; flex-direction: column; gap: 5px; color: var(--skin-label, #aab4bd); font-size: 12px; min-width: 260px; }
  .device-midi { display: flex; flex-direction: column; gap: 4px; }
  .midi-activity {
    margin-left: 10px;
    color: var(--skin-on, #a9dfad);
    font-size: 12px;
    font-weight: normal;
    text-transform: none;
    letter-spacing: normal;
  }
  .midi-activity.quiet { color: var(--skin-dim, #66707b); }
  .midi-dot {
    display: inline-block;
    width: 7px;
    height: 7px;
    border-radius: 50%;
    background: var(--skin-on, #9fd6a3);
    margin-right: 5px;
    animation: midi-flash 0.6s ease-out forwards;
  }
  @keyframes midi-flash {
    from { box-shadow: 0 0 6px 2px #9fd6a366; }
    to { box-shadow: none; opacity: 0.55; }
  }

  .device-midi-title { color: var(--skin-label, #aab4bd); font-size: 12px; }
  .surface-row { color: var(--skin-label, #aab4bd); font-size: 12px; align-items: center; }
  .surface-row { flex-wrap: wrap; }
  .surface-detail { flex-basis: 100%; color: var(--host-danger, #d6a3a3); font-size: 11px; line-height: 1.35; }
  .surface-dot { width: 7px; height: 7px; border-radius: 50%; background: var(--skin-dim, #5c6672);
                 display: inline-block; flex: 0 0 auto; }
  .surface-dot.connected { background: #35c46f; }
  .surface-dot.connecting { background: var(--skin-warn, #d9a13c); }
  .surface-dot.heldElsewhere { background: var(--skin-warn, #d9a13c); }
  .surface-dot.failed { background: #e05656; }
  .device-midi-empty { color: var(--skin-dim, #7d8894); font-size: 12px; }
  .device-midi-row { display: flex; align-items: center; gap: 8px; min-height: 30px; font-size: 12px; color: var(--skin-text, #d6dbe0); }

  .project-panel {
    display: flex;
    flex-direction: column;
    gap: 8px;
    margin: 8px 14px 0;
    padding: 10px;
    border: 1px solid var(--skin-gridS, #3b4652);
    border-radius: 6px;
    background: var(--skin-card, #171a1d);
  }
  .project-fields { display: flex; align-items: flex-end; gap: 12px; flex-wrap: wrap; }
  .project-field { display: flex; flex-direction: column; gap: 5px; color: var(--skin-label, #aab4bd); font-size: 12px; }
  .project-field input { width: 180px; }
  .project-target { display: flex; align-items: center; gap: 6px; padding-bottom: 2px; }
  .project-appid { color: var(--skin-label, #96a2ad); font-size: 12px; }
  .project-note { margin: 0; color: var(--skin-label, #96a2ad); font-size: 12px; line-height: 1.45; max-width: 60em; }
  .project-build-log {
    margin: 0;
    padding: 8px;
    max-height: 160px;
    overflow: auto;
    background: var(--skin-bg, #101315);
    border: 1px solid var(--skin-grid, #2a333d);
    border-radius: 4px;
    color: var(--skin-label, #9fb2a9);
    font-size: 11px;
    white-space: pre-wrap;
  }
  .project-build-log.failed { color: var(--host-danger, #e4b3b3); border-color: var(--host-danger-line, #7a4a4a); }
  .project-elsewhere { margin: 8px 14px 0; }
  .project-licence { display: flex; flex-direction: column; gap: 6px; align-items: flex-start; max-width: 60em; }
  .project-licence textarea {
    width: 100%;
    font-size: 11px;
    font-family: var(--host-font-mono);
    resize: vertical;
  }

  /* Over the workspace, not in its column: see the markup. Above the drawer's layer, beside it. */
  .host-notices { position: absolute; z-index: 30; top: 8px; right: 14px;
    width: min(440px, calc(100% - 28px)); display: flex; flex-direction: column; align-items: stretch;
    gap: 6px; pointer-events: none; }
  .host-notices.beside-drawer { right: calc(clamp(380px, 40vw, 560px) + 14px);
    width: min(440px, calc(100% - clamp(380px, 40vw, 560px) - 28px)); }
  .host-notices > * { pointer-events: auto; box-shadow: 0 8px 22px #080a0caa; }

  .host-error {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
    padding: 6px 6px 6px 10px;
    border: 1px solid var(--host-danger-line, #7a4a4a);
    border-radius: 6px;
    background: var(--host-danger-surface, #2a1d1d);
    color: var(--host-danger, #e4b3b3);
    font-size: 12px;
    overflow-wrap: anywhere;
  }
  .host-error > button { flex: none; }

  .host-save-notice { padding: 6px 10px; border: 1px solid var(--host-line); border-left: 2px solid var(--host-accent);
    border-radius: 6px; color: var(--host-text); background: var(--host-surface);
    font-size: 12px; overflow-wrap: anywhere; }

  .rack-workspace { flex: 1; min-height: 0; min-width: 0; display: flex; overflow: hidden; }
  .host-edit-actions { display: flex; align-items: center; gap: 4px; }
  .rack-library { flex: 0 0 330px; width: 330px; min-width: 0; display: flex; flex-direction: column;
    margin: 12px 14px 12px 0; border: 1px solid var(--host-line); border-radius: 4px; background: var(--host-surface); }
  .manage-library { margin-left: auto; }
  .sound-save-actions { display: flex; flex-wrap: wrap; gap: 5px; margin-left: auto; }
  @media (max-width: 780px) {
    .rack-workspace { flex-direction: column; overflow: auto; }
    .rack-workspace .host-columns { flex: none; min-height: 180px; }
    .rack-library { flex: none; width: auto; max-height: 300px; margin: 0 14px 12px; }
  }
  .host-columns {
    flex: 1;
    min-width: 0;
    display: flex;
    gap: 12px;
    min-height: 0;
    padding: 12px 14px;
  }

  /* The dock: a strip of its own, never part of the columns' scroll. Collapsed it is just
     the tab bar, so the gesture that opened it is the gesture that gets the space back. */
  .host-dock {
    flex: 0 0 auto;
    display: flex;
    flex-direction: column;
    min-height: 0;
    border-top: 1px solid var(--host-line);
    background: var(--host-surface);
  }
  .host-dock.collapsed { height: auto; }
  /* The grip is visible: a bar with a handle in the middle, so the dock reads as something
     you can pull up. Dragging up grows it; a double-click fits it to the tab. */
  .dock-grip {
    height: 9px;
    flex: none;
    cursor: ns-resize;
    touch-action: none;
    background: var(--host-surface-raised, #20272e);
    border-bottom: 1px solid var(--host-line-soft, #2c353e);
    display: grid;
    place-items: center;
  }
  .dock-grip::after { content: ''; width: 44px; height: 3px; border-radius: 2px; background: var(--host-line-strong, #526170); }
  .dock-grip:hover { background: var(--host-accent-surface, #24313d); }
  .dock-grip:hover::after { background: var(--skin-primary, #5b9bd5); }
  .host-dock.comparing { outline: 2px solid var(--skin-warn, #d9a652); outline-offset: -2px; }
  .sound-differences { display: flex; align-items: center; flex-wrap: wrap; gap: 8px; padding: 5px 8px; background: var(--host-pending-surface, #49371e); color: var(--skin-warn, #ffdfa4); max-height: 5rem; overflow-y: auto; }
  .dock-tabs {
    display: flex;
    align-items: center;
    gap: 4px;
    padding: 4px 14px;
    border-bottom: 1px solid var(--skin-grid, #2c343d);
  }
  .dock-tab {
    background: none;
    border: 1px solid transparent;
    border-radius: 4px 4px 0 0;
    color: var(--skin-label, #9aa5b1);
    padding: 3px 10px;
    font-size: 12px;
    cursor: pointer;
  }
  .dock-tab:hover { color: var(--skin-text, #d6dbe0); }
  .dock-tab.on { color: var(--skin-text, #fff); background: var(--host-accent-surface, #24313d); border-color: var(--skin-primary, #5b9bd5); }
  .dock-subject {
    flex: 1;
    text-align: right;
    color: var(--skin-label, #96a2ad);
    font-size: 12px;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }
  .dock-collapse { padding: 2px 8px; }
  .dock-target-context { display: flex; align-items: center; gap: 8px; flex-wrap: wrap; flex: none; padding: 7px 12px; background: var(--host-surface); border-bottom: 1px solid var(--host-line-soft); min-width: 0; }
  .parameter-target { min-width: 0; max-width: 230px; }
  .target-owner { font-size: 12px; font-weight: 600; }
  .target-separator, .target-context-path { color: var(--host-text-soft); }
  .target-context-path { font-size: 11px; overflow-wrap: anywhere; }
  .target-open-editor { margin-left: auto; }
  .dock-tabs { flex-wrap: wrap; }
  .sounds-dock .dock-body { padding: 0; overflow: hidden; display: flex; }
  .sounds-dock .dock-body-content { flex: 1; min-height: 0; gap: 0; }
  .host-columns:not(.catalogue-open) .browser-column { display: none; }
  .dock-body {
    flex: 1;
    min-height: 0;
    overflow-y: auto;
    padding: 10px 14px 12px;
  }
  .dock-body-content {
    display: flex;
    flex-direction: column;
    gap: 8px;
    min-width: 0;
  }
  /* Inside the dock these blocks are the content, not one more section in a stack: the rule
     that separated them from what came above has nothing above it any more. */
  .dock-body-content > .fx-chain:first-of-type,
  .dock-body-content > .macros:first-of-type,
  .dock-body-content > .returns:first-of-type,
  .dock-body-content > .sends:first-of-type,
  .dock-body-content > .outputs:first-of-type,
  .dock-body-content > .hw-config:first-of-type { border-top: none; padding-top: 0; }

  .rack-column, .browser-column {
    flex: 1;
    display: flex;
    flex-direction: column;
    gap: 8px;
    min-width: 0;
    min-height: 0;
    overflow-y: auto;
    border: 1px solid var(--skin-gridS, #3b4652);
    border-radius: 6px;
    background: var(--skin-card, #171a1d);
    padding: 10px;
  }
  /* The native editor can leave Hostage exactly half a desktop window. Name the rack's
     remaining inline space so its cards respond to the width they actually receive, not to
     the still-wide top-level window. */
  .rack-column { container-name: rack; container-type: inline-size; }

  .view-switch { display: flex; gap: 4px; margin-left: auto; }

  .column-head {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
  }

  .column-head input[type="search"] {
    flex: 1;
    max-width: 260px;
  }

  .empty-hint { color: var(--skin-label, #96a2ad); padding: 12px 4px; }

  .part {
    position: relative;
    display: flex;
    flex-direction: row;
    align-items: stretch;
    gap: 10px;
    border: 1px solid var(--skin-grid, #2c343d);
    border-radius: 5px;
    padding: 8px;
    background: var(--skin-raised, #1c2126);
  }
  .part.focused { border-color: var(--skin-primary, #67abe3); box-shadow: inset 0 0 0 1px var(--skin-primary, #3d81c4); }
  .part.disabled { background: var(--skin-card, #181c20); }
  .part.disabled .part-main, .part.disabled .part-performance { opacity: 0.68; }
  /* The face on the left, the row's full height; the three lines to its right. */
  .part-art {
    flex: none;
    position: relative;      /* the tile inside is absolute: it fills this, it never sizes it */
    align-self: stretch;
    width: 96px;             /* a recognisable plug-in face beside two predictable rows */
    min-height: 78px;
    max-height: 96px;        /* wrapping controls must not turn a landscape face into a tower */
    padding: 0;
    border: none;
    background: none;
    cursor: pointer;
    border-radius: 4px;
    overflow: hidden;
  }
  .part-art :global(.plugin-tile) { border-radius: 4px; }
  .part-body { flex: 1; min-width: 0; display: flex; flex-direction: column; gap: 8px; }
  .part-head { display: flex; align-items: flex-start; gap: 8px; min-width: 0; }
  .mini { display: inline-flex; align-items: center; gap: 4px; }
  /* The part's range, as a button: it says where the part plays and opens the keyboard to
     change it, which is the same thing said twice in the right order. */
  .range-button { font-variant-numeric: tabular-nums; min-width: 64px; border-left: 4px solid var(--part-color, var(--skin-gridS, #3b4652)); }
  .mini-label { font-size: 11px; color: var(--skin-label, #aab4bd); letter-spacing: 0.3px; }

  .part-main {
    flex: 1;
    min-width: 0;
    display: flex;
    flex-direction: column;
    align-items: flex-start;
    justify-content: center;
    gap: 2px;
    background: none;
    border: none;
    color: inherit;
    text-align: left;
    cursor: pointer;
    padding: 0;
    font: inherit;
  }
  .part-name { max-width: 100%; font-weight: 650; font-size: 13px; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .part-states { display: inline-flex; align-items: center; justify-content: flex-end; gap: 4px; flex-wrap: wrap; }
  .part-state { padding: 2px 6px; border: 1px solid var(--skin-gridS, #46515b); background: var(--skin-raised, #20262c); color: var(--skin-label, #b5c0c8); font-size: 10px; font-weight: 700; letter-spacing: 0.04em; text-transform: uppercase; white-space: nowrap; }
  .part-state.problem, .part-state.muted { border-color: var(--host-danger-line, #7a4a4a); background: var(--host-danger-surface, #2a1d1d); color: var(--host-danger, #e8b5b5); }
  .part-state.off { border-color: var(--skin-gridS, #626a72); background: var(--skin-raised, #25292d); color: var(--skin-label, #b4bbc1); }
  .part-state.soloed { border-color: var(--skin-warn, #806d36); background: var(--host-pending-surface, #2a2618); color: var(--skin-warn, #ead58f); }
  /* Flex none and outside anything that wraps: the strip lands at the same x on every
     row whatever the part is called, which is the rule the insert rows already follow
     ("the mouse travels a fixed short distance instead of chasing however long a
     plug-in's name is"). */
  .part-actions { flex: none; display: flex; align-items: center; gap: 3px; }
  .action-sep { width: 1px; height: 18px; margin: 0 2px; background: var(--host-line-soft); }
  /* Square, at the control height, so six of them read as one strip rather than six
     words of six lengths. The glyph fills two thirds of the square.

     The doubled root is not decoration. hostage-theme.css styles every button as
     `.host-workspace.host-workspace button` with `padding: 4px 10px`, and a plain
     `.part-actions button.icon` loses to it — which left 8px of content width inside a
     30px button, and a 19px icon squashed to 8px wide. "The squares are big enough but the
     icons are quite small" was the exact report. Out-specifying the theme the way the
     theme out-specifies everything else is the fix, and a size prop alone is not. */
  .host-workspace.host-workspace .part-actions button.icon {
    display: inline-flex;
    align-items: center;
    justify-content: center;
    width: var(--host-control-height);
    height: var(--host-control-height);
    padding: 0;
  }
  .host-workspace.host-workspace .part-actions button.icon:disabled { opacity: 0.35; }
  /* The confirm state on an icon has no words to change, so it changes colour instead —
     the same red the menu's "Confirm remove" wore — and the tooltip says the rest. */
  .host-workspace.host-workspace .part-actions button.icon.confirming { border-color: var(--host-danger); background: var(--host-danger-surface); color: var(--host-danger); }
  .part-performance { display: flex; align-items: center; gap: 10px; min-width: 0; flex-wrap: wrap; }
  .preset-walk { flex: 0 1 220px; min-width: 150px; display: inline-flex; align-items: center; gap: 3px; }
  .preset-walk .ghost { flex: none; padding: 0 8px; font-size: 16px; line-height: 1; }
  .preset-name { flex: 1; min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap;
                 font-size: 12px; color: var(--skin-label, #aab4bd); }
  .part-vendor { color: var(--skin-label, #96a2ad); font-size: 12px; }

  .part-controls { flex: 1; min-width: 290px; display: flex; align-items: center; justify-content: flex-end; gap: 7px; flex-wrap: wrap; }

  .instrument-list { display: flex; flex-direction: column; gap: 4px; }
  .instrument {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
    border: 1px solid var(--skin-grid, #2c343d);
    border-radius: 5px;
    padding: 6px 8px;
    background: var(--skin-raised, #1c2126);
  }
  .instrument-id { flex: 1; display: flex; flex-direction: column; min-width: 0; }
  .instrument-name { font-weight: 600; }
  .instrument-vendor { color: var(--skin-label, #96a2ad); font-size: 12px; }

  .scan-paths {
    display: flex;
    flex-direction: column;
    gap: 6px;
    border-top: 1px solid var(--skin-grid, #2c343d);
    padding-top: 8px;
  }
  .scan-path-add { display: flex; gap: 6px; }
  .scan-path-add input { flex: 1; }
  .scan-path {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
    color: var(--skin-label, #9aa5b1);
    font-size: 12px;
    overflow-wrap: anywhere;
  }
  .dim { color: var(--skin-label, #96a2ad); font-size: 12px; }

  .param-view {
    display: flex;
    flex-direction: column;
    gap: 6px;
    border-top: 1px solid var(--skin-grid, #2c343d);
    padding-top: 8px;
    min-height: 0;
  }
  .param-head { display: flex; align-items: center; gap: 8px; }
  .param-head input { flex: 1; min-width: 0; }
  .param-warning {
    padding: 4px 8px;
    border: 1px solid var(--skin-warn, #7a6a3a);
    border-radius: 4px;
    background: var(--host-pending-surface, #2a2618);
    color: var(--skin-warn, #e0cf9a);
    font-size: 12px;
  }
  /* The list fills the dock; the dock is what you size (the grip above it). */
  .param-list { display: flex; flex-direction: column; gap: 4px; }
  .param-place { flex: none; font: 600 9px var(--host-font-mono, monospace); color: var(--skin-warn, #ff9408); letter-spacing: .04em;
                 border: 1px solid var(--skin-warn, #5a4020); border-radius: 9px; padding: 1px 6px; white-space: nowrap; }
  .param-group { display: flex; align-items: center; gap: 6px; width: 100%; text-align: left;
                 background: var(--skin-card, #161e27); border: 1px solid var(--skin-grid, #232c36); border-radius: 4px;
                 color: var(--skin-label, #aab4bd); font-size: 12px; font-weight: 600; padding: 4px 8px;
                 cursor: pointer; }
  .show-range { display:flex; align-items:center; gap:6px; padding:4px 8px; border:1px solid var(--host-accent); border-radius:4px; }
  .macro-learning { display:flex; align-items:center; flex-wrap:wrap; gap:8px; padding:6px 8px; background:#51232a; color:#ffe7e7; max-height:6rem; overflow:auto; }
  .param-row.learned { outline:1px solid #e88490; outline-offset:-1px; border-radius:4px; }
  .param-row { display: flex; align-items: center; gap: 8px; }
  .param-pin { flex: none; padding: 0 3px; color: var(--skin-dim, #6d7883); font-size: 12px; line-height: 16px; }
  .param-pin.on { color: var(--skin-warn, #e0c060); }
  /* The two short lists sit above the groups and read as a landing strip rather than as more
     of the same list — a rule under each, and a heading small enough not to compete with the
     group headings below. */
  .param-shortlist { display: flex; flex-direction: column; gap: 2px; padding-bottom: 4px;
                     margin-bottom: 4px; border-bottom: 1px solid var(--skin-grid, #2c343d); }
  .param-shortlist-head { color: var(--skin-label, #96a2ad); font-size: 11px; text-transform: uppercase;
                          letter-spacing: 0.06em; }
  .param-segments { display: inline-flex; gap: 2px; flex: 1; min-width: 0; }
  .param-segments button { flex: 1; min-width: 0; overflow: hidden; text-overflow: ellipsis;
                           white-space: nowrap; font-size: 11px; padding: 3px 5px;
                           background: var(--skin-raised, #1c2630); color: var(--skin-label, #aab4bd); border: 1px solid var(--skin-gridS, #2c3742);
                           border-radius: 3px; cursor: pointer; }
  .param-segments button.on { background: var(--skin-primary, #2c6ca8); color: var(--skin-primary-ink, #fff); border-color: var(--skin-primary, #2c6ca8); }
  .param-stepper { display: inline-flex; gap: 2px; }
  .param-stepper button { font-size: 12px; padding: 0 8px; background: var(--skin-raised, #1c2630); color: var(--skin-label, #9aa5b1);
                          border: 1px solid var(--skin-gridS, #2c3742); border-radius: 3px; cursor: pointer; }
  .param-stepper button:disabled { opacity: 0.35; cursor: default; }
  .param-group-arrow { color: var(--skin-dim, #66707b); }
  .param-group-count { margin-left: auto; color: var(--skin-dim, #66707b); font-weight: 400; }
  .param-row.assigned .param-name { color: var(--skin-primary, #7fb4e0); }
  .quick-learn.armed { color: var(--skin-warn, #d9a13c); border-color: var(--skin-warn, #d9a13c);
                       animation: midi-learn-pulse 1s ease-in-out infinite; }
  .param-value { cursor: text; }
  .param-edit { width: 90px; font-size: 11px; background: var(--skin-bg, #10161c); color: var(--skin-text, #d6dbe0);
                border: 1px solid var(--skin-primary, #3d81c4); border-radius: 3px; padding: 1px 4px; }
  .param-name { flex: 0 0 130px; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; font-size: 12px; }
  .param-value { background: none; border: 0; padding: 0; font: inherit; cursor: text; flex: 0 0 92px; text-align: right; color: var(--skin-label, #aab4bd); font-size: 12px; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .param-diag { color: var(--skin-label, #8795a0); font-size: 11px; margin: -2px 0 0 138px; }

  .transport { display: flex; align-items: center; gap: 4px; }
  .transport-action { min-width: 26px; padding: 2px 5px; }
  .transport-action:disabled { opacity: 0.35; cursor: default; }
  .beat-dots { display: inline-flex; gap: 3px; align-items: center; }
  .beat-dots i { width: 7px; height: 7px; border-radius: 50%; background: var(--host-line, var(--skin-gridS, #3b4652)); display: block; }
  .beat-dots i.on { background: var(--skin-warn, #ff9408); box-shadow: 0 0 5px var(--skin-warn, #ff9408); }
  .transport-action.tap { min-width: 34px; font-size: 11px; }
  .ts-slash { color: var(--skin-dim, #7d8894); }
  .transport-position {
    min-width: 44px;
    text-align: center;
    color: var(--skin-label, #9aa5b1);
    font-variant-numeric: tabular-nums;
  }
  button.toggle.warn { color: var(--host-danger, #e4b3b3); border-color: var(--host-danger-line, #7a4a4a); }
  .fx-chain, .macros, .sends, .outputs, .returns, .hw-config {
    display: flex;
    flex-direction: column;
    gap: 6px;
    border-top: 1px solid var(--skin-grid, #2c343d);
    padding-top: 8px;
  }
  .send-row { display: flex; align-items: center; gap: 8px; font-size: 12px; }
  .send-name { flex: 0 0 110px; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; font-size: 12px; }
  input.editable-name { box-sizing: border-box; min-width: 0; }
  .send-row input[type='range'] { flex: 1; min-width: 60px; }
  .return-block { display: flex; flex-direction: column; gap: 4px; }
  .return-block .fx-chain { border-top: none; padding-top: 0; margin-left: 8px; }
  .return-level { display: inline-flex; align-items: center; gap: 6px; }
  .return-level small { font: 11px var(--host-font-mono, monospace); color: var(--host-text-soft); min-width: 52px; }
  .hw-error {
    padding: 4px 8px;
    border: 1px solid var(--host-danger-line, #7a4a4a);
    border-radius: 4px;
    background: var(--host-danger-surface, #2a1d1d);
    color: var(--host-danger, #e4b3b3);
    font-size: 11px;
  }
  .hw-send { display: flex; align-items: flex-end; }
  .midi-source { display: flex; align-items: center; gap: 10px; flex-wrap: wrap; font-size: 12px; padding-bottom: 6px; }
  .midi-source label { display: flex; align-items: center; gap: 6px; }
  .hw-recall {
    display: flex;
    flex-direction: column;
    gap: 6px;
    margin-top: 8px;
    padding-top: 8px;
    border-top: 1px solid var(--skin-grid, #2c343d);
  }
  .hw-recall-head { display: flex; align-items: baseline; gap: 8px; font-size: 12px; }
  .hw-patch-name { color: var(--skin-text, #d8e0e8); overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .hw-patch-size, .hw-patch-none { color: var(--skin-dim, #7d8894); font-size: 11px; }
  .hw-recall-row, .hw-capturing { display: flex; align-items: center; gap: 6px; flex-wrap: wrap; font-size: 12px; }
  .hw-policy { display: flex; align-items: center; gap: 4px; margin-left: auto; font-size: 11px; color: var(--skin-label, #9aa5b1); }
  /* The armed state has to read as armed from across a room: this is the moment somebody is
     standing at the synth pressing its own Send button, not looking at the screen. */
  .hw-capturing {
    padding: 6px 8px;
    border: 1px solid var(--skin-gridS, #4a6a7a);
    border-radius: 4px;
    background: var(--skin-raised, #1b262c);
  }
  /* A patch name is two words. Left to flex freely it became a text field the width of the
     whole dock, which reads as a place to write a paragraph. */
  .hw-capturing input[type='text'] { flex: 1; min-width: 90px; max-width: 220px; }
  .hw-listen { color: var(--skin-primary, #9fd0e4); }
  .hw-heard { color: var(--skin-dim, #7d8894); font-size: 11px; }
  .hw-sending { font-size: 11px; color: var(--skin-primary, #9fd0e4); }
  .hw-handshake { display: flex; align-items: center; gap: 8px; flex-wrap: wrap; font-size: 12px; }
  .hw-handshake label { display: flex; align-items: center; gap: 6px; }
  .hw-handshake-note { color: var(--skin-dim, #7d8894); font-size: 11px; }
  .hw-handshake-custom { display: flex; align-items: center; gap: 6px 10px; flex-wrap: wrap; font-size: 11px; color: var(--skin-dim, #9aa5b1); }
  .hw-handshake-custom label { display: flex; align-items: center; gap: 4px; }
  .hw-handshake-custom input[type='text'] { width: 150px; font-family: ui-monospace, Menlo, Consolas, monospace; }
  .hw-handshake-custom input[type='number'] { width: 64px; }
  .hw-handshake-custom small { flex-basis: 100%; color: var(--skin-dim, #7d8894); }
  .hw-compare-row { display: flex; align-items: center; gap: 6px; font-size: 12px; }
  .hw-compare-row label { display: flex; align-items: center; gap: 6px; }
  .hw-compare { display: flex; flex-direction: column; gap: 4px; padding: 6px 8px; border: 1px solid var(--skin-grid, #2c343d); border-radius: 4px; background: var(--skin-card, #14191e); font-size: 12px; }
  .hw-compare-head { display: flex; align-items: center; gap: 6px; flex-wrap: wrap; }
  .hw-compare-head .ghost { margin-left: auto; }
  /* Offsets read as a table without being one: fixed-width pairs that wrap. */
  .hw-compare-list { display: flex; flex-wrap: wrap; gap: 4px 12px; font-family: ui-monospace, Menlo, Consolas, monospace; font-size: 11px; }
  .hw-diff { display: inline-flex; gap: 8px; }
  .hw-diff-where { color: var(--skin-dim, #7d8894); min-width: 80px; }
  .hw-diff-bytes { color: var(--skin-text, #d8e0e8); }
  /* A question in the floating stack (.host-notices), a card like the error and the saved
     message under it. Its buttons wrap under the words when the card is narrow. */
  .patch-prompt {
    position: relative;
    display: flex;
    align-items: center;
    gap: 8px;
    flex-wrap: wrap;
    padding: 8px 10px;
    border: 1px solid var(--skin-gridS, #4a6a7a);
    border-radius: 6px;
    background: var(--skin-raised, #1b262c);
    font-size: 12px;
  }
  .patch-prompt-text { flex: 1; min-width: 200px; color: var(--skin-text, #cfe0ea); }
  .patch-prompt:has(> .notice-fold) { padding-right: 34px; }
  /* Its words too many to sit beside its buttons: the buttons go under them, at the end. */
  .patch-prompt.long .patch-prompt-text { flex-basis: 100%; }
  .patch-prompt.long .patch-prompt-text + button { margin-left: auto; }
  .notice-fold { position: absolute; top: 4px; right: 4px; width: 24px; height: 24px; padding: 0; line-height: 1; }
  .host-notice-chip { align-self: flex-end; padding: 4px 12px; border: 1px solid var(--skin-gridS, #4a6a7a); border-radius: 999px;
    background: var(--skin-raised, #1b262c); color: var(--skin-text, #cfe0ea); font-size: 12px; cursor: pointer; }
  .host-notice-chip:hover, .host-notice-chip:focus-visible { border-color: var(--host-accent); }
  .fx-head { display: flex; align-items: center; justify-content: space-between; gap: 8px; }
  .tile-button {
    flex: none;
    display: inline-flex;
    padding: 0;
    border: none;
    border-radius: 4px;
    background: none;
    cursor: pointer;
  }
  .tile-button:hover { outline: 1px solid var(--skin-primary, #5b9bd5); outline-offset: 1px; }
  .tile-revert { flex: none; padding: 0 3px; font-size: 12px; line-height: 16px; }

  .fx-row { display: flex; align-items: center; gap: 8px; font-size: 12px; }
  /* The insertion line is drawn on the row the pointer is over, on the side it will land —
     an inset shadow rather than a real element, so the rows never shift while you aim. */
  .fx-row.drop-before { box-shadow: inset 0 2px 0 0 var(--skin-primary, #5b9bd5); }
  .fx-row.drop-after  { box-shadow: inset 0 -2px 0 0 var(--skin-primary, #5b9bd5); }
  .fx-row.lifted { opacity: 0.45; }
  .fx-grip {
    flex: none;
    cursor: grab;
    padding: 0 2px;
    color: var(--skin-dim, #6d7883);
    font-size: 13px;
    line-height: 1;
    user-select: none;
  }
  .fx-grip:hover { color: var(--skin-text, #d6dbe0); }
  .fx-row .ghost { flex: none; padding: 2px 6px; font-size: 11px; line-height: 18px; }
  /* Running is green, bypassed is red. Struck-through text said "deleted" — the one state
     this row can never be in — and it took reading the Byp button to find out otherwise. */
  .fx-name { flex: 1; display: flex; align-items: center; gap: 6px; min-width: 0; color: var(--skin-on, #8fc4a8); overflow: hidden; white-space: nowrap; }
  .fx-name > span { overflow: hidden; text-overflow: ellipsis; }
  .fx-row.bypassed .fx-name { color: #d68a8a; }
  .fx-row.unresolved .fx-name { color: var(--host-danger, #d6a3a3); font-style: italic; }
  .macro-row { display: flex; align-items: center; gap: 8px; }
  .macro-row.on .macro-name { color: var(--skin-text, #d6dbe0); border-color: var(--skin-primary, #5b9bd5); }
  .macro-name { box-sizing: border-box; flex: 0 0 112px; min-width: 0; font-size: 12px; }
  .macro-value { font: 600 12px var(--host-font-mono, monospace); color: var(--host-text-soft); min-width: 38px; }
  /* One target a row: its name, the band it drives, remove. */
  .macro-targets { display: flex; flex-direction: column; gap: 4px; margin-left: 8px; }
  .macro-target {
    display: flex;
    align-items: center;
    gap: 10px;
    border: 1px solid var(--skin-gridS, #3b4652);
    border-radius: 3px;
    padding: 3px 6px;
    font-size: 11px;
    color: var(--skin-label, #9aa5b1);
  }
  .macro-target-name { flex: 0 0 200px; min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .macro-target.unresolved { color: var(--host-danger, #d6a3a3); border-color: var(--host-danger-line, #7a4a4a); }

  .pages {
    --slot-action-size: 28px;
    container: control-pages / inline-size;
    min-width: 0; padding: 14px;
    background: var(--host-surface); border: 1px solid var(--host-line-soft); border-radius: 6px;
  }
  .pages-head { display: flex; align-items: center; gap: 8px; flex-wrap: wrap; margin-bottom: 12px; }
  .pages-head > strong { font-size: 16px; font-weight: 600; }
  .pages-count, .page-auto, .pages-footer { color: var(--host-text-soft); font-size: 11px; }
  .pages-actions { display: flex; gap: 6px; margin-left: auto; }
  .pages button { min-height: 30px; padding: 5px 8px; white-space: nowrap; font-size: 12px; }
  .page-tabs { display: flex; flex-wrap: wrap; gap: 7px; padding-bottom: 12px; }
  .page-tab { display: inline-flex; align-items: center; border: 1px solid var(--host-line-soft); border-radius: 4px; overflow: hidden; background: var(--host-field); }
  .page-tab.on { border-color: var(--host-accent); background: var(--host-accent-surface); }
  .page-tab button { border: 0; border-left: 1px solid var(--host-line-soft); border-radius: 0; background: transparent; min-width: 30px; align-self: stretch; }
  .page-auto { padding-right: 6px; }
  .page-name { box-sizing: border-box; width: 114px; min-width: 0; min-height: 32px; background: none; color: inherit; border: none; padding: 6px 9px; }
  .slot-columns, .slot-row { display: grid; grid-template-columns: 25px minmax(150px, 1fr) 102px 100px calc(var(--slot-action-size) * 2 + 6px); gap: 9px; align-items: center; }
  .slot-columns { font-size: 10px; letter-spacing: .06em; color: var(--host-text-soft); padding: 8px 6px; border-block: 1px solid var(--host-line-soft); }
  .slot-row { box-sizing: border-box; min-height: 58px; padding: 8px 6px; border-bottom: 1px solid var(--host-line-soft); font-size: 12px; }
  .slot-row.armed { background: var(--host-accent-surface); }
  .slot-id { color: var(--host-text-soft); font-variant-numeric: tabular-nums; font-size: 11px; }
  .slot-assignment { display: flex; align-items: center; gap: 7px; min-width: 0; }
  .slot-assignment-text { min-width: 0; flex: 1; }
  .slot-name { display: block; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; font-weight: 600; }
  .slot-name.slot-empty { font-weight: 400; color: var(--host-text-soft); }
  .slot-owner { display: flex; align-items: center; gap: 5px; min-width: 0; margin-top: 2px; color: var(--host-text-soft); font-size: 11px; }
  .slot-owner > span:last-child { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .slot-thumbnail { position: relative; flex: none; width: 25px; height: 18px; border-left: 2px solid var(--slot-color); border-radius: 2px; overflow: hidden; }
  .pages .slot-clear { min-height: 25px; min-width: 25px; padding: 0 3px; background: transparent; flex: none; }
  .slot-value { display: flex; flex-direction: column; gap: 3px; min-width: 0; }
  .slot-value input { width: 100%; min-width: 0; margin: 0; height: 17px; accent-color: var(--host-accent); }
  .slot-value output, .slot-dash { text-align: center; font-size: 11px; color: var(--host-text-soft); font-variant-numeric: tabular-nums; }
  .slot-midi { display: flex; align-items: center; justify-content: space-between; gap: 3px; font-size: 11px; color: var(--host-text-soft); min-width: 0; }
  .slot-midi strong { display: block; color: var(--host-text); font-size: 11px; font-weight: 500; }
  .slot-actions { display: flex; gap: 6px; justify-content: flex-end; }
  .host-workspace.host-workspace .pages .slot-actions button { display: inline-flex; align-items: center; justify-content: center; flex: none;
    box-sizing: border-box; width: var(--slot-action-size); height: var(--slot-action-size);
    min-width: var(--slot-action-size); min-height: var(--slot-action-size); padding: 0; }
  .host-workspace.host-workspace .pages .slot-actions button.armed { color: var(--host-accent); border-color: var(--host-accent); background: var(--host-accent-surface); }
  .slot-warning { display: block; color: var(--host-danger); font-size: 11px; }
  .slot-listening { display: block; color: var(--host-accent); font-size: 11px; margin-top: 2px; }
  .pages-footer { padding-top: 10px; }
  @container control-pages (max-width: 620px) {
    .slot-columns { grid-template-columns: 25px 1fr calc(var(--slot-action-size) * 2 + 6px); }
    .slot-value-title, .slot-midi-title { display: none; }
    .slot-row { grid-template-columns: 25px minmax(100px, 1fr) calc(var(--slot-action-size) * 2 + 6px); row-gap: 7px; }
    .slot-assignment { grid-column: 2; }
    .slot-actions { grid-column: 3; grid-row: 1 / span 2; }
    .slot-value { grid-column: 2; grid-row: 2; max-width: 140px; }
    .slot-midi { grid-column: 2 / 4; grid-row: 3; justify-content: flex-start; gap: 8px; }
    .slot-midi strong { display: inline; margin-right: 6px; }
    .slot-midi::before { content: 'MIDI'; font-size: 10px; letter-spacing: .04em; }
  }
  @container control-pages (max-width: 430px) {
    .pages-actions { width: 100%; justify-content: flex-end; margin-left: 0; }
  }
  @media (pointer: coarse) {
    .pages { --slot-action-size: 44px; }
    .pages button { min-height: 44px; }
    .pages .slot-clear { min-width: 30px; }
  }
  @keyframes midi-learn-pulse { 50% { opacity: 0.45; } }

  /* A wide vendor editor takes at most half of CONspire, leaving Hostage about 1024px on a
     common 2048px desktop. The catalogue tolerates the smaller share; rack cards do not —
     their identity, six actions and performance controls need the extra room. */
  @media (max-width: 1120px) {
    .rack-column { flex-grow: 1.65; }
    .browser-column { flex-grow: 1; }
  }

  /* At that split the rack is around 600px wide. Give the preset and live controls their own
     deliberate rows instead of letting flexbox repeatedly squeeze and wrap both groups. */
  @container rack (max-width: 620px) {
    .part-performance {
      display: grid;
      grid-template-columns: minmax(0, 1fr);
      gap: 6px;
    }
    .preset-walk { width: 100%; min-width: 0; }
    .part-controls { width: 100%; min-width: 0; justify-content: flex-start; gap: 5px; }
  }

  /* Below this, even an asymmetric pair cannot give a useful width to both columns. Keep
     both available, but stack them and let each retain its own vertical scroll. */
  @media (max-width: 900px) {
    .host-columns { flex-direction: column; }
    .rack-column, .browser-column { flex: 1 1 0; }
  }

</style>
