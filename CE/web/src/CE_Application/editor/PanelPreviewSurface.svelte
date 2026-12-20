<script>
  import { openDialog, noteMenuPointer, openMenu, answerMenu, lastMenuClosed, scriptMenu, menuRowStates, menuRowStateOf, menuOpenRequest } from '../stores/scriptUi.js';
  import { menuThemeForSet } from '../utils/menuTheme.js';
  import { buildMenu, menuOpensOn, menuIsButton, performMenuRow, withRowState, shortcutRows } from '../utils/menuModel.js';
  import { MENU_BAR_LEVELS, MENU_BAR_MORE, barMenu, barTitles, nextTitle, readMenuBar } from '../utils/menuBarModel.js';
  import { drawColour } from '../scripting/scriptColours.js';
  import { createMenuLearn, ccFromHex, learnedValue, learnedLabel } from '../utils/menuLearn.js';
  import { notify as menuNotify, dismissNotification as menuDismiss } from '../stores/scriptUi.js';
  import ScriptMenu from './ScriptMenu.svelte';
  import { parameterGroup, parameterAccent, parameterFeedback, parameterEntries, parameterBindingFor, splitParameterItemId } from '../utils/parameterStatus.js';
  import { rangeResetValue } from '../utils/rangeReset.js';
  import { keyedStoreView } from '../utils/keyedStoreView.js';
  import { sharedAnimationFrame } from '../utils/sharedAnimationFrame.js';
  import { hostWindowShown } from '../stores/hostWindow.js';
  import { getContext, onDestroy, setContext, untrack, tick } from 'svelte';
  import { choiceKeyIndex } from '../utils/choiceKeyboard.js';
  import { CONTROL_SET_CONTEXT_KEY, CONTROL_SET_LAMP_CONTEXT_KEY, CONTROL_SET_SOURCES_CONTEXT_KEY, controlSetForPanel } from '../models/controlSets.js';
  import { keptIfSame, samePlain } from '../utils/keptIfSame.js';
  import { pinned } from '../utils/pinned.svelte.js';
  const NO_SETS = Object.freeze([]);
  import { PANEL_SURFACE_CONTEXT_KEY } from '../utils/linearEdges.js';
  import { resolveControlFamily, resolveControlForSet } from '../models/controlSetFamilies.js';
  import PanelSolidLayer from './PanelSolidLayer.svelte';
  import { SURFACE_SCALE_CONTEXT_KEY } from '../utils/materialRaster.js';
  import { keyboardConfig, keyboardContext, keyboardNoteAt, keyboardPress, keyboardRange } from '../utils/keyboardLayout.js';
  import { demoHeld } from '../utils/keyboardDemo.js';
  import CanvasControl from './CanvasControl.svelte';
  import GuideLines from './GuideLines.svelte';
  import { isDisplayOnly } from '../utils/displayMode.js';
  import { needsImageRole, resolveAriaLabel, resolveTooltip, roleWithNothingToOperate, performanceKindOf } from '../utils/coreAccessibility.js';
  import { captionsByOwner, spokenName } from '../utils/accessibilityCheck.js';
  import { isMeterFamily, isRibbonFamily } from '../models/componentFamilies.js';
  import {
    RETURN_MODE, normalizeReturnBehavior, restValueFor, returnStep, returnStep2DAxes,
  } from '../utils/returnToRest.js';
  import {
    collectSourceIds, resolveActiveLayoutId, isActiveSource, activeFilterOf, findLayout, backlightOnFrom,
    pressTargetAt, layoutTimeout, isParamSource, parseParamSource, parameterInfo,
    isStateSource, stateKeyOf, stateInfo, moveCursor, regionStartOffset,
  } from '../utils/lcdZones.js';
  import { deviceParameterValues } from '../stores/deviceParameterValues.js';
  import { profileParameters, deviceRoleMappings, profileParameterPages, midiDestinations, midiInputs, deviceTransportCapabilities } from '../stores/deviceProfileStores.js';
  import { deviceSyncFeedback, feedbackEndpointAvailable, noteDeviceFeedbackRead } from '../stores/deviceSyncFeedback.js';
  import { gaiaSyncStatus } from '../utils/gaiaSyncStatus.js';
  import { customLcdInfo, formatLcdInfo } from '../utils/customLcdInfo.js';
  import { linkedEnvelopeConfig, linkedEnvelopeStages, linkedEnvelopePoints, linkedEnvelopeDragValue, linkedEnvelopeValue, linkedEnvelopeHold } from '../utils/linkedEnvelope.js';
  import { hasPatternEditing, GaiaPatternHistory, editSelectedPatternNote, patternEditingShortcut } from '../utils/gaiaPatternEditing.js';
  import { layoutFor } from '../utils/arpPatternLayouts.js';
  import { SIMULATED_DEVICE } from '../utils/midiEndpoints.js';
  import { getCustomArpeggiator, syncCustomArpeggiatorValues, revealArpeggiatorNote } from '../utils/customComponentArpeggiator.js';
  import { createGaiaPatternTransfer } from '../utils/gaiaPatternTransfer.js';
  import { startDeviceSync } from '../stores/deviceMidiOps.js';
  import { deepClone } from '../utils/deepClone.js';
  import { refreshProfileParameters } from '../stores/deviceProfileSession.js';
  import { pixelTextMetrics, pixelTextWidth, pixelCharIndexAt } from '../utils/pixelFont.js';
  import * as textEdit from '../utils/textEditBuffer.js';
  import { get } from 'svelte/store';
  import { lcdDesignLayoutIds } from '../stores/lcdDesignLayout.js';
  import { provideDisplayLayouts } from '../stores/displayLayouts.js';
  import { provideScrollPositions } from '../stores/scrollPositions.js';
  import { provideComponentPhases, takePendingPhase } from '../stores/componentPhases.js';
  import { updateControlProperty } from '../stores/controls.js';
  import { commitDeviceParameter } from '../stores/deviceProfiles.js';
  import { showGuides } from '../stores/editorView.js';
  import { showPreviewSelectionRing } from '../stores/runtimePreferences.js';
  import {
    panelPreviewSessions,
    panelPreviewDebugEnabled,
    previewInspectedControlId,
    createInteractionPreviewSession,
    updatePanelPreviewSession,
    commitPanelPreviewSelectAction,
    setPreviewInspectedControlId,
    previewSwitchOn,
  } from '../stores/interactionPreview.js';
  import { keyframeOverlays } from '../stores/keyframeOverlays.js';
  import { sortControlsForRender } from '../utils/controlOrder.js';
  import { sceneryHoldSet } from '../utils/sceneryModel.js';
  import { scriptTouchedControlIds } from '../stores/scriptTouchedControls.js';
  import { sceneControlIds, sceneMoveReach } from '../utils/sceneFormat.js';
  import { SCENE_STAGE, createSceneRunStore, registerSceneRun } from '../stores/sceneStage.js';
  import { partRectOf, pointInRect, pointerInRect } from '../utils/sceneClock.js';
  import { systemReducedMotion } from '../stores/reducedMotion.js';
  import { countRolesInPanels, resolveClockDevice } from '../utils/deviceRoles.js';
  import { layerNames, normalizeLayerName, normalizePanelLayers } from '../utils/panelLayers.js';
  import { buildSceneryRenderPlan, controlItem } from '../utils/sceneryRenderPlan.js';
  import { initialMountCount, nextMountCount, mountIncomplete, scheduleNextSlice } from '../utils/progressiveMount.js';
  import SceneryGround from './SceneryGround.svelte';
  import { flatControls, controlPanelRect } from '../utils/containment.js';
  import { choiceKeyAtPoint, choiceSelectionMode, isChoiceGroupBehavior, selectedChoiceKeys, stepChoice } from '../utils/choiceGroupLayout.js';
  import {
    listboxRows, listboxRowStride, listboxRowIndexAtPoint, listboxMaxScroll, isSelectableRow,
    listboxConfig, listboxIndexOfValue, listboxStep, listboxScrollIntoView, listboxRowHeight,
    listboxFilterHeight,
  } from '../utils/listboxLayout.js';
  import { resolveInteractiveControl } from '../utils/interactionRuntime.js';
  import { applySectionValues } from '../utils/sectionValueOverrides.js';
  import { recallRowSlot } from '../stores/presetChoiceSync.js';
  import { visibleChoiceRows, dependsOnId, dependentControl, sortDependentControls } from '../utils/dependentChoices.js';
  import { decibelFraction, decibelPosition, meterPosition, meterPeak, meterZoneIndexAt } from '../utils/meterLayout.js';
  import { meterBallistics, meterTestLevel, meterValueAt, stepNeedle } from '../utils/meterMotion.js';
  import { meterNeedsPeak } from '../models/meterDeviceParts.js';
  import {
    envelopeConfig, envelopePoints, envelopeGeometry, envHitNode, envFromPx,
    envDragNode, envAddNode, envRemoveNode, normalizePoints,
  } from '../utils/envelopeLayout.js';
  import {
    createVoice, demoNotes, envelopeMotionOf, envelopeRuns, envelopeTimeline, stepVoice, voicePosition,
  } from '../utils/envelopeMotion.js';
  import { controlPortValues, isFanoutControl } from '../utils/controlPortValues.js';
  import {
    matrixConfig, matrixAmounts, matrixGeometry, matrixCellAtPoint, matrixCellRect,
    matrixAmountAt, matrixAmountFromDrag, matrixSetAmount, matrixIndex, matrixCols,
  } from '../utils/matrixLayout.js';
  import {
    joystickConfig, joystickPos, joystickGeometry, joyFromPx,
  } from '../utils/joystickLayout.js';
  import { joystickMotionOf, joystickMoves } from '../utils/joystickMotion.js';
  import {
    curveConfig, curveFilter, curveGeometry, curveDrag, curveNormal, curveMode, curveBands,
    curveBandAt, curveBandDrag, curveWave, curveWaveDrag, curveHz, curveBandDb, formatCurveHz, formatCurveDb, formatCurveWave,
    curveDotPx, curveWaveDotPx,
  } from '../utils/curveLayout.js';
  import { curveMotionOf, curveMoves } from '../utils/curveMotion.js';
  import { liveValuePatch } from '../scripting/liveValue.js';
  import {
    crossfaderConfig, crossfaderMix, crossfaderGeometry, crossfaderMixFromPx,
    crossfaderDetent,
  } from '../utils/crossfaderLayout.js';
  import { numpadConfig, numpadDisplayText, numpadKeyAt, numpadPress } from '../utils/numpadLayout.js';
  import {
    ribbonConfig, ribbonValue, ribbonVertical, ribbonGeometry, ribbonValueFromPx,
    ribbonSnap,
  } from '../utils/ribbonLayout.js';
  import { macroConfig, macroValue, macroGeometry, macroKnobHit } from '../utils/macroLayout.js';
  import {
    orbitConfig, orbitNodes, orbitGeometry, orbitHitNode, pxToOrbit, nodeAngle,
    orbitSynced, orbitCycleBars,
  } from '../utils/orbitLayout.js';
  import {
    looperConfig, looperLanes, looperGeometry, laneRect, laneAtPoint, pxToLane,
    recordAppend, normalizeGesture, looperPlaybackSeconds,
    looperSynced, looperLoopBars,
  } from '../utils/looperLayout.js';
  import {
    routerConfig, routerCurvePoints, routerGeometry, routerHitNode, routerNodeFromPx,
    routerInputFromState, routerSourceIsMidi,
  } from '../utils/routerLayout.js';
  import {
    timbreConfig, timbreAnchors, timbreGeometry, timbreHitAnchor, timbreFromPx,
  } from '../utils/timbreLayout.js';
  import {
    turingConfig, turingSteps, turingLength, turingStepIndex, turingGeometry,
    stepAtPoint, valueFromY, turingStepsPerSecond, mutateStep,
    turingSynced, turingSyncedStepAt, turingSyncedPhaseAt,
  } from '../utils/turingLayout.js';
  import {
    kineticConfig, kineticParams, kineticInitial, kineticGeometry, kineticFromPx,
    stepKinetic, kineticKick, kineticSynced,
  } from '../utils/kineticLayout.js';
  import {
    constellationConfig, constellationPresets, constellationGeometry,
    constellationHitPreset, constellationFromPx, wanderPos,
    constellationSynced, constellationWanderBars, nearestPreset,
  } from '../utils/constellationLayout.js';
  import {
    constraintConfig, constraintMembers, constraintMode, applyConstraint,
    constraintGeometry, barAtPoint, valueFromY as constraintValueFromY,
  } from '../utils/constraintLayout.js';
  import {
    chordPadConfig, chordPadLayout as chordPadLayoutMode, chordPadPads, wheelSlots,
    gridGeometry, gridHit, wheelGeometry, wheelHit, padNotes,
    chordPadVelocity, chordPadChannel, noteOnBytes, noteOffBytes, bytesToHex,
  } from '../utils/chordPadLayout.js';
  import {
    arpConfig, arpRate, arpVelocity, arpChannel, arpBaseNotes, arpSequence,
    stepFires, stepIndexAt, swingDelay, gateSeconds, stepSeconds, arpStepCell, arpHead,
    effectiveSwing as arpEffectiveSwing,
    arpGeometry, arpCellAt, toggleMute, arpPhase,
    arpSynced, arpDivision, syncedPhaseAt,
  } from '../utils/arpLayout.js';
  import {
    advanceStep, gateMs, sequencerConfig, sequencerDirection, sequencerSteps, sequencerSynced,
    stepMs, stepNotes, syncedStepsBetween, sequencerGeometry, sequencerTracks, sequencerPattern,
    isCellOn as isSeqCellOn, cellAtPoint as seqCellAt, toggleCell as toggleSeqCell,
  } from '../utils/stepSequencerLayout.js';
  import { stepMotionOf, stepMotionMoves } from '../utils/stepSequencerMotion.js';
  import { wheelMotionOf, wheelMoves } from '../utils/wheelMotion.js';
  import { drumMotionOf, drumMotionMoves } from '../utils/drumPadMotion.js';
  import { crossfaderMotionOf, crossfaderMoves } from '../utils/crossfaderMotion.js';
  import { chordMotionOf, chordMoves, arpMotionOf, arpMoves } from '../utils/chordArpMotion.js';
  import { ribbonMotionOf, ribbonMoves } from '../utils/noteRibbonMotion.js';
  import { transportMotionOf, transportMoves } from '../utils/transportMotion.js';
  import { looperMotionOf, looperMoves } from '../utils/looperMotion.js';
  import { macroMotionOf, macroMoves } from '../utils/macroMotion.js';
  import { turingMotionOf, turingMoves } from '../utils/turingMotion.js';
  import { recorderMotionOf, recorderMoves } from '../utils/recorderMotion.js';
  import { orbitMotionOf, orbitMoves } from '../utils/orbitMotion.js';
  import { kineticMotionOf, kineticMoves } from '../utils/kineticMotion.js';
  import { constellationMotionOf, constellationMoves } from '../utils/constellationMotion.js';
  import { timbreMotionOf, timbreMoves } from '../utils/timbreMotion.js';
  import { routerMotionOf, routerMoves } from '../utils/routerMotion.js';
  import { phraseMotionOf, phraseMoves } from '../utils/phraseMotion.js';
  import { setlistMotionOf, setlistMoves } from '../utils/setlistMotion.js';
  import { harmoniserMotionOf, harmoniserMoves } from '../utils/harmoniserMotion.js';
  import { splitMotionOf, splitMoves } from '../utils/splitZoneMotion.js';
  import { constraintMotionOf, constraintMoves } from '../utils/constraintMotion.js';
  import { numpadMotionOf, numpadMoves } from '../utils/numpadMotion.js';
  import { panicMotionOf, panicMoves } from '../utils/panicMotion.js';
  import { comboboxMotionOf, rowDelay } from '../utils/comboboxMotion.js';
  import { progressMotionOf } from '../utils/progressMotion.js';
  import { withMotionSources } from '../utils/motionSources.js';
  import { matrixMotionOf, matrixMoves } from '../utils/matrixMotion.js';
  // The touch-strip Ribbon (a parameter control) already owns the plain
  // ribbonConfig/ribbonGeometry names, so the note ribbon's come in aliased.
  import {
    ribbonConfig as nrConfig, ribbonMode as nrMode, ribbonZones as nrZones,
    ribbonHorizontal as nrHorizontal, ribbonChannel as nrChannel,
    ribbonGeometry as nrGeometry, inRibbon as nrInside,
    positionAlong as nrAlong, positionAcross as nrAcross,
    snapZone as nrSnapZone, glideStep as nrGlideStep,
    bendBytes as nrBendBytes, ccBytes as nrCcBytes,
    touchVelocity as nrVelocity, modValue as nrModValue, modCc as nrModCc,
  } from '../utils/noteRibbonLayout.js';
  import {
    drumConfig, drumRows, drumCols, drumPads, drumChannel, drumMode, drumGateMs, drumVelocity,
    drumGeometry, padHit, padRect, padStrikeY, padStrikeX, strikeVelocity, chokedBy, drumOrigin,
    padRolls, rollIntervalMs, rollDelayMs, rollVelocity,
    strikeAction, flamMs, ghostVelocity,
  } from '../utils/drumPadLayout.js';
  import { createRepeatClock } from '../utils/repeatClock.js';
  import {
    midiNoteState, midiExpressionState, midiRouteEvents, startNoteInputListener, clearNoteInput,
  } from '../stores/noteInput.js';
  import {
    panicConfig, panicMessages, panicGeometry, panicHit,
    EMERGENCY_PANIC, isPanicShortcut, DEFAULT_PANIC_SHORTCUT,
  } from '../utils/panicLayout.js';
  import {
    phraseConfig, phraseSteps, phraseRows, phraseSynced, phraseDivision, phraseRate,
    phraseDirection, phraseStepSeconds, gateSeconds as phraseGateSeconds,
    phraseGeometry, cellAtPoint as phraseCellAt, toggleCell, phrasePattern,
    stepAtIndex as phraseStepAt, EMPTY_SOUNDING as PHRASE_EMPTY,
    playStep as phrasePlayStep, releaseAll as phraseReleaseAll,
    phraseBeatsPerStep, tiesForward, phraseSwingSeconds, ratchetOffsets, noteGateSeconds,
    phraseChainOn, phraseChainLoops, loadPattern,
  } from '../utils/phraseLayout.js';
  import { slotForLap, chainSwitches } from '../utils/songChain.js';
  import {
    recorderConfig, recorderState, recorderTake, recorderChannel, recorderPlaying,
    recorderSynced, recorderBars, recorderLoopSeconds, isRecordingState,
    recordNoteOn, recordNoteOff, closeOpenNotes, takeIsEmpty, nextPassFor,
    eventsInWindow, eventSeconds, playedNote, playedVelocity,
    onLoopBoundary, toggleRecordState, phaseAtTime, countInLaps, loadSlot,
  } from '../utils/noteRecorderLayout.js';
  import { noteOutputEvents, publishNoteOutput, noteOutputFromBytes } from '../stores/noteOutput.js';
  import {
    harmoniserConfig, harmoniserRange, harmoniserKeys, EMPTY_HELD,
    releaseAllHarmony, reconcileHarmony, soundingPitches, heldInputNotes,
    strumDelays, harmoniserChannel,
  } from '../utils/harmoniserLayout.js';
  import {
    setlistConfig, setlistScenes, setlistCount, setlistIndex, setlistWraps,
    setlistGeometry, rowAtPoint, stepIndex, gotoIndex, footswitchEdge, recallPlan,
    footswitchBackEdge, crossfadeMs, blendValues,
  } from '../utils/setlistLayout.js';
  import {
    splitConfig, splitZones, splitRange, splitInputChannel, splitGeometry,
    noteAtPoint as splitNoteAt, hitZoneEdge, dragSplitPoint,
    EMPTY_SOUNDING, pressNote as splitPress, releaseNote as splitRelease,
    releaseAll as splitReleaseAll, reconcileHeld as splitReconcile, soundingNotes,
    routeCc as splitRouteCc, trackCc as splitTrackCc, heldLatchingCcs,
    routeBend as splitRouteBend, routePressure as splitRoutePressure,
    bendBytes, pressureBytes, trackBend, offCentreBends, soundingZoneIds,
    routePolyPressure, polyPressureBytes, applySplitScriptAction,
  } from '../utils/splitZoneLayout.js';
  import {
    transportConfig, transportGeometry as tpGeometry, hitTransportButton,
    transportSource as tpSource, tapTempo, crossedSteps, transportIsFollowing,
    cyclePhaseAt, musicalDelta, loopRegion, countInBars,
  } from '../utils/transportLayout.js';
  import {
    transport, startTransport, stopTransport, toggleTransport,
    setTransportBpm, setTransportSource, setTransportClockOut, setTransportClockDevice, transportSwingNow, setTransportSwing,
    transportBeatsNow, isTransportRunning, transportBpmNow,
    setTransportSignature, transportBeatsPerBar, transportJumpSeq,
    setTransportLoop, startTransportWithCountIn, isCountingIn, countInBeatsLeft,
  } from '../stores/transport.js';
  import { noteLevels } from '../utils/midiNoteInput.js';
  import { heldNotes as inputHeldNotes, heldNoteEntries as inputHeldEntries, heldNotesInOrder as inputHeldInOrder } from '../utils/midiNoteInput.js';
  import { triggerRawMidiAction } from '../bridge/bridge.js';
  import {
    activeMidiControlBindings,
    matchesMidiControl,
    midiControlMessage,
    midiControlValue,
  } from '../utils/midiControlBindings.js';
  import { EMPTY_NRPN_STATE, applyNrpnEvents } from '../utils/nrpn.js';
  import { expressionEventsFromHex } from '../utils/midiNoteInput.js';
  import { tabGeometry, tabAtPoint, tabPages } from '../utils/tabContainerLayout.js';
  import { scrollByWheel, scrollGeometry, thumbRect, minScroll, maxScroll, clampScroll } from '../utils/scrollAreaLayout.js';
  import { latestMidiInputMessage } from '../stores/deviceProfileStores.js';
  import {
    createTimedButtonPreviewController,
    isTimedButtonBehavior,
  } from '../utils/timedButtonPreview.js';
  import { buttonFiring, createButtonFiring } from '../utils/customButtonFiring.js';
  import { labelShows, labelSourceId } from '../utils/labelShows.js';
  import { shownAs, shownLight, shownText } from '../utils/labelText.js';
  import { demoShown } from '../stores/demoShown.js';
  import {
    createMomentaryButtonPreviewController,
    isPressToTalkBehavior,
    isRepeatingBehavior,
  } from '../utils/momentaryButtonPreview.js';
  import {
    adjustRangeValue,
    adjustRangeHandleValue,
    clampRangeHandleValue,
    formatRangeValue,
    getCurrentRangeValue,
    getRangeActiveHandle,
    getRangeEndValue,
    getRangeMax,
    getRangeMin,
    getRangeStartValue,
    isRangeBehavior,
    isRangeTextInputKey,
    isSliderRangeBehavior,
    isTwoValueRange,
    normalizedRangePointerValue,
    parseRangeInputValue,
    resolveRangeDisplayValue,
    resolveRangeZone,
    resolveMouseDirection,
    snapRangeValue,
  } from '../utils/rangeBehavior.js';
  import {
    createCircularSliderScrub,
    createRangeScrub,
    createRangeTrackScrub,
    createSliderTrackScrub,
    getCircularSliderDragMode,
    isLinearSliderGeometry,
    scrubSample,
  } from '../utils/scrubRuntime.js';
  import {
    formatSliderReadout,
    getSliderActiveHandle,
    getSliderGeometry,
    getSliderStep,
    getSliderLegalRangeForHandle,
    getSliderResolvedValues,
    getSliderValueMode,
    isSliderBehavior,
    parseSliderInputValue,
    snapSliderValue,
  } from '../utils/sliderBehavior.js';
  import {
    resolveCircularPoint,
    resolveLinearPointerPoint,
    resolveSliderNormalizedFromPoint,
    sliderValueToAngle } from '../utils/sliderGeometry.js';
  import { knobHandleSize, knobTrackOf } from '../utils/knobTrack.js';
  import {
    getCustomHitZones,
    getCustomValueChannels,
    getCustomBehaviors,
    isCustomMouseDirectionReversed,
    normalizeCustomChannelValue,
    resolveCustomHitZoneAtPoint,
    behaviorTakesInput,
    channelForBehaviorInput,
    resolveCustomInteractionPatch,
    customButtonActPatch,
    sourcedCustomValues,
    seedCustomValues,
    snapCustomChannelValue,
    stepCustomChannelValue,
  } from '../utils/customComponentInteraction.js';
  import {
    firstSliderControlZone, hasSliderControlParts, sliderControlBlurPatch, sliderControlFocusZonePatch,
    sliderControlForZone, sliderControlKeyValue, sliderControlPressFocusPatch, sliderControlResetValue,
    sliderControlWheelValue,
  } from '../utils/sliderControlPart.js';
  import { floating } from '../utils/floatingUi.js';
  import { dispatchInteraction, dispatchKeyEvent, scriptsHear, scriptsHearOn, runMarkerAction, menuReadValue, menuWriteValue, menuRunAction, dispatchPanelEvent } from '../scripting/panelRuntime.js';
  import { playGesture, watchGesture } from '../utils/gestureEvents.js';
  import {
    registerKeysSurface, isLiveSurface, keysCapture, keysBubble, keysUp, letGo as keysLetGo,
    noteRaised as keysNoteRaised, keyFields, pianoSilence, keyIsTheEditors,
  } from '../scripting/scriptKeys.js';
  import { sendKeyToHostLate } from '../utils/hostKeys.js';
  import { isTextEntryTarget } from '../utils/textEntry.js';
  import { customNumericFields, customNumericPatch, customArpeggiatorKeyPatch } from '../utils/customNumericEditing.js';
  import { numberOr } from '../utils/primitives.js';
  import { DEFAULT_DEVICE_ROLE } from '../stores/deviceConstants.js';

  let {
    panel,
    scale = 1,
    bgLayers = {},
    // The panel's grid is an aid to editing, drawn on the editor's canvas only: Preview, the Designer's
    // stage and the exported player leave it out (the owner's decision, 2026-12-03). Behind the Deep
    // Zoom's space it turned the dark into graph paper. Taken and not drawn, for callers that pass it.
    gridStyle: _gridStyle = '',
    surfaceRef = $bindable(null),
    // A meter's test signal (utils/meterMotion.js) moves it with nothing connected: in the editor's
    // Preview and its stages, never in an exported plug-in (Player.svelte says false).
    testSignals = true,
  } = $props();

  // Several control families own self-scheduling animation loops. Their data remains reachable
  // after unmount, so a loop that only checks the last panel snapshot would otherwise run forever.
  let surfaceDestroyed = false;
  onDestroy(() => { surfaceDestroyed = true; });

  // The set this panel's controls resolve their colour tokens against. Through context rather
  // than the editor's store because the Player renders a document the editor's panel list has
  // never seen — CanvasControl prefers this when present (stores/controlSets.js).
  //
  // Read through pinned values (utils/pinned.svelte.js), here and in every control's props, never
  // from `panel` directly: a write to any control replaces the panel, and whatever reads the panel
  // for its set works itself out again for every control on it. Through a derived the set came out the
  // same object, so nothing was worked out again, but every control was still marked as possibly
  // changed and checked; pinned, a write that leaves the set as it was marks nothing.
  const panelControlSetPin = pinned(() => controlSetForPanel(panel));
  let panelControlSet = $derived(panelControlSetPin());
  const panelSetSourcesPin = pinned(() => ({ document: panel?.controlSets ?? NO_SETS }), (a, b) => a.document === b.document);
  let panelSetSourcesNow = $derived(panelSetSourcesPin());
  setContext(CONTROL_SET_CONTEXT_KEY, () => panelControlSet);
  setContext(PANEL_SURFACE_CONTEXT_KEY, () => panel);
  // A set pinned to one control is looked up among the panel's own sets too (the Player has no
  // library: a set the panel uses is carried in the document).
  const panelSetSources = () => panelSetSourcesNow;
  setContext(CONTROL_SET_SOURCES_CONTEXT_KEY, panelSetSources);
  // The set's lamp, for every material filter on this panel; and the set's own material for the
  // panel behind the controls (a black tolex, a bead-blasted plate), lit by the same lamp
  // (PanelSolidLayer, which draws it once rather than under every repaint).
  setContext(CONTROL_SET_LAMP_CONTEXT_KEY, () => panelControlSet?.lamp ?? null);
  // The zoom, for the materials beneath that draw their light once (EffectSurfaceActive): a new zoom
  // asks for it at the new density.
  setContext(SURFACE_SCALE_CONTEXT_KEY, () => scale);
  // The panel's menus in its control set's colours (utils/menuTheme.js); null keeps their own.
  let menuTheme = $derived(menuThemeForSet(panelControlSet));
  // The panel's own, when the author kept a material while applying a set (utils/controlSetApply.js).
  let panelMaterial = $derived(panel?.surfaceMaterial ?? panelControlSet?.panel?.material ?? null);

  const DEFAULT_LAYER_ORDER = ['solid', 'gradient', 'image', 'texture'];

  // The panel's own layer order, not one inferred from array position. Inferring it meant
  // deleting an unrelated control could restack the whole panel — see utils/panelLayers.js.
  let panelLayers = $derived(normalizePanelLayers(panel?.layers, panel?.controls ?? []));
  let orderedLayerNames = $derived(layerNames(panelLayers));
  let hiddenLayers = $derived(new Set(panelLayers.filter((l) => l.visible === false).map((l) => l.name)));
  let orderedControls = $derived(
    sortControlsForRender(panel?.controls ?? [], orderedLayerNames)
      .filter((control) => !hiddenLayers.has(normalizeLayerName(control?._children?.Core?.layer)))
  );
  /**
   * EVERY control on the panel — containers and their children alike.
   *
   * `orderedControls` is the top-level list, and a component inside a Group or a Tab page is not in
   * it. That was invisible for as long as everything ran off the render, because the value-source
   * chain reaches children through `childPreviewPropsFor`; the moment anything sweeps the panel
   * itself — a run ticker, a panic, a scene recall — the top-level list is the wrong one. A nested
   * arpeggiator drew its lane, lit its playhead and played NOTHING: its ticker started from the
   * child render, then looked for arps in a list it was not in and self-stopped.
   *
   * Derived rather than flattened at each call site, because the tickers ask on every frame.
   */
  let allControls = $derived(flatControls(orderedControls ?? []));

  // What to PAINT — same decision the editor surface makes, from the same module, except that here
  // a scenery layer compiles whether or not it is locked: there is nothing to edit in preview, so
  // the lock has no meaning and holding the DOM elements open would buy nothing. `orderedControls`
  // is untouched, because every other thing in this file that reads it is asking about behaviour
  // rather than about paint.
  // A control a scene animates stays live too (utils/sceneFormat.js sceneControlIds).
  let neverFold = $derived.by(() => {
    const scened = sceneControlIds(panel?.animationScenes);
    return scened.size ? new Set([...($scriptTouchedControlIds ?? []), ...scened]) : $scriptTouchedControlIds;
  });
  // And covers everywhere a scene moves it, so a control it slides under is not folded beneath it.
  let sceneMoves = $derived(sceneMoveReach(panel?.animationScenes));
  let previewPlan = $derived(buildSceneryRenderPlan(panel,
    { preview: true, fold: true, neverFold, moves: sceneMoves }));

  // The panel's scenes, playing on their triggers (stores/sceneStage.js, utils/sceneRuntime.js): in
  // Preview and the plug-in, which are this surface. Not inside the Animation Designer's stage, which
  // is this surface too and has a stage of its own: there a scene moves only under the playhead.
  const outerSceneStage = getContext(SCENE_STAGE) ?? null;
  // A scene's markers call the scripts' actions as it passes them (scripting/panelRuntime.js).
  const sceneRun = outerSceneStage ? null : createSceneRunStore({ onMarker: (action, { scene, direction }) => runMarkerAction(action, { scene: scene?.name ?? '', direction }) });
  if (sceneRun) setContext(SCENE_STAGE, sceneRun);
  $effect(() => { sceneRun?.setScenes(panel?.animationScenes ?? []); });
  $effect(() => { sceneRun?.setReducedMotion($systemReducedMotion); });
  // The panel opens: when this surface first shows it, and when it shows another. Preview mounts the
  // surface each time it starts, so entering Preview plays the panel's opening again.
  let openedPanelId;
  $effect(() => {
    const id = panel?.id ?? null;
    if (!sceneRun || id === openedPanelId) return;
    openedPanelId = id;
    untrack(() => sceneRun.open());
  });
  // The beat, only while some scene waits on it: a panel without one does not hear the transport.
  let sceneBeatWanted = $derived(!!sceneRun && (panel?.animationScenes ?? []).some((scene) => scene?.trigger?.type === 'beat'));
  $effect(() => {
    if (!sceneBeatWanted) return undefined;
    return transport.subscribe((state) => sceneRun.beat(state?.running ? state.beats : null));
  });
  // Scripts reach it by the panel they belong to (ce.anim.play(scene), seek, effect, swap).
  $effect(() => {
    const id = panel?.id ?? null;
    if (!sceneRun || id == null) return undefined;
    return registerSceneRun(id, sceneRun);
  });
  onDestroy(() => sceneRun?.destroy());
  /** A gesture on a control, for the scenes that wait on it. */
  const sceneGesture = (control, eventId) => {
    const id = getControlId(control);
    if (sceneRun && id) sceneRun.fire({ type: 'event', controlId: id, event: eventId });
  };
  /**
   * Input for the scenes a gesture drives (utils/sceneClock.js): 'pointer', 'wheel', or a drag's
   * 'press', 'drag' and 'release'. Asked only of a control some scene listens to; returns whether
   * one did.
   */
  const sceneInput = (control, kind, payload, local = null) => {
    const id = getControlId(control);
    const hears = kind === 'press' || kind === 'drag' || kind === 'release' ? 'drag' : kind;
    if (!sceneRun || !id || !sceneRun.listens(hears, id)) return false;
    // A clock on the whole control hears it all; one on a part (utils/sceneClock.js partRectOf),
    // only what is over that part as it is drawn, its set applied.
    const drawn = resolvedPreviewFor(control)?.control ?? control;
    for (const part of sceneRun.clockParts(hears, id)) {
      if (!part) { sceneRun.input(id, kind, payload); continue; }
      const rect = partRectOf(drawn, part);
      if (!rect) continue;
      if (kind === 'pointer') sceneRun.input(id, kind, { ...(payload?.inside === false || !local ? { x: 0, y: 0, inside: false } : pointerInRect(local, rect)), part });
      else if (kind === 'wheel' && pointInRect(local, rect)) sceneRun.input(id, kind, { ...payload, part });
    }
    return true;
  };
  /** A drag, for the scenes it drives: on the whole control, and on each part it was pressed on. */
  function dragForScenes(control, id) {
    let engaged = [];
    return (kind, payload) => {
      if (kind === 'press') {
        const drawn = resolvedPreviewFor(control)?.control ?? control;
        engaged = [...sceneRun.clockParts('drag', id)].filter((part) => !part || pointInRect(payload, partRectOf(drawn, part)));
      }
      for (const part of engaged) sceneRun.input(id, kind, part ? { ...payload, part } : payload);
    };
  }
  /** Where the pointer is over a control, 0 to 1 across and down, from the element it is over. */
  const pointerFraction = (event, inside = true) => {
    const rect = event?.currentTarget?.getBoundingClientRect?.();
    if (!rect || !rect.width || !rect.height) return { x: 0, y: 0, inside: false };
    return { x: (event.clientX - rect.left) / rect.width, y: (event.clientY - rect.top) / rect.height, inside };
  };

  /**
   * Which folded controls are drawn live over their own ground.
   *
   * Preview is where folding is unambiguously safe: a folded control is inert here by definition,
   * and nothing in preview can select or drag it. The one thing preview does do to a scenery
   * control is ring it when it is the inspected one, so that control is held live — which is
   * exactly what sceneryHoldSet exists for, and cheaper than teaching the ground about a highlight
   * that changes.
   *
   * Per ground rather than per panel: the plan emits one for every layer that folded anything, and
   * a control may only be hoisted above the ground it actually belongs to.
   */
  let groundHolds = $derived.by(() => {
    const holds = new Map();
    for (const item of previewPlan.items) {
      if (item.type !== 'ground') continue;
      holds.set(item.layer, sceneryHoldSet(item.controls, (c) => getControlId(c) === $previewInspectedControlId));
    }
    return holds;
  });

  // The plan, with each ground's held controls drawn immediately after it — above the rest of that
  // ground and below every live control on the layer, which is where the fold guarantees they fit.
  // Each control's caption (a Label attached to it, printing its own words): what a screen reader
  // calls the control when its author wrote no Screen-reader text (utils/accessibilityCheck.js).
  // Kept while it says the same: a new Map for every write to the panel was a new spoken name to
  // work out for every control on it (and their props with it).
  const spokenCaptionsPin = pinned(() => captionsByOwner(panel?.controls ?? []), samePlain);
  let spokenCaptions = $derived(spokenCaptionsPin());
  let allRenderItems = $derived.by(() => {
    if (groundHolds.size === 0) return previewPlan.items;
    const out = [];
    for (const item of previewPlan.items) {
      out.push(item);
      if (item.type !== 'ground') continue;
      for (const control of groundHolds.get(item.layer)?.held ?? []) out.push(controlItem(control));
    }
    return out;
  });

  // Player and Preview used to mount every live control in one synchronous block. On the 783
  // control AN1x panel that produced a one-second long task before the first control appeared.
  // Use the same ordered-prefix strategy as the editor surface: paint a useful first slice, then
  // append the remainder immediately after successive paints. Sessions and script state are built
  // for the whole panel before this point, so a control mounted in a later slice sees current state.
  let panelIdentity = $derived(panel?.id ?? null);
  // Effects do not run during server rendering, and they run after the first client render. Tie the
  // saved progress to the panel it belongs to so SSR and panel switches synchronously use a first
  // slice. A same-panel document update keeps already-mounted controls instead of tearing them down.
  let mountProgress = $state({
    panelId: untrack(() => panelIdentity),
    count: untrack(() => initialMountCount(allRenderItems.length)),
  });
  let mountedCount = $derived(
    mountProgress.panelId === panelIdentity
      ? mountProgress.count
      : initialMountCount(allRenderItems.length)
  );
  $effect(() => {
    const panelId = panelIdentity;
    const total = allRenderItems.length;
    const current = mountedCount;
    if (mountProgress.panelId !== panelId || mountProgress.count > total) {
      mountProgress = { panelId, count: Math.min(current, total) };
    }
    if (!mountIncomplete(current, total)) return;
    return scheduleNextSlice(() => {
      mountProgress = { panelId, count: nextMountCount(current, total) };
    });
  });
  let renderItems = $derived(
    mountedCount >= allRenderItems.length ? allRenderItems : allRenderItems.slice(0, mountedCount)
  );
  /**
   * Id -> control, over the WHOLE tree.
   *
   * `orderedControls` is RENDER order and holds top-level controls only, because a nested control
   * is drawn by its container. Using it to answer "which control is this id?" therefore returned
   * null for anything inside a Group — and eleven places asked exactly that. The window pointerup
   * handler was one of them: it looked the pressed control up, got null, and skipped the release,
   * so a nested pad could be pressed and never released. Render order stays as it is; lookups come
   * from here.
   */
  let controlsById = $derived(new Map(flatControls(panel?.controls ?? []).map((c) => [getControlId(c), c])));
  const controlById = (id) => controlsById.get(String(id ?? '')) ?? null;
  const renderIdNamespacePin = pinned(() => `panel-preview-${panel?.id ?? 'panel'}`);
  let previewRenderIdNamespace = $derived(renderIdNamespacePin());

  let pointerActiveControlId = $state('');
  let pointerActiveElement = $state(null);
  let draggingRange = $state(false);
  let pointerDownPoint = $state({ x: 0, y: 0 });
  let pointerDownZone = $state('');
  let listboxDrag = null; // { id, startY, startScroll, moved } while drag-scrolling a listbox
  let listboxMomentumFrame = null;
  function stopListboxMomentum() {
    if (listboxMomentumFrame != null) cancelAnimationFrame(listboxMomentumFrame);
    listboxMomentumFrame = null;
  }
  function startListboxMomentum(control, drag) {
    stopListboxMomentum();
    const cfg = listboxConfig(control);
    if (!drag?.moved || cfg.momentum !== true || cfg.scrollMode !== 'smooth'
        || performance.now() - drag.lastAt > 100) return;
    let velocity = drag.velocity || 0;
    let previousAt = performance.now();
    const id = getControlId(control);
    const tick = now => {
      listboxMomentumFrame = null;
      const current = controlById(id);
      if (!current || isDisabled(current) || isReadOnly(current)) return;
      const dt = Math.min(50, now - previousAt);
      previousAt = now;
      const before = numberOr(sessionFor(current)?.listboxScrollTop, 0);
      const max = listboxMaxScroll(lbControl(current), listboxViewport(current), lbFilter(current));
      const next = Math.max(0, Math.min(max, before + velocity * dt));
      patchControlSession(id, { listboxScrollTop: next });
      velocity *= Math.exp(-dt / 180);
      if (Math.abs(velocity) > 0.02 && next > 0 && next < max) listboxMomentumFrame = requestAnimationFrame(tick);
    };
    if (Math.abs(velocity) > 0.02) listboxMomentumFrame = requestAnimationFrame(tick);
  }
  let listboxDoubleTap = false; // this press is the 2nd tap of a double-click on a listbox
  // Transient interaction-event tracking (onDoubleClick timing, onPointerMove throttle).
  let lastPointerDownAt = 0;
  let lastPointerDownId = '';
  let lastPointerDownPosition = { x: 0, y: 0 };
  let lastPointerMoved = false;
  let lastPointerMoveDispatchAt = 0;
  let pointerStartValue = $state(0);
  let rangeScrub = null;
  let sliderScrub = null;
  let pointerSliderHandle = $state('');
  let pointerCustomHitZone = $state(null);
  let pointerCustomStartValues = $state({});
  // One pointer gesture's drag state for a component's knob part (utils/sliderControlPart.js keeps
  // the gesture's scrub in it, as the panel keeps `sliderScrub`). Plain, not $state: it is mutated.
  let pointerCustomDragState = null;
  let keyboardFocusControlId = $state('');
  let lastInputMode = $state('pointer');
  let openComboboxControlId = $state('');
  let comboboxQuery = $state('');
  // The Combobox's Glide: where the highlight is in the open list (utils/comboboxMotion.js), or null.
  let comboboxGlide = $state(null);
  $effect(() => { void openComboboxControlId; comboboxGlide = null; });

  const timedButtonPreview = createTimedButtonPreviewController({
    patchSession: (controlId, patch) => patchControlSession(controlId, patch),
  });

  // The momentary twin: `repeating` and `press_to_talk`, which the Properties panel has offered all
  // along and nothing honoured. Same channel as the timed controller, so both are only session
  // patches and neither needs a private path into bindings or the script runtime.
  const momentaryButtonPreview = createMomentaryButtonPreviewController({
    patchSession: (controlId, patch) => patchControlSession(controlId, patch),
  });
  const oneShotTimers = new Map();
  // A component's button that fires other than as it is pressed (Interact card › Fires and
  // Afterwards: after a hold, on a double click, again and again while held, once only). Its value
  // goes through the press path; while it is spent, a component with no other behaviour is disabled,
  // as the panel's one-shot button is.
  const customButtonFiring = createButtonFiring({
    act: ({ controlId, zone }, what) => {
      const control = controlById(controlId);
      if (control) patchControlSession(controlId, customButtonActPatch(control, sessionFor(control), zone, what));
    },
    flags: ({ controlId, sole }, flags) => {
      const { disabled, ...rest } = flags;
      const patch = sole && disabled !== undefined ? { ...rest, disabled } : rest;
      if (Object.keys(patch).length) patchControlSession(controlId, patch);
    },
  });
  // The firing of the behaviour a grab area drives, its key, and what `act` needs; null for a button
  // that fires as it always has.
  function customFiringFor(control, hitZoneEntry) {
    const behaviors = getCustomBehaviors(control) ?? {};
    const behaviorName = hitZoneEntry?.zone?.targetBehavior ?? '';
    const config = buttonFiring(behaviors[behaviorName]);
    if (!config) return null;
    const controlId = getControlId(control);
    return { config, key: `${controlId}::${behaviorName}`, context: { controlId, zone: hitZoneEntry, sole: Object.keys(behaviors).length === 1 } };
  }
  let scrollDrag = null;

  function setScrollOffset(control, offset) {
    const t = control._children.Transform;
    const next = clampScroll(offset, t.width, t.height, control);
    patchControlSession(getControlId(control), { scrollOffset: next });
    emitDeviceBindingsForPatch(control, { scrollX: next.x, scrollY: next.y });
    return next;
  }

  // Where each Scroll Area is, and scrolling one, for scripts (stores/scrollPositions.js): the same
  // clamp, session and ports as the wheel and the thumb.
  onDestroy(provideScrollPositions({
    at: (id) => {
      const control = controlById(id);
      if (control?._children?.Core?.controlType !== 'ScrollArea') return null;
      const cfg = control._children.ScrollArea ?? {};
      return sessionFor(control)?.scrollOffset ?? { x: cfg.scrollX ?? 0, y: cfg.scrollY ?? 0 };
    },
    to: (id, offset) => {
      const control = controlById(id);
      if (control?._children?.Core?.controlType !== 'ScrollArea') return null;
      return setScrollOffset(control, offset);
    },
  }));

  function beginScrollDrag(control, point) {
    if (control?._children?.Core?.controlType !== 'ScrollArea') return;
    const t = control._children.Transform, cfg = control._children.ScrollArea;
    const geom = scrollGeometry(t.width, t.height, control);
    const axis = geom.showY && point.x >= geom.viewport.w ? 'y'
      : geom.showX && point.y >= geom.viewport.h ? 'x' : '';
    if (!axis) return;
    let offset = sessionFor(control)?.scrollOffset ?? { x: cfg.scrollX ?? 0, y: cfg.scrollY ?? 0 };
    const thumb = thumbRect(axis, offset, t.width, t.height, control);
    const length = axis === 'y' ? thumb.h : thumb.w;
    const track = axis === 'y' ? geom.viewport.h : geom.viewport.w;
    const minimum = minScroll(t.width, t.height, control)[axis];
    const ratio = (maxScroll(t.width, t.height, control)[axis] - minimum) / Math.max(1, track - length);
    if (point[axis] < thumb[axis] || point[axis] > thumb[axis] + length) {
      offset = setScrollOffset(control, { ...offset, [axis]: minimum + (point[axis] - length / 2) * ratio });
    }
    scrollDrag = { id: getControlId(control), axis, pointer: point[axis], offset, ratio };
  }

  function bindSurface(node) {
    surfaceRef = node;

    return {
      destroy() {
        if (surfaceRef === node) surfaceRef = null;
      },
    };
  }

  function getControlId(control) {
    return String(control?._children?.Core?.id ?? '');
  }

  /* --- Right-click, and where the pointer is ----------------------------------------------
   *
   * A press that is not the left button never reaches handlePointerDown's script events, so a
   * script could not hear a right-click at all, though onPointerDown documents `mouse.button`.
   * `contextmenu` is the event for it: it also fires for the keyboard's menu key and Shift+F10,
   * and for a long press on a touch screen, none of which a pointerdown would cover.
   *
   * The browser's own menu is kept unless a script hears onContextMenu: a panel with no script for
   * it behaves as it always did.
   */
  function surfacePoint(clientX, clientY) {
    const box = surfaceRef?.getBoundingClientRect?.();
    const s = scale || 1;
    return box ? { x: (clientX - box.left) / s, y: (clientY - box.top) / s } : { x: 0, y: 0 };
  }

  let surfacePressAt = 0;
  function noteSurfacePointer(event) {
    const at = surfacePoint(event.clientX, event.clientY);
    noteMenuPointer(at.x, at.y);
    surfacePressAt = performance.now();
    pressAuthoredMenu(event);
  }

  /* --- A control's own menu (utils/menuModel.js) --------------------------------------------
   *
   * Rows authored in the Core tab, on the control or on the panel. A right-click opens one that
   * says "right-click"; a click opens one that says "click", which is what makes a button a menu
   * button. The rows are read when the menu opens, so a tick shows the value as it is then.
   *
   * A pick writes through the script runtime's own doors (menuWriteValue), so the value moves
   * and reaches the device exactly as a script's set() would, on a panel with or without scripts.
   */
  function controlNamed(name) {
    const want = String(name ?? '');
    if (!want) return null;
    let loose = null;
    for (const control of controlsById.values()) {
      const has = String(control?._children?.Core?.name ?? '');
      if (has === want) return control;
      if (!loose && has.toLowerCase() === want.toLowerCase()) loose = control;
    }
    return loose;
  }

  function menuDefaultOf(control) {
    if (!control || isCustomComponent(control)) return undefined;
    const behavior = getBehavior(control);
    if (isRangeControl(control)) {
      if (isTwoValueSpinner(control)) return undefined;
      return rangeResetValue({ ...behavior, defaultValue: behavior.defaultCurrentValue ?? behavior.defaultValue },
        control._children.Designer?.lcdReadout);
    }
    const rows = control._children?.Value?.rows;
    const marked = Array.isArray(rows) ? rows.find((row) => row?.selectedByDefault === true) : null;
    if (marked) return rowValue(marked);
    const stated = behavior?.defaultValue;
    return stated == null || stated === '' ? undefined : stated;
  }

  /* MIDI learn from a menu row (utils/menuLearn.js): the person's own, for as long as the panel
   * is open. Waiting is said in a message that stays until a controller moves; picking the row
   * again while it waits stops waiting. */
  const menuLearn = createMenuLearn();
  let menuLearnNote = null;
  const menuLearnQuiet = () => { if (menuLearnNote != null) { menuDismiss(menuLearnNote); menuLearnNote = null; } };
  function menuLearnStart(name) {
    menuLearnQuiet();
    if (menuLearn.learning() === name) { menuLearn.cancel(); return; }
    menuLearn.learn(name);
    menuLearnNote = menuNotify(`MIDI learn: move a controller for ${name}`, { duration: 0 });
  }
  function menuLearnHear(hex) {
    const message = ccFromHex(hex);
    if (!message) return;
    const heard = menuLearn.hear(message);
    if (heard.learned) {
      menuLearnQuiet();
      menuNotify(`${heard.learned} follows ${learnedLabel(heard.link)}`);
    }
    for (const name of heard.learned ? [heard.learned] : heard.moves) {
      const target = controlNamed(name);
      if (!target || isDisabled(target)) continue;
      const world = menuWorld(target);
      menuWriteValue(name, learnedValue(message.value, { range: world.rangeOf(name), choices: world.choicesOf(name) }));
    }
  }

  function menuWorld(control) {
    return {
      self: componentTargetName(control),
      exists: (name) => !!controlNamed(name),
      valueOf: (name) => menuReadValue(name),
      defaultOf: (name) => menuDefaultOf(controlNamed(name)),
      choicesOf: (name) => {
        const target = controlNamed(name);
        return target ? getValueRows(target).map((row) => ({ label: row.displayText ?? String(rowValue(row)), value: rowValue(row) })) : [];
      },
      rangeOf: (name) => {
        const target = controlNamed(name);
        if (!target || !isRangeControl(target)) return null;
        const behavior = getBehavior(target);
        const min = Number(behavior?.min ?? 0);
        const max = Number(behavior?.max ?? 1);
        return Number.isFinite(min) && Number.isFinite(max) ? { min, max, step: Number(behavior?.step) || 0 } : null;
      },
      setValue: (name, value) => menuWriteValue(name, value),
      runAction: (ref, pick) => menuRunAction(ref, pick),
      learnedOf: (name) => learnedLabel(menuLearn.learnedOf(controlNamed(name)?._children?.Core?.name ?? name)),
      learning: () => menuLearn.learning(),
      learn: (name) => menuLearnStart(String(controlNamed(name)?._children?.Core?.name ?? name)),
      forget: (name) => { menuLearn.forget(String(controlNamed(name)?._children?.Core?.name ?? name)); },
    };
  }

  /** Open a control's menu, or the panel's (`control` null). True when one opened. */
  function openAuthoredMenu(control, at, { keyboard = false, press = false } = {}) {
    const world = menuWorld(control);
    const authored = control ? control._children?.Core?.menu : panel?.menu;
    const built = buildMenu(authored && control ? { ...authored, rows: withRowState(authored.rows, menuRowStateOf($menuRowStates, componentTargetName(control))) } : authored, world);
    if (!built.items.length) return false;
    const id = control ? getControlId(control) : '';
    const opened = openMenu({ items: built.items, title: built.title, width: built.width, density: built.density, accent: drawColour(built.accent).css ?? '', at, owner: id, keyboard, press }, (pick) => {
      if (!pick) return;
      performMenuRow(built.runs.get(pick.path.join('\n')), pick, world);
      const info = { id: pick.id, label: pick.label, path: pick.path };
      // The control's own scripts hear onMenuPick; a row of the panel's menu has no control to
      // tell, so the panel's scripts hear onPanelMenuPick.
      if (id) dispatchInteraction(id, 'onMenuPick', info);
      else dispatchPanelEvent('onPanelMenuPick', info);
    });
    return !opened.problem;
  }

  const authoredMenuOn = (control) => (control && !isDisabled(control) ? menuOpensOn(control._children?.Core?.menu) : 'off');
  const controlUnder = (event) => {
    const el = event.target?.closest?.('[data-control-id]');
    return el ? controlById(el.getAttribute('data-control-id')) : null;
  };

  const isMenuButton = (control) => menuIsButton(authoredMenuOn(control));

  /* Opens = press: the menu drops as the button goes down, and letting go over a row picks it, so
   * one press, a drag and a release choose a row; letting go on the button leaves the menu open.
   * The press is kept from the control under it: a button that took the pointer would also keep
   * every move of it, and no row would know the pointer was over it. */
  /* --- The Menu Bar (utils/menuBarModel.js), and what a menu button shares with it ------------
   *
   * A title of a Menu Bar and a menu button are the same thing to the pointer and the keyboard:
   * something that drops a menu under itself. `menuSourceAt` says which one is under the pointer,
   * and everything below works on that, so a bar and a row of buttons behave alike and one can
   * hand over to the other. */
  const isMenuBar = (control) => String(control?._children?.Core?.controlType ?? '') === 'MenuBar';
  const barRows = (control) => withRowState(control?._children?.MenuBar?.rows, menuRowStateOf($menuRowStates, componentTargetName(control)));
  // The title the keyboard is on while no menu is open.
  let barLit = $state({ id: '', part: '' });

  /* The titles of a bar that are not showing because the bar is too narrow for them, by id. The
   * page says: what fits is the browser's to know (MenuBarRenderer.svelte measures and writes it
   * on "»"). */
  function barHidden(control) {
    const more = surfaceRef?.querySelector?.(`[data-control-id="${CSS.escape(getControlId(control))}"] [data-menubar-hidden]`);
    try { return more ? JSON.parse(more.getAttribute('data-menubar-hidden')) : []; } catch { return []; }
  }

  function sourceOf(control, part = '') {
    if (!control || isDisabled(control)) return null;
    if (isMenuBar(control)) {
      if (part === MENU_BAR_MORE) {
        return barHidden(control).length
          ? { control, id: getControlId(control), part, mode: readMenuBar(control._children.MenuBar).opens, hasMenu: true }
          : null;
      }
      const title = part ? barTitles(barRows(control)).find((entry) => entry.id === part) : null;
      return title && title.enabled
        ? { control, id: getControlId(control), part, mode: readMenuBar(control._children.MenuBar).opens, hasMenu: title.hasMenu }
        : null;
    }
    const mode = authoredMenuOn(control);
    return menuIsButton(mode) ? { control, id: getControlId(control), part: '', mode, hasMenu: true } : null;
  }
  /* The title under the pointer. Asked of the page by where the pointer is, not by what the event
   * landed on: a control's content takes no pointer events while the panel runs (the control's own
   * box does), so the event's target is the bar and never a title. */
  function barTitleAt(event) {
    const bar = event.target?.closest?.('[data-control-id]');
    for (const title of bar?.querySelectorAll?.('[data-menubar-item]') ?? []) {
      const box = title.getBoundingClientRect();
      if (event.clientX >= box.left && event.clientX < box.right && event.clientY >= box.top && event.clientY < box.bottom) {
        return title.getAttribute('data-menubar-item') ?? '';
      }
    }
    return '';
  }
  const menuSourceAt = (event) => {
    const control = controlUnder(event);
    return sourceOf(control, isMenuBar(control) ? barTitleAt(event) : '');
  };
  const sameSource = (open, source) => !!open && !!source && open.owner === source.id && (open.ownerPart ?? '') === source.part;
  /** The source the open menu hangs under, when it is a menu button's or a bar's. */
  const openSourceOf = (open) => (open?.owner ? sourceOf(controlById(open.owner), open.ownerPart ?? '') : null);
  const openSource = (source, options) => (source.part
    ? openBarMenu(source.control, source.part, options)
    : openAuthoredMenu(source.control, { controlId: source.id }, options));

  /** Open one title's menu. A title with no rows under it is a plain item: its own action runs. */
  function openBarMenu(control, part, { keyboard = false, press = false } = {}) {
    const id = getControlId(control);
    const rows = barRows(control);
    const world = { ...menuWorld(control), self: '' };
    const tell = (pick, path) => dispatchInteraction(id, 'onMenuPick', { menu: path[0], id: pick.id, label: pick.label, path });
    const hidden = barHidden(control);
    if (part === MENU_BAR_MORE) return openBarOverflow(control, hidden, { keyboard, press });
    // A title that is not showing is reached by its key or by a script: its menu drops under "»",
    // which is where it is on the bar.
    const under = hidden.includes(part) ? MENU_BAR_MORE : part;
    const menu = barMenu({ ...control._children.MenuBar, rows }, part);
    const built = menu ? buildMenu(menu, world) : null;
    if (!built?.items.length) {
      const row = rows.find((entry) => entry.separator !== true && String(entry.id ?? '') === part);
      if (!row) return false;
      const pick = { id: part, label: String(row.label ?? ''), path: [part] };
      answerMenu(undefined);
      performMenuRow({ action: row.action, target: String(row.target ?? '').trim(), value: row.value, run: String(row.run ?? '').trim() }, pick, world);
      tell(pick, [part]);
      barLit = { id, part: under };
      return false;
    }
    const opened = openMenu({
      items: built.items, title: '', width: built.width, density: built.density, accent: drawColour(built.accent).css ?? '',
      at: { controlId: id, part: under }, owner: id, ownerPart: under, keyboard, press,
    }, (pick) => {
      // Closed from the keyboard with nothing picked: the keyboard is back on the bar, on this title.
      if (!pick) { if (keyboard) barLit = { id, part: under }; return; }
      performMenuRow(built.runs.get(pick.path.join('\n')), pick, world);
      tell(pick, [part, ...pick.path]);
    });
    if (!opened.problem) barLit = { id: '', part: '' };
    return !opened.problem;
  }

  /* The menu under "»": the titles that did not fit, top to bottom as they were left to right, each
   * with its own menu under it. So a row is one level further down than on a bar that fits, and
   * picking it is what it always was: the same action, the same onMenuPick with the same path. */
  function openBarOverflow(control, hidden, { keyboard = false, press = false } = {}) {
    const id = getControlId(control);
    const rows = barRows(control);
    const world = { ...menuWorld(control), self: '' };
    const section = { ...control._children.MenuBar, rows };
    const bar = readMenuBar(section);
    const builds = new Map();
    const items = [];
    for (const title of barTitles(rows)) {
      if (title.separator || !hidden.includes(title.id)) continue;
      const menu = barMenu(section, title.id);
      const built = menu ? buildMenu(menu, world) : null;
      builds.set(title.id, built);
      items.push({ id: title.id, label: title.label, icon: title.icon, enabled: title.enabled, hint: title.shortcut, ...(built?.items.length ? { items: built.items } : {}) });
    }
    const opened = openMenu({
      items, title: '', width: bar.menuWidth, density: bar.density, accent: drawColour(bar.accent).css ?? '',
      at: { controlId: id, part: MENU_BAR_MORE }, owner: id, ownerPart: MENU_BAR_MORE, keyboard, press,
    }, (pick) => {
      if (!pick) { if (keyboard) barLit = { id, part: MENU_BAR_MORE }; return; }
      const [part, ...below] = pick.path;
      if (below.length) performMenuRow(builds.get(part)?.runs.get(below.join('\n')), pick, world);
      else {
        // A title with no rows, picked from the list: what it does on the bar.
        const row = rows.find((entry) => entry.separator !== true && String(entry.id ?? '') === part);
        if (row) performMenuRow({ action: row.action, target: String(row.target ?? '').trim(), value: row.value, run: String(row.run ?? '').trim() }, pick, world);
      }
      dispatchInteraction(id, 'onMenuPick', { menu: part, id: pick.id, label: pick.label, path: pick.path });
    }, { levels: MENU_BAR_LEVELS });
    if (!opened.problem) barLit = { id: '', part: '' };
    return !opened.problem;
  }

  /* --- A row's own key (`shortcut` on a row, utils/menuModel.js) --------------------------------
   *
   * Every authored row that has one, of every Menu Bar, every control's own menu and the panel's,
   * with what pressing it does: what picking the row does, the menu shut. Asked for by scriptKeys.js
   * when a key comes, so it is always the rows as they are now. */
  function authoredMenuShortcuts() {
    const out = [];
    const add = (rows, control, kind) => {
      for (const entry of shortcutRows(rows)) out.push({ keys: entry.keys, label: entry.label, run: () => runMenuShortcut(control, kind, entry.path) });
    };
    for (const control of allControls) {
      // With what scripts changed laid over them: a script can give a row a key, or take one away.
      if (isMenuBar(control)) add(barRows(control), control, 'bar');
      else if (menuOpensOn(control._children?.Core?.menu) !== 'off') add(withRowState(control._children.Core.menu.rows, menuRowStateOf($menuRowStates, componentTargetName(control))), control, 'own');
    }
    if (menuOpensOn(panel?.menu) !== 'off') add(panel.menu.rows, null, 'panel');
    return out;
  }

  function runMenuShortcut(control, kind, path) {
    if (control && isDisabled(control)) return;
    if (kind === 'bar') {
      const [part, ...below] = path;
      const source = sourceOf(control, part);
      if (!source) return;                                    // the title is greyed, or gone
      if (!below.length) { openBarMenu(control, part, { keyboard: true }); return; }   // a title: its menu, or its own action
      const world = { ...menuWorld(control), self: '' };
      const menu = barMenu({ ...control._children.MenuBar, rows: barRows(control) }, part);
      const pick = shortcutPick(menu ? buildMenu(menu, world) : null, below, world);
      if (pick) dispatchInteraction(source.id, 'onMenuPick', { menu: part, id: pick.id, label: pick.label, path });
      return;
    }
    const world = menuWorld(control);
    const authored = control ? control._children?.Core?.menu : panel?.menu;
    const rows = control ? withRowState(authored?.rows, menuRowStateOf($menuRowStates, componentTargetName(control))) : authored?.rows;
    const pick = shortcutPick(buildMenu({ ...authored, rows }, world), path, world);
    if (!pick) return;
    if (control) dispatchInteraction(getControlId(control), 'onMenuPick', { id: pick.id, label: pick.label, path });
    else dispatchPanelEvent('onPanelMenuPick', { id: pick.id, label: pick.label, path });
  }

  /** Do what picking the row at `path` does. null when it is greyed, under a greyed row, or a submenu. */
  function shortcutPick(built, path, world) {
    let items = built?.items ?? [];
    let item = null;
    for (const id of path) {
      item = items.find((candidate) => !candidate.separator && candidate.id === id) ?? null;
      if (!item || item.enabled === false) return null;
      items = item.items ?? [];
    }
    if (!item || item.items?.length) return null;
    answerMenu(undefined);
    const pick = { id: item.id, label: item.label, path };
    performMenuRow(built.runs.get(path.join('\n')), pick, world);
    return pick;
  }

  /* A script asked for a menu (ce.ui.menuOpen): open it as the keyboard would, first row lit. The
   * request is answered once, by the surface that has the control. */
  let menuRequestSeen = 0;
  $effect(() => {
    const request = $menuOpenRequest;
    if (!request || request.n === menuRequestSeen) return;
    menuRequestSeen = request.n;
    untrack(() => {
      const control = controlById(request.controlId);
      if (!control || isDisabled(control)) return;
      if (isMenuBar(control)) openBarMenu(control, request.part, { keyboard: true });
      else openAuthoredMenu(control, { controlId: request.controlId }, { keyboard: true });
    });
  });

  /* Opens = press: the menu drops as the button goes down, and letting go over a row picks it, so
   * one press, a drag and a release choose a row; letting go on the button leaves the menu open.
   * The press is kept from the control under it: a button that took the pointer would also keep
   * every move of it, and no row would know the pointer was over it. */
  function pressAuthoredMenu(event) {
    if (event.button !== 0 || event.target?.closest?.('.script-menu')) return;
    const source = menuSourceAt(event);
    if (source?.mode !== 'press' || !source.hasMenu) return;
    event.preventDefault();
    event.stopPropagation();
    event.target.closest('[data-control-id]')?.focus?.({ preventScroll: true });
    // The press that closed this menu (any press outside a menu closes it) does not open it again.
    // It closed while this press was being handled, so after the press itself happened.
    const closed = lastMenuClosed();
    if (closed.owner === source.id && closed.part === source.part && closed.at >= event.timeStamp) return;
    openSource(source, { press: true });
  }

  /* Opens = hover: the menu drops when the pointer rests on the control, and closes a moment after
   * the pointer has left both the control and the menu. The moment is what lets the pointer cross
   * the gap between them. */
  let hoverMenuTimer = 0;
  function watchHoverMenu(event, leaving = false) {
    clearTimeout(hoverMenuTimer);
    const open = $scriptMenu;
    const openIsHover = openSourceOf(open)?.mode === 'hover';
    const inMenu = !leaving && !!event.target?.closest?.('.script-menu');
    const source = leaving || inMenu ? null : menuSourceAt(event);
    if (inMenu || (openIsHover && sameSource(open, source))) return;
    if (source?.mode === 'hover' && source.hasMenu && !sameSource(open, source)) {
      hoverMenuTimer = setTimeout(() => openSource(source), 180);
      return;
    }
    if (openIsHover) hoverMenuTimer = setTimeout(() => answerMenu(undefined, open.id), 300);
  }

  /** A click on a menu button, or on a bar's title, drops its menu. The press that closed the same
   *  menu does not. A title with no menu is a plain item, and a click picks it however menus open. */
  function handleSurfaceClick(event) {
    if (event.target?.closest?.('.script-menu')) return;
    const source = menuSourceAt(event);
    if (!source) return;
    if (!source.hasMenu) { openSource(source); return; }
    if (source.mode !== 'click') return;
    const closed = lastMenuClosed();
    if (closed.owner === source.id && closed.part === source.part && closed.at >= surfacePressAt - 100) return;
    openSource(source);
  }

  /** With one menu open under a button or a title, moving onto the next opens that one: that is
   *  what makes a row of them, or a Menu Bar, a menu bar. */
  function handleSurfacePointerOver(event) {
    if (!event.target?.closest?.('[data-preview-role="menubar"]') && barHover.id) barHover = { id: '', part: '' };
    watchHoverMenu(event);
    const open = $scriptMenu;
    if (!open?.owner || event.target?.closest?.('.script-menu')) return;
    const source = menuSourceAt(event);
    if (!source?.hasMenu || sameSource(open, source) || !openSourceOf(open)) return;
    clearTimeout(hoverMenuTimer);
    openSource(source, { press: open.press === true && event.buttons === 1 });
  }

  /* Inside a Menu Bar the pointer goes from title to title without leaving the control, so nothing
   * says it entered one: the bar is watched while the pointer moves over it, and each title it
   * comes onto counts as entered. That lights the title, and does what entering a menu button does. */
  let barHover = $state({ id: '', part: '' });
  function handleSurfacePointerMove(event) {
    const el = event.target?.closest?.('[data-preview-role="menubar"]');
    if (!el) return;
    const id = el.getAttribute('data-control-id') ?? '';
    const part = sourceOf(controlById(id), barTitleAt(event))?.part ?? '';
    if (barHover.id === id && barHover.part === part) return;
    barHover = { id, part };
    handleSurfacePointerOver(event);
  }

  /* A title's key that its label cannot show (it shows Alt and one of its own letters, underlined)
   * is said by a tip under the title: when the pointer has rested on it, or the keyboard is on it,
   * and no menu is open. Drawn by the panel, in the colours its menus have, since a browser's own
   * tooltip comes in the browser's colours and never for the keyboard. */
  const BAR_TIP_AFTER = 450;
  let barTip = $state(null);   // { label, keys, left, top } in the panel's pixels
  let barTipTimer = 0;
  $effect(() => {
    const at = barLit.id ? barLit : barHover;
    const fromKeys = !!barLit.id;
    clearTimeout(barTipTimer);
    barTip = null;
    if ($scriptMenu || !at.id || !at.part || at.part === MENU_BAR_MORE) return undefined;
    const title = barTitles(barRows(controlById(at.id))).find((entry) => entry.id === at.part);
    if (!title?.shortcut || title.mnemonic >= 0) return undefined;
    barTipTimer = setTimeout(() => {
      const el = surfaceRef?.querySelector?.(`[data-control-id="${CSS.escape(at.id)}"] [data-menubar-item="${CSS.escape(at.part)}"]`);
      const box = el?.getBoundingClientRect?.();
      const whole = surfaceRef?.getBoundingClientRect?.();
      if (!box || !whole) return;
      const k = scale || 1;
      const below = (box.bottom - whole.top) / k + 5;
      barTip = {
        label: title.label, keys: title.shortcut,
        left: Math.max(4, (box.left - whole.left) / k),
        // Under the title, or over it at the foot of the panel.
        top: below + 24 > panel.height ? (box.top - whole.top) / k - 27 : below,
      };
    }, fromKeys ? 0 : BAR_TIP_AFTER);
    return () => clearTimeout(barTipTimer);
  });

  /* The keyboard on a menu button and on a Menu Bar. Enter, Space and Down open the menu with its
   * first row lit, which is what those keys do on a menu button anywhere; on a bar, Left and Right
   * first choose the title. They are taken on the way in, so the control does not also act on them. */
  function handleSurfaceMenuKey(event) {
    if ($scriptMenu || event.ctrlKey || event.metaKey || event.altKey || event.repeat) return;
    const el = event.target;
    if (!el?.matches?.('.canvas-control[data-control-id]')) return;
    const control = controlById(el.getAttribute('data-control-id'));
    if (!control || isDisabled(control)) return;
    const opening = event.key === 'Enter' || event.key === ' ' || event.key === 'ArrowDown';
    if (isMenuBar(control)) {
      const id = getControlId(control);
      const rows = barRows(control);
      const hidden = barHidden(control);
      const at = barLit.id === id ? barLit.part : '';
      let part = '';
      if (event.key === 'ArrowRight' || event.key === 'ArrowLeft') part = nextTitle(rows, at, event.key === 'ArrowLeft' ? -1 : 1, hidden);
      else if (event.key === 'Home') part = nextTitle(rows, '', 1, hidden);
      else if (event.key === 'End') part = nextTitle(rows, '', -1, hidden);
      else if (opening) part = at || nextTitle(rows, '', 1, hidden);
      else if (event.key === 'Escape' && at) { barLit = { id: '', part: '' }; event.preventDefault(); event.stopPropagation(); keyboardOn(control); return; }
      if (!part) return;
      event.preventDefault();
      event.stopPropagation();
      keyboardOn(control);
      if (opening) openBarMenu(control, part, { keyboard: true });
      else barLit = { id, part };
      return;
    }
    if (!opening || !isMenuButton(control)) return;
    event.preventDefault();
    event.stopPropagation();
    keyboardOn(control);
    openAuthoredMenu(control, { controlId: getControlId(control) }, { keyboard: true });
  }

  /* The keyboard is working this control, so Preview says so as a key on any other control does
   * (handleKeyDown): the ring, and Focused. A key a bar or a menu button takes on the way in never
   * reaches handleKeyDown, nor does one spent in the menu it opened; without this a bar the pointer
   * focused and the keys then worked was never Focused, and after Escape closed its menu the
   * keyboard was on it with nothing to say so until it was tabbed to again. */
  function keyboardOn(control) {
    if (!control || isDisabled(control)) return;
    if (getBehavior(control)?.focusable === false || getMouse(control)?.focusable === false) return;
    const controlId = getControlId(control);
    lastInputMode = 'keyboard';
    keyboardFocusControlId = controlId;
    inspectPreviewControl(controlId);
    if (!sessionFor(control)?.focused) patchControlSession(controlId, { focused: true });
  }

  /** A menu the keys closed has given the keyboard back to `element`: a bar or a menu button that
   * opened it has the keyboard now, however the menu was opened. */
  function menuKeyboardBack(element) {
    const control = controlById(element?.getAttribute?.('data-control-id') ?? '');
    if (control && (isMenuBar(control) || isMenuButton(control)) && document.activeElement === element) keyboardOn(control);
  }

  /** The keyboard has left a bar: no title is lit. */
  function handleSurfaceFocusOut(event) {
    if (barLit.id && event.target?.getAttribute?.('data-control-id') === barLit.id) barLit = { id: '', part: '' };
  }

  /** The menu buttons that make a bar with this one: those on its line, left to right. */
  function menuBarOf(owner) {
    const boxOf = (control) => {
      const el = surfaceRef?.querySelector?.(`[data-control-id="${CSS.escape(getControlId(control))}"]`);
      return el?.getBoundingClientRect?.() ?? null;
    };
    const mine = boxOf(owner);
    if (!mine) return [];
    return allControls
      .filter((control) => isMenuButton(control))
      .map((control) => ({ control, box: boxOf(control) }))
      .filter(({ box }) => box && box.width > 0 && box.top < mine.bottom && box.bottom > mine.top)
      .sort((a, b) => a.box.left - b.box.left)
      .map(({ control }) => control);
  }

  /** Left and Right at the top of a menu button's menu go to the next button of its bar. */
  function stepMenuBar(direction) {
    const owner = controlById($scriptMenu?.owner);
    if (isMenuBar(owner) && $scriptMenu.ownerPart) {
      // Along a Menu Bar: the next title's menu, or the title itself where it has none.
      const part = nextTitle(barRows(owner), $scriptMenu.ownerPart, direction, barHidden(owner));
      if (!part || part === $scriptMenu.ownerPart) return false;
      if (sourceOf(owner, part)?.hasMenu) return openBarMenu(owner, part, { keyboard: true });
      answerMenu(undefined, $scriptMenu.id);
      barLit = { id: getControlId(owner), part };
      return true;
    }
    if (!isMenuButton(owner)) return false;
    const bar = menuBarOf(owner);
    const at = bar.indexOf(owner);
    if (at < 0 || bar.length < 2) return false;
    const next = bar[(at + (direction < 0 ? -1 : 1) + bar.length) % bar.length];
    return openAuthoredMenu(next, { controlId: getControlId(next) }, { keyboard: true });
  }

  function handleSurfaceContextMenu(event) {
    // The script's own menu: a right-click on it is not a request for another.
    if (event.target?.closest?.('.script-menu')) { event.preventDefault(); return; }
    const el = event.target?.closest?.('[data-control-id]');
    const control = el ? controlById(el.getAttribute('data-control-id')) : null;
    const live = control && !isDisabled(control) ? control : null;
    const heard = !!live && scriptsHear('onContextMenu');
    // The control's own menu, or the panel's where the control has none. A script that hears the
    // right-click as well is still told, and a menu it opens takes the place of this one.
    const own = authoredMenuOn(live) === 'right-click' ? live
      : menuOpensOn(panel?.menu) === 'right-click' ? null : undefined;
    if (!heard && own === undefined) return;
    event.preventDefault();
    event.stopPropagation();
    if (!live) {
      const where = surfacePoint(event.clientX, event.clientY);
      noteMenuPointer(where.x, where.y);
      openAuthoredMenu(null, where);
      return;
    }
    const box = el.getBoundingClientRect();
    // From the keyboard there is no pointer: the browser reports no click (detail 0), and where it
    // says the event was is its own guess. The middle of the control is where the menu belongs.
    const keyboard = event.button !== 2 && event.detail === 0;
    const clientX = keyboard ? box.left + box.width / 2 : event.clientX;
    const clientY = keyboard ? box.top + box.height / 2 : event.clientY;
    const at = surfacePoint(clientX, clientY);
    noteMenuPointer(at.x, at.y);
    const openOwn = () => { if (own !== undefined) openAuthoredMenu(own, at, { keyboard }); };
    if (!heard) { openOwn(); return; }
    const s = scale || 1;
    // The script is asked first. A handler that returns true keeps the right-click, and one that
    // opens a menu of its own has answered it; otherwise the control's own menu opens.
    const asked = dispatchInteraction(getControlId(control), 'onContextMenu', {
      x: Math.round((clientX - box.left) / s),
      y: Math.round((clientY - box.top) / s),
      button: 2,
      modifiers: (event.shiftKey ? 1 : 0) | (event.ctrlKey ? 2 : 0) | (event.altKey ? 4 : 0) | (event.metaKey ? 8 : 0),
      keyboard,
    }, { answer: true });
    if (!asked) { openOwn(); return; }
    const menuBefore = $scriptMenu?.id ?? null;
    asked.then((kept) => { if (!kept && ($scriptMenu?.id ?? null) === menuBefore) openOwn(); }, openOwn);
  }

  /* --- Component events (design doc §45) ---------------------------------------
   *
   * The event catalogue was 24 events and not one of them came from a component. After §44 a
   * script could drive 302 component members and could not be told anything — a step firing, a
   * scene changing, a take finishing were all invisible, and the only way to notice was to poll a
   * read() on a timer.
   *
   * One raiser, so every family reports the same way and the "did it change" bookkeeping lives in
   * one place rather than eleven. dispatchInteraction is the same door the pointer events already
   * use: it resolves the control name, refuses to re-enter while handlers are running, and hands
   * back a promise the caller is free to drop.
   */
  const componentCycleCount = {};   // id -> loops since the panel opened
  const componentLastStage = {};    // id -> last stage reported, so a stage fires once
  const componentLastZone = {};     // id -> last meter zone reported
  const componentLastPreset = {};   // id -> last Constellation preset reported

  function componentTargetName(control) {
    return String(control?._children?.Core?.name ?? '');
  }

  /** Raise one component event. `target` is in the payload as well as on the envelope, because
   *  on("*", "step", …) is a legitimate subscription and the handler has to know which arp. */
  function raiseComponent(control, handler, payload) {
    dispatchInteraction(getControlId(control), handler,
      { target: componentTargetName(control), ...payload });
  }

  /** What a value source notices (a meter's band, an envelope's stage, a constellation's star) it
   *  notices while the preview is drawn: resolvedPreviewFor runs in the template. A dispatch writes
   *  state (the runtime's execution status, and whatever a handler sets), which Svelte refuses
   *  inside a derivation: state_unsafe_mutation stopped the drawing of a meter a route moved
   *  across a band. So those are raised once the drawing is done, in the order they were seen. */
  function afterDraw(raise) {
    queueMicrotask(raise);
  }

  /** Raise onCycle when a 0..1 phase has just wrapped. The tickers all advance phase with `% 1`,
   *  so a phase that went DOWN is a wrap — the same test each ticker already makes to decide
   *  whether to re-baseline. */
  function raiseComponentCycle(control, phase, previous) {
    if (!(phase < previous)) return;
    raiseComponentCycleNow(control);
  }

  /** The same event for a component that knows it wrapped rather than inferring it from a phase.
   *  The COUNT lives here either way — two counters for one component's laps would disagree the
   *  first time one of them missed a frame, and `onCycle` promises a count. */
  function raiseComponentCycleNow(control) {
    const id = getControlId(control);
    const count = (componentCycleCount[id] ?? 0) + 1;
    componentCycleCount[id] = count;
    raiseComponent(control, 'onCycle', { count });
  }

  /** Raise onStage when a component enters a stage it was not in. Fires once per change, and the
   *  first sighting only BASELINES: reporting "idle" on the frame a panel opens would tell a
   *  script the recorder had just stopped, which is not what opening a panel means. */
  function raiseComponentStage(control, stage) {
    const id = getControlId(control);
    const previous = componentLastStage[id];
    if (previous === stage) return;
    componentLastStage[id] = stage;
    if (previous === undefined) return;
    raiseComponent(control, 'onStage', { stage, previous });
  }

  function inspectPreviewControl(controlId = '') {
    if (!$panelPreviewDebugEnabled) return;
    setPreviewInspectedControlId(controlId);
  }

  function getBehavior(control) {
    return control?._children?.Behavior ?? null;
  }

  // The Mouse section rides alongside Behavior into every scrub built here, so
  // a drag-mode or sensitivity set in the Mouse tab reaches the core.
  function getMouse(control) {
    return control?._children?.Mouse ?? null;
  }

  // A knob/MIDI update replaces one session. Reading the whole $store here
  // invalidated every previewPropsFor, cloning and rebuilding the entire panel.
  // Cross-control displays still track every source they actually read.
  const previewSessionView = keyedStoreView(panelPreviewSessions);
  onDestroy(previewSessionView.destroy);
  // A running keyframe animation's pose (stores/keyframeOverlays.js), per control, so a frame of
  // one animation re-resolves one control and not the panel.
  const keyframeOverlayView = keyedStoreView(keyframeOverlays);
  onDestroy(keyframeOverlayView.destroy);
  // What a control's Demo is drawing (stores/demoShown.js), per control, for the Labels that show it.
  const demoShownView = keyedStoreView(demoShown);
  onDestroy(demoShownView.destroy);

  function sessionFor(control) {
    const controlId = getControlId(control);
    return previewSessionView.values.get(controlId) ?? createInteractionPreviewSession(control);
  }

  function resolvedPreviewFor(rawControl) {
    const session = sessionFor(rawControl);
    const baseOverrides = session?.enabled === false ? {} : session;
    // The keyframe pose rides in with the session: this surface resolves the control itself and
    // hands CanvasControl the result, so the overlay has to be applied here, not there.
    const keyframeOverlay = keyframeOverlayView.values.get(getControlId(rawControl)) ?? null;
    const posed = keyframeOverlay ? { ...(baseOverrides ?? {}), keyframeOverlay } : baseOverrides;
    // A component's value that takes it from a panel control (`valueSource`, a meter made into
    // layers that showed another control's value), read as the meter read its Value Source, before
    // its peak is held from it.
    const keyed = isCustomComponent(rawControl) ? withSourcedValues(rawControl, posed) : posed;
    // A component's held peaks (a meter made into layers: its clip lamp, a peak needle), kept as
    // a meter's are, below; the bindings read them as `channel.<name>.peak`.
    const customPeaks = componentPeaks(rawControl, keyed);
    const previewOverrides = customPeaks ? { ...(keyed ?? {}), customPeaks } : keyed;
    // Host automation of a field on the component's OWN section (an Arp's rate, a joystick's x)
    // lands here first, so every apply*ValueSource below and the renderer itself read the section
    // as they always do. It has to happen before the chain rather than inside it: several of those
    // functions read the ORIGINAL `control` rather than the resolved one, so an overlay applied
    // later would be visible to some of them and not others. See utils/sectionValueOverrides.js.
    // The control set's family patch comes first of all (models/controlSetFamilies.js): a set may
    // replace a State — a toggle with a lamp keeps its body when checked — and a state that was
    // already applied to the document's control is a state the set can no longer change. Tokens
    // are resolved later, in CanvasControl, as they are for every control.
    const control = applyDeviceSyncStatus(applySectionValues(resolveControlFamily(rawControl, panelControlSet, panelSetSources()), previewOverrides?.sectionValues));
    // shareUnchanged: what the resolution leaves as it was stays the control's own shared, frozen
    // objects (interactionRuntime.js, reshareUnchanged), not a copy each for as long as it is drawn;
    // the value sources below copy what they change.
    const resolved = applyKeyboardValueSource(control, resolveInteractiveControl(control, previewOverrides, { shareUnchanged: true }));
    // Last, each component's own motion that is on is told whether its Demo may play here (utils/motionSources.js:
    // `testSignals`, never in an exported plug-in), as ten functions here each used to tell one.
    return withMotionSources(control, applyLabelShowsSource(control, applySetlistValueSource(control, applyHarmoniserValueSource(control, applyRecorderValueSource(control, applyPhraseValueSource(control, applySplitZoneValueSource(control, applyTransportValueSource(control, applyPanicValueSource(control, applyDrumPadsValueSource(control, applyNoteRibbonValueSource(control, applyStepSequencerValueSource(control, applyArpValueSource(control, applyChordPadValueSource(control, applyConstraintValueSource(control, applyConstellationValueSource(control, applyKineticValueSource(control, applyTuringValueSource(control, applyTimbreValueSource(control, applyRouterValueSource(control, applyLooperValueSource(control, applyOrbitValueSource(control, applyMacroValueSource(control, applyRibbonValueSource(control, applyNumpadValueSource(control, applyCrossfaderValueSource(control, applyJoystickValueSource(control, applyCurveValueSource(control, applyMatrixValueSource(control, applyEnvelopeValueSource(control, applyMeterValueSource(control, applyPixelValueSource(control, applyLcdValueSource(control, resolved)))))))))))))))))))))))))))))))), testSignals);
  }

  // A Label that shows something of a control (utils/labelShows.js): its words, from that control's
  // live value as this surface resolves it, written into its text before it is drawn.
  function applyLabelShowsSource(control, resolved) {
    const shows = labelShows(control);
    if (!shows) return resolved;
    const base = resolved?.control ?? control;
    const text = base?._children?.Text;
    if (!text) return resolved;
    const source = controlById(labelSourceId(control));
    // The control it shows is not on the panel: its own words, as on the canvas.
    if (!source) return resolved;
    // The source as this surface draws it (a meter's live reading); a Label that itself shows
    // something is read as it stands, so two Labels showing each other cannot go round for ever.
    const drawnSource = !labelShows(source) ? (resolvedPreviewFor(source)?.control ?? source) : source;
    // While the control's Demo moves it (stores/demoShown.js), its Labels say and show what is drawn.
    const live = withDemoShown(drawnSource, demoShownView.values.get(getControlId(source)));
    const content = shownText(live, shows, sessionFor(source));
    // A crossfader's A and B Labels, lit by its gains (utils/labelText.js shownLight).
    const light = shownLight(live, shows);
    const transform = base._children?.Transform;
    const lit = light !== null && transform ? { Transform: { ...transform, opacity: Number(transform.opacity ?? 1) * light } } : null;
    // Which text it is, for a text swap's "when the value arrives" (utils/textEffects.js).
    const as = shownAs(shows, sessionFor(source));
    return { ...resolved, control: { ...base, _children: { ...base._children, ...lit, Text: { ...text, content, shownAs: as } } } };
  }
  // A crossfader or a wheel as its Demo draws it: the Demo's value in place of its own.
  function withDemoShown(source, shown) {
    if (typeof shown !== 'number') return source;
    const kids = source?._children ?? {};
    if (kids.Crossfader) return { ...source, _children: { ...kids, Crossfader: { ...kids.Crossfader, __mix: shown } } };
    if (kids.Ribbon) return { ...source, _children: { ...kids, Ribbon: { ...kids.Ribbon, __value: shown } } };
    return source;
  }

  function applyDeviceSyncStatus(control) {
    if (hasPatternEditing(control)) {
      const next = deepClone(control);
      next._children.Designer.patternEditingState = customSessionValues(control).__arpEditState ?? {};
      return next;
    }
    const config = control?._children?.Designer?.deviceSyncFeedback;
    if (config?.kind !== 'gaiaArpeggio') return control;
    const grid = allControls.find(c => c._children?.Core?.name === config.gridName);
    if (!grid) return control;
    const role = grid._children?.DeviceBindings?.bindings?.find(b => b.parameterId === layoutFor(grid).endStep)?.deviceRole;
    const status = gaiaSyncStatus({ grid, values: customSessionValues(grid), feedback: $deviceSyncFeedback?.[role],
      mapping: $deviceRoleMappings?.[role], destinations: $midiDestinations, inputs: $midiInputs, capabilities: $deviceTransportCapabilities });
    const next = deepClone(control);
    next._children.Core.description = status.detail;
    next._children.Core.tooltip = status.detail;
    const text = next._children.Parts._children.feedback._children.Text;
    text.content = `● ${status.text}`;
    text._children.Fill.colour = status.colour;
    return next;
  }

  // The current numeric value + range of a value-producing control (slider,
  // knob, range spinner, number) from its live preview session.
  function lcdSourceValueRange(src) {
    const custom = customLcdInfo(src, customSessionValues(src));
    if (custom) return { value: custom.value, min: custom.min, max: custom.max };
    const behavior = getBehavior(src);
    if (!isRangeBehavior(behavior)) return null;
    const value = isSliderControl(src)
      ? currentSliderRoleValue(src, currentSliderActiveHandle(src))
      : currentRangeValue(src);
    return { value, min: getRangeMin(behavior), max: getRangeMax(behavior) };
  }

  function lcdRangeForSource(srcId) {
    const id = String(srcId ?? '');
    if (!id) return null;
    const src = controlById(id);
    if (!src) return null;
    const range = lcdSourceValueRange(src);
    return range && range.value !== undefined ? range : null;
  }

  /**
   * Live info for a '@param:...' zone source: the profile's parameter definition, plus whatever
   * the device's live state says it is set to.
   *
   * Read through the stores rather than through a bound control, which is the whole point — a zone
   * naming a parameter needs no proxy control, and works whether or not one happens to exist.
   * Missing profile, missing mapping or an unknown id all answer null, so the zone paints nothing
   * and whatever sits under it survives; an invented value would be worse than a blank.
   */
  function lcdParamInfo(sourceId) {
    const parsed = parseParamSource(sourceId, DEFAULT_DEVICE_ROLE);
    if (!parsed) return null;
    const profileId = String($deviceRoleMappings?.[parsed.role]?.profileId ?? '');
    if (!profileId) return null;
    const parameters = $profileParameters?.[profileId];
    if (!Array.isArray(parameters)) return null;
    const parameter = parameters.find((entry) => String(entry?.id ?? '') === parsed.parameterId);
    if (!parameter) return null;
    return parameterInfo(parameter, $deviceParameterValues?.[parsed.role]?.[parsed.parameterId]);
  }

  /**
   * What one source id currently reads as — the single resolver for every kind of zone source.
   *
   * "@active"/"@active#kind" resolve to the most recently touched control (restricted to this
   * display's activeScope and to the kind filter); '@state:' reads the display's own record; a
   * '@param:' source resolves through the profile and the device's live state; anything else is
   * still a control id, resolved as it always was.
   *
   * It is a function rather than three inline branches because TWO callers need it and they must
   * not disagree: the live map composition paints from, and the hit test that decides whether a
   * zone painted anything at all. When only composition knew how to resolve a source, a zone that
   * drew nothing still swallowed presses aimed at the soft key showing through underneath it.
   */
  function lcdLiveInfoFor(control, display, id) {
    if (isParamSource(id)) return lcdParamInfo(id);
    if (isStateSource(id)) {
      const activeLayoutId = control?._children?.Core?.controlType === 'PixelDisplay'
        ? resolvePixelActiveLayoutId(control) : resolveLcdActiveLayoutId(control);
      const layout = findLayout(display?.layouts, activeLayoutId);
      const key = stateKeyOf(id);
      return key ? stateInfo(lcdStateFor(control)[key], layout?.cursorMax) : null;
    }
    const resolvedId = isActiveSource(id) ? lcdResolveActive(id, display) : id;
    const src = resolvedId ? controlById(resolvedId) : null;
    return src ? lcdSourceInfo(src) : null;
  }

  // Rich live info about a source control for the zones engine: value/range, its
  // name, an On/Off or choice text, and a selector key for page switching.
  function lcdSourceInfo(src) {
    if (!src) return null;
    if (src._children?.Designer?.deviceSyncFeedback?.kind === 'gaiaArpeggio') {
      const resolved = applyDeviceSyncStatus(src);
      return { present: true, text: resolved._children.Parts._children.feedback._children.Text.content.replace(/^\u25CF /, '') };
    }
    const custom = customLcdInfo(src, customSessionValues(src));
    if (custom) return custom;
    const behavior = getBehavior(src);
    const session = sessionFor(src);
    const info = {
      present: true,
      name: String(src?._children?.Core?.name ?? ''),
      value: 0, min: 0, max: 127, text: '', on: false, selector: '',
    };
    // 'address' show-kind: the device parameter this control is bound to (if
    // any), so the panel can print e.g. a CC/NRPN address instead of "----".
    const bind = (src?._children?.DeviceBindings?.bindings ?? []).find((b) => b?.parameterId);
    if (bind) info.address = String(bind.parameterId);
    if (isRangeBehavior(behavior)) {
      const range = lcdSourceValueRange(src);
      if (range) { info.value = range.value; info.min = range.min; info.max = range.max; info.selector = String(range.value); }
    }
    const family = String(behavior?.family ?? '').trim().toLowerCase();
    const buttonType = String(behavior?.buttonType ?? '').trim().toLowerCase();
    if (String(src?._children?.Core?.controlType ?? '') === 'Label') {
      // A label's editable text is its Text.content.
      info.text = String(src?._children?.Text?.content ?? '');
    } else if (isComboboxControl(src) || buttonType === 'radio' || buttonType === 'cyclic') {
      // Multi-choice: the selector is the internal value; the text is the option's
      // human label (so the screen shows "Bright", not "option_2").
      const choice = session?.valueOverrideEnabled === true
        ? session.valueOverride
        : (isComboboxControl(src) ? currentComboboxValue(src) : behavior?.defaultValue);
      info.selector = String(choice ?? '');
      const row = getValueRows(src).find((r) => String(rowValue(r)) === String(choice ?? ''));
      info.text = String(row?.displayText ?? choice ?? '');
    } else if (family === 'select' || String(behavior?.valueType ?? '') === 'bool') {
      info.on = previewSwitchOn(behavior, session);
      info.text = info.on ? 'On' : 'Off';
      info.value = info.on ? 1 : 0; info.min = 0; info.max = 1;
      info.selector = info.on ? '1' : '0';
    } else if (family === 'trigger') {
      // Momentary / action buttons have no stored value: read the live pressed
      // (or executed) state so the display shows 1/On while held, 0/Off at rest.
      info.on = session?.pressed === true || session?.executed === true;
      info.text = info.on ? 'On' : 'Off';
      info.value = info.on ? 1 : 0; info.min = 0; info.max = 1;
      info.selector = info.on ? '1' : '0';
    }
    return formatLcdInfo(info, src._children.Designer?.lcdReadout);
  }

  // --- On-screen editing (an edit zone writes back to its target) ---
  // Edit targets: '@edit' (the display's own text), a Label (its Text.content) —
  // both free-text with a caret — or a Combobox/Radio/Cyclic, which becomes a
  // choice cycler (no caret; wheel/arrows change the selected option).
  let lcdEdit = $state({ id: '', zoneId: '', sourceId: '', kind: '', caret: 0, original: '', active: false });
  // The soft key currently flashing, as a REGION rather than a zone id: { id, row, c0, c1 },
  // 0-based. See lcdFlashPress for why it is a region, and why it is timed.
  let lcdPress = $state({ id: '', row: -1, c0: 0, c1: 0 });
  let lcdPressTimer = 0;

  // Per-display state the layouts can read and the soft keys can move: { [controlId]: { cursor } }.
  // Transient like everything else here — a menu's selection is where you are, not what the panel
  // is, so it belongs beside lcdEdit rather than in the document.
  let lcdDisplayState = $state({});

  // Auto-return timers, one per display: { [controlId]: timer }. Plain object rather than $state —
  // nothing renders from it, and making it reactive would re-derive every display on every tick.
  const lcdLayoutTimers = {};

  // Which layout a soft key has navigated each display to: { [controlId]: layoutId }.
  // TRANSIENT, exactly like lcdEdit above it — a press is a performance action, not an edit to the
  // panel document, so it must not reach the store and must not survive leaving preview.
  let lcdPressedLayout = $state({});

  // The layout each display shows, and showing another, for scripts (stores/displayLayouts.js):
  // text() and clear() with no layout act on the layout on screen, and layout() shows one as a soft
  // key does, timeout and all. A Pixel Display has no soft keys; a script's layout() is kept in the
  // same map and wins over its selector the same way.
  onDestroy(provideDisplayLayouts({
    showing: (id) => {
      const control = controlById(id);
      if (!control) return '';
      return String(control?._children?.Core?.controlType ?? '') === 'PixelDisplay'
        ? resolvePixelActiveLayoutId(control) : resolveLcdActiveLayoutId(control);
    },
    show: (id, layoutId) => {
      const control = controlById(id);
      if (!control) return;
      lcdPressedLayout = { ...lcdPressedLayout, [id]: String(layoutId ?? '') };
      lcdScheduleLayoutTimeout(control, String(layoutId ?? ''));
    },
  }));

  function lcdDisplayOf(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'LcdDisplay'
      ? (control?._children?.Display ?? null) : null;
  }
  // The editable section for either display type (@edit target + edit options
  // live here). name is the section key for updateControlProperty writes.
  function editSectionOf(control) {
    const type = String(control?._children?.Core?.controlType ?? '');
    if (type === 'LcdDisplay') return { type, section: control?._children?.Display ?? null, name: 'Display' };
    if (type === 'PixelDisplay') return { type, section: control?._children?.Pixel ?? null, name: 'Pixel' };
    return { type: '', section: null, name: '' };
  }
  function lcdSourceControl(sourceId) {
    return controlById(sourceId);
  }
  // What kind of edit a zone source supports: 'text' | 'choice' | 'none'.
  function lcdEditKindOf(sourceId) {
    const sid = String(sourceId ?? '');
    if (sid === '@edit') return 'text';
    const src = lcdSourceControl(sid);
    if (!src) return 'none';
    // A Label is only editable from the screen when its Text.editable flag is on.
    if (String(src?._children?.Core?.controlType ?? '') === 'Label') {
      return src?._children?.Text?.editable === true ? 'text' : 'none';
    }
    const bt = String(getBehavior(src)?.buttonType ?? '').trim().toLowerCase();
    if (isComboboxControl(src) || bt === 'radio' || bt === 'cyclic') return 'choice';
    return 'none';
  }
  function lcdEditOpts(section) {
    return { charset: String(section?.editCharset ?? 'upper'), maxLength: Math.max(0, Math.round(numberOr(section?.editMaxLength, 16))) };
  }
  // All editable "edit" zones on the active layout (text/choice targets), in order.
  function lcdEditZones(control) {
    const display = lcdDisplayOf(control);
    if (!display || !Array.isArray(display.layouts) || !display.layouts.length) return [];
    const layout = findLayout(display.layouts, resolveLcdActiveLayoutId(control));
    const out = [];
    for (const z of (layout?.zones ?? [])) {
      if (String(z?.show ?? '') !== 'edit' || z?.visible === false) continue;
      const kind = lcdEditKindOf(z?.sourceId);
      if (kind !== 'none') out.push({ zone: z, sourceId: String(z?.sourceId ?? ''), kind });
    }
    return out;
  }

  // --- PixelDisplay edit targets (pixel-positioned 'edit' elements) ---
  function pixelDisplayOf(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'PixelDisplay'
      ? (control?._children?.Pixel ?? null) : null;
  }
  // The elements the renderer is currently showing: the active layout's, else
  // the flat list (mirrors PixelDisplayRenderer).
  function pixelActiveElements(control) {
    const pixel = pixelDisplayOf(control);
    if (!pixel) return [];
    const layouts = Array.isArray(pixel.layouts) ? pixel.layouts : [];
    if (layouts.length) {
      const layout = findLayout(layouts, resolvePixelActiveLayoutId(control));
      return Array.isArray(layout?.elements) ? layout.elements : [];
    }
    return Array.isArray(pixel.elements) ? pixel.elements : [];
  }
  // Editable 'edit' elements on the active layout, in order.
  function pixelEditElements(control) {
    const out = [];
    for (const el of pixelActiveElements(control)) {
      if (String(el?.kind ?? '') !== 'edit' || el?.visible === false) continue;
      const kind = lcdEditKindOf(el?.sourceId);
      if (kind !== 'none') out.push({ element: el, id: String(el?.id ?? ''), sourceId: String(el?.sourceId ?? ''), kind });
    }
    return out;
  }
  // Text-layout params for a pixel element's rendered string (grid px), so the
  // caret lands between characters exactly as the renderer draws them. The
  // rendered line is prefix + editText + suffix; alignment uses the full
  // rendered width, and the caret is offset past the prefix.
  function pixelTextLayout(control, element, sourceId) {
    const elX = Math.round(numberOr(element?.x, 0));
    const boxW = Math.max(0, Math.round(numberOr(element?.w, 0)));
    const customFont = pixelDisplayOf(control)?.customFont;
    const { height: rowH } = pixelTextMetrics(element, customFont);
    const prefixLen = String(element?.prefix ?? '').length;
    const editText = lcdEditText(control, sourceId);
    const len = editText.length;
    const rendered = `${element?.prefix ?? ''}${editText}${element?.suffix ?? ''}`;
    const renderedLen = rendered.length;
    const textW = pixelTextWidth(rendered, element, customFont);
    let startX = elX;
    if (boxW > 0) {
      const align = String(element?.align ?? 'left');
      if (align === 'center') startX = elX + Math.round((boxW - textW) / 2);
      else if (align === 'right') startX = elX + boxW - textW;
    }
    return { startX, rendered, element, customFont, len, prefixLen, renderedLen, textW, elY: Math.round(numberOr(element?.y, 0)), rowH };
  }
  // Element bounds (grid px) → is a control-local click inside it?
  function pixelElementContainsPoint(control, element, pt) {
    const pixel = pixelDisplayOf(control);
    const transform = control?._children?.Transform ?? {};
    const width = numberOr(transform.width, 0);
    const height = numberOr(transform.height, 0);
    if (!pixel || !pt || width <= 0 || height <= 0) return false;
    const padding = Math.max(0, numberOr(pixel.padding, 8));
    const pixW = Math.max(1, Math.round(numberOr(pixel.pixelsW, 128)));
    const pixH = Math.max(1, Math.round(numberOr(pixel.pixelsH, 64)));
    const sx = Math.max(1e-6, (width - padding * 2) / pixW);
    const sy = Math.max(1e-6, (height - padding * 2) / pixH);
    const gx = (pt.x - padding) / sx;
    const gy = (pt.y - padding) / sy;
    const lay = pixelTextLayout(control, element, String(element?.sourceId ?? ''));
    const w = Math.max(1, Math.round(numberOr(element?.w, 0)) || lay.textW);
    const x0 = Math.round(numberOr(element?.x, 0));
    return gx >= x0 - 1 && gx <= x0 + w + 1 && gy >= lay.elY - 1 && gy <= lay.elY + lay.rowH + 1;
  }
  // Caret index from a click on a pixel edit element.
  function pixelCaretFromPoint(control, element, pt) {
    const pixel = pixelDisplayOf(control);
    const transform = control?._children?.Transform ?? {};
    const width = numberOr(transform.width, 0);
    const padding = Math.max(0, numberOr(pixel?.padding, 8));
    const pixW = Math.max(1, Math.round(numberOr(pixel?.pixelsW, 128)));
    const sx = Math.max(1e-6, (width - padding * 2) / pixW);
    const lay = pixelTextLayout(control, element, String(element?.sourceId ?? ''));
    const gx = (pt.x - padding) / sx;
    // Clicked rendered-column → subtract the prefix to get a caret into editText.
    const caret = pixelCharIndexAt(lay.rendered, gx - lay.startX, lay.element, lay.customFont) - lay.prefixLen;
    return Math.max(0, Math.min(lay.len, caret));
  }

  // Unified edit targets for whichever display type this control is.
  function screenEditTargets(control) {
    const type = String(control?._children?.Core?.controlType ?? '');
    if (type === 'LcdDisplay') return lcdEditZones(control).map((t) => ({ ...t, id: String(t.zone?.id ?? '') }));
    if (type === 'PixelDisplay') return pixelEditElements(control);
    return [];
  }

  // Map a click point (control-local px) to a character cell {row, col},
  // mirroring the renderer's geometry (padding, cols/rows, char/line gaps).
  function lcdCellFromPoint(control, pt) {
    const display = lcdDisplayOf(control);
    const transform = control?._children?.Transform ?? {};
    const width = numberOr(transform.width, 0);
    const height = numberOr(transform.height, 0);
    if (!display || !pt || width <= 0 || height <= 0) return null;
    const padding = Math.max(0, numberOr(display.padding, 10));
    const cols = Math.max(1, Math.round(numberOr(display.cols, 16)));
    const rows = Math.max(1, Math.round(numberOr(display.rows, 2)));
    const charSpacing = Math.max(0, numberOr(display.charSpacing, 1));
    const lineSpacing = Math.max(0, numberOr(display.lineSpacing, 3));
    const cellW = Math.max(1, (Math.max(1, width - padding * 2) - (cols - 1) * charSpacing) / cols);
    const cellH = Math.max(1, (Math.max(1, height - padding * 2) - (rows - 1) * lineSpacing) / rows);
    return {
      col: Math.floor((pt.x - padding) / (cellW + charSpacing)),
      row: Math.floor((pt.y - padding) / (cellH + lineSpacing)),
    };
  }

  function lcdZoneContainsCell(zone, cell, cols) {
    if (!cell) return false;
    const zoneRow = Math.round(numberOr(zone?.row, 1)) - 1;
    const c0 = Math.round(numberOr(zone?.colStart, 1)) - 1;
    const c1 = Math.round(numberOr(zone?.colEnd, cols)) - 1;
    return cell.row === zoneRow && cell.col >= c0 && cell.col <= c1;
  }

  // Caret index for a click cell inside a zone; outside -> end of text. Mirrors
  // fitToRegion's alignment padding + the prefix so the caret lands on the same
  // character the renderer drew under the click.
  function lcdCaretFromCell(zone, cell, cols, textLen) {
    if (!cell) return textLen;
    const c0 = Math.round(numberOr(zone?.colStart, 1)) - 1;
    const c1 = Math.max(c0, Math.round(numberOr(zone?.colEnd, cols)) - 1);
    if (!lcdZoneContainsCell(zone, cell, cols)) return textLen;
    const width = c1 - c0 + 1;
    const prefixLen = String(zone?.prefix ?? '').length;
    const suffixLen = String(zone?.suffix ?? '').length;
    const startOff = regionStartOffset(width, prefixLen + textLen + suffixLen, zone?.align);
    return Math.max(0, Math.min(textLen, cell.col - c0 - startOff - prefixLen));
  }

  // Arm an edit target: text kinds remember the original for Esc-cancel.
  function lcdArmEdit(control, target, caret) {
    lcdEdit = {
      id: getControlId(control),
      zoneId: String(target.id ?? target.zone?.id ?? ''),
      sourceId: target.sourceId,
      kind: target.kind,
      caret,
      original: target.kind === 'text' ? lcdEditText(control, target.sourceId) : '',
      active: true,
    };
  }
  const LCD_EDIT_IDLE = { id: '', zoneId: '', sourceId: '', kind: '', caret: 0, original: '', active: false };

  /** The pressable zone under a pointer position on an LcdDisplay, or null. */
  function lcdPressTargetFor(control, local) {
    if (String(control?._children?.Core?.controlType ?? '') !== 'LcdDisplay') return null;
    const display = lcdDisplayOf(control);
    if (!display || !Array.isArray(display.layouts) || !display.layouts.length) return null;
    const layout = findLayout(display.layouts, resolveLcdActiveLayoutId(control));
    if (!layout) return null;
    const cols = Math.max(1, Math.round(numberOr(display.cols, 16)));
    return pressTargetAt(layout.zones ?? [], lcdCellFromPoint(control, local), cols,
      lcdStateFor(control), (id) => lcdLiveInfoFor(control, display, id));
  }

  /**
   * Perform a soft key's action. Returns true when the press was consumed.
   *
   * Two actions, and both are deliberately things a performer does mid-song rather than things an
   * author does once: navigate to another page, or move a control. Anything structural belongs in
   * the inspector, which is the same line componentVerbs.js draws for script verbs.
   */
  /**
   * Light a soft key for long enough to be seen.
   *
   * A FLASH, NOT A HELD STATE, and that is a decision rather than a shortcut. Holding the
   * highlight until pointer-up reads better in principle and gets STUCK in practice: press a key,
   * drag off the display, release, and the pointer-up never arrives at this control — leaving a
   * key lit with nothing to turn it off. A soft key fires on press and is momentary, so the
   * feedback is momentary too, on its own timer, and cannot outlive itself.
   *
   * 140ms because a click can be shorter than a frame at 60Hz: tying the flash to the real press
   * duration would make a fast click produce no visible feedback at all.
   *
   * A REGION, NOT A ZONE ID, and that one is not a preference either. A `{ layout }` press changes
   * the page, so by the time anything paints, the zone that was pressed belongs to the layout the
   * screen has just LEFT — looking it up by id in the now-active layout finds nothing and the key
   * never lights. (Measured: zero inverted cells.) Freezing the row and column span at press time
   * lights the place the finger was, over whatever page arrives, which is what a hardware soft key
   * does: the feedback is positional, and soft-key rows sit in the same place across pages.
   */
  function lcdFlashPress(control, zone) {
    if (lcdPressTimer) clearTimeout(lcdPressTimer);
    const cols = Math.max(1, Math.round(numberOr(lcdDisplayOf(control)?.cols, 16)));
    const row = Math.max(0, Math.round(numberOr(zone?.row, 1)) - 1);
    const c0 = Math.max(0, Math.min(cols - 1, Math.round(numberOr(zone?.colStart, 1)) - 1));
    const c1 = Math.max(c0, Math.min(cols - 1, Math.round(numberOr(zone?.colEnd, cols)) - 1));
    lcdPress = { id: getControlId(control), row, c0, c1 };
    lcdPressTimer = setTimeout(() => {
      lcdPress = { id: '', row: -1, c0: 0, c1: 0 };
      lcdPressTimer = 0;
    }, 140);
  }

  /**
   * Start (or restart) a navigated layout's auto-return.
   *
   * Only a layout reached BY PRESS gets a timer. Timing out of a layout the selector chose would
   * fight the selector, which would just choose it again on the next frame — a screen that flickers
   * rather than one that returns.
   *
   * It does not chain: the layout you land on does not start a timer of its own. Two pages whose
   * timeouts point at each other would otherwise ping-pong forever on an idle panel, and a menu
   * that returns you once is the behaviour anyone actually wants.
   */
  function lcdScheduleLayoutTimeout(control, layoutId) {
    const controlId = getControlId(control);
    if (lcdLayoutTimers[controlId]) clearTimeout(lcdLayoutTimers[controlId]);
    delete lcdLayoutTimers[controlId];

    const display = lcdDisplayOf(control);
    const spec = layoutTimeout(findLayout(display?.layouts, layoutId));
    if (!spec) return;

    lcdLayoutTimers[controlId] = setTimeout(() => {
      delete lcdLayoutTimers[controlId];
      const back = spec.to && (display?.layouts ?? []).some((l) => String(l?.id ?? '') === spec.to)
        ? spec.to : '';
      if (back) {
        lcdPressedLayout = { ...lcdPressedLayout, [controlId]: back };
      } else {
        // Stop overriding entirely, so the selector or the page default answers again.
        const { [controlId]: _gone, ...rest } = lcdPressedLayout;
        lcdPressedLayout = rest;
      }
    }, spec.ms);
  }

  /**
   * The display's state as the ACTIVE LAYOUT sees it.
   *
   * The cursor belongs to the display and the bound belongs to the layout, so a page change can
   * leave the selection past the new page's last item — and a marker zone that exists for no index
   * the page has draws nothing at all, which reads as a menu with no selection rather than as a
   * number out of range. Folding it here rather than on arrival covers the selector and the
   * timeout too, which change the layout without any press to hang a clamp on.
   */
  function lcdStateFor(control) {
    const held = lcdDisplayState[getControlId(control)];
    if (!held) return {};
    const display = lcdDisplayOf(control);
    const layout = findLayout(display?.layouts, resolveLcdActiveLayoutId(control));
    const max = Math.max(0, Math.round(numberOr(layout?.cursorMax, 0)));
    const cursor = Math.round(numberOr(held.cursor, 0));
    return cursor > max ? { ...held, cursor: max } : held;
  }

  /**
   * Auto-return counts from the LAST INTERACTION, not from arrival.
   *
   * The timer used to start only on the press that navigated, so moving the cursor near the
   * deadline could be answered by the page leaving under your finger a moment later. The state
   * diagram this was built from says "5s idle", and idle means idle — every press that the page
   * consumed is activity.
   *
   * Only a layout REACHED BY A PRESS restarts, which is the same rule that decides whether the
   * timer runs at all: restarting on a selector-chosen layout would start a timer the selector
   * would immediately fight.
   */
  function lcdRestartLayoutTimeout(control) {
    const controlId = getControlId(control);
    if (!lcdPressedLayout[controlId] || !lcdLayoutTimers[controlId]) return;
    lcdScheduleLayoutTimeout(control, lcdPressedLayout[controlId]);
  }

  function lcdPerformPress(control, zone) {
    const controlId = getControlId(control);
    const press = zone?.press ?? {};

    const layoutId = String(press.layout ?? '');
    if (layoutId) {
      const display = lcdDisplayOf(control);
      // An unknown layout id is a no-op rather than a blank screen: the same ruling the enum verbs
      // make, and for the same reason — a typo that changes nothing is debuggable.
      if (!(display?.layouts ?? []).some((l) => String(l?.id ?? '') === layoutId)) return false;
      lcdPressedLayout = { ...lcdPressedLayout, [controlId]: layoutId };
      lcdScheduleLayoutTimeout(control, layoutId);
      lcdFlashPress(control, zone);
      return true;
    }

    // Move the selection. The range is the ACTIVE LAYOUT's, because how many items a page has is a
    // property of that page — a two-item menu and a six-item one are different layouts.
    if (press.cursor !== undefined && press.cursor !== null) {
      const display = lcdDisplayOf(control);
      const layout = findLayout(display?.layouts, resolveLcdActiveLayoutId(control));
      const max = numberOr(layout?.cursorMax, 0);
      if (max <= 0) return false;
      const now = numberOr(lcdStateFor(control).cursor, 0);
      const next = moveCursor(now, press.cursor, max);
      lcdDisplayState = {
        ...lcdDisplayState,
        [controlId]: { ...(lcdDisplayState[controlId] ?? {}), cursor: next },
      };
      lcdRestartLayoutTimeout(control);
      lcdFlashPress(control, zone);
      return true;
    }

    const setName = String(press.set ?? '');
    if (setName) {
      // Addressed the way a script addresses a control — by NAME, falling back to an id — because
      // a panel author typing into the inspector has the name in front of them and not the id.
      const target = allControls.find((c) => String(c?._children?.Core?.name ?? '') === setName)
        ?? controlById(setName);
      if (!target) return false;
      const behavior = getBehavior(target);
      if (!isRangeBehavior(behavior)) return false;
      const value = snapRangeValue(behavior, numberOr(press.to, getRangeMin(behavior)));
      // THROUGH patchControlSession, NOT updatePanelPreviewSession. The two differ by one line —
      // `emitDeviceBindingsForPatch` — and that line is the difference between moving a number on
      // screen and sending the parameter to the instrument. Writing the session directly made the
      // soft key look like it worked while the device never heard it, which is the worst shape a
      // bug can take on a control surface.
      patchControlSession(getControlId(target), { valueOverrideEnabled: true, valueOverride: value });
      lcdRestartLayoutTimeout(control);
      lcdFlashPress(control, zone);
      return true;
    }
    return false;
  }

  // Text edit target read/write: '@edit' -> the display's own editText
  // (Display.editText or Pixel.editText), else a Label's content.
  function lcdEditText(control, sourceId) {
    if (String(sourceId) === '@edit') return String(editSectionOf(control).section?.editText ?? '');
    return String(lcdSourceControl(sourceId)?._children?.Text?.content ?? '');
  }
  function lcdWriteEditText(control, sourceId, text) {
    if (String(sourceId) === '@edit') {
      const id = getControlId(control);
      const { name } = editSectionOf(control);
      if (id && name) updateControlProperty(id, `${name}.editText`, text);
      return;
    }
    const sid = getControlId(lcdSourceControl(sourceId));
    if (sid) updateControlProperty(sid, 'Text.content', text);
  }
  // Apply a text op to the active target, persist it, and move the caret.
  function lcdApplyEdit(control, opName, arg) {
    const { section } = editSectionOf(control);
    const id = getControlId(control);
    if (!section || !id || !lcdEdit.active) return;
    const opts = lcdEditOpts(section);
    const cur = lcdEditText(control, lcdEdit.sourceId);
    // Leave the EXISTING text untouched (no charset normalisation — that would
    // eat e.g. lowercase letters under the 'upper' set); the charset/maxLength
    // constrain only new input via insert/cycle.
    const buf = textEdit.clampCaret({ text: cur, caret: lcdEdit.caret });
    let next;
    switch (opName) {
      case 'insert': {
        // 'upper' has no lowercase, so auto-uppercase typed letters.
        const ch = opts.charset === 'upper' && typeof arg === 'string' ? arg.toUpperCase() : arg;
        next = textEdit.insert(buf, ch, opts);
        break;
      }
      case 'backspace': next = textEdit.backspace(buf); break;
      case 'delete': next = textEdit.deleteForward(buf); break;
      case 'left': next = textEdit.moveCaret(buf, -1); break;
      case 'right': next = textEdit.moveCaret(buf, 1); break;
      case 'home': next = textEdit.caretHome(buf); break;
      case 'end': next = textEdit.caretEnd(buf); break;
      case 'cycle': next = textEdit.cycleChar(buf, arg, opts); break;
      default: return;
    }
    if (next.text !== cur) lcdWriteEditText(control, lcdEdit.sourceId, next.text);
    lcdEdit = { ...lcdEdit, id, caret: next.caret, active: true };
  }

  // Choice cycler: move the bound combobox/radio/cyclic to the prev/next option.
  function lcdCurrentChoice(src) {
    const session = sessionFor(src);
    if (session?.valueOverrideEnabled === true) return session.valueOverride;
    if (isComboboxControl(src)) return currentComboboxValue(src);
    return getBehavior(src)?.defaultValue ?? getValueRows(src)[0]?.internalValue ?? getValueRows(src)[0]?.id ?? '';
  }
  function lcdCycleChoice(control, sourceId, delta) {
    const src = lcdSourceControl(sourceId);
    if (!src) return;
    const rows = getValueRows(src).filter((r) => r?.enabled !== false);
    if (!rows.length) return;
    const cur = String(lcdCurrentChoice(src));
    let idx = rows.findIndex((r) => String(rowValue(r)) === cur);
    if (idx < 0) idx = 0;
    const nextIdx = ((idx + Math.sign(delta || 1)) % rows.length + rows.length) % rows.length;
    selectComboboxRow(src, rows[nextIdx]);
    lcdEdit = { ...lcdEdit, id: getControlId(control), sourceId, kind: 'choice', active: true };
  }

  // The layout active in the editor preview (design layout as the resting default,
  // overridden by a live selector value or an overlay). Shared with the renderer feed.
  function resolveLcdActiveLayoutId(control) {
    const display = lcdDisplayOf(control);
    if (!display || !Array.isArray(display.layouts) || !display.layouts.length) return '';
    const pages = display.pages ?? {};
    const selSrc = pages.selectorSourceId ? lcdSourceControl(pages.selectorSourceId) : null;
    const selInfo = selSrc ? lcdSourceInfo(selSrc) : null;
    const selectorValue = selInfo ? selInfo.selector : undefined;
    const activeOverlayLayoutId = resolveActiveOverlayLayout(display);
    // The inspector's transient design-layout selection (in-memory store, never
    // persisted) acts as the resting default while previewing from the editor.
    const designId = String(get(lcdDesignLayoutIds)[getControlId(control)] ?? '');
    const hasDesign = designId && display.layouts.some((l) => String(l?.id ?? '') === designId);
    let effPages = hasDesign ? { ...pages, defaultLayoutId: designId } : pages;
    // A soft key beats the selector and the design default, because navigating by hand is the most
    // recent thing the user said. It does NOT beat an overlay: an overlay is a transient
    // interruption (a "saved" flash) and should be seen over whatever page you had navigated to.
    const pressed = String(lcdPressedLayout[getControlId(control)] ?? '');
    if (pressed && display.layouts.some((l) => String(l?.id ?? '') === pressed)) {
      effPages = { ...effPages, defaultLayoutId: pressed };
      return resolveActiveLayoutId(effPages, display.layouts, { activeOverlayLayoutId });
    }
    return resolveActiveLayoutId(effPages, display.layouts, { selectorValue, activeOverlayLayoutId });
  }

  // The control most recently clicked / dragged / changed — resolves the
  // reserved "@active" zone source so a zone can follow whatever is touched.
  let lcdActiveId = $state('');
  let parameterRecent = $state([]);
  let parameterFocus = $state('');
  let parameterEditorUi = $state({ info: false, pinned: false, pinnedId: '' });
  // Per-control last-activity time (press or change), for scoped @active. Plain
  // object: reads happen at render, driven reactive by lcdActiveId changing.
  const lcdActiveAt = {};

  function rememberParameter(id, focus = true) {
    if (!parameterItem(id)) return;
    if (focus) parameterFocus = id;
    parameterRecent = [id, ...parameterRecent.filter(other => other !== id)].slice(0, 6);
  }
  // Item ids are control ids, plus `controlId::channel` for a component's further channel bindings
  // (utils/parameterStatus.js parameterEntries). Every item still acts on its control.
  function parameterItem(id) {
    const { controlId, port } = splitParameterItemId(id);
    const src = controlById(controlId), s = src?._children;
    const binding = src ? parameterBindingFor(src, id) : null;
    if (!binding || ['trigger', 'text', 'pageIndex'].includes(binding.port) || s.Designer?.arpeggiator?.enabled) return null;
    const channel = s.ValueChannels?._children?.[binding.port];
    // The component's readout speaks for its first parameter; a further channel for itself.
    const meta = port ? { label: channel?.label || port } : (s.Designer?.lcdReadout ?? {});
    const info = port ? null : lcdSourceInfo(src);
    const behavior = getBehavior(src), session = sessionFor(src);
    let value, min = 0, max = 127, step = 1, choices = [];
    if (channel && channel.type !== 'array') {
      value = customSessionValues(src)[binding.port]; min = Number(channel.min ?? 0); max = Number(channel.max ?? 127);
      step = Number(channel.step ?? 1);
      choices = (meta.choices ?? []).map(c => ({ value: c.value, label: c.label }));
      if (channel.type === 'bool' && !choices.length) choices = [{ value: false, label: 'Off' }, { value: true, label: 'On' }];
    } else if (binding.port === 'state') {
      value = session?.checked ?? behavior.defaultValue ?? false;
      choices = [{ value: false, label: 'Off' }, { value: true, label: 'On' }];
    } else if (isComboboxControl(src)) {
      value = currentComboboxValue(src);
      choices = getValueRows(src).filter(r => r.enabled !== false).map(r => ({ value: rowValue(r), label: r.displayText }));
    } else if (isRangeBehavior(behavior)) {
      value = currentRangeValue(src); min = getRangeMin(behavior); max = getRangeMax(behavior);
      step = Number(behavior.step ?? 1);
    } else return null;
    const wireName = binding.parameterId;
    const title = String(meta.label ?? wireName).replace(/^TONE \d+\s*\/\s*/i, '');
    return { id, parameterId: wireName, title, value, min, max, step: step > 0 ? step : 1, choices,
      displayValue: info?.text || String(info?.value ?? value), displayMin: info?.min ?? min, displayMax: info?.max ?? max,
      displayNumber: info?.value ?? Number(value), group: parameterGroup(wireName), accent: parameterAccent(wireName),
      disabled: isDisabled(src) || isReadOnly(src), feedback: parameterFeedback(binding, value, $deviceSyncFeedback) };
  }
  function writeParameter(id, requested, dragging = false) {
    const { controlId, port } = splitParameterItemId(id);
    const item = parameterItem(id), src = controlById(controlId);
    if (!item || item.disabled) return;
    const s = src._children, binding = parameterBindingFor(src, id);
    let value;
    if (item.choices.length) {
      const choice = item.choices.find(c => String(c.value) === String(requested));
      if (!choice) return;
      value = choice.value;
    } else {
      const n = Number(requested); if (!Number.isFinite(n)) return;
      value = Math.max(item.min, Math.min(item.max, item.min + Math.round((n - item.min) / item.step) * item.step));
    }
    rememberParameter(id, false);
    if (String(value) === String(item.value) && sessionFor(src)?.dragging !== true) return;
    if (port) {
      // A further channel writes only itself; the control's own value belongs to its first parameter.
      patchControlSession(controlId, { customValues: { [binding.port]: value }, dragging });
    } else if (s.ValueChannels?._children?.[binding.port]) {
      patchControlSession(controlId, { customValues: { [binding.port]: value }, valueOverrideEnabled: true, valueOverride: value, dragging });
    } else if (binding.port === 'state') patchControlSession(controlId, { checked: !!value, dragging });
    else patchControlSession(controlId, { valueOverrideEnabled: true, valueOverride: value, dragging });
  }
  function parameterEditorModel(control) {
    if (!control?._children?.Display?.parameterEditor) return null;
    const scope = control._children.Display.activeScope ?? [];
    const items = scope
      .flatMap((controlId) => { const c = controlById(controlId); return c ? parameterEntries(c).map((entry) => entry.id) : [controlId]; })
      .map(parameterItem).filter(Boolean);
    const fallback = items.find(i => i.parameterId === 'tone1.filter.cutoff')?.id ?? items[0]?.id;
    const graphs = allControls.filter(c => linkedEnvelopeConfig(c)).map(c => ({ id: getControlId(c),
      sources: Object.values(linkedEnvelopeConfig(c)).map(link => link.controlId), points: envWorkingPoints(c) }));
    return { items, activeId: items.some(i => i.id === parameterFocus) ? parameterFocus : fallback,
      recent: parameterRecent, graphs, select: rememberParameter, write: writeParameter,
      ui: parameterEditorUi, updateUi: patch => { parameterEditorUi = { ...parameterEditorUi, ...patch }; } };
  }

  // Resolve "@active" for a display: the most recently active control, optionally
  // restricted to a scope (list of Core.ids). Empty scope = any control.
  function lcdActiveForScope(scope) {
    const list = (Array.isArray(scope) ? scope : []).map(String).filter(Boolean);
    if (!list.length) return lcdActiveId;
    let best = ''; let bestAt = -1;
    for (const id of list) {
      const at = lcdActiveAt[id];
      if (at !== undefined && at > bestAt) { bestAt = at; best = id; }
    }
    return best;
  }

  // Coarse "kind" of a control, for "@active#kind" zone filtering. Sliders/knobs/
  // numbers are 'value'; momentary/toggle/select buttons are 'switch'; multi-
  // choice pickers are 'choice'.
  function lcdControlKind(src) {
    const custom = customLcdInfo(src, customSessionValues(src));
    if (custom) return custom.kind;
    const behavior = getBehavior(src);
    const family = String(behavior?.family ?? '').trim().toLowerCase();
    const buttonType = String(behavior?.buttonType ?? '').trim().toLowerCase();
    if (isComboboxControl(src) || buttonType === 'radio' || buttonType === 'cyclic') return 'choice';
    if (family === 'trigger' || family === 'select' || String(behavior?.valueType ?? '') === 'bool') return 'switch';
    if (family === 'range') return 'value';
    return 'other';
  }

  // Resolve an "@active" (optionally "@active#kind") source to a concrete control
  // id. Without a filter it's just the scoped active control; with a filter it
  // resolves only when the currently-active control is of that kind, so a
  // filtered zone stays empty while an off-kind control is being touched.
  function lcdResolveActive(id, display) {
    const base = lcdActiveForScope(display?.activeScope);
    if (!base) return '';
    const filter = activeFilterOf(id);
    if (!filter) return base;
    const ctrl = controlById(base);
    return ctrl && lcdControlKind(ctrl) === filter ? base : '';
  }

  // Change-time tracking for overlay pages: stamp when a control's value changes.
  let lcdChangeAt = $state({});
  // A reactive clock bumped by timers so timed overlays auto-dismiss while idle.
  let overlayClock = $state(0);
  const lcdPrevValue = {};
  /* --- Parameter metadata for '@param:' zones ------------------------------------------------
   *
   * A '@param:' zone resolves through `profileParameters`, and NOTHING WAS FILLING THAT STORE for
   * a panel the user just opened. The only thing that asks is the Device tab's browser, on mount —
   * so a panel whose screen reports eight parameters showed eight blanks until you happened to
   * visit a tab that has nothing to do with it. Worse quietly: that request is paginated at 160, so
   * on the profiles this feature is most for — the GAIA's 793 parameters, the AN1x's 1,296 —
   * anything past the first page stayed blank even after visiting it.
   *
   * So the preview asks for what its own zones name. `askedParameterPages` makes it exactly once
   * per (profile, offset): the effect re-runs whenever the store it reads changes, and a request
   * that did not guard itself would answer its own reply forever.
   */
  const askedParameterPages = new Set();

  /** Every profile id the visible displays' '@param:' zones actually need. */
  function paramProfilesNeeded() {
    const wanted = new Map();
    for (const control of orderedControls) {
      const type = String(control?._children?.Core?.controlType ?? '');
      const section = type === 'LcdDisplay' ? control?._children?.Display
        : type === 'PixelDisplay' ? control?._children?.Pixel : null;
      if (!section) continue;
      for (const id of (type === 'PixelDisplay' ? pixelSourceIds(section) : collectSourceIds(section))) {
        if (!isParamSource(id)) continue;
        const parsed = parseParamSource(id, DEFAULT_DEVICE_ROLE);
        const profileId = String($deviceRoleMappings?.[parsed?.role]?.profileId ?? '');
        if (parsed && profileId) wanted.set(profileId, parsed.role);
      }
    }
    return wanted;
  }

  $effect(() => {
    for (const [profileId, role] of paramProfilesNeeded()) {
      const page = $profileParameterPages?.[profileId];
      const loaded = Array.isArray($profileParameters?.[profileId])
        ? $profileParameters[profileId].length : 0;
      // Nothing yet, or a page boundary with more behind it. `hasMore` is the browser's own
      // paging flag, so this walks the list the same way and stops where it stops.
      const complete = page && page.hasMore === false;
      if (loaded && complete) continue;
      const offset = loaded;
      const key = `${profileId}:${offset}`;
      if (askedParameterPages.has(key)) continue;
      askedParameterPages.add(key);
      refreshProfileParameters(profileId, role, { offset });
    }
  });

  let overlayTimers = [];

  // Schedule a re-render at each distinct timer-overlay duration so an overlay
  // drops when its window elapses even if the user stops interacting.
  function scheduleOverlayTicks() {
    overlayTimers.forEach((t) => clearTimeout(t));
    overlayTimers = [];
    const durations = new Set();
    for (const control of orderedControls) {
      const type = String(control?._children?.Core?.controlType ?? '');
      const section = type === 'LcdDisplay' ? control?._children?.Display
        : type === 'PixelDisplay' ? control?._children?.Pixel : null;
      if (!section) continue;
      for (const ov of (section?.pages?.overlays ?? [])) {
        if (String(ov?.dismiss ?? 'timer').trim().toLowerCase() === 'timer') {
          durations.add(Math.max(30, numberOr(ov?.duration, 800)));
        }
      }
    }
    for (const d of durations) {
      overlayTimers.push(setTimeout(() => { overlayClock = Date.now(); }, d + 20));
    }
  }

  // What each control's reading was, by the control object and its session: a control neither written
  // nor touched reads as it did, and working out every control's reading at every value written
  // anywhere was the panel's size in work for each write. Not for a device's sync feedback, which
  // reads another control.
  const lcdSigMemo = new WeakMap();
  $effect(() => {
    const sessionsNow = $panelPreviewSessions; // re-run when any preview value changes
    const now = Date.now();
    let changed = false;
    // untrack the self-read so writing lcdChangeAt below doesn't re-trigger us.
    const next = untrack(() => ({ ...lcdChangeAt }));
    let lastChangedId = '';
    for (const control of orderedControls) {
      const id = getControlId(control);
      if (!id) continue;
      const session = sessionsNow?.[id];
      const memo = lcdSigMemo.get(control);
      let sig;
      if (memo && memo.session === session) sig = memo.sig;
      else {
        const info = lcdSourceInfo(control);
        sig = info ? `${info.value}|${info.selector}|${info.on}` : '';
        if (!control?._children?.Designer?.deviceSyncFeedback) lcdSigMemo.set(control, { session, sig });
      }
      if (lcdPrevValue[id] !== undefined && lcdPrevValue[id] !== sig) { next[id] = now; changed = true; lastChangedId = id; }
      lcdPrevValue[id] = sig;
    }
    if (changed) {
      lcdChangeAt = next;
      if (lastChangedId) { lcdActiveAt[lastChangedId] = now; lcdActiveId = lastChangedId; }
      scheduleOverlayTicks();
    }
  });

  onDestroy(() => overlayTimers.forEach((t) => clearTimeout(t)));
  // The soft-key timers, on the same terms as the overlay ones above: a pending auto-return or
  // press flash would otherwise fire into a component that no longer exists.
  onDestroy(() => {
    for (const t of Object.values(lcdLayoutTimers)) clearTimeout(t);
    if (lcdPressTimer) clearTimeout(lcdPressTimer);
  });
  // Leaving preview drops the echoed notes. A keyboard unplugged mid-note never
  // sends its note-off, and a pad stuck lit forever looks like a bug.
  // Leaving preview silences the rig. A note the panel was holding has no other
  // way to stop once this surface is gone — nothing is left to send its
  // note-off. Only when something actually sounded, so closing an untouched
  // panel is quiet.
  onDestroy(() => {
    if (transportStartedBySurface) {
      transportStartedBySurface = false;
      stopTransport();
    }
    if (sentAnyNote) firePanicEmergency({ flashButtons: false });
    else if (noteInputStarted) clearNoteInput();
  });

  // Which overlay layout is currently active (timer window, or latched until a
  // different control changes). Best-effort timing; verify in-browser.
  function resolveActiveOverlayLayout(display) {
    const overlays = display?.pages?.overlays ?? [];
    if (!overlays.length) return '';
    void overlayClock; // re-evaluate when the overlay timers fire
    const now = Date.now();
    const times = Object.values(lcdChangeAt);
    const globalMax = times.length ? Math.max(...times) : -1;
    let best = ''; let bestAt = -1;
    for (const ov of overlays) {
      const at = lcdChangeAt[String(ov?.sourceId ?? '')];
      if (at === undefined) continue;
      const dismiss = String(ov?.dismiss ?? 'timer').trim().toLowerCase();
      const active = dismiss === 'untilchange' ? at === globalMax : (now - at) < numberOr(ov?.duration, 800);
      if (active && at > bestAt) { bestAt = at; best = String(ov?.layoutId ?? ''); }
    }
    return best;
  }

  // Drive an LcdDisplay from live control values: the primary/extra value fields,
  // and (for zone layouts) a __live info map + the resolved active page.
  function applyLcdValueSource(control, resolved) {
    if (String(control?._children?.Core?.controlType ?? '') !== 'LcdDisplay') return resolved;
    const display = control?._children?.Display;
    if (!display) return resolved;

    const hasLayouts = Array.isArray(display.layouts) && display.layouts.length > 0;
    const primary = lcdRangeForSource(display.valueSourceId);
    const fields = Array.isArray(display.fields) ? display.fields : [];
    const fieldRanges = fields.map((f) => lcdRangeForSource(f?.sourceId));

    const live = {};
    if (hasLayouts) {
      for (const id of collectSourceIds(display)) {
        const info = lcdLiveInfoFor(control, display, id);
        if (info) live[id] = info;
      }
    }

    // Optional live drives for the panel lighting: a range control for
    // brightness (mapped 0-100 across its range), a switch for the backlight.
    const brightRange = display.brightnessSourceId ? lcdRangeForSource(display.brightnessSourceId) : null;
    const backCtrl = display.backlightSourceId
      ? controlById(display.backlightSourceId) : null;
    const backInfo = backCtrl ? lcdSourceInfo(backCtrl) : null;

    // A device parameter bound directly onto this display (text/brightness/
    // backlight port) lands in the preview session as an override.
    const ownSession = sessionFor(control) ?? {};
    const hasOwnOverride = ownSession.textOverride !== undefined
      || ownSession.brightnessOverride !== undefined
      || ownSession.backlightOverride !== undefined;

    if (!hasLayouts && !primary && !fieldRanges.some(Boolean) && !brightRange && !backInfo && !hasOwnOverride) return resolved;

    // Shallow clone that shares heavy read-only fields (imageSrc, layouts, pages)
    // by reference; only the Display + the field entries we mutate are copied.
    const base = resolved?.control ?? control;
    const baseDisplay = base?._children?.Display ?? {};
    const cd = { ...baseDisplay };
    if (Array.isArray(baseDisplay.fields)) cd.fields = baseDisplay.fields.map((f) => ({ ...f }));
    const clone = { ...base, _children: { ...base._children, Display: cd } };
    if (cd) {
      if (brightRange) {
        const span = brightRange.max - brightRange.min;
        const frac = span === 0 ? 0 : Math.max(0, Math.min(1, (brightRange.value - brightRange.min) / span));
        cd.brightness = Math.round(frac * 100);
      }
      if (backInfo) cd.backlightOn = backlightOnFrom(backInfo);
      if (primary) { cd.value = primary.value; cd.valueMin = primary.min; cd.valueMax = primary.max; }
      // Direct device bindings win over source-control drives (more specific).
      if (ownSession.brightnessOverride !== undefined) cd.brightness = ownSession.brightnessOverride;
      if (ownSession.backlightOverride !== undefined) cd.backlightOn = ownSession.backlightOverride === true;
      if (ownSession.textOverride !== undefined) cd.editText = String(ownSession.textOverride);
      if (Array.isArray(cd.fields)) {
        fieldRanges.forEach((range, i) => {
          if (range && cd.fields[i]) { cd.fields[i].value = range.value; cd.fields[i].min = range.min; cd.fields[i].max = range.max; }
        });
      }
      if (hasLayouts) {
        cd.__live = live;
        // Active layout: design layout as the resting default, overridden by a
        // live selector value or an overlay (shared resolver).
        // And the overlay up, if one is: its coming up is a message (a flash of the backlight,
        // utils/lcdEffects.js).
        cd.__page = { activeLayoutId: resolveLcdActiveLayoutId(control), overlayId: resolveActiveOverlayLayout(display) || '' };
        // Live edit marker: text edits carry the caret; a choice edit highlights
        // the armed zone (the renderer parks the block on its first cell).
        const controlId = getControlId(control);
        // The display's own state, for zones that declare `visibleWhen` and for '@state:' sources.
        cd.__state = lcdStateFor(control);
        // Which soft key is lit right now, for the renderer to draw in inverse.
        cd.__press = (lcdPress.id === controlId && lcdPress.row >= 0)
          ? { row: lcdPress.row, c0: lcdPress.c0, c1: lcdPress.c1 } : null;
        cd.__edit = (lcdEdit.active && lcdEdit.id === controlId)
          ? { active: true, caret: lcdEdit.caret, zoneId: lcdEdit.zoneId, kind: lcdEdit.kind } : null;
      }
    }
    return { ...resolved, control: clone };
  }

  // --- Meter: value-driven level meter -----------------------------------
  // Peak-hold state per control id + a lazy rAF ticker so the peak marker keeps
  // decaying between value changes (only runs while a peak-hold meter exists).
  let meterClock = $state(0);
  const meterPeakState = {};
  let meterTickerRunning = false;
  let meterAnimationFrame = null;
  onDestroy(() => { if (meterAnimationFrame != null) cancelAnimationFrame(meterAnimationFrame); });
  function ensureMeterTicker() {
    if (meterTickerRunning) return;
    meterTickerRunning = true;
    const loop = () => {
      // A falling peak, a test signal or a needle on its way (utils/meterMotion.js) each want a frame.
      const anyPeak = flatControls(orderedControls ?? []).some((c) =>
        (isMeterFamily(c?._children?.Core?.controlType) && (meterMoves(c?._children?.Meter) || progressDemoOn(c))) || peakChannels(c).length > 0);
      if (!anyPeak) { meterTickerRunning = false; return; } // self-stop when none remain
      if (hostShown) meterClock = Date.now();   // the peak decays by the time, seen or not
      meterAnimationFrame = requestAnimationFrame(loop);
    };
    meterAnimationFrame = requestAnimationFrame(loop);
  }

  function withSourcedValues(control, session) {
    const values = session?.customValues ?? {};
    const sourced = sourcedCustomValues(control, values, lcdRangeForSource);
    return sourced === values ? session : { ...(session ?? {}), customValues: sourced };
  }

  // A component's channels that hold their peak (`peakHold`: a meter made into layers).
  function peakChannels(control) {
    if (String(control?._children?.Core?.controlType ?? '') !== 'CustomComponent') return [];
    return Object.entries(getCustomValueChannels(control) ?? {}).filter(([, channel]) => channel?.peakHold);
  }

  // Each such channel's held peak, 0 to 1, as a meter's peak is kept (meterPeak: held for its hold
  // time, then falling at its rate), from the channel's value as the session has it; null for a
  // component with none.
  function componentPeaks(control, session) {
    const channels = peakChannels(control);
    if (!channels.length) return null;
    ensureMeterTicker();
    void meterClock; // re-evaluate as the peaks fall
    const id = getControlId(control);
    const now = Date.now();
    const peaks = {};
    for (const [name, channel] of channels) {
      const raw = session?.customValues?.[name] ?? channel.currentValue ?? channel.defaultValue;
      // A meter on a decibel scale holds its peak, and lets it fall, on that scale (`peakHold.scale`);
      // the peak is handed on as a fraction again, so a binding reads it as it reads the value.
      const db = channel.peakHold.scale === 'db';
      const fraction = normalizeCustomChannelValue(channel, raw);
      const pos = db ? decibelPosition(fraction, channel.peakHold.dbFloor, channel.peakHold.dbCeil) : fraction;
      const key = `${id}:${name}`;
      const prev = meterPeakState[key] ?? { peak: pos, peakAt: now };
      const next = meterPeak({
        prevPeak: prev.peak, prevPeakAt: prev.peakAt, prevUpdatedAt: prev.updatedAt, pos, now,
        holdMs: numberOr(channel.peakHold.holdMs, 1200), decayPerSec: numberOr(channel.peakHold.decayPerSec, 0.4),
      });
      meterPeakState[key] = { ...next, updatedAt: now };
      peaks[name] = db ? decibelFraction(next.peak, channel.peakHold.dbFloor, channel.peakHold.dbCeil) : next.peak;
    }
    return peaks;
  }

  // What moves a meter on the ticker: its peak falling, a test signal, a needle's ballistics.
  const meterTestKind = (meter) => (testSignals ? String(meter?.testSignal ?? '') : '');
  // A Progress bar's Demo (utils/progressMotion.js) moves it as a test signal does.
  const progressDemoOn = (c) => testSignals && String(c?._children?.Core?.controlType ?? '') === 'ProgressBar'
    && progressMotionOf(c?._children?.Progress ?? {}).demo !== 'off';
  function meterMoves(meter) {
    return meter?.peakHold === true || !!meterTestKind(meter) || !!meterBallistics(meter);
  }
  // Each needle with ballistics: where it is drawn, how fast it is going, and when that was.
  let meterNeedleState = {};

  // Inject the meter's live value + peak-hold onto the resolved Meter section:
  // the value comes from a routed/session value, a linked range control
  // (valueSourceId), or the static config; the peak decays via the ticker. The renderer reads Meter.__value /
  // Meter.__peak.
  function applyMeterValueSource(control, resolved) {
    if (!isMeterFamily(control?._children?.Core?.controlType)) return resolved;
    const base = resolved?.control ?? control;
    const meter = base?._children?.Meter;
    if (!meter) return resolved;

    const range = meter.valueSourceId ? lcdRangeForSource(meter.valueSourceId) : null;
    const session = sessionFor(control);
    const routed = session?.valueOverrideEnabled === true;
    // A test signal is the level only while nothing else gives one (utils/meterMotion.js).
    // A Progress bar's Demo is a test signal of its own (utils/progressMotion.js): Preview only, as one is.
    const progressDemo = testSignals && String(base?._children?.Core?.controlType ?? '') === 'ProgressBar'
      ? progressMotionOf(base?._children?.Progress ?? {}).demo : 'off';
    const testKind = !routed && !(range && range.value !== undefined) ? (progressDemo !== 'off' ? progressDemo : meterTestKind(meter)) : '';
    if (testKind) { ensureMeterTicker(); void meterClock; }
    const value = routed
      ? numberOr(session.valueOverride, 0)
      : range && range.value !== undefined ? range.value
        : testKind ? meterValueAt(meterTestLevel(testKind, Date.now()), meter)
          : numberOr(meter.value, 0);
    const nextMeter = { ...meter, __value: value };
    if (range && !routed) { nextMeter.valueMin = range.min; nextMeter.valueMax = range.max; }

    // A needle's ballistics: the drawing goes to the level as a spring would (`__drawn`, 0 to 1 along
    // the scale); the reading, the Label and the animations keep the level itself.
    const ballistics = meterBallistics(meter);
    if (ballistics) {
      ensureMeterTicker();
      void meterClock;
      const id = getControlId(control);
      const now = Date.now();
      const target = meterPosition(value, nextMeter);
      const prev = meterNeedleState[id];
      const next = stepNeedle(prev ?? { pos: target, vel: 0 }, target, prev ? now - prev.at : 0, ballistics);
      meterNeedleState[id] = { ...next, at: now };
      nextMeter.__drawn = next.pos;
    }

    // Crossing into a different threshold band, which is what an overload LED is lit from. The
    // zones are the meter's OWN, via meterZoneIndexAt, so the band a script hears about is the
    // band the meter draws. The first sighting baselines: a panel opening at 0 has not "crossed"
    // into the bottom zone.
    {
      const id = getControlId(control);
      const zone = meterZoneIndexAt(meterPosition(value, nextMeter), nextMeter);
      const previous = componentLastZone[id];
      componentLastZone[id] = zone;
      if (previous !== undefined && previous !== zone) {
        afterDraw(() => raiseComponent(control, 'onZone', { zone: zone + 1, previous: previous + 1, value }));
      }
    }

    // Peak Hold's marker, or a part drawn from the held peak: a peak needle, a clip lamp
    // (models/meterDeviceParts.js).
    if (meter.peakHold === true || meterNeedsPeak(base)) {
      ensureMeterTicker();
      void meterClock; // re-evaluate as the peak decays
      const pos = meterPosition(value, nextMeter);
      const id = getControlId(control);
      const now = Date.now();
      const prev = meterPeakState[id] ?? { peak: pos, peakAt: now };
      const next = meterPeak({
        prevPeak: prev.peak, prevPeakAt: prev.peakAt, prevUpdatedAt: prev.updatedAt, pos, now,
        holdMs: numberOr(meter.peakHoldMs, 1200), decayPerSec: numberOr(meter.peakDecayPerSec, 0.4),
      });
      meterPeakState[id] = { ...next, updatedAt: now };
      nextMeter.__peak = next.peak;
    }
    return { ...resolved, control: { ...base, _children: { ...base._children, Meter: nextMeter } } };
  }

  // --- Envelope: draggable breakpoint / curve editor ----------------------
  const ENV_PAD = 10;
  let envDrag = null; // { id, index } while dragging a node
  function isEnvelopeControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'Envelope';
  }
  function envGeomFor(control) {
    const t = control?._children?.Transform ?? {};
    return envelopeGeometry(numberOr(t.width, 0), numberOr(t.height, 0), ENV_PAD);
  }
  // The working points: the live session copy while dragging, else the model.
  function envWorkingPoints(control) {
    if (linkedEnvelopeConfig(control)) return linkedEnvelopePoints(control, linkedEnvValues(control), sessionFor(control)?.envHold ?? control._children.Envelope.holdPreview);
    const sess = sessionFor(control)?.envPoints;
    return Array.isArray(sess) ? sess : envelopePoints(control);
  }
  function linkedEnvValues(control) {
    return Object.fromEntries(Object.entries(linkedEnvelopeConfig(control) ?? {}).map(([stage, link]) => {
      const source = controlById(link.controlId);
      return [stage, linkedEnvelopeValue(link, source ? customSessionValues(source)[link.channel] : link.defaultValue)];
    }));
  }
  function setLinkedEnvStage(control, stage, value, dragging = false) {
    const link = linkedEnvelopeConfig(control)?.[stage];
    const source = link && controlById(link.controlId);
    if (!source || isDisabled(source) || isReadOnly(source)) return false;
    const next = linkedEnvelopeValue(link, value);
    // Use the fader's existing send policy and binding. The graph has no duplicate
    // device binding, and receiving or merely rendering a graph never sends MIDI.
    patchControlSession(link.controlId, { customValues: { [link.channel]: next },
      valueOverrideEnabled: true, valueOverride: next, dragging });
    lcdActiveAt[link.controlId] = Date.now(); lcdActiveId = link.controlId;
    rememberParameter(link.controlId);
    return true;
  }
  function finishLinkedEnvDrag(control, cancelled = false) {
    if (!envDrag?.stage) return false;
    const drag = envDrag;
    envDrag = null;
    if (drag.stage === 'sustain') {
      if (cancelled) patchControlSession(getControlId(control), { envHold: drag.startHold });
    } else if (drag.changed) {
      for (const stage of drag.changedStages ?? [drag.stage]) setLinkedEnvStage(control, stage,
        cancelled ? drag.startValues[stage] : linkedEnvValues(control)[stage], false);
    }
    // Clear the source's echo guard even if the drag did not change a value.
    updatePanelPreviewSession(drag.sourceId, { dragging: false });
    if (drag.levelSourceId) updatePanelPreviewSession(drag.levelSourceId, { dragging: false });
    return true;
  }
  function linkedEnvKey(control, event) {
    const stages = linkedEnvelopeStages(control);
    if (!stages.length || event.ctrlKey || event.metaKey || event.altKey) return false;
    if (event.key === 'Escape' && envDrag?.id === getControlId(control) && envDrag.stage) {
      handleWindowPointerUp(event, { cancelled: true });
      return true;
    }
    const byKey = { a: 'attack', d: 'decay', s: 'sustain', r: 'release' };
    const selected = byKey[String(event.key).toLowerCase()];
    if (stages.includes(selected)) {
      patchControlSession(getControlId(control), { envActiveIndex: stages.indexOf(selected) + 1 });
      return true;
    }
    const index = Math.max(1, Math.min(stages.length, sessionFor(control)?.envActiveIndex ?? 1));
    let stage = stages[index - 1];
    if (stage === 'sustain') {
      const old = linkedEnvelopeHold(sessionFor(control)?.envHold ?? control._children.Envelope.holdPreview);
      const next = event.key === 'Home' ? .05 : event.key === 'End' ? .25
        : event.key === 'ArrowLeft' ? old - .005 : event.key === 'ArrowRight' ? old + .005 : null;
      if (next !== null) patchControlSession(getControlId(control), { envHold: linkedEnvelopeHold(next), envActiveIndex: index });
      return next !== null || ['ArrowUp', 'ArrowDown'].includes(event.key);
    }
    if (stage === 'decay' && stages.includes('sustain') && ['ArrowUp','ArrowDown'].includes(event.key)) stage = 'sustain';
    const link = linkedEnvelopeConfig(control)[stage];
    const value = linkedEnvValues(control)[stage];
    const sign = ['ArrowUp', 'ArrowRight'].includes(event.key) ? 1 : ['ArrowDown', 'ArrowLeft'].includes(event.key) ? -1 : 0;
    const next = event.key === 'Home' ? link.min : event.key === 'End' ? link.max : sign ? value + sign * (event.shiftKey ? 10 : 1) : null;
    if (next == null) return false;
    patchControlSession(getControlId(control), { envActiveIndex: index });
    if (linkedEnvelopeValue(link, next) !== value) setLinkedEnvStage(control, stage, next);
    return true;
  }
  // Envelope presets keep the start (and one-shot end) pinned to y=0; free/MSEG
  // shapes let every node move in y. Ends always keep their x (span the axis).
  function envLockY(control, points) {
    const preset = String(envelopeConfig(control).preset ?? 'adsr');
    if (preset === 'free' || preset === 'mseg') return [];
    return [0, points.length - 1];
  }
  function envSnap(control, pt) {
    const cfg = envelopeConfig(control);
    const sx = numberOr(cfg.snapX, 0);
    const sy = numberOr(cfg.snapY, 0);
    return {
      x: sx > 0 ? Math.round(pt.x / sx) * sx : pt.x,
      y: sy > 0 ? Math.round(pt.y / sy) * sy : pt.y,
    };
  }
  function commitEnvPoints(control, points) {
    updateControlProperty(getControlId(control), 'Envelope.points', points);
  }
  // A control-like with its Envelope points swapped, for resolving fan-out
  // values from the in-progress (session) shape before it's committed.
  function envControlWith(control, points) {
    return { ...control, _children: { ...control._children, Envelope: { ...control._children?.Envelope, points } } };
  }
  // Fan-out: send EVERY bound port's resolved value to its device parameter.
  // One multi-port control (Envelope) → many device parameters at once.
  function emitControlPortFanout(control, phase = 'commit') {
    const values = controlPortValues(control);
    if (!values) return;
    const controlId = getControlId(control);
    portsSentAs[controlId] = JSON.stringify(values);
    for (const binding of activeDeviceBindings(control)) {
      const v = values[String(binding?.port ?? '')];
      if (v === undefined) continue;
      commitDeviceParameter({
        requestId: `panel_preview_${controlId || 'control'}_${phase}_${Date.now()}`,
        deviceRole: binding.deviceRole || 'mainSynth',
        parameterId: binding.parameterId,
        value: v,
        interactionPhase: phase,
        dryRun: binding.dryRun !== false,
      });
    }
  }
  // A SCRIPT'S WRITE TO A SOURCE IS SENT. Only a drag, a running ticker or an incoming signal sent
  // a source's ports, so ce.components.macro.value(), ribbon.value(), joystick.move(),
  // constellation.probe() and the rest moved what was drawn and left every bound parameter where it
  // was (the Constellation's review, docs/design/api-descriptions-handoff.md). So a change to what a
  // stored source sends is sent, once, as a commit. Not on opening: what is stored was never sent
  // on opening, and that is unchanged. Not what a drag has just sent and committed (`portsSentAs`).
  // Not a running Orbit, Looper, Kinetic or wandering Constellation: its ticker sends what it
  // plays, from where it is. Not a Router, whose ports follow its input, nor a Turing Machine,
  // whose follow the step it is on: each sends on its own clock.
  const portsSentAs = {};     // { [id]: the port values last sent, as JSON }
  const portsStoredAs = {};   // { [id]: what the stored control sends, as JSON; '' while a ticker sends }
  function storedSourceSends(control) {
    switch (String(control?._children?.Core?.controlType ?? '')) {
      case 'Keyboard': case 'Router': case 'Turing': return null;
      case 'Orbit': return orbitConfig(control).running !== false ? null : orbitControlWith(control, orbitPhaseFor(control));
      case 'Looper': return looperConfig(control).running !== false ? null : looperControlWith(control, looperPhaseFor(control));
      case 'Kinetic': return kineticConfig(control).running !== false ? null : kineticControlWith(control, kineticStateFor(control));
      case 'Constellation': return constellationConfig(control).running === true ? null : control;
      default: return control;
    }
  }
  $effect(() => {
    for (const c of allControls) {
      if (!isFanoutControl(c)) continue;
      const id = getControlId(c);
      if (!id) continue;
      const sends = storedSourceSends(c);
      const values = sends ? controlPortValues(sends) : null;
      const seen = values ? JSON.stringify(values) : '';
      const before = portsStoredAs[id];
      portsStoredAs[id] = seen;
      if (!seen || !before || before === seen || portsSentAs[id] === seen) continue;
      untrack(() => emitControlPortFanout(sends, 'commit'));
    }
  });
  // Inject the live working points + resolved phase onto the resolved Envelope
  // so the renderer draws the in-progress drag and the playhead.
  // --- An envelope that runs itself (utils/envelopeMotion.js; the Components showcase's Envelope) ---
  // Run on notes: the panel's own keyboards and MIDI in, shown and never sent; a Demo in Preview
  // only (`testSignals`, false in an exported plug-in). Each envelope keeps a voice (what is held,
  // when it began, when it was let go), and a clock runs while one plays or a demo waits for its
  // next note. Nothing here writes a session a binding could send from.
  const envVoices = {};
  const envDemoStart = {};
  let envClock = $state(0);
  let envTickerRunning = false;
  let envAnimationFrame = null;
  onDestroy(() => { if (envAnimationFrame != null) cancelAnimationFrame(envAnimationFrame); });
  function envelopeTicks(c) {
    if (!isEnvelopeControl(c)) return false;
    const motion = envelopeMotionOf(c._children.Envelope ?? {});
    if (!envelopeRuns(motion, { testSignals })) return false;
    const voice = envVoices[getControlId(c)];
    return (testSignals && motion.demo) || !!(voice && voice.startAt >= 0 && (voice.gate || voice.releaseAt >= 0));
  }
  function ensureEnvelopeTicker() {
    if (envTickerRunning || typeof requestAnimationFrame !== 'function') return;
    envTickerRunning = true;
    const loop = () => {
      if (!flatControls(orderedControls ?? []).some(envelopeTicks)) { envTickerRunning = false; return; }
      if (hostShown) envClock = performance.now();
      envAnimationFrame = requestAnimationFrame(loop);
    };
    envAnimationFrame = requestAnimationFrame(loop);
  }
  /** Every note the panel holds down: its keyboards' (played, and their demos) and MIDI in's. */
  function panelHeldNotes() {
    const held = new Set();
    for (const c of flatControls(orderedControls ?? [])) {
      if (!isKeyboardControl(c)) continue;
      const session = sessionFor(c) ?? {};
      for (const note of session.keyboardHeld ?? []) held.add(Number(note));
      if (keyboardDemoKind(c) !== 'off') for (const entry of session.keyboardDemo ?? []) held.add(Number(entry.note));
    }
    ensureNoteInput();
    for (const entry of inputHeldEntries($midiNoteState.notes, 0)) held.add(Number(entry.note));
    return held;
  }
  /** Where a running envelope's playhead is now, its voice stepped by what is held. */
  function envelopeRun(control, env, points) {
    const motion = envelopeMotionOf(env);
    if (!envelopeRuns(motion, { testSignals })) return null;
    ensureEnvelopeTicker();
    void envClock;
    const id = getControlId(control);
    const now = performance.now();
    const tl = envelopeTimeline(points, env, motion);
    const held = motion.playOn === 'notes' ? panelHeldNotes() : new Set();
    if (testSignals && motion.demo) {
      envDemoStart[id] ??= now;
      for (const note of demoNotes(now - envDemoStart[id], tl)) held.add(note);
    }
    const voice = stepVoice(envVoices[id] ?? createVoice(), held, now, tl, { legato: motion.legato });
    envVoices[id] = voice;
    return { ...voicePosition(voice, points, tl, now), startAt: voice.startAt, releaseAt: voice.releaseAt };
  }

  function applyEnvelopeValueSource(control, resolved) {
    if (!isEnvelopeControl(control)) return resolved;
    const base = resolved?.control ?? control;
    const env = base?._children?.Envelope;
    if (!env) return resolved;
    const linked = linkedEnvelopeConfig(control);
    const sessPoints = linked ? envWorkingPoints(control) : sessionFor(control)?.envPoints;
    const phaseRange = env.phaseSourceId ? lcdRangeForSource(env.phaseSourceId) : null;
    const phase = phaseRange
      ? (phaseRange.max === phaseRange.min ? 0 : (phaseRange.value - phaseRange.min) / (phaseRange.max - phaseRange.min))
      : undefined;
    const run = envelopeRun(control, env, Array.isArray(sessPoints) ? sessPoints : envelopePoints(base));
    // A point being dragged, and the one under the pointer, for the edit aids (Grow, Readout, Guides).
    const dragging = envDrag && envDrag.id === getControlId(control) ? envDrag.index : -1;
    const hover = Number(sessionFor(control)?.envHover ?? -1);
    if (!Array.isArray(sessPoints) && phase === undefined && !run && dragging < 0 && hover < 0) return resolved;
    const nextEnv = { ...env, __dragging: dragging, __hover: hover };
    if (linked) { nextEnv.__stageValues = linkedEnvValues(control); nextEnv.__hold = linkedEnvelopeHold(sessionFor(control)?.envHold ?? env.holdPreview); }
    if (Array.isArray(sessPoints)) nextEnv.points = sessPoints;
    if (run) {
      // The envelope's own run takes the playhead; its stages are the envelope's (attack, decay,
      // sustain, release, end), heard by a script's onStage as they come.
      nextEnv.__run = run;
      if (run.active) nextEnv.__phase = run.phase;
      afterDraw(() => raiseComponentStage(control, run.active ? run.stage : 'end'));
    } else if (phase !== undefined) {
      nextEnv.__phase = Math.max(0, Math.min(1, phase));
      // Where the playhead is, in the envelope's own terms: before the sustain point, past it, or
      // at the end. Polled, because the phase is driven by whatever value source is bound to it and
      // there is no envelope ticker to hang a transition off — so raiseComponentStage baselines the
      // first sighting rather than announcing a stage the panel simply opened in.
      const pts = normalizePoints(nextEnv.points);
      const sustainAt = Math.round(numberOr(nextEnv.sustainIndex, -1));
      const sustainX = sustainAt >= 0 && pts[sustainAt] ? pts[sustainAt].x : null;
      const at = nextEnv.__phase;
      const stage = at >= 1 ? 'end'
        : (sustainX !== null && at >= sustainX ? 'release' : (at <= 0 ? 'start' : 'attack'));
      afterDraw(() => raiseComponentStage(control, stage));
    }
    return { ...resolved, control: { ...base, _children: { ...base._children, Envelope: nextEnv } } };
  }
  // Pointer-down on an envelope: start dragging the node under the cursor.
  // Returns true when it grabbed a node (so the generic handler leaves it alone).
  function handleEnvelopePointerDown(control, localPoint, isDoubleTap) {
    if (!isEnvelopeControl(control) || envelopeConfig(control).editable === false) return false;
    const geom = envGeomFor(control);
    const points = envWorkingPoints(control);
    const hit = envHitNode(points, geom, localPoint.x, localPoint.y, Math.max(8, numberOr(envelopeConfig(control).nodeRadius, 4) + 6));
    const linked = linkedEnvelopeConfig(control);
    if (linked) {
      const stage = points[hit]?.id, link = linked[stage];
      const source = link && controlById(link.controlId);
      if (!source || isDisabled(source) || isReadOnly(source)) return false;
      envDrag = { id: getControlId(control), index: hit, stage, sourceId: link.controlId,
        startValue: linkedEnvValues(control)[stage], startValues: linkedEnvValues(control),
        startHold: linkedEnvelopeHold(sessionFor(control)?.envHold ?? control._children.Envelope.holdPreview),
        startPoint: localPoint, changed: false, changedStages: new Set() };
      if (stage !== 'sustain') updatePanelPreviewSession(link.controlId, { dragging: true });
      if (stage === 'decay' && linked.sustain) {
        envDrag.levelSourceId = linked.sustain.controlId;
        updatePanelPreviewSession(linked.sustain.controlId, { dragging: true });
      }
      patchControlSession(getControlId(control), { envActiveIndex: hit });
      return true; // Fixed-stage graphs never add/remove nodes on a double click.
    }
    if (isDoubleTap) {
      // Double-click: remove an interior node, or add one where there's none.
      if (hit > 0 && hit < points.length - 1) {
        const removed = envRemoveNode(points, hit);
        commitEnvPoints(control, removed);
        emitControlPortFanout(envControlWith(control, removed), 'commit');
      } else if (hit < 0 && envelopeConfig(control).addOnDoubleClick !== false) {
        const norm = envSnap(control, envFromPx(localPoint.x, localPoint.y, geom));
        const { points: added, index } = envAddNode(points, norm.x, norm.y);
        commitEnvPoints(control, added);
        emitControlPortFanout(envControlWith(control, added), 'commit');
        patchControlSession(getControlId(control), { envActiveIndex: index });
      }
      envDrag = null;
      return true;
    }
    if (hit < 0) return false;
    envDrag = { id: getControlId(control), index: hit };
    patchControlSession(getControlId(control), { envActiveIndex: hit, envPoints: points });
    return true;
  }

  // --- Mod Matrix: modulation routing grid --------------------------------
  let matrixDrag = null; // { id, r, c, startAmount, startY } while dragging a cell
  function isMatrixControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'Matrix';
  }
  function matrixGeomFor(control) {
    const t = control?._children?.Transform ?? {};
    return matrixGeometry(numberOr(t.width, 0), numberOr(t.height, 0), control);
  }
  function matrixWorkingAmounts(control) {
    const sess = sessionFor(control)?.matrixAmounts;
    return Array.isArray(sess) ? sess : matrixAmounts(control);
  }
  function commitMatrixAmounts(control, amounts) {
    updateControlProperty(getControlId(control), 'Matrix.amounts', amounts);
  }
  function matrixControlWith(control, amounts) {
    return { ...control, _children: { ...control._children, Matrix: { ...control._children?.Matrix, amounts } } };
  }
  function applyMatrixValueSource(control, resolved) {
    if (!isMatrixControl(control)) return resolved;
    const sess = sessionFor(control)?.matrixAmounts;
    const base = resolved?.control ?? control;
    const m = base?._children?.Matrix;
    if (!m) return resolved;
    // A matrix with motion (utils/matrixMotion.js; the Components showcase's Matrix) is told whether its
    // Demo may move the amounts drawn here (`testSignals`: never in an exported plug-in). Drawn only: the
    // amounts its ports send are the real ones.
    const moves = matrixMoves(matrixMotionOf(m));
    if (!Array.isArray(sess) && !moves) return resolved;
    const next = { ...m };
    if (Array.isArray(sess)) next.__amounts = sess;
    if (moves) next.__testSignals = testSignals;
    return { ...resolved, control: { ...base, _children: { ...base._children, Matrix: next } } };
  }
  // Pointer-down on a matrix: grab the cell under the cursor for a knob drag.
  function handleMatrixPointerDown(control, localPoint) {
    if (!isMatrixControl(control) || matrixConfig(control).editable === false) return false;
    const cell = matrixCellAtPoint(matrixGeomFor(control), localPoint.x, localPoint.y);
    if (!cell) return false;
    matrixDrag = { id: getControlId(control), r: cell.r, c: cell.c, startAmount: matrixAmountAt(control, cell.r, cell.c), startY: localPoint.y };
    patchControlSession(getControlId(control), { matrixActiveCell: cell, matrixAmounts: matrixWorkingAmounts(control) });
    return true;
  }

  // --- Vector Joystick: XY pad with a draggable puck ----------------------
  const JOY_PAD = 10;
  let joyDrag = null; // { id } while dragging the puck
  function isJoystickControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'VectorJoystick';
  }
  function joyGeomFor(control) {
    const t = control?._children?.Transform ?? {};
    return joystickGeometry(numberOr(t.width, 0), numberOr(t.height, 0), JOY_PAD);
  }
  function joyWorkingPos(control) {
    const sess = sessionFor(control)?.joyPos;
    return (sess && typeof sess === 'object') ? sess : joystickPos(control);
  }
  function commitJoyPos(control, pos) {
    updateControlProperty(getControlId(control), 'Joystick.x', pos.x);
    updateControlProperty(getControlId(control), 'Joystick.y', pos.y);
  }
  function joyControlWith(control, pos) {
    return { ...control, _children: { ...control._children, Joystick: { ...control._children?.Joystick, x: pos.x, y: pos.y } } };
  }
  function joyTrailNext(control, pos) {
    if (joystickConfig(control).showTrail !== true) return undefined;
    const cap = Math.max(2, Math.round(numberOr(joystickConfig(control).trailLength, 24)));
    const cur = sessionFor(control)?.joyTrail;
    const arr = Array.isArray(cur) ? cur.slice(-(cap - 1)) : [];
    arr.push(pos);
    return arr;
  }
  function applyJoystickValueSource(control, resolved) {
    if (!isJoystickControl(control)) return resolved;
    const session = sessionFor(control);
    const sess = session?.joyPos;
    const trail = session?.joyTrail;
    const base = resolved?.control ?? control;
    const j = base?._children?.Joystick;
    if (!j) return resolved;
    // A pad with motion (utils/joystickMotion.js; the Components showcase's XY pad) is told what the
    // hand is doing, and whether a demo may run here (`testSignals`: never in an exported plug-in).
    // Drawn only: nothing here is a value a binding sends.
    const moves = joystickMoves(joystickMotionOf(j));
    if (!(sess && typeof sess === 'object') && !Array.isArray(trail) && !moves) return resolved;
    const next = { ...j };
    if (sess && typeof sess === 'object') { next.__x = sess.x; next.__y = sess.y; }
    if (Array.isArray(trail)) next.__trail = trail;
    if (moves) {
      next.__held = session?.joyHeld === true;
      next.__hover = session?.joyHover === true;
      next.__testSignals = testSignals;
    }
    return { ...resolved, control: { ...base, _children: { ...base._children, Joystick: next } } };
  }
  // Pointer-down on a joystick: jump the puck to the click point + start dragging.
  function handleJoystickPointerDown(control, localPoint) {
    if (!isJoystickControl(control) || joystickConfig(control).editable === false) return false;
    const pos = joyFromPx(localPoint.x, localPoint.y, joyGeomFor(control));
    joyDrag = { id: getControlId(control) };
    patchControlSession(getControlId(control), { joyPos: pos, joyTrail: joyTrailNext(control, pos), joyHeld: true });
    emitControlPortFanout(joyControlWith(control, pos), 'continuous');
    return true;
  }
  // --- Curve Display: a filter's response, following the controls it is linked to -----------
  //
  // It holds nothing a device hears. Its cutoff and resonance are the linked knobs', read here as
  // the meter reads its source, and a drag of its dot writes those knobs through their own
  // session, so what they are bound to is sent by them, once, under their own send policy (the
  // linked envelope's way, above). An axis with no link moves the display's own stored value.
  const CURVE_PAD = 10;
  const CURVE_AXES = ['cutoff', 'resonance'];
  const CURVE_BAND_AXES = ['freq', 'gain', 'q'];
  const CURVE_WAVE_AXES = ['waveWidth', 'waveLevel'];
  let curveDragState = null; // { id, band, axes, start, startPoint, sources, locked, changed } while dragging a dot
  function isCurveControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'CurveDisplay';
  }
  function curveGeomFor(control) {
    const t = control?._children?.Transform ?? {};
    return curveGeometry(numberOr(t.width, 0), numberOr(t.height, 0), CURVE_PAD);
  }
  // A linked control, when it is there and still produces a value.
  function curveSourceById(sourceId) {
    const id = String(sourceId ?? '');
    const source = id ? controlById(id) : null;
    return source && isRangeBehavior(getBehavior(source)) ? source : null;
  }
  // The linked control for one of the filter's two values.
  function curveSource(control, axis) {
    return curveSourceById(curveConfig(control)[`${axis}SourceId`]);
  }
  // What the links say right now: { cutoff, resonance, typeText }, each absent where there is no
  // link. An unlinked axis reads the drag in progress, if there is one.
  function curveLive(control, axes = CURVE_AXES) {
    const own = sessionFor(control)?.curvePos;
    const live = {};
    for (const axis of axes) {
      const source = curveSource(control, axis);
      const at = source ? curveNormal(lcdSourceValueRange(source)) : null;
      if (at !== null) live[axis] = at;
      else if (own && typeof own === 'object' && own[axis] !== undefined) live[axis] = own[axis];
    }
    // The selector: the filter's names its type, the waveform's its shape.
    const wave = axes === CURVE_WAVE_AXES;
    const typeId = String(curveConfig(control)[wave ? 'waveSourceId' : 'typeSourceId'] ?? '');
    const typeSource = typeId ? controlById(typeId) : null;
    if (typeSource) live[wave ? 'shapeText' : 'typeText'] = String(lcdSourceInfo(typeSource)?.text ?? '');
    return live;
  }
  // The same for an equaliser: beside each band, what its three links say, and for an unlinked
  // value the drag in progress.
  function curveLiveBands(control) {
    const own = sessionFor(control)?.curveBands ?? {};
    const bands = Array.isArray(curveConfig(control).bands) ? curveConfig(control).bands : [];
    return bands.map((band, index) => {
      const live = {};
      for (const axis of CURVE_BAND_AXES) {
        const source = curveSourceById(band?.[`${axis}SourceId`]);
        const at = source ? curveNormal(lcdSourceValueRange(source)) : null;
        if (at !== null) live[axis] = at;
        else if (own[index]?.[axis] !== undefined) live[axis] = own[index][axis];
      }
      return live;
    });
  }
  function applyCurveValueSource(control, resolved) {
    if (!isCurveControl(control)) return resolved;
    const base = resolved?.control ?? control;
    const curve = base?._children?.Curve;
    if (!curve) return resolved;
    // A display with motion (utils/curveMotion.js; the Components showcase's Curve Display) is told
    // whether a hand holds a dot, which dot the pointer is over, and whether its Demo may move what it
    // draws here (`testSignals`: never in an exported plug-in). Drawn only: a Demo moves no value.
    const session = sessionFor(control);
    const moving = curveMoves(curveMotionOf(curve))
      ? { __held: session?.curveHeld === true, __hover: Number.isInteger(session?.curveHover) ? session.curveHover : -1, __testSignals: testSignals }
      : null;
    const drawn = (next) => ({ ...resolved, control: { ...base, _children: { ...base._children, Curve: { ...next, ...(moving ?? {}) } } } });
    if (curveMode(curve) === 'eq') {
      const live = curveLiveBands(control);
      const active = session?.curveActiveBand;
      if (!Number.isInteger(active) && !live.some((band) => Object.keys(band).length)) return moving ? drawn(curve) : resolved;
      return drawn({ ...curve, __bands: live, __activeBand: active });
    }
    if (curveMode(curve) === 'wave') {
      const live = curveLive(control, CURVE_WAVE_AXES);
      if (!Object.keys(live).length) return moving ? drawn(curve) : resolved;
      return drawn({ ...curve, __waveWidth: live.waveWidth, __waveLevel: live.waveLevel, __shapeText: live.shapeText });
    }
    const live = curveLive(control);
    if (live.cutoff === undefined && live.resonance === undefined && live.typeText === undefined) return moving ? drawn(curve) : resolved;
    return drawn({ ...curve, __cutoff: live.cutoff, __resonance: live.resonance, __typeText: live.typeText });
  }
  // The dot under a point of a curve display, for Grow under hand: an equaliser's band, the one dot
  // of a filter or a waveform (0), or -1.
  function curveDotAt(control, at) {
    const cfg = curveConfig(control);
    const geom = curveGeomFor(control);
    const reach = Math.max(14, numberOr(cfg.dotRadius, 6) + 8);
    if (curveMode(cfg) === 'eq') return curveBandAt(curveBands(cfg, curveLiveBands(control)), geom, cfg, at.x, at.y, reach);
    const dot = curveMode(cfg) === 'wave'
      ? curveWaveDotPx(curveWave(cfg, curveLive(control, CURVE_WAVE_AXES)), geom)
      : curveDotPx(curveFilter(cfg, curveLive(control)), geom, cfg);
    return Math.hypot(at.x - dot.px, at.y - dot.py) <= reach ? 0 : -1;
  }
  // Move a linked knob or slider to a position in its own range, as a hand on it would.
  function writeCurveSource(source, at, dragging) {
    const behavior = getBehavior(source);
    const min = getRangeMin(behavior), max = getRangeMax(behavior);
    const value = snapRangeValue(behavior, min + at * (max - min));
    const id = getControlId(source);
    if (dragging && value === lcdSourceValueRange(source)?.value) return false;
    patchControlSession(id, { ...liveValuePatch(value, source), dragging });
    lcdActiveAt[id] = Date.now(); lcdActiveId = id;
    rememberParameter(id);
    return true;
  }
  // Pointer-down on a curve display: take hold of a dot. The filter's from wherever the pointer
  // is; an equaliser's by pressing on it, since it has several. The drag is relative, so a press
  // moves nothing: a jump to the pointer would be a jump in the sound.
  function handleCurvePointerDown(control, localPoint) {
    if (!isCurveControl(control) || curveConfig(control).editable === false) return false;
    const cfg = curveConfig(control);
    let band = -1, axes = CURVE_AXES, start, linkOf = (axis) => cfg[`${axis}SourceId`];
    if (curveMode(cfg) === 'eq') {
      const bands = curveBands(cfg, curveLiveBands(control));
      band = curveBandAt(bands, curveGeomFor(control), cfg, localPoint.x, localPoint.y,
        Math.max(14, numberOr(cfg.dotRadius, 6) + 8));
      if (band < 0) return false;
      axes = ['freq', 'gain'];
      start = { kind: bands[band].kind, freq: bands[band].freq, gain: bands[band].gain };
      linkOf = (axis) => cfg.bands[band]?.[`${axis}SourceId`];
      patchControlSession(getControlId(control), { curveActiveBand: band });
    } else if (curveMode(cfg) === 'wave') {
      const wave = curveWave(cfg, curveLive(control, CURVE_WAVE_AXES));
      axes = CURVE_WAVE_AXES;
      start = { waveWidth: wave.width, waveLevel: wave.level };
    } else {
      const filter = curveFilter(cfg, curveLive(control));
      start = { cutoff: filter.cutoff, resonance: filter.resonance };
    }
    const sources = {}, locked = {};
    for (const axis of axes) {
      const source = curveSourceById(linkOf(axis));
      if (!source) continue;
      if (isDisabled(source) || isReadOnly(source)) { locked[axis] = true; continue; }
      sources[axis] = getControlId(source);
      // The source's echo guard: what it sends must not come back and fight the hand.
      updatePanelPreviewSession(sources[axis], { dragging: true });
    }
    curveDragState = { id: getControlId(control), band, axes, start, startPoint: localPoint, sources, locked, changed: new Set() };
    // For its motion: a hand has the dot (drawn only; never sent).
    patchControlSession(getControlId(control), { curveHeld: true });
    return true;
  }
  function moveCurveDrag(control, local, fine) {
    const drag = curveDragState;
    const dx = local.x - drag.startPoint.x, dy = local.y - drag.startPoint.y;
    const next = drag.band >= 0
      ? curveBandDrag(drag.start, dx, dy, curveGeomFor(control), curveConfig(control), fine)
      : drag.axes === CURVE_WAVE_AXES ? curveWaveDrag(drag.start, dx, dy, curveGeomFor(control), fine)
        : curveDrag(drag.start, dx, dy, curveGeomFor(control), curveConfig(control), fine);
    const own = {};
    for (const axis of drag.axes) {
      if (drag.locked[axis]) continue;
      const source = drag.sources[axis] ? controlById(drag.sources[axis]) : null;
      if (source) { if (writeCurveSource(source, next[axis], true)) drag.changed.add(axis); }
      else own[axis] = next[axis];
    }
    if (!Object.keys(own).length) return;
    const session = sessionFor(control);
    if (drag.band >= 0) {
      const held = session?.curveBands ?? {};
      patchControlSession(getControlId(control), { curveBands: { ...held, [drag.band]: { ...(held[drag.band] ?? {}), ...own } } });
    } else {
      patchControlSession(getControlId(control), { curvePos: { ...(session?.curvePos ?? {}), ...own } });
    }
  }
  function finishCurveDrag(control, cancelled = false) {
    const drag = curveDragState;
    if (!drag) return false;
    curveDragState = null;
    patchControlSession(getControlId(control), { curveHeld: false });
    for (const axis of drag.axes) {
      const source = drag.sources[axis] ? controlById(drag.sources[axis]) : null;
      if (!source) continue;
      // The last value again, as a commit; or, cancelled, the value the drag started from.
      if (drag.changed.has(axis)) {
        writeCurveSource(source, cancelled ? drag.start[axis] : curveNormal(lcdSourceValueRange(source)), false);
      }
      // Clear the source's echo guard even if the drag did not change a value.
      updatePanelPreviewSession(drag.sources[axis], { dragging: false });
    }
    const id = getControlId(control);
    const session = sessionFor(control);
    if (drag.band >= 0) {
      const own = session?.curveBands?.[drag.band];
      const bands = curveConfig(control).bands;
      if (own && !cancelled && Array.isArray(bands)) {
        updateControlProperty(id, 'Curve.bands', bands.map((band, index) => (index === drag.band ? { ...band, ...own } : band)));
      }
      patchControlSession(id, { curveBands: undefined, curveActiveBand: undefined });
      return true;
    }
    const own = session?.curvePos;
    if (own && typeof own === 'object') {
      if (!cancelled) {
        for (const axis of drag.axes) {
          if (own[axis] !== undefined) updateControlProperty(id, `Curve.${axis}`, own[axis]);
        }
      }
      patchControlSession(id, { curvePos: undefined });
    }
    return true;
  }
  // Keys on a focused curve display, in Preview. The arrows move the dot as a drag does: left and
  // right its first value, up and down its second, a hundredth of the plot a press and a tenth
  // with Shift. An equaliser has several dots, so 1 to 9 choose the band the arrows move, and
  // [ and ] narrow and widen a bell, which no drag does. A linked control is moved by at least
  // one of its own steps and sends as a turn of it would; an unlinked value is the display's own.
  // What a curve display is to a screen reader: a slider, since the keys move it, whose value is
  // said in words. Its number is the first value, across the plot, as a percentage.
  function curveSpoken(control) {
    const cfg = curveConfig(control);
    const percent = (value) => `${Math.round(numberOr(value, 0) * 100)}%`;
    if (curveMode(cfg) === 'eq') {
      const bands = curveBands(cfg, curveLiveBands(control));
      const held = sessionFor(control)?.curveKeyBand;
      const index = Number.isInteger(held) && held < bands.length ? held : 0;
      const band = bands[index];
      if (!band) return { now: 0, text: 'No bands' };
      return { now: Math.round(band.freq * 100), text: `Band ${index + 1} of ${bands.length}, ${formatCurveHz(curveHz(band.freq, cfg))}, ${formatCurveDb(curveBandDb(band, cfg))}` };
    }
    if (curveMode(cfg) === 'wave') {
      const wave = curveWave(cfg, curveLive(control, CURVE_WAVE_AXES));
      return { now: Math.round(wave.width * 100), text: `${formatCurveWave(wave)}, level ${percent(wave.level)}` };
    }
    const filter = curveFilter(cfg, curveLive(control));
    return { now: Math.round(filter.cutoff * 100), text: `Cutoff ${formatCurveHz(curveHz(filter.cutoff, cfg))}, resonance ${percent(filter.resonance)}` };
  }
  const CURVE_KEY_MOVES = { ArrowLeft: [0, -1], ArrowRight: [0, 1], ArrowDown: [1, -1], ArrowUp: [1, 1],
    '[': [2, -1], ']': [2, 1], '{': [2, -1], '}': [2, 1] };
  function curveKey(control, event) {
    if (!isCurveControl(control) || event.ctrlKey || event.metaKey || event.altKey) return false;
    const cfg = curveConfig(control);
    if (cfg.editable === false) return false;
    const id = getControlId(control);
    if (event.key === 'Escape' && curveDragState?.id === id) { finishCurveDrag(control, true); return true; }
    if (curveDragState?.id === id) return false;
    const mode = curveMode(cfg);
    let band = -1, axes, current, linkOf = (axis) => cfg[`${axis}SourceId`];
    if (mode === 'eq') {
      const bands = curveBands(cfg, curveLiveBands(control));
      if (!bands.length) return false;
      if (/^[1-9]$/.test(event.key)) {
        const wanted = Number(event.key) - 1;
        if (wanted < bands.length) patchControlSession(id, { curveKeyBand: wanted, curveActiveBand: wanted });
        return wanted < bands.length;
      }
      const held = sessionFor(control)?.curveKeyBand;
      band = Number.isInteger(held) && held < bands.length ? held : 0;
      axes = CURVE_BAND_AXES;
      current = bands[band];
      linkOf = (axis) => cfg.bands[band]?.[`${axis}SourceId`];
    } else if (mode === 'wave') {
      const wave = curveWave(cfg, curveLive(control, CURVE_WAVE_AXES));
      axes = CURVE_WAVE_AXES;
      current = { waveWidth: wave.width, waveLevel: wave.level };
    } else {
      const filter = curveFilter(cfg, curveLive(control));
      axes = CURVE_AXES;
      current = { cutoff: filter.cutoff, resonance: filter.resonance };
    }
    // Home and End are a slider's: the first value, all the way down and all the way up.
    const end = event.key === 'Home' ? 0 : event.key === 'End' ? 1 : null;
    const move = end === null ? CURVE_KEY_MOVES[event.key] : [0, end ? 1 : -1];
    const axis = move ? axes[move[0]] : undefined;
    if (!axis) return false;
    const step = end === null ? (event.shiftKey && move[0] < 2 ? 0.1 : 0.01) * move[1] : move[1];
    const from = numberOr(current[axis], 0.5);
    const unit = (value) => Math.min(1, Math.max(0, value));
    if (band >= 0) patchControlSession(id, { curveKeyBand: band, curveActiveBand: band });
    const source = curveSourceById(linkOf(axis));
    if (source) {
      if (isDisabled(source) || isReadOnly(source)) return true;
      // A knob has steps of its own: a hundredth that falls short of one becomes the next whole one.
      const behavior = getBehavior(source);
      const min = getRangeMin(behavior), max = getRangeMax(behavior);
      const before = lcdSourceValueRange(source)?.value;
      let at = unit(from + step);
      for (let k = 2; k <= 200 && at > 0 && at < 1 && snapRangeValue(behavior, min + at * (max - min)) === before; k += 1) at = unit(from + step * k);
      if (snapRangeValue(behavior, min + at * (max - min)) !== before) writeCurveSource(source, at, false);
      return true;
    }
    const next = unit(from + step);
    if (band >= 0) {
      updateControlProperty(id, 'Curve.bands', cfg.bands.map((entry, index) => (index === band ? { ...entry, [axis]: next } : entry)));
    } else {
      updateControlProperty(id, `Curve.${axis}`, next);
    }
    return true;
  }
  // Spring-return glide back to centre on release (rAF loop, emits fan-out).
  // --- The spring-back, once ------------------------------------------------
  //
  // The joystick, the crossfader and the ribbon each shipped their own return glide before the
  // capability existed, and all three were the same twenty lines: cancel if re-grabbed, step toward
  // a target, write the session, fan out, and on arrival commit and raise onSettled. What differed
  // was the glide maths (a constant-rate walk, per-axis on the joystick), the session keys, and one
  // component's extras.
  //
  // So: one driver, `returnStep` for the maths, and the differences injected. Their three
  // vocabularies (`returnToCenter` + `returnRate`, versus `returnMode` + `returnValue`) are
  // normalised at READ time by `normalizeReturnBehavior` rather than migrated in the file — a
  // migration has to be right first time on documents nobody can re-check, and a normaliser keeps
  // working for a panel authored years ago that was never re-saved.
  //
  // The three gain something from this beyond tidiness: they had `returnToCenter` and now have the
  // whole vocabulary, so a crossfader can spring to an end and a joystick to a corner.
  function startComponentReturn({ id, section, control, read, write, commit, cancelled, settled2D = false, defaultRate = 4 }) {
    const behavior = normalizeReturnBehavior(section, { defaultRate });
    const restScalar = restValueFor(behavior);
    // `null` is "this control does not return" — the latch case, which is not this function's job.
    if (restScalar === null) return false;

    cancelReturn(id);
    const from = read();
    const rest = settled2D ? { x: restScalar, y: restScalar } : restScalar;
    const token = { cancelled: false };
    activeReturns.set(id, token);

    const startedAt = (typeof performance !== 'undefined' ? performance.now() : Date.now());
    const tick = () => {
      if (token.cancelled) return;
      // A new grab wins over the spring — the hand on the control beats the glide.
      if (cancelled()) { activeReturns.delete(id); return; }

      const now = (typeof performance !== 'undefined' ? performance.now() : Date.now());
      const step = settled2D
        ? returnStep2DAxes(from, rest, now - startedAt, behavior, behavior.returnAxes)
        : returnStep(from, rest, now - startedAt, behavior);

      write(step.value, step.done);
      if (step.done) {
        activeReturns.delete(id);
        commit(step.value);
        return;
      }
      requestAnimationFrame(tick);
    };
    // Run the first frame now rather than waiting one: a zero return time means snap, and a snap
    // that takes 16ms is not a snap.
    tick();
    return true;
  }

  function startJoystickReturn(control) {
    const id = getControlId(control);
    return startComponentReturn({
      id,
      control,
      section: joystickConfig(control),
      settled2D: true,
      read: () => joyWorkingPos(control),
      // The trail is the joystick's own extra and stays with it: the driver knows about a value,
      // not about the ribbon of past positions this component draws behind its puck.
      write: (pos, done) => {
        patchControlSession(id, { joyPos: pos, joyTrail: joyTrailNext(control, pos) });
        emitControlPortFanout(joyControlWith(control, pos), done ? 'commit' : 'continuous');
      },
      commit: (pos) => {
        commitJoyPos(control, pos);
        patchControlSession(id, { joyPos: undefined });
        raiseComponent(control, 'onSettled', { value: pos.x, x: pos.x, y: pos.y });
      },
      cancelled: () => !!joyDrag && joyDrag.id === id,
    });
  }

  // --- Crossfader: 1-D A/B blend fader ------------------------------------
  const XF_PAD = 10;
  let xfadeDrag = null; // { id } while dragging the handle
  function isCrossfaderControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'Crossfader';
  }
  function xfadeGeomFor(control) {
    const t = control?._children?.Transform ?? {};
    return crossfaderGeometry(numberOr(t.width, 0), numberOr(t.height, 0), control, XF_PAD);
  }
  function xfadeWorkingMix(control) {
    const sess = sessionFor(control)?.xfadeMix;
    return typeof sess === 'number' ? sess : crossfaderMix(control);
  }
  function commitXfadeMix(control, mix) {
    updateControlProperty(getControlId(control), 'Crossfader.mix', mix);
  }
  function xfadeControlWith(control, mix) {
    return { ...control, _children: { ...control._children, Crossfader: { ...control._children?.Crossfader, mix } } };
  }
  function applyCrossfaderValueSource(control, resolved) {
    if (!isCrossfaderControl(control)) return resolved;
    const session = sessionFor(control);
    const sess = session?.xfadeMix;
    const base = resolved?.control ?? control;
    const x = base?._children?.Crossfader;
    if (!x) return resolved;
    // A fader with motion (utils/crossfaderMotion.js; the Components showcase's Crossfader) is told
    // whether a hand holds it and whether its Demo may move it here (`testSignals`: never in an
    // exported plug-in). Drawn only: the mix its ports send is the hand's, and the Demo's is never it.
    const moves = crossfaderMoves(crossfaderMotionOf(x));
    if (typeof sess !== 'number' && !moves) return resolved;
    const next = { ...x };
    if (typeof sess === 'number') next.__mix = sess;
    if (moves) { next.__held = session?.xfadeHeld === true; next.__testSignals = testSignals; }
    return { ...resolved, control: { ...base, _children: { ...base._children, Crossfader: next } } };
  }
  function handleCrossfaderPointerDown(control, localPoint) {
    if (!isCrossfaderControl(control) || crossfaderConfig(control).editable === false) return false;
    const raw = crossfaderMixFromPx(localPoint.x, localPoint.y, xfadeGeomFor(control));
    const mix = crossfaderDetent(raw, crossfaderConfig(control).detent);
    xfadeDrag = { id: getControlId(control) };
    patchControlSession(getControlId(control), { xfadeMix: mix, xfadeHeld: true });
    emitControlPortFanout(xfadeControlWith(control, mix), 'continuous');
    return true;
  }
  function startCrossfaderReturn(control) {
    const id = getControlId(control);
    return startComponentReturn({
      id,
      control,
      section: crossfaderConfig(control),
      read: () => xfadeWorkingMix(control),
      write: (mix, done) => {
        patchControlSession(id, { xfadeMix: mix });
        emitControlPortFanout(xfadeControlWith(control, mix), done ? 'commit' : 'continuous');
      },
      commit: (mix) => {
        commitXfadeMix(control, mix);
        patchControlSession(id, { xfadeMix: undefined });
        raiseComponent(control, 'onSettled', { value: mix });
      },
      cancelled: () => !!xfadeDrag && xfadeDrag.id === id,
    });
  }

  // --- Numpad: type a number, commit it -----------------------------------
  //
  // A press builds a PENDING entry in the session and only Enter writes Value.value. Typing 1, 2, 7
  // on a pad bound to a preset must not recall 1, then 12, then 127 on the way past — see
  // numpadLayout.js. The rules live there; this is the pointer half.
  function isNumpadControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'Numpad';
  }
  function applyNumpadValueSource(control, resolved) {
    if (!isNumpadControl(control)) return resolved;
    const sess = sessionFor(control);
    const base = resolved?.control ?? control;
    const numpad = base?._children?.Numpad;
    if (!numpad) return resolved;
    // A pad with motion (utils/numpadMotion.js; the Components showcase's Numpad) is told whether its Demo
    // may type here (`testSignals`: never in an exported plug-in). Drawn only: a key pressed takes it
    // over, and what is sent is the pad's own.
    const moves = numpadMoves(numpadMotionOf(numpad));
    if (!moves && (!sess || (sess.numpadPending === undefined && sess.numpadDown === undefined
      && sess.numpadRejected === undefined))) return resolved;
    return { ...resolved, control: { ...base, _children: { ...base._children, Numpad: {
      ...numpad,
      ...(moves ? { __testSignals: testSignals } : {}),
      __pending: sess?.numpadPending ?? '',
      __down: sess?.numpadDown ?? '',
      __rejected: sess?.numpadRejected ?? '',
    } } } };
  }
  function handleNumpadPointerDown(control, localPoint) {
    if (!isNumpadControl(control)) return false;
    const cfg = numpadConfig(control);
    if (cfg.editable === false) return false;
    const t = control?._children?.Transform ?? {};
    const key = numpadKeyAt(localPoint.x, localPoint.y, numberOr(t.width, 0), numberOr(t.height, 0), cfg);
    if (!key) return false;

    const id = getControlId(control);
    const pending = String(sessionFor(control)?.numpadPending ?? '');
    const result = numpadPress(key, pending, cfg);

    patchControlSession(id, {
      numpadPending: result.pending,
      numpadDown: key.id,
      numpadRejected: result.rejected,
    });

    if (result.commit !== null) {
      // The one place a value leaves this component. Committed to the document so a binding sends
      // it, and announced so a script can act on the entry rather than on every keypress.
      updateControlProperty(id, 'Value.value', result.commit);
      emitDeviceBindingsForPatch(control, { valueOverride: result.commit });
      raiseComponent(control, 'onEntered', { value: result.commit });
    }
    return true;
  }
  function endNumpadPress(control) {
    if (!isNumpadControl(control)) return false;
    patchControlSession(getControlId(control), { numpadDown: '' });
    return true;
  }

  // --- Ribbon / pitch-mod wheel: 1-D absolute-touch strip -----------------
  const RIB_PAD = 8;
  let ribbonDrag = null; // { id } while touching the strip
  function isRibbonControl(control) {
    return isRibbonFamily(control?._children?.Core?.controlType);
  }
  function ribGeomFor(control) {
    const t = control?._children?.Transform ?? {};
    return ribbonGeometry(numberOr(t.width, 0), numberOr(t.height, 0), RIB_PAD, control);
  }
  function ribWorkingValue(control) {
    const sess = sessionFor(control)?.ribbonValue;
    return typeof sess === 'number' ? sess : ribbonValue(control);
  }
  function commitRibbonValue(control, value) {
    updateControlProperty(getControlId(control), 'Ribbon.value', value);
  }
  // Inject the live value + touch onto the resolved Ribbon (for the renderer and
  // the fan-out — `touch` reads __touch).
  function ribControlWith(control, value, touched) {
    return { ...control, _children: { ...control._children, Ribbon: { ...control._children?.Ribbon, __value: value, __touch: touched === true } } };
  }
  function applyRibbonValueSource(control, resolved) {
    if (!isRibbonControl(control)) return resolved;
    const session = sessionFor(control);
    const v = session?.ribbonValue;
    const base = resolved?.control ?? control;
    const r = base?._children?.Ribbon;
    if (!r) return resolved;
    // A wheel or strip with motion (utils/wheelMotion.js; the Components showcase's pitch and mod
    // wheels) is told whether its Demo may move it here (`testSignals`: never in an exported plug-in).
    // Drawn only: the value its ports send is the hand's, and the Demo's is never it.
    const moves = wheelMoves(wheelMotionOf(r));
    if (typeof v !== 'number' && !moves) return resolved;
    const next = { ...r };
    if (typeof v === 'number') { next.__value = v; next.__touch = session?.ribbonTouch === true; }
    if (moves) next.__testSignals = testSignals;
    return { ...resolved, control: { ...base, _children: { ...base._children, Ribbon: next } } };
  }
  function handleRibbonPointerDown(control, localPoint) {
    if (!isRibbonControl(control) || ribbonConfig(control).editable === false) return false;
    const value = ribbonSnap(ribbonValueFromPx(localPoint.x, localPoint.y, ribGeomFor(control), ribbonVertical(control)), control);
    ribbonDrag = { id: getControlId(control) };
    patchControlSession(getControlId(control), { ribbonValue: value, ribbonTouch: true });
    emitControlPortFanout(ribControlWith(control, value, true), 'continuous');
    return true;
  }
  // On release: fire the touch-off gate, then either latch, snap, or glide back
  // to the rest value (returnMode).
  function releaseRibbon(control) {
    const id = getControlId(control);
    // The touch gate is the ribbon's own extra: a released ribbon is untouched whether it springs
    // back or latches, so it is cleared on both paths rather than inside the glide.
    const started = startComponentReturn({
      id,
      control,
      section: ribbonConfig(control),
      defaultRate: 8,
      read: () => ribWorkingValue(control),
      write: (value, done) => {
        patchControlSession(id, { ribbonValue: value, ribbonTouch: false });
        emitControlPortFanout(ribControlWith(control, value, false), done ? 'commit' : 'continuous');
      },
      commit: (value) => {
        commitRibbonValue(control, value);
        patchControlSession(id, { ribbonValue: undefined });
        raiseComponent(control, 'onSettled', { value });
      },
      cancelled: () => !!ribbonDrag && ribbonDrag.id === id,
    });
    if (started) return;

    // Latch / hold: `restValueFor` said this control does not return, so the value it was left at
    // IS the value. Committed here rather than glided to itself.
    const value = ribWorkingValue(control);
    commitRibbonValue(control, value);
    patchControlSession(id, { ribbonTouch: false, ribbonValue: undefined });
    emitControlPortFanout(ribControlWith(control, value, false), 'commit');
  }

  // --- Macro: one knob → many assignments (fan-out) -----------------------
  let macroDrag = null; // { id, startY, startValue } while turning the knob
  function isMacroControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'Macro';
  }
  function macroWorkingValue(control) {
    const sess = sessionFor(control)?.macroValue;
    return typeof sess === 'number' ? sess : macroValue(control);
  }
  function commitMacroValue(control, value) {
    updateControlProperty(getControlId(control), 'Macro.value', value);
  }
  function macroControlWith(control, value) {
    return { ...control, _children: { ...control._children, Macro: { ...control._children?.Macro, value } } };
  }
  function applyMacroValueSource(control, resolved) {
    if (!isMacroControl(control)) return resolved;
    const sess = sessionFor(control)?.macroValue;
    const base = resolved?.control ?? control;
    const m = base?._children?.Macro;
    if (!m) return resolved;
    // A macro with motion (utils/macroMotion.js; the Components showcase's Macro) is told whether its
    // Demo may turn it here (`testSignals`: never in an exported plug-in). Drawn only: what its slots
    // send is the real position.
    const moves = macroMoves(macroMotionOf(m));
    if (typeof sess !== 'number' && !moves) return resolved;
    const next = { ...m };
    if (typeof sess === 'number') next.__value = sess;
    if (moves) next.__testSignals = testSignals;
    return { ...resolved, control: { ...base, _children: { ...base._children, Macro: next } } };
  }
  // Pointer-down on the knob starts a vertical drag (up = more).
  function handleMacroPointerDown(control, localPoint) {
    if (!isMacroControl(control) || macroConfig(control).editable === false) return false;
    const t = control?._children?.Transform ?? {};
    const geom = macroGeometry(numberOr(t.width, 0), numberOr(t.height, 0), control);
    if (!macroKnobHit(geom, localPoint.x, localPoint.y)) return false;
    macroDrag = { id: getControlId(control), startY: localPoint.y, startValue: macroWorkingValue(control) };
    patchControlSession(getControlId(control), { dragging: true });
    return true;
  }

  // --- Orbit: a self-running spatial poly-LFO (fan-out) -------------------
  // The Orbit animates itself: a lazy rAF ticker advances each running Orbit's
  // phase by rate·dt, re-renders (orbitClock), and fans out every satellite's
  // live value to its device parameter. Satellites can also be dragged to a new
  // radius/angle. Only runs while a running Orbit exists (self-stops).
  const ORBIT_PAD = 10;
  // The Orbit re-renders at rAF (~60Hz) but a free-running modulator must NOT
  // spam that many MIDI messages per bound port. Cap each port's send rate and
  // skip sends when its value hasn't meaningfully moved (a parked satellite is
  // silent). ~40Hz max / ~0.5-of-127-step epsilon keeps it smooth yet lean.
  const ORBIT_EMIT_MS = 25;
  const ORBIT_EMIT_EPS = 0.004;
  let orbitClock = $state(0);
  // Every free-running control's ticker steps in one shared frame, and the clock moves once after
  // all of them; one loop each moved it once per ticker (utils/sharedAnimationFrame.js says why).
  //
  // While the host's window is minimised or hides ours (stores/hostWindow.js), the clock and the
  // steps shown stand still: they are what redraws the running controls, and nobody can see them.
  // So do the meter's and the step sequencer's clocks, and the displays' own (LcdDisplayRenderer,
  // PixelDisplayRenderer). The tickers do not: what they send (values to bound targets, MIDI,
  // notes, script events) is sent from the ticker loops themselves, every frame as before. Shown
  // again, one move redraws every running control where it now is.
  let hostShown = true;
  const orbitFrame = sharedAnimationFrame(() => { if (hostShown) { orbitClock = Date.now(); noteShownSteps(); } });
  const stopWatchingHostWindow = hostWindowShown.subscribe((shown) => {
    const wasShown = hostShown;
    hostShown = shown !== false;
    if (hostShown && !wasShown) { orbitClock = Date.now(); noteShownSteps(); }
  });
  onDestroy(stopWatchingHostWindow);
  // WHAT A STEP SEQUENCE DRAWS MOVES WITH ITS STEP, NOT ITS CLOCK. Turing, Arp and Phrase are drawn
  // from the step they are on (their renderers' `head` and `playStep`), so they read their entry
  // here instead of orbitClock: it is worked out every frame, after the tickers, from what their
  // value sources inject, and changes, and resolves them again, only when what they draw does.
  // Reading the clock, each was resolved sixty times a second to draw the same step.
  let shownSteps = $state({});   // { [id]: what the sequence shows }
  function noteShownSteps() {
    for (const c of turingControls()) if (turingConfig(c).running !== false) showStep(c, turingShownStep(withLiveSections(c), c));
    for (const c of arpControls()) if (arpConfig(c).running !== false) showStep(c, arpShownStep(withLiveSections(c), c));
    for (const c of phraseControls()) {
      if (phraseConfig(c).running === false) continue;
      showStep(c, phraseShownStep(c, withLiveSections(c)._children?.Phrase ?? {}));
    }
  }
  function showStep(control, shown) {
    const id = getControlId(control);
    if (shownSteps[id] !== shown) shownSteps[id] = shown;
  }
  /** The control with the host's automation of its own section, as its value source is handed it. */
  function withLiveSections(control) {
    const session = sessionFor(control);
    return applySectionValues(control, session?.enabled === false ? undefined : session?.sectionValues);
  }
  // The sequencer's own frame stamp, so `applyStepSequencerValueSource` re-runs as the playhead
  // walks. Separate from `orbitClock` because the two tickers self-stop independently.
  let seqClock = $state(0);
  const orbitPhaseState = {};   // { [id]: phase 0..1 }
  const orbitLastSent = {};     // { [`${id}:${port}`]: { value, at } }
  let orbitTickerRunning = false;
  let orbitLastMs = 0;
  let orbitDrag = null;         // { id, index } while dragging a satellite
  function isOrbitControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'Orbit';
  }
  function orbitControls() {
    return allControls.filter((c) => isOrbitControl(c));
  }
  // Bumped by a seek, so a stopped Orbit or Looper, which reads no clock, is drawn where it was
  // moved to.
  let sourceSought = $state(0);
  function orbitPhaseFor(control) {
    const id = getControlId(control);
    // A seek made while no preview ran (stores/componentPhases.js) is where it starts, as the arp's.
    if (orbitPhaseState[id] === undefined) {
      const sought = takePendingPhase(id);
      if (sought !== undefined) orbitPhaseState[id] = sought;
    }
    if (orbitPhaseState[id] !== undefined) return orbitPhaseState[id];
    return ((numberOr(orbitConfig(control).phase, 0) % 1) + 1) % 1;
  }
  function ensureOrbitTicker() {
    if (orbitTickerRunning) return;
    orbitTickerRunning = true;
    orbitLastMs = Date.now();
    const loop = () => {
      if (surfaceDestroyed) { orbitTickerRunning = false; return; }
      const running = orbitControls().filter((c) => orbitConfig(c).running !== false);
      if (!running.length) { orbitTickerRunning = false; return; } // self-stop
      const now = Date.now();
      const dt = Math.min(0.1, Math.max(0, (now - orbitLastMs) / 1000)); // clamp big gaps
      orbitLastMs = now;
      for (const c of running) {
        const id = getControlId(c);
        if (orbitSynced(c)) {
          // One cycle = N bars. Every satellite's `ratio` is turns per cycle,
          // so the whole constellation inherits the tempo from this one number.
          const wasSynced = orbitPhaseState[id];
          orbitPhaseState[id] = cyclePhaseAt(transportBeatsNow(), orbitCycleBars(c), transportBeatsPerBar());
          if (wasSynced !== undefined) raiseComponentCycle(c, orbitPhaseState[id], wasSynced);
        } else {
          const rate = numberOr(orbitConfig(c).rate, 0.25);
          const prev = orbitPhaseState[id] ?? orbitPhaseFor(c);
          orbitPhaseState[id] = (prev + rate * dt) % 1;
          raiseComponentCycle(c, orbitPhaseState[id], prev);
        }
        emitClockFanout(orbitControlWith(c, orbitPhaseState[id]), now, 'orbit');
      }
      orbitFrame(loop);
    };
    orbitFrame(loop);
  }
  // Rate-capped, change-filtered fan-out for a free-running clock (Orbit,
  // Looper): send a bound port's value only when it moved ≥ epsilon AND that
  // port hasn't sent within ORBIT_EMIT_MS. The `control` already carries its
  // live __phase. Keeps a self-running modulator from flooding MIDI.
  function emitClockFanout(control, now, tag = 'clock') {
    const values = controlPortValues(control);
    if (!values) return;
    const controlId = getControlId(control);
    for (const binding of activeDeviceBindings(control)) {
      const port = String(binding?.port ?? '');
      const v = values[port];
      if (v === undefined) continue;
      const key = `${controlId}:${port}`;
      const prev = orbitLastSent[key];
      if (prev && Math.abs(prev.value - v) < ORBIT_EMIT_EPS) continue; // parked / no move
      if (prev && (now - prev.at) < ORBIT_EMIT_MS) continue;           // rate cap
      orbitLastSent[key] = { value: v, at: now };
      commitDeviceParameter({
        requestId: `panel_preview_${controlId || 'control'}_${tag}_${now}`,
        deviceRole: binding.deviceRole || 'mainSynth',
        parameterId: binding.parameterId,
        value: v,
        interactionPhase: 'continuous',
        dryRun: binding.dryRun !== false,
      });
    }
  }
  // A control-like with its Orbit phase (and optional node override) swapped in,
  // for resolving fan-out / rendering from the live clock before it's committed.
  function orbitControlWith(control, phase, nodes = null) {
    const orbit = { ...control._children?.Orbit, __phase: phase };
    if (Array.isArray(nodes)) orbit.nodes = nodes;
    return { ...control, _children: { ...control._children, Orbit: orbit } };
  }
  function orbitGeomFor(control) {
    const t = control?._children?.Transform ?? {};
    return orbitGeometry(numberOr(t.width, 0), numberOr(t.height, 0), ORBIT_PAD);
  }
  // The working nodes: the live session copy while dragging, else the model.
  function orbitWorkingNodes(control) {
    const sess = sessionFor(control)?.orbitNodes;
    return Array.isArray(sess) ? sess : orbitNodes(control);
  }
  // Inject the live clock phase (+ any drag session state) onto the resolved
  // Orbit so the renderer animates. Reads Orbit.__phase / __drag.
  function applyOrbitValueSource(control, resolved) {
    if (!isOrbitControl(control)) return resolved;
    const base = resolved?.control ?? control;
    const orbit = base?._children?.Orbit;
    if (!orbit) return resolved;
    if (orbit.running !== false) { ensureOrbitTicker(); void orbitClock; } else void sourceSought;
    const nextOrbit = { ...orbit, __phase: orbitPhaseFor(control) };
    const sess = sessionFor(control);
    if (Array.isArray(sess?.orbitNodes)) nextOrbit.nodes = sess.orbitNodes;
    if (typeof sess?.orbitDragIndex === 'number') nextOrbit.__drag = sess.orbitDragIndex;
    // An orbit with motion (utils/orbitMotion.js; the Components showcase's Orbit) is told whether its
    // Demo may move it here (`testSignals`: never in an exported plug-in). Drawn only: what it sends is
    // the real orbit's.
    if (orbitMoves(orbitMotionOf(orbit))) {
      nextOrbit.__testSignals = testSignals;
      if (sess?.orbitTouch === true) nextOrbit.__held = true;
    }
    return { ...resolved, control: { ...base, _children: { ...base._children, Orbit: nextOrbit } } };
  }
  // Pointer-down on a satellite starts dragging it to a new radius/angle.
  function handleOrbitPointerDown(control, localPoint) {
    if (!isOrbitControl(control) || orbitConfig(control).editable === false) return false;
    const geom = orbitGeomFor(control);
    const phase = orbitPhaseFor(control);
    const hit = orbitHitNode(control, phase, geom, localPoint.x, localPoint.y, 14);
    if (hit < 0) {
      // On an orbit its Demo is moving (utils/orbitMotion.js), a press anywhere takes the Demo over: the
      // satellites it draws are not where the real ones are, so one could not be caught. Held until let
      // go; the real satellites are then there to be dragged.
      if (orbitMotionOf(orbitConfig(control)).demo === 'off') return false;
      orbitDrag = { id: getControlId(control), index: -1 };
      patchControlSession(getControlId(control), { orbitTouch: true });
      return true;
    }
    orbitDrag = { id: getControlId(control), index: hit };
    patchControlSession(getControlId(control), { orbitDragIndex: hit });
    return true;
  }
  // Move a satellite: place it under the pointer at the current phase (its base
  // angle is back-solved so it sits there now), live into session + fan-out.
  function moveOrbitDrag(control, localPoint) {
    const geom = orbitGeomFor(control);
    const phase = orbitPhaseFor(control);
    const nodes = orbitWorkingNodes(control).map((s) => ({ ...s }));
    const node = nodes[orbitDrag.index];
    if (!node) return;
    const { radius, angle } = pxToOrbit(localPoint.x, localPoint.y, geom);
    node.radius = radius;
    // Displayed angle = base + ratio·phase·360 ⇒ base = displayed − advance.
    const advance = numberOr(node.ratio, 1) * phase * 360;
    let base = angle - advance;
    base = ((base % 360) + 360) % 360;
    node.angle = base;
    patchControlSession(getControlId(control), { orbitNodes: nodes });
    emitControlPortFanout(orbitControlWith(control, phase, nodes), 'continuous');
  }
  // Release a satellite: commit the node array, drop the session override.
  function releaseOrbitDrag(control) {
    const sess = sessionFor(control)?.orbitNodes;
    if (Array.isArray(sess)) {
      updateControlProperty(getControlId(control), 'Orbit.nodes', sess);
      emitControlPortFanout(orbitControlWith(control, orbitPhaseFor(control), sess), 'commit');
    }
    patchControlSession(getControlId(control), { orbitNodes: undefined, orbitDragIndex: undefined, orbitTouch: undefined });
  }

  // --- Gesture Looper: record a control motion, loop it on the clock ---------
  // Same self-running clock as the Orbit (phase advances by dt / loopSeconds),
  // plus recording: press-and-move inside a lane paints a value-over-loop gesture
  // (x = loop position, y = value); on release it commits and loops.
  const LOOP_PAD = 8;
  const looperPhaseState = {};  // { [id]: phase 0..1 }
  let looperTickerRunning = false;
  let looperLastMs = 0;
  let looperRec = null;         // { id, lane } while recording a lane
  function isLooperControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'Looper';
  }
  function looperControls() {
    return allControls.filter((c) => isLooperControl(c));
  }
  function looperPhaseFor(control) {
    const id = getControlId(control);
    // A seek made while no preview ran (stores/componentPhases.js) is where it starts, as the arp's.
    if (looperPhaseState[id] === undefined) {
      const sought = takePendingPhase(id);
      if (sought !== undefined) looperPhaseState[id] = sought;
    }
    if (looperPhaseState[id] !== undefined) return looperPhaseState[id];
    return ((numberOr(looperConfig(control).phase, 0) % 1) + 1) % 1;
  }
  function looperControlWith(control, phase, lanes = null) {
    const looper = { ...control._children?.Looper, __phase: phase };
    if (Array.isArray(lanes)) looper.lanes = lanes;
    return { ...control, _children: { ...control._children, Looper: looper } };
  }
  function ensureLooperTicker() {
    if (looperTickerRunning) return;
    looperTickerRunning = true;
    looperLastMs = Date.now();
    const loop = () => {
      if (surfaceDestroyed) { looperTickerRunning = false; return; }
      const running = looperControls().filter((c) => looperConfig(c).running !== false);
      if (!running.length) { looperTickerRunning = false; return; } // self-stop
      const now = Date.now();
      const dt = Math.min(0.1, Math.max(0, (now - looperLastMs) / 1000));
      looperLastMs = now;
      for (const c of running) {
        const id = getControlId(c);
        if (looperSynced(c)) {
          // The loop point is the bar line: phase comes straight from the
          // transport position, so a take recorded over two bars comes back
          // over two bars however long it's been running.
          const wasSynced = looperPhaseState[id];
          looperPhaseState[id] = cyclePhaseAt(transportBeatsNow(), looperLoopBars(c), transportBeatsPerBar());
          if (wasSynced !== undefined) raiseComponentCycle(c, looperPhaseState[id], wasSynced);
          if (!(looperRec && looperRec.id === id)) emitClockFanout(looperControlWith(c, looperPhaseState[id]), now, 'loop');
          continue;
        }
        const prev = looperPhaseState[id] ?? looperPhaseFor(c);
        looperPhaseState[id] = (prev + dt / looperPlaybackSeconds(c, transportBpmNow())) % 1;
        raiseComponentCycle(c, looperPhaseState[id], prev);
        // Don't fight a recording in progress on this control's lane.
        if (!(looperRec && looperRec.id === id)) emitClockFanout(looperControlWith(c, looperPhaseState[id]), now, 'loop');
      }
      orbitFrame(loop);
    };
    orbitFrame(loop);
  }
  function looperGeomFor(control) {
    const t = control?._children?.Transform ?? {};
    const lanes = looperLanes(control);
    return looperGeometry(numberOr(t.width, 0), numberOr(t.height, 0), Math.max(1, lanes.length), LOOP_PAD);
  }
  // Inject the live clock phase (+ in-progress recording) onto the resolved
  // Looper so the renderer animates + shows the take. Reads __phase/__recLane/…
  function applyLooperValueSource(control, resolved) {
    if (!isLooperControl(control)) return resolved;
    const base = resolved?.control ?? control;
    const looper = base?._children?.Looper;
    if (!looper) return resolved;
    if (looper.running !== false) { ensureLooperTicker(); void orbitClock; } else void sourceSought;
    const next = { ...looper, __phase: looperPhaseFor(control) };
    if (looperSynced(control)) next.__beatsPerBar = $transport.beatsPerBar;
    // A looper with motion (utils/looperMotion.js; the Components showcase's Looper) is told whether its
    // Demo may draw here (`testSignals`: never in an exported plug-in). Drawn only: the lanes it sends are
    // the real ones.
    if (looperMoves(looperMotionOf(looper))) next.__testSignals = testSignals;
    const sess = sessionFor(control);
    if (typeof sess?.looperRecLane === 'number') { next.__recLane = sess.looperRecLane; next.__recPoints = sess.looperRecPoints ?? []; }
    return { ...resolved, control: { ...base, _children: { ...base._children, Looper: next } } };
  }
  // Pointer-down inside a lane starts recording that lane from scratch.
  function handleLooperPointerDown(control, localPoint) {
    if (!isLooperControl(control) || looperConfig(control).editable === false) return false;
    const geom = looperGeomFor(control);
    const lane = laneAtPoint(geom, localPoint.y, looperLanes(control).length);
    if (lane < 0) return false;
    const rect = laneRect(geom, lane);
    const first = pxToLane(rect, localPoint.x, localPoint.y);
    looperRec = { id: getControlId(control), lane };
    patchControlSession(getControlId(control), { looperRecLane: lane, looperRecPoints: [{ t: first.t, v: first.v }], dragging: true });
    return true;
  }
  // While recording: append the pointer's (t,v) and fan the drawn value live.
  function moveLooperRec(control, localPoint) {
    const geom = looperGeomFor(control);
    const rect = laneRect(geom, looperRec.lane);
    const p = pxToLane(rect, localPoint.x, localPoint.y);
    const pts = recordAppend(sessionFor(control)?.looperRecPoints ?? [], p.t, p.v);
    patchControlSession(getControlId(control), { looperRecPoints: pts });
    // Emit this lane's drawn value at the drawn position immediately.
    const lanes = looperLanes(control).map((l, i) => (i === looperRec.lane ? { ...l, points: pts } : l));
    emitControlPortFanout(looperControlWith(control, p.t, lanes), 'continuous');
  }
  // Release: commit the recorded lane, drop the session take.
  function releaseLooperRec(control) {
    const sess = sessionFor(control);
    const pts = normalizeGesture(sess?.looperRecPoints ?? []);
    const lane = sess?.looperRecLane;
    if (typeof lane === 'number' && pts.length) {
      const lanes = looperLanes(control).map((l, i) => (i === lane ? { ...l, points: pts } : l));
      updateControlProperty(getControlId(control), 'Looper.lanes', lanes);
    }
    patchControlSession(getControlId(control), { looperRecLane: undefined, looperRecPoints: undefined, dragging: false });
  }

  // --- Expression Router: shape an input signal, fan it to many params -------
  // In preview the input comes from a linked on-panel control (source = 'link')
  // or the section's test value; the shaped curve output fans out on change. The
  // transfer-curve nodes are draggable. (In the Player, incoming MIDI feeds it.)
  const ROUTER_PAD = 8;
  const ROUTER_HEADER = 26;
  const lastRouterInput = {};   // { [id]: input } — emit fan-out only on change
  let routerDrag = null;        // { id, index } while dragging a curve node
  function isRouterControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'Router';
  }
  // The live input 0..1: a linked control's normalized value, else the test value.
  function routerInputLive(control) {
    const cfg = routerConfig(control);
    const source = String(cfg.source ?? '');
    if (source === 'link' && cfg.sourceControlId) {
      const range = lcdRangeForSource(cfg.sourceControlId);
      if (range && range.max !== range.min) return Math.max(0, Math.min(1, (range.value - range.min) / (range.max - range.min)));
    } else if (routerSourceIsMidi(source)) {
      // Real hardware. `undefined` means that controller has never been seen,
      // which is different from it having arrived at zero — only the former
      // falls back to the design-time test value.
      ensureNoteInput();
      const live = routerInputFromState(control, $midiExpressionState.expression);
      if (live !== undefined) return live;
    }
    return Math.max(0, Math.min(1, numberOr(cfg.testInput, 0)));
  }
  // Is this router actually being driven by hardware right now? Drives the
  // renderer's live/test badge, so a silent controller is obvious rather than
  // looking like a working one parked at the test value.
  function routerInputIsLive(control) {
    const cfg = routerConfig(control);
    const source = String(cfg.source ?? '');
    if (!routerSourceIsMidi(source)) return false;
    ensureNoteInput();
    return routerInputFromState(control, $midiExpressionState.expression) !== undefined;
  }
  function routerControlWith(control, curve) {
    const router = { ...control._children?.Router };
    if (Array.isArray(curve)) router.curve = curve;
    return { ...control, _children: { ...control._children, Router: router } };
  }
  // The curve editing rect (matches the renderer: header row + left ~52%).
  function routerCurveLayout(control) {
    const t = control?._children?.Transform ?? {};
    const w = numberOr(t.width, 0);
    const h = numberOr(t.height, 0);
    const curveW = Math.round((w - ROUTER_PAD * 2) * 0.52);
    const bodyH = Math.max(20, h - (ROUTER_PAD + ROUTER_HEADER) - ROUTER_PAD);
    const geom = routerGeometry(curveW + ROUTER_PAD * 2, bodyH + ROUTER_PAD * 2, ROUTER_PAD);
    return { geom, gy: ROUTER_HEADER };
  }
  function routerWorkingPoints(control) {
    const sess = sessionFor(control)?.routerCurve;
    return Array.isArray(sess) ? sess : routerCurvePoints(control);
  }
  // Inject the live input (+ any in-progress curve drag) and fan out on change.
  function applyRouterValueSource(control, resolved) {
    if (!isRouterControl(control)) return resolved;
    const base = resolved?.control ?? control;
    const router = base?._children?.Router;
    if (!router) return resolved;
    const input = routerInputLive(control);
    const next = { ...router, __input: input, __live: routerInputIsLive(control) };
    const sess = sessionFor(control);
    if (Array.isArray(sess?.routerCurve)) next.curve = sess.routerCurve;
    if (typeof sess?.routerDragIndex === 'number') next.__drag = sess.routerDragIndex;
    // A router with motion (utils/routerMotion.js; the Components showcase's Router) is told whether its
    // Demo may move the input drawn here (`testSignals`: never in an exported plug-in). Drawn only: what
    // it fans out below is the real input's.
    if (routerMoves(routerMotionOf(router))) next.__testSignals = testSignals;
    // Fan out the shaped destinations whenever the input moved (preview link).
    const id = getControlId(control);
    if (lastRouterInput[id] === undefined || Math.abs(lastRouterInput[id] - input) > 0.0015) {
      lastRouterInput[id] = input;
      emitControlPortFanout({ ...base, _children: { ...base._children, Router: next } }, 'continuous');
    }
    return { ...resolved, control: { ...base, _children: { ...base._children, Router: next } } };
  }
  // Pointer-down on a transfer-curve node starts dragging it.
  function handleRouterPointerDown(control, localPoint) {
    if (!isRouterControl(control) || routerConfig(control).editable === false) return false;
    const { geom, gy } = routerCurveLayout(control);
    const pts = routerWorkingPoints(control);
    const hit = routerHitNode(pts, geom, localPoint.x, localPoint.y - gy, 12);
    if (hit < 0) return false;
    routerDrag = { id: getControlId(control), index: hit };
    patchControlSession(getControlId(control), { routerDragIndex: hit });
    return true;
  }
  // Drag a curve node: ends keep their x (0/1), interior x stays between neighbours.
  function moveRouterDrag(control, localPoint) {
    const { geom, gy } = routerCurveLayout(control);
    const pts = routerWorkingPoints(control).map((p) => ({ ...p }));
    const node = pts[routerDrag.index];
    if (!node) return;
    const norm = routerNodeFromPx(localPoint.x, localPoint.y - gy, geom);
    const isFirst = routerDrag.index === 0;
    const isLast = routerDrag.index === pts.length - 1;
    node.x = isFirst ? 0 : isLast ? 1 : Math.max(pts[routerDrag.index - 1].x, Math.min(pts[routerDrag.index + 1].x, norm.x));
    node.y = norm.y;
    patchControlSession(getControlId(control), { routerCurve: pts });
  }
  function releaseRouterDrag(control) {
    const sess = sessionFor(control)?.routerCurve;
    if (Array.isArray(sess)) updateControlProperty(getControlId(control), 'Router.curve', sess);
    patchControlSession(getControlId(control), { routerCurve: undefined, routerDragIndex: undefined });
  }

  // --- Timbre Space: control by meaning — blend patch anchors with the puck ---
  const TIMBRE_PAD = 10;
  let timbreDrag = null;   // { id, kind: 'puck' | 'anchor', index }
  function isTimbreControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'Timbre';
  }
  function timbreGeomFor(control) {
    const t = control?._children?.Transform ?? {};
    return timbreGeometry(numberOr(t.width, 0), numberOr(t.height, 0), TIMBRE_PAD);
  }
  function timbreWorkingAnchors(control) {
    const sess = sessionFor(control)?.timbreAnchors;
    return Array.isArray(sess) ? sess : timbreAnchors(control);
  }
  function timbrePuckWorking(control) {
    const sess = sessionFor(control);
    const cfg = timbreConfig(control);
    return {
      x: typeof sess?.timbreX === 'number' ? sess.timbreX : numberOr(cfg.x, 0.5),
      y: typeof sess?.timbreY === 'number' ? sess.timbreY : numberOr(cfg.y, 0.5),
    };
  }
  function timbreControlWith(control, puck, anchors) {
    const timbre = { ...control._children?.Timbre, __x: puck.x, __y: puck.y };
    if (Array.isArray(anchors)) timbre.anchors = anchors;
    return { ...control, _children: { ...control._children, Timbre: timbre } };
  }
  // Inject the live puck (+ any anchor drag) and mark what's being dragged.
  function applyTimbreValueSource(control, resolved) {
    if (!isTimbreControl(control)) return resolved;
    const base = resolved?.control ?? control;
    const timbre = base?._children?.Timbre;
    if (!timbre) return resolved;
    const sess = sessionFor(control);
    const puck = timbrePuckWorking(control);
    const next = { ...timbre, __x: puck.x, __y: puck.y };
    if (Array.isArray(sess?.timbreAnchors)) next.anchors = sess.timbreAnchors;
    if (sess?.timbreDrag) next.__drag = sess.timbreDrag;
    // A timbre pad with motion (utils/timbreMotion.js; the Components showcase's Timbre) is told whether
    // its Demo may move the puck drawn here (`testSignals`: never in an exported plug-in). Drawn only:
    // the blend it sends is the real puck's.
    if (timbreMoves(timbreMotionOf(timbre))) next.__testSignals = testSignals;
    return { ...resolved, control: { ...base, _children: { ...base._children, Timbre: next } } };
  }
  // Pointer-down: grab an anchor if one is under the cursor, else jump + drag puck.
  function handleTimbrePointerDown(control, localPoint) {
    if (!isTimbreControl(control) || timbreConfig(control).editable === false) return false;
    const id = getControlId(control);
    const geom = timbreGeomFor(control);
    const hit = timbreHitAnchor(control, geom, localPoint.x, localPoint.y, 13);
    if (hit >= 0) {
      timbreDrag = { id, kind: 'anchor', index: hit };
      patchControlSession(id, { timbreDrag: `anchor:${hit}` });
      return true;
    }
    const p = timbreFromPx(localPoint.x, localPoint.y, geom);
    timbreDrag = { id, kind: 'puck', index: -1 };
    patchControlSession(id, { timbreX: p.x, timbreY: p.y, timbreDrag: 'puck' });
    emitControlPortFanout(timbreControlWith(control, p), 'continuous');
    return true;
  }
  // Drag the puck (blend) or an anchor (reposition a patch on the pad).
  function moveTimbreDrag(control, localPoint) {
    const geom = timbreGeomFor(control);
    const p = timbreFromPx(localPoint.x, localPoint.y, geom);
    if (timbreDrag.kind === 'anchor') {
      const anchors = timbreWorkingAnchors(control).map((a) => ({ ...a }));
      if (anchors[timbreDrag.index]) { anchors[timbreDrag.index].x = p.x; anchors[timbreDrag.index].y = p.y; }
      patchControlSession(getControlId(control), { timbreAnchors: anchors });
      emitControlPortFanout(timbreControlWith(control, timbrePuckWorking(control), anchors), 'continuous');
    } else {
      patchControlSession(getControlId(control), { timbreX: p.x, timbreY: p.y });
      emitControlPortFanout(timbreControlWith(control, p), 'continuous');
    }
  }
  // The drag arrives as an ARGUMENT rather than being read off the module variable, because the
  // caller clears that variable before calling — and used to clear it one line too early, so this
  // read threw on the null and the position was never committed. Taking it explicitly means the
  // call order cannot break the function again.
  function releaseTimbreDrag(control, drag) {
    const id = getControlId(control);
    const sess = sessionFor(control);
    if (!drag) return;
    if (drag.kind === 'anchor' && Array.isArray(sess?.timbreAnchors)) {
      updateControlProperty(id, 'Timbre.anchors', sess.timbreAnchors);
      emitControlPortFanout(timbreControlWith(control, timbrePuckWorking(control), sess.timbreAnchors), 'commit');
    } else if (drag.kind === 'puck') {
      const puck = timbrePuckWorking(control);
      updateControlProperty(id, 'Timbre.x', puck.x);
      updateControlProperty(id, 'Timbre.y', puck.y);
      emitControlPortFanout(timbreControlWith(control, puck), 'commit');
    }
    patchControlSession(id, { timbreAnchors: undefined, timbreDrag: undefined, timbreX: undefined, timbreY: undefined });
  }

  // --- Turing Modulator: a stepped generative sequence that locks or evolves --
  // Same self-running clock as the Orbit/Looper (phase advances by rate/length).
  // The evolving register lives in the session: when the step index advances, the
  // incoming step mutates with probability = randomness (Math.random supplies the
  // roll + new value; the pure mutateStep decides). Step bars are draggable to
  // seed/edit the sequence. Generative mutations stay ephemeral (session only).
  const TURING_PAD = 8;
  const turingPhaseState = {};   // { [id]: phase 0..1 }
  const turingLastIdx = {};      // { [id]: last step index }
  const turingJumpState = {};    // { [id]: transport jump counter seen }
  let turingTickerRunning = false;
  let turingLastMs = 0;
  let turingDrag = null;         // { id } while painting step bars
  function isTuringControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'Turing';
  }
  function turingControls() {
    return allControls.filter((c) => isTuringControl(c));
  }
  function turingPhaseFor(control) {
    const id = getControlId(control);
    // A seek made while no preview ran (stores/componentPhases.js) is where it starts, as the arp's.
    if (turingPhaseState[id] === undefined) {
      const sought = takePendingPhase(id);
      if (sought !== undefined) turingPhaseState[id] = sought;
    }
    if (turingPhaseState[id] !== undefined) return turingPhaseState[id];
    return ((numberOr(turingConfig(control).phase, 0) % 1) + 1) % 1;
  }
  function turingLiveSteps(control) {
    const sess = sessionFor(control)?.turingSteps;
    return Array.isArray(sess) ? sess : turingSteps(control);
  }
  // The register a running machine mutates is its own copy, in the session: a change to the
  // panel's steps (a script's step() or fill(), the inspector) was never heard again once it had
  // mutated. So a change to the stored steps starts the register from them (the Turing Machine's
  // review, docs/design/api-descriptions-handoff.md).
  const turingStoredSteps = {};   // { [id]: the stored steps last seen, as JSON }
  $effect(() => {
    for (const c of turingControls()) {
      const id = getControlId(c);
      const seen = JSON.stringify(turingConfig(c).steps ?? null);
      if (turingStoredSteps[id] !== undefined && turingStoredSteps[id] !== seen) {
        untrack(() => { if (Array.isArray(sessionFor(c)?.turingSteps)) patchControlSession(id, { turingSteps: undefined }); });
      }
      turingStoredSteps[id] = seen;
    }
  });
  /** The step the renderer highlights: its `head`, from the phase this injects. `raw` is the
      document's control, which the phase is kept under. */
  function turingShownStep(control, raw = control) {
    return turingStepIndex(turingControlWith(control, turingPhaseFor(raw)));
  }
  function turingControlWith(control, phase, steps) {
    const turing = { ...control._children?.Turing, __phase: phase };
    if (Array.isArray(steps)) turing.__steps = steps;
    return { ...control, _children: { ...control._children, Turing: turing } };
  }
  function ensureTuringTicker() {
    if (turingTickerRunning) return;
    turingTickerRunning = true;
    turingLastMs = Date.now();
    const loop = () => {
      if (surfaceDestroyed) { turingTickerRunning = false; return; }
      const running = turingControls().filter((c) => turingConfig(c).running !== false);
      if (!running.length) { turingTickerRunning = false; return; } // self-stop
      const now = Date.now();
      const dt = Math.min(0.1, Math.max(0, (now - turingLastMs) / 1000));
      turingLastMs = now;
      for (const c of running) {
        const id = getControlId(c);
        const len = turingLength(c);
        let phase; let idx;
        if (turingSynced(c)) {
          // Position in, step out — same rule as the Arp. A stopped transport
          // holds the register where it is rather than freezing it mid-mutation
          // at some arbitrary point, because the step index is a function of
          // the position and the position isn't moving.
          const beats = transportBeatsNow();
          phase = turingSyncedPhaseAt(beats, c);
          idx = turingSyncedStepAt(beats, c);
          turingPhaseState[id] = phase;
          // Same rule as the Arp: a host locate must not look like the
          // sequence advanced, or the register mutates for steps it skipped.
          const jump = transportJumpSeq();
          const jumped = turingJumpState[id] !== jump;
          turingJumpState[id] = jump;
          if (jumped || !isTransportRunning()) {
            turingLastIdx[id] = idx;
            emitClockFanout(turingControlWith(c, phase, turingLiveSteps(c)), now, 'turing');
            continue;
          }
        } else {
          const prev = turingPhaseState[id] ?? turingPhaseFor(c);
          phase = (prev + (turingStepsPerSecond(c) / len) * dt) % 1;
          turingPhaseState[id] = phase;
          raiseComponentCycle(c, phase, prev);
          idx = Math.max(0, Math.min(len - 1, Math.floor(phase * len)));
        }
        // Mutate when the step index advances (skip while the user is editing it).
        if (turingLastIdx[id] !== idx) {
          // Synced, the phase belongs to the transport, so the wrap is the index going back.
          if (turingSynced(c) && turingLastIdx[id] > idx) raiseComponentCycle(c, 0, 1);
          turingLastIdx[id] = idx;
          if (!(turingDrag && turingDrag.id === id)) {
            const randomness = Math.max(0, Math.min(1, numberOr(turingConfig(c).randomness, 0)));
            if (randomness > 0) {
              const base = turingLiveSteps(c);
              const mutated = mutateStep(base, idx, Math.random(), Math.random(), randomness);
              patchControlSession(id, { turingSteps: mutated });
            }
          }
          // The step, with the value the register now holds at it — which is the whole point of
          // this component, and the one number a script would otherwise have to go and fetch.
          const live = turingLiveSteps(c);
          raiseComponent(c, 'onStep', { index: idx + 1, of: len, notes: [], value: live[idx] });
        }
        emitClockFanout(turingControlWith(c, phase, turingLiveSteps(c)), now, 'turing');
      }
      orbitFrame(loop);
    };
    orbitFrame(loop);
  }
  function applyTuringValueSource(control, resolved) {
    if (!isTuringControl(control)) return resolved;
    const base = resolved?.control ?? control;
    const turing = base?._children?.Turing;
    if (!turing) return resolved;
    if (turing.running !== false) { ensureTuringTicker(); void shownSteps[getControlId(control)]; }
    const next = { ...turing, __phase: turingPhaseFor(control) };
    const sess = sessionFor(control)?.turingSteps;
    if (Array.isArray(sess)) next.__steps = sess;
    // A Turing machine with motion (utils/turingMotion.js; the Components showcase's Turing machine) is
    // told whether its Demo may draw here (`testSignals`: never in an exported plug-in) and whether a hand
    // is on its bars, which takes the Demo over. Drawn only: the register it sends is the real one.
    if (turingMoves(turingMotionOf(turing))) {
      next.__testSignals = testSignals;
      if (sessionFor(control)?.turingHeld === true) next.__held = true;
    }
    return { ...resolved, control: { ...base, _children: { ...base._children, Turing: next } } };
  }
  function turingGeomFor(control) {
    const t = control?._children?.Transform ?? {};
    const showGate = turingConfig(control).showGate !== false;
    return turingGeometry(numberOr(t.width, 0), numberOr(t.height, 0) - (showGate ? 10 : 0), turingLength(control), TURING_PAD);
  }
  // Set the step under the cursor to the pointer's value (paint the sequence).
  function paintTuringStep(control, localPoint) {
    const geom = turingGeomFor(control);
    const i = stepAtPoint(geom, localPoint.x, turingLength(control));
    if (i < 0) return;
    const v = valueFromY(geom, localPoint.y);
    const steps = turingLiveSteps(control).slice();
    steps[i] = v;
    patchControlSession(getControlId(control), { turingSteps: steps });
    emitClockFanout(turingControlWith(control, turingPhaseFor(control), steps), Date.now(), 'turing');
  }
  function handleTuringPointerDown(control, localPoint) {
    if (!isTuringControl(control) || turingConfig(control).editable === false) return false;
    const geom = turingGeomFor(control);
    if (stepAtPoint(geom, localPoint.x, turingLength(control)) < 0) return false;
    turingDrag = { id: getControlId(control) };
    patchControlSession(getControlId(control), { turingHeld: true });
    paintTuringStep(control, localPoint);
    return true;
  }
  function releaseTuringDrag(control) {
    patchControlSession(getControlId(control), { turingHeld: undefined });
    const sess = sessionFor(control)?.turingSteps;
    if (Array.isArray(sess)) updateControlProperty(getControlId(control), 'Turing.steps', sess);
    // Keep the session register so evolution continues from the edited seed.
  }

  // --- Kinetic Modulator: a physics ball you fling around a box ---------------
  // The physics integration is stateful, so the evolving ball state (+ trail)
  // lives in plain maps advanced by the shared clock; the pure stepKinetic does
  // the maths. Fling: drag sets position and derives a throw velocity; on release
  // the ball flies off and the ticker takes over. Generative state is ephemeral.
  const KINETIC_PAD = 8;
  const kineticStateMap = {};   // id -> { x, y, vx, vy, bounced }
  const kineticTrailMap = {};   // id -> [{ x, y }...]
  let kineticTickerRunning = false;
  let kineticLastMs = 0;
  let kineticDrag = null;       // { id, lastX, lastY, lastT } while flinging
  function isKineticControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'Kinetic';
  }
  function kineticControls() {
    return allControls.filter((c) => isKineticControl(c));
  }
  function kineticStateFor(control) {
    return kineticStateMap[getControlId(control)] ?? kineticInitial(control);
  }
  // A running ball moves from its own state, and the stored launch (`initial`) was read only before
  // its first frame: a script's launch() or velocity() was never seen once it ran. So a change to
  // the launch throws the ball again from it (the Kinetic Modulator's review,
  // docs/design/api-descriptions-handoff.md).
  const kineticStoredLaunch = {};   // { [id]: the stored launch last seen, as JSON }
  /** Throw the ball again from a launch that changed; true when it did. Plain maps, so it is safe
   *  where the ball is drawn (applyKineticValueSource) as well as in the effect below. */
  function rethrowOnNewLaunch(c) {
    const id = getControlId(c);
    const seen = JSON.stringify(kineticConfig(c).initial ?? null);
    const changed = kineticStoredLaunch[id] !== undefined && kineticStoredLaunch[id] !== seen;
    if (changed) {
      kineticStateMap[id] = { ...kineticInitial({ ...c, _children: { ...c._children, Kinetic: { ...kineticConfig(c), __state: undefined } } }), bounced: false };
    }
    kineticStoredLaunch[id] = seen;
    return changed;
  }
  $effect(() => {
    for (const c of kineticControls()) {
      if (untrack(() => rethrowOnNewLaunch(c)) && kineticConfig(c).running !== false) untrack(() => ensureKineticTicker());
    }
  });
  function kineticControlWith(control, state, trail, extra) {
    const k = { ...control._children?.Kinetic, __state: state };
    if (Array.isArray(trail)) k.__trail = trail;
    if (extra) Object.assign(k, extra);
    return { ...control, _children: { ...control._children, Kinetic: k } };
  }
  const kineticBeatsState = {};   // id -> last transport reading, for synced balls
  function pushKineticTrail(id, state) {
    const tr = kineticTrailMap[id] ?? [];
    tr.push({ x: state.x, y: state.y });
    while (tr.length > 16) tr.shift();
    kineticTrailMap[id] = tr;
  }
  function ensureKineticTicker() {
    if (kineticTickerRunning) return;
    kineticTickerRunning = true;
    kineticLastMs = Date.now();
    const loop = () => {
      if (surfaceDestroyed) { kineticTickerRunning = false; return; }
      const active = kineticControls().filter((c) => kineticConfig(c).running !== false || (kineticDrag && kineticDrag.id === getControlId(c)));
      if (!active.length) { kineticTickerRunning = false; return; } // self-stop
      const now = Date.now();
      const dt = Math.min(0.05, Math.max(0, (now - kineticLastMs) / 1000));
      kineticLastMs = now;
      for (const c of active) {
        const id = getControlId(c);
        if (kineticDrag && kineticDrag.id === id) continue; // driven by the fling drag
        const params = kineticParams(c);
        const prev = kineticStateMap[id] ?? kineticInitial(c);
        // Synced, the sim advances in MUSICAL time: the step is the beats that
        // passed, converted at the 120bpm reference, so tempo scales the motion
        // and a stopped transport freezes the ball. This one can't be made
        // drift-free — it's an integrator, there's nothing to recompute from.
        let step = dt;
        if (kineticSynced(c)) {
          const beats = transportBeatsNow();
          const before = kineticBeatsState[id];
          kineticBeatsState[id] = beats;
          if (!isTransportRunning() || before === undefined) continue;
          step = Math.min(0.05, musicalDelta(before, beats));
          if (step <= 0) continue;
        }
        let next = stepKinetic(prev, step, params);
        // Keep-alive: a nearly-stalled ball gets a fresh random kick.
        if (params.keepAlive > 0 && Math.hypot(next.vx, next.vy) < 0.05) {
          next = { ...next, ...kineticKick(next, params.keepAlive, Math.random(), Math.random()) };
        }
        kineticStateMap[id] = next;
        pushKineticTrail(id, next);
        // stepKinetic already reports the wall it hit; nothing was listening.
        if (next.bounced && !prev.bounced) {
          raiseComponent(c, 'onBounce', { x: next.x, y: next.y, vx: next.vx, vy: next.vy });
        }
        emitClockFanout(kineticControlWith(c, next, null, { __bounce: next.bounced }), now, 'kinetic');
      }
      orbitFrame(loop);
    };
    orbitFrame(loop);
  }
  function applyKineticValueSource(control, resolved) {
    if (!isKineticControl(control)) return resolved;
    const base = resolved?.control ?? control;
    const k = base?._children?.Kinetic;
    if (!k) return resolved;
    const id = getControlId(control);
    // Here as well as in the effect: the effect runs after this has drawn, and a STOPPED ball has
    // nothing to draw it again, so a new launch was not shown until the ball was started — it sat
    // where the factory launch (a new Kinetic runs) had left it, then jumped.
    rethrowOnNewLaunch(control);
    if (k.running !== false || (kineticDrag && kineticDrag.id === id)) { ensureKineticTicker(); void orbitClock; }
    const next = { ...k, __state: kineticStateMap[id] ?? kineticInitial(control), __trail: kineticTrailMap[id] ?? [] };
    if (kineticDrag && kineticDrag.id === id) next.__drag = true;
    // A kinetic with motion (utils/kineticMotion.js; the Components showcase's Kinetic) is told whether its
    // Demo may move a ball of its own here (`testSignals`: never in an exported plug-in). Drawn only.
    if (kineticMoves(kineticMotionOf(k))) next.__testSignals = testSignals;
    return { ...resolved, control: { ...base, _children: { ...base._children, Kinetic: next } } };
  }
  function kineticGeomFor(control) {
    const t = control?._children?.Transform ?? {};
    return kineticGeometry(numberOr(t.width, 0), numberOr(t.height, 0), KINETIC_PAD);
  }
  function handleKineticPointerDown(control, localPoint) {
    if (!isKineticControl(control) || kineticConfig(control).editable === false) return false;
    const geom = kineticGeomFor(control);
    const p = kineticFromPx(localPoint.x, localPoint.y, geom);
    const id = getControlId(control);
    kineticDrag = { id, lastX: p.x, lastY: p.y, lastT: Date.now() };
    kineticStateMap[id] = { x: p.x, y: p.y, vx: 0, vy: 0, bounced: false };
    ensureKineticTicker();
    return true;
  }
  // Track the finger and derive a throw velocity from its recent movement.
  function moveKineticDrag(control, localPoint) {
    const geom = kineticGeomFor(control);
    const p = kineticFromPx(localPoint.x, localPoint.y, geom);
    const now = Date.now();
    const dt = Math.max(0.001, (now - kineticDrag.lastT) / 1000);
    const id = getControlId(control);
    const vx = (p.x - kineticDrag.lastX) / dt;
    const vy = (p.y - kineticDrag.lastY) / dt;
    kineticStateMap[id] = { x: p.x, y: p.y, vx, vy, bounced: false };
    pushKineticTrail(id, kineticStateMap[id]);
    kineticDrag.lastX = p.x; kineticDrag.lastY = p.y; kineticDrag.lastT = now;
    emitControlPortFanout(kineticControlWith(control, kineticStateMap[id]), 'continuous');
    orbitClock = now;
  }
  // Release: clamp the fling velocity; the ticker integrates from here.
  function releaseKineticDrag(control) {
    const id = getControlId(control);
    const st = kineticStateMap[id];
    if (st) {
      const cap = kineticParams(control).maxSpeed * 1.5;
      const sp = Math.hypot(st.vx, st.vy);
      if (sp > cap) { const kk = cap / sp; kineticStateMap[id] = { ...st, vx: st.vx * kk, vy: st.vy * kk }; }
    }
    ensureKineticTicker();
  }

  // --- Preset Constellation: recall/morph a preset library; wander the probe --
  const constPhaseState = {};   // { [id]: wander phase 0..1 }
  let constTickerRunning = false;
  let constLastMs = 0;
  let constDrag = null;         // { id, kind: 'probe' | 'star', index }
  function isConstControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'Constellation';
  }
  function constControls() { return allControls.filter((c) => isConstControl(c)); }
  function constGeomFor(control) {
    const t = control?._children?.Transform ?? {};
    return constellationGeometry(numberOr(t.width, 0), numberOr(t.height, 0), 10);
  }
  function constWorkingPresets(control) {
    const s = sessionFor(control)?.constPresets;
    return Array.isArray(s) ? s : constellationPresets(control);
  }
  function constModelProbe(control) {
    const cfg = constellationConfig(control);
    return { x: numberOr(cfg.probeX, 0.5), y: numberOr(cfg.probeY, 0.5) };
  }
  function constControlWith(control, probe, presets) {
    const con = { ...control._children?.Constellation, __probeX: probe.x, __probeY: probe.y };
    if (Array.isArray(presets)) con.presets = presets;
    return { ...control, _children: { ...control._children, Constellation: con } };
  }
  function ensureConstTicker() {
    if (constTickerRunning) return;
    constTickerRunning = true;
    constLastMs = Date.now();
    const loop = () => {
      if (surfaceDestroyed) { constTickerRunning = false; return; }
      const running = constControls().filter((c) => constellationConfig(c).running === true);
      if (!running.length) { constTickerRunning = false; return; } // self-stop
      const now = Date.now();
      const dt = Math.min(0.1, Math.max(0, (now - constLastMs) / 1000));
      constLastMs = now;
      for (const c of running) {
        const id = getControlId(c);
        if (constDrag && constDrag.id === id) continue;      // manual override
        // Synced, the wander cycle is a bar count: the probe reaches the same
        // point of the field on the same bar every time round.
        const phase = constellationSynced(c)
          ? cyclePhaseAt(transportBeatsNow(), constellationWanderBars(c), transportBeatsPerBar())
          : ((constPhaseState[id] ?? 0) + numberOr(constellationConfig(c).wanderRate, 0.08) * dt) % 1;
        constPhaseState[id] = phase;
        emitClockFanout(constControlWith(c, wanderPos(phase)), now, 'constellation');
      }
      orbitFrame(loop);
    };
    orbitFrame(loop);
  }
  // Inject the live probe (drag > wander > committed) + any star drag + marker.
  function applyConstellationValueSource(control, resolved) {
    if (!isConstControl(control)) return resolved;
    const base = resolved?.control ?? control;
    const con = base?._children?.Constellation;
    if (!con) return resolved;
    const id = getControlId(control);
    const running = con.running === true;
    if (running) { ensureConstTicker(); void orbitClock; }
    const sess = sessionFor(control);
    let probe;
    if (typeof sess?.constX === 'number') probe = { x: sess.constX, y: sess.constY };
    else if (running) probe = wanderPos(constPhaseState[id] ?? 0);
    else probe = { x: numberOr(con.probeX, 0.5), y: numberOr(con.probeY, 0.5) };
    const next = { ...con, __probeX: probe.x, __probeY: probe.y };
    if (Array.isArray(sess?.constPresets)) next.presets = sess.constPresets;
    if (sess?.constDrag) next.__drag = sess.constDrag;
    // A constellation with motion (utils/constellationMotion.js; the Components showcase's
    // Constellation) is told whether its Demo may move the probe drawn here (`testSignals`: never in an
    // exported plug-in). Drawn only: the blend it sends is the real probe's.
    if (constellationMoves(constellationMotionOf(con))) next.__testSignals = testSignals;

    // Snap mode recalls the nearest star exactly, so "which star" is a discrete moment. Blend mode
    // is a continuous morph and has none — nothing is recalled, so nothing is reported.
    if (String(con.mode ?? 'blend') === 'snap') {
      const near = nearestPreset(Array.isArray(next.presets) ? next.presets : [], probe.x, probe.y);
      const previous = componentLastPreset[id];
      const nowId = String(near?.id ?? '');
      componentLastPreset[id] = nowId;
      if (previous !== undefined && previous !== nowId && nowId) {
        afterDraw(() => raiseComponent(control, 'onRecall', { id: nowId, label: String(near?.label ?? '') }));
      }
    }
    return { ...resolved, control: { ...base, _children: { ...base._children, Constellation: next } } };
  }
  // Pointer-down: grab a preset star if under the cursor, else jump + drag probe.
  function handleConstellationPointerDown(control, localPoint) {
    if (!isConstControl(control) || constellationConfig(control).editable === false) return false;
    const id = getControlId(control);
    const geom = constGeomFor(control);
    const hit = constellationHitPreset(control, geom, localPoint.x, localPoint.y, 13);
    if (hit >= 0) {
      constDrag = { id, kind: 'star', index: hit };
      patchControlSession(id, { constDrag: `star:${hit}` });
      return true;
    }
    const p = constellationFromPx(localPoint.x, localPoint.y, geom);
    constDrag = { id, kind: 'probe', index: -1 };
    patchControlSession(id, { constX: p.x, constY: p.y, constDrag: 'probe' });
    emitControlPortFanout(constControlWith(control, p), 'continuous');
    return true;
  }
  function moveConstDrag(control, localPoint) {
    const geom = constGeomFor(control);
    const p = constellationFromPx(localPoint.x, localPoint.y, geom);
    if (constDrag.kind === 'star') {
      const presets = constWorkingPresets(control).map((x) => ({ ...x }));
      if (presets[constDrag.index]) { presets[constDrag.index].x = p.x; presets[constDrag.index].y = p.y; }
      patchControlSession(getControlId(control), { constPresets: presets });
      emitControlPortFanout(constControlWith(control, constModelProbe(control), presets), 'continuous');
    } else {
      patchControlSession(getControlId(control), { constX: p.x, constY: p.y });
      emitControlPortFanout(constControlWith(control, p), 'continuous');
    }
  }
  // Same shape as releaseTimbreDrag above, and it had the same defect: the caller nulls constDrag
  // before calling, so reading `.kind` here threw and the star or probe position was lost.
  function releaseConstDrag(control, drag) {
    const id = getControlId(control);
    const sess = sessionFor(control);
    if (!drag) return;
    if (drag.kind === 'star' && Array.isArray(sess?.constPresets)) {
      updateControlProperty(id, 'Constellation.presets', sess.constPresets);
    } else if (drag.kind === 'probe' && typeof sess?.constX === 'number') {
      updateControlProperty(id, 'Constellation.probeX', sess.constX);
      updateControlProperty(id, 'Constellation.probeY', sess.constY);
    }
    patchControlSession(id, { constPresets: undefined, constX: undefined, constY: undefined, constDrag: undefined });
  }

  // --- Constraint Cell: drag a member bar; the rule moves the others ----------
  let constraintDrag = null;    // { id, index } while dragging a member bar
  function isConstraintControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'Constraint';
  }
  function constraintGeomFor(control) {
    const t = control?._children?.Transform ?? {};
    const count = Math.max(1, constraintMembers(control).length);
    return constraintGeometry(numberOr(t.width, 0), numberOr(t.height, 0), count, 8, 16);
  }
  function constraintWorkingValues(control) {
    const sess = sessionFor(control)?.constraintValues;
    return Array.isArray(sess) ? sess : constraintMembers(control).map((m) => m.value);
  }
  function constraintControlWith(control, values) {
    return { ...control, _children: { ...control._children, Constraint: { ...control._children?.Constraint, __values: values } } };
  }
  // Inject the live (in-progress) values + dragged index onto the resolved cell.
  function applyConstraintValueSource(control, resolved) {
    if (!isConstraintControl(control)) return resolved;
    const base = resolved?.control ?? control;
    const c = base?._children?.Constraint;
    if (!c) return resolved;
    const sess = sessionFor(control);
    // A constraint with motion (utils/constraintMotion.js; the Components showcase's Constraint) is told
    // whether its Demo may move its bars here (`testSignals`: never in an exported plug-in). Drawn only: a
    // hand dragging a bar takes it over, and what is sent is the real values.
    const moves = constraintMoves(constraintMotionOf(c));
    if (!moves && !Array.isArray(sess?.constraintValues) && sess?.constraintDrag === undefined) return resolved;
    const next = { ...c };
    if (moves) next.__testSignals = testSignals;
    if (Array.isArray(sess?.constraintValues)) next.__values = sess.constraintValues;
    if (typeof sess?.constraintDrag === 'number') next.__drag = sess.constraintDrag;
    return { ...resolved, control: { ...base, _children: { ...base._children, Constraint: next } } };
  }
  // Set the dragged member from the pointer's Y, then run the solver.
  function solveConstraintFrom(control, localPoint) {
    const geom = constraintGeomFor(control);
    const nv = constraintValueFromY(geom, localPoint.y);
    const working = constraintWorkingValues(control);
    const next = applyConstraint(working, constraintMode(control), constraintDrag.index, nv, { minGap: numberOr(constraintConfig(control).minGap, 0) });
    patchControlSession(getControlId(control), { constraintValues: next });
    emitControlPortFanout(constraintControlWith(control, next), 'continuous');
  }
  function handleConstraintPointerDown(control, localPoint) {
    if (!isConstraintControl(control) || constraintConfig(control).editable === false) return false;
    const geom = constraintGeomFor(control);
    const idx = barAtPoint(geom, localPoint.x, constraintMembers(control).length);
    if (idx < 0) return false;
    constraintDrag = { id: getControlId(control), index: idx };
    // Seed the working values from the model so the solver has a base.
    patchControlSession(getControlId(control), { constraintValues: constraintMembers(control).map((m) => m.value), constraintDrag: idx });
    solveConstraintFrom(control, localPoint);
    return true;
  }
  function releaseConstraintDrag(control) {
    const sess = sessionFor(control)?.constraintValues;
    if (Array.isArray(sess)) {
      const members = constraintMembers(control).map((m, i) => ({ ...m, value: Math.max(0, Math.min(1, numberOr(sess[i], m.value))) }));
      updateControlProperty(getControlId(control), 'Constraint.members', members);
      emitControlPortFanout(constraintControlWith(control, members.map((m) => m.value)), 'commit');
    }
    patchControlSession(getControlId(control), { constraintValues: undefined, constraintDrag: undefined });
  }

  // --- Note input echo: light the note controls from INCOMING MIDI ------------
  // One listener, one held-note model, four consumers. Every note-playing
  // control can mirror what's arriving on the hardware input, which turns the
  // Chord Pad into a chord analyser, the Drum Pads into a sequencer monitor, and
  // lets the Arp be driven from an external keyboard.
  let noteInputStarted = false;
  function ensureNoteInput() {
    if (noteInputStarted) return;
    noteInputStarted = true;
    startNoteInputListener();
  }
  // The notes a control should echo, honouring its channel filter (0 = omni).
  // Returns [] when the control has echo switched off, so nothing is drawn and
  // no work is done for the common case.
  function echoNotesFor(cfg) {
    if (cfg?.echo !== true) return [];
    ensureNoteInput();
    return inputHeldNotes($midiNoteState.notes, numberOr(cfg.echoChannel, 0));
  }
  // How hard each echoed note is being played (poly pressure if a finger is
  // leaning on it, else the velocity it was struck at) so the echo can show
  // dynamics instead of just on/off.
  function echoLevelsFor(cfg) {
    if (cfg?.echo !== true) return null;
    ensureNoteInput();
    return noteLevels($midiNoteState.notes, $midiExpressionState.expression, numberOr(cfg.echoChannel, 0));
  }

  // --- Chord Pad: PLAY the synth (MIDI notes, not parameters) -----------------
  // The only control here that emits notes: pressing a pad sends note-on for each
  // chord tone (optionally strummed), releasing sends note-off. Notes go out as
  // raw MIDI via the same bridge action the scripting runtime uses, so they reach
  // whatever hardware output the 'mainSynth' role holds. Held pads + sounding
  // notes live in the session so the renderer can light up.
  const chordHeld = {};         // id -> { [padId]: number[] }  (sounding notes per pad)
  const chordStrumTimers = {};  // id -> Map(padId, Set(timeoutId))
  let chordPress = null;        // { id, padId } while a pad is held by the pointer
  function isChordPadControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'ChordPad';
  }
  // Set once anything on this panel actually sounds a note. Auto-panic on exit
  // checks it, so closing a panel that never played stays silent instead of
  // firing 64 messages at the rig for no reason.
  let sentAnyNote = false;
  /**
   * Which device the panel's notes are played to.
   *
   * Resolved from the panel itself, exactly as the transport's clock already was — see
   * resolveClockDevice, whose own comment records that this used to be the literal string
   * 'mainSynth' in six places and that a panel naming any other device had its messages dropped
   * with no way to find out. sendNoteBytes was the seventh, and it was still there: every
   * note-playing control — the ribbon, the chord pad, the drum pads, the arp — played to a device
   * called `mainSynth` whatever the panel was for. On the AN1x panel, whose device is "Yamaha
   * AN1x", that is a device nobody configured, so the note resolved no mapping and went nowhere.
   *
   * A panel that names exactly one device is unambiguous; one that names several needs to be asked,
   * and until there is somewhere to ask, sending to the first of them would be a guess with a synth
   * on the end of it. Empty means nothing is sent, which is the honest outcome.
   */
  let noteDeviceRole = $derived(resolveClockDevice('', countRolesInPanels([panel]).keys()));

  function sendNoteBytes(bytes, actionId, sourceType = '', sourceId = '') {
    if ((bytes?.[0] & 0xF0) === 0x90) sentAnyNote = true;
    if (noteDeviceRole) {
      triggerRawMidiAction({ deviceRole: noteDeviceRole, actionId, message: bytesToHex(bytes), dryRun: false });
    }
    // Every note the panel plays passes through here, which is what makes
    // "record what I just played" one tap instead of six integrations.
    const tapped = noteOutputFromBytes(bytes, sourceType, sourceId);
    if (tapped) publishNoteOutput(tapped);
  }
  // Push the union of every held pad's notes into the session (for the renderer).
  function syncChordSession(control) {
    const id = getControlId(control);
    const map = chordHeld[id] ?? {};
    const padIds = Object.keys(map);
    const notes = [...new Set(padIds.flatMap((k) => map[k]))].sort((a, b) => a - b);
    patchControlSession(id, { chordHeldIds: padIds, chordNotes: notes });
  }
  function chordNoteOn(control, padId, notes) {
    const id = getControlId(control);
    const cfg = chordPadConfig(control);
    const ch = chordPadChannel(control);
    const vel = chordPadVelocity(control);
    const strum = Math.max(0, numberOr(cfg.strumMs, 0));
    (chordHeld[id] ??= {})[padId] = notes;
    // The event fires either way, including when the pad is feeding an Arp and stays silent: the
    // pad WAS struck, and a script lighting it should not care who plays the notes.
    raiseComponent(control, 'onHit', { id: padId, note: notes[0], notes: [...notes], velocity: vel });
    // Feeding an Arp? Record the held notes (the Arp reads them, the renderer
    // lights up) but stay silent — the Arp does the playing.
    if (chordPadFeedsArp(control)) { syncChordSession(control); return; }
    notes.forEach((note, i) => {
      if (strum > 0 && i > 0) {
        const timers = (chordStrumTimers[id] ??= new Map());
        const pending = timers.get(padId) ?? new Set();
        timers.set(padId, pending);
        const t = setTimeout(() => {
          pending.delete(t);
          if (pending.size === 0) timers.delete(padId);
          // A release can happen before a later strummed voice is due. Only sound it while this
          // exact pad press still owns the note.
          if ((chordHeld[id] ?? {})[padId] === notes) {
            sendNoteBytes(noteOnBytes(ch, note, vel), `note_on_${note}`);
          }
        }, strum * i);
        pending.add(t);
      } else {
        sendNoteBytes(noteOnBytes(ch, note, vel), `note_on_${note}`);
      }
    });
    syncChordSession(control);
  }
  function chordNoteOff(control, padId) {
    const id = getControlId(control);
    const map = chordHeld[id] ?? {};
    const notes = map[padId];
    if (!notes) return;
    const pending = chordStrumTimers[id]?.get(padId);
    for (const timer of pending ?? []) clearTimeout(timer);
    chordStrumTimers[id]?.delete(padId);
    const ch = chordPadChannel(control);
    // Only silence notes no OTHER held pad is still sounding.
    const stillHeld = new Set(Object.entries(map).filter(([k]) => k !== padId).flatMap(([, v]) => v));
    if (!chordPadFeedsArp(control)) {
      for (const note of notes) if (!stillHeld.has(note)) sendNoteBytes(noteOffBytes(ch, note), `note_off_${note}`);
    }
    delete map[padId];
    raiseComponent(control, 'onRelease', { id: padId, note: notes[0], notes: [...notes] });
    syncChordSession(control);
  }
  function chordAllOff(control) {
    const id = getControlId(control);
    for (const timers of chordStrumTimers[id]?.values?.() ?? []) {
      for (const timer of timers) clearTimeout(timer);
    }
    chordStrumTimers[id] = new Map();
    for (const padId of Object.keys(chordHeld[id] ?? {})) chordNoteOff(control, padId);
  }
  // Inject the held pads + sounding notes so the renderer lights up.
  function applyChordPadValueSource(control, resolved) {
    if (!isChordPadControl(control)) return resolved;
    const base = resolved?.control ?? control;
    const c = base?._children?.ChordPad;
    if (!c) return resolved;
    const sess = sessionFor(control);
    const echo = echoNotesFor(c);
    // A pad with motion (utils/chordArpMotion.js; the Components showcase's Chord Pad and Arp) is told
    // whether its Demo may play here (`testSignals`: never in an exported plug-in). Drawn only: the
    // Demo's chords are never sent.
    const moves = chordMoves(chordMotionOf(c));
    if (!sess?.chordHeldIds && !sess?.chordNotes && !echo.length && !moves) return resolved;
    const next = { ...c, __held: sess?.chordHeldIds ?? [], __notes: sess?.chordNotes ?? [] };
    if (echo.length) { next.__echo = echo; next.__echoLevels = echoLevelsFor(c); }
    if (moves) next.__testSignals = testSignals;
    return { ...resolved, control: { ...base, _children: { ...base._children, ChordPad: next } } };
  }
  // Which pad (if any) is under the pointer — shared by both layouts.
  function chordPadAtPoint(control, localPoint) {
    const t = control?._children?.Transform ?? {};
    const w = numberOr(t.width, 0);
    const h = numberOr(t.height, 0);
    const cfg = chordPadConfig(control);
    const pianoH = cfg.showPiano !== false ? 26 : 0;
    if (chordPadLayoutMode(control) === 'grid') {
      const pads = chordPadPads(control);
      const geom = gridGeometry(w, h, Math.max(1, pads.length), Math.max(1, Math.round(numberOr(cfg.gridCols, 4))), 10, 30, pianoH);
      const i = gridHit(geom, localPoint.x, localPoint.y, pads.length);
      return i >= 0 ? pads[i] : null;
    }
    const geom = wheelGeometry(w, h - pianoH, 10, 30);
    const hit = wheelHit(geom, localPoint.x, localPoint.y);
    if (!hit) return null;
    const slot = wheelSlots(control)[hit.index];
    return hit.ring === 'minor' ? slot.minor : slot.major;
  }
  function handleChordPadPointerDown(control, localPoint) {
    if (!isChordPadControl(control) || chordPadConfig(control).editable === false) return false;
    const pad = chordPadAtPoint(control, localPoint);
    if (!pad) return false;
    const id = getControlId(control);
    const latch = chordPadConfig(control).latch === true;
    // Latch: a second tap on a sounding pad silences it.
    if (latch && (chordHeld[id] ?? {})[pad.id]) { chordNoteOff(control, pad.id); return true; }
    if (!latch) chordAllOff(control);            // momentary: one pad at a time
    chordNoteOn(control, pad.id, padNotes(control, pad));
    if (!latch) chordPress = { id, padId: pad.id };
    return true;
  }
  // Drag across pads → legato: release the old pad, sound the new one.
  function moveChordPress(control, localPoint) {
    const pad = chordPadAtPoint(control, localPoint);
    if (!pad || pad.id === chordPress.padId) return;
    chordNoteOff(control, chordPress.padId);
    chordNoteOn(control, pad.id, padNotes(control, pad));
    chordPress.padId = pad.id;
  }
  function releaseChordPress(control) {
    if (chordPadConfig(control).latch === true) return;   // latched pads keep ringing
    chordAllOff(control);
  }

  // --- Arpeggiator: walk the held notes on the clock --------------------------
  // The second note-emitting control. It shares the Chord Pad's output path
  // (sendNoteBytes) and the shared rAF clock the modulators use. Each fired step
  // sends note-on for its notes and schedules the matching note-off a gate
  // later; swing delays the odd steps. Notes come from its own key/scale chord,
  // or from whatever a linked Chord Pad is holding.
  const ARP_PAD = 8;
  const arpPhaseState = {};     // id -> phase 0..1 across the whole sequence
  const arpLastIdx = {};
  const arpCycles = {};         // id -> how many times the phase has been round
  const arpLastStep = {};       // id -> the free-running step number last acted on
  const arpTimers = {};         // id -> [timeoutId...]  (swing delays + note-offs)
  const arpSounding = {};       // id -> Set(note) currently ringing
  const arpLatched = {};        // id -> last non-empty linked note set
  const arpPlayedCell = {};     // id -> the cell a "random" arp last played, for its playhead
  const arpBeatsState = {};     // id -> last transport reading, for synced arps
  const arpJumpState = {};      // id -> transport jump counter seen (see tickSyncedArp)
  let arpTickerRunning = false;
  let arpLastMs = 0;
  function isArpControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'Arp';
  }
  function arpControls() {
    return allControls.filter((c) => isArpControl(c));
  }
  // A Chord Pad that feeds a running Arp goes SILENT itself — the Arp plays its
  // notes. Otherwise you'd hear the block chord under the arpeggio.
  function chordPadFeedsArp(control) {
    const id = getControlId(control);
    if (!id) return false;
    return arpControls().some((c) => {
      const cfg = arpConfig(c);
      return String(cfg.source ?? 'chord') === 'link' && String(cfg.linkId ?? '') === id && cfg.running !== false;
    });
  }
  // The linked Chord Pad's held notes (null when the Arp uses its own chord).
  function arpSourceNotes(control) {
    const cfg = arpConfig(control);
    const source = String(cfg.source ?? 'chord');
    if (source !== 'link' && source !== 'input') return null;
    let live;
    if (source === 'input') {
      // Straight off the hardware keyboard — the same held-note model the echo
      // displays use, so an arp and a lit Chord Pad always agree.
      ensureNoteInput();
      live = inputHeldInOrder($midiNoteState.notes, numberOr(cfg.inputChannel, 0));
    } else {
      const linkId = String(cfg.linkId ?? '');
      const map = linkId ? (chordHeld[linkId] ?? {}) : {};
      live = [...new Set(Object.values(map).flat())];
    }
    // In the order pressed, for "asPlayed" (arpLayout.arpSequence); every other pattern sorts them.
    const id = getControlId(control);
    if (live.length) { arpLatched[id] = live; return live; }
    if (cfg.latch === true && Array.isArray(arpLatched[id])) return arpLatched[id];
    return [];
  }
  // A control-like carrying its live phase + linked notes, for the engine and
  // the renderer.
  function arpControlWith(control, phase) {
    const notes = arpSourceNotes(control);
    const arp = { ...control._children?.Arp };
    if (phase !== null) arp.__phase = phase;
    if (notes) arp.__sourceNotes = notes;
    const played = arpPlayedCell[getControlId(control)];
    if (played !== undefined) arp.__head = played;
    return { ...control, _children: { ...control._children, Arp: arp } };
  }
  /** What the renderer draws that moves: its `head` into the sequence, and the notes the sequence is
      built from, which a linked Chord Pad holds in a map nothing reacts to. */
  function arpShownStep(control, raw = control) {
    const live = arpControlWith(control, arpPhaseFor(raw));
    const seq = arpSequence(live, arpBaseNotes(live));
    return `${seq.length ? arpHead(live, seq.length) : -1}:${seq.map(String).join(' ')}`;
  }
  /** The cell a step plays, picked once per step; a "random" arp's pick is its playhead too. */
  function arpPlayCell(control, live, idx, length) {
    const id = getControlId(control);
    const cell = arpStepCell(live, idx, length, Math.random());
    if (cell !== idx) arpPlayedCell[id] = cell; else delete arpPlayedCell[id];
    return cell;
  }
  function arpPhaseFor(control) {
    const id = getControlId(control);
    // A seek made while no preview ran (stores/componentPhases.js) is where it starts.
    if (arpPhaseState[id] === undefined) {
      const sought = takePendingPhase(id);
      if (sought !== undefined) arpPhaseState[id] = sought;
    }
    return arpPhaseState[id] !== undefined ? arpPhaseState[id] : arpPhase(control);
  }
  // A script's phase() and read(t, "phase") ask here (stores/componentPhases.js): where the arp is in
  // its sequence, and a seek. Running, the next step plays from there; stopped, it starts there. A
  // synced arp's position is the Transport's, so the runtime does not seek one.
  onDestroy(provideComponentPhases({
    where: (id) => {
      const control = controlById(id);
      if (control && isArpControl(control)) return arpPhaseFor(control);
      // The Turing Machine, the Orbit and the Looper keep their position the same way (their
      // reviews): their phase() is a seek too.
      if (control && isTuringControl(control)) return turingPhaseFor(control);
      if (control && isOrbitControl(control)) return orbitPhaseFor(control);
      if (control && isLooperControl(control)) return looperPhaseFor(control);
      return null;
    },
    seek: (id, phase) => {
      const control = controlById(id);
      const at = ((numberOr(phase, 0) % 1) + 1) % 1;
      if (control && isArpControl(control)) {
        arpPhaseState[id] = at;
        // Drawn there at once, stopped too: a stopped arp has no ticker to redraw it.
        showStep(control, arpShownStep(withLiveSections(control), control));
      } else if (control && isTuringControl(control)) {
        turingPhaseState[id] = at;
        showStep(control, turingShownStep(control));
      } else if (control && isOrbitControl(control)) {
        orbitPhaseState[id] = at;
        // A stopped Orbit has no ticker to redraw it or send what its satellites now say.
        if (orbitConfig(control).running === false) {
          sourceSought += 1;
          emitControlPortFanout(orbitControlWith(control, at), 'commit');
        }
      } else if (control && isLooperControl(control)) {
        looperPhaseState[id] = at;
        if (looperConfig(control).running === false) {
          sourceSought += 1;
          emitControlPortFanout(looperControlWith(control, at), 'commit');
        }
      }
    },
  }));
  function arpAllOff(control) {
    const id = getControlId(control);
    const timers = arpTimers[id] ?? [];
    const ringing = arpSounding[id];
    if (!timers.length && !(ringing && ringing.size)) return;
    for (const t of timers) clearTimeout(t);
    arpTimers[id] = [];
    const ch = arpChannel(control);
    for (const note of ringing ?? []) sendNoteBytes(noteOffBytes(ch, note), `arp_off_${note}`);
    arpSounding[id] = new Set();
  }
  function arpFireStep(control, notes, stepIdx, bpm = null) {
    const id = getControlId(control);
    const cfg = arpConfig(control);
    const ch = arpChannel(control);
    const vel = arpVelocity(control);
    const secs = stepSeconds(control, bpm);
    const gateMs = gateSeconds(control, secs) * 1000;
    const push = (t) => (arpTimers[id] ??= []).push(t);
    const fire = () => {
      for (const note of notes) {
        sendNoteBytes(noteOnBytes(ch, note, vel), `arp_on_${note}`);
        (arpSounding[id] ??= new Set()).add(note);
        push(setTimeout(() => {
          sendNoteBytes(noteOffBytes(ch, note), `arp_off_${note}`);
          arpSounding[id]?.delete(note);
        }, gateMs));
      }
    };
    const delayMs = swingDelay(stepIdx, arpEffectiveSwing(control, transportSwingNow()), secs) * 1000;
    if (delayMs > 0) push(setTimeout(fire, delayMs)); else fire();
  }
  // A synced Arp doesn't advance a phase of its own — it asks the transport
  // where the music is and works out which step that is. Two consequences worth
  // the extra branch: it can never drift away from anything else on the clock,
  // and a frame that arrives late FIRES the steps it slept through (crossedSteps)
  // instead of leaving a hole in the bar. When the transport is stopped the Arp
  // holds its position and stays silent, which is what a stopped transport means.
  function tickSyncedArp(control, id, live, seq) {
    const beats = transportBeatsNow();
    const div = arpDivision(control);
    arpPhaseState[id] = syncedPhaseAt(beats, control, seq.length);
    const prev = arpBeatsState[id];
    arpBeatsState[id] = beats;
    // A locate, a loop wrap or a rewind is a discontinuity, not playing on.
    // Catching up through one would fire every step the locator skipped, which
    // is a burst of notes nobody asked for. Re-baseline and start again.
    const jump = transportJumpSeq();
    if (arpJumpState[id] !== jump) { arpJumpState[id] = jump; return; }
    if (!isTransportRunning() || prev === undefined || beats <= prev) return;
    const bpm = transportBpmNow();
    const { steps } = crossedSteps(prev, beats, div);
    for (const global of steps) {
      const idx = ((global % seq.length) + seq.length) % seq.length;
      // A synced Arp has no phase of its own to watch, so the wrap is the step index going back.
      if (arpLastIdx[id] > idx) raiseComponentCycle(control, 0, 1);
      arpLastIdx[id] = idx;
      // `global` is the free-running step number and `idx` the position in the note sequence: the
      // Euclidean mask is measured in the former, hand mutes in the latter. "random" plays a cell
      // of its own picking (arpStepCell); swing still follows the step.
      const cell = arpPlayCell(control, live, idx, seq.length);
      if (stepFires(live, cell, global)) {
        arpFireStep(control, seq[cell], idx, bpm);
        raiseComponent(control, 'onStep', { index: cell + 1, of: seq.length, notes: [...seq[cell]] });
      }
    }
  }
  function ensureArpTicker() {
    if (arpTickerRunning) return;
    arpTickerRunning = true;
    arpLastMs = Date.now();
    const loop = () => {
      if (surfaceDestroyed) { arpTickerRunning = false; return; }
      const running = arpControls().filter((c) => arpConfig(c).running !== false);
      if (!running.length) { arpTickerRunning = false; return; }   // self-stop
      const now = Date.now();
      const dt = Math.min(0.1, Math.max(0, (now - arpLastMs) / 1000));
      arpLastMs = now;
      for (const c of running) {
        const id = getControlId(c);
        const live = arpControlWith(c, null);
        const seq = arpSequence(live, arpBaseNotes(live));
        if (!seq.length) {                       // nothing held — park at the start
          arpPhaseState[id] = 0;
          arpLastIdx[id] = -1;
          delete arpPlayedCell[id];
          arpCycles[id] = 0;
          delete arpLastStep[id];
          // Forget the synced reading too, or the first frame after notes come
          // back would "catch up" every step of the silence.
          delete arpBeatsState[id];
          arpAllOff(c);
          continue;
        }
        if (arpSynced(c)) { tickSyncedArp(c, id, live, seq); continue; }
        const prev = arpPhaseState[id] ?? arpPhaseFor(c);
        const phase = (prev + (arpRate(c) / seq.length) * dt) % 1;
        arpPhaseState[id] = phase;
        raiseComponentCycle(c, phase, prev);
        const idx = stepIndexAt(phase, seq.length);
        // A FREE-RUNNING ARP HAS NO STEP NUMBER — it reads a position out of a phase, and a
        // position has no history. Counting the times the phase has been round gives it one, and
        // that number does two jobs a bare index cannot:
        //
        //   it retriggers. A one-slot sequence — a block chord, or a single held note — sits at
        //   index 0 for ever, so "fire when the index changes" fired once and then never again:
        //   `pattern: 'chord'` sounded one chord and fell silent for the rest of the session.
        //
        //   it is what a Euclidean rhythm is measured in. Reduced to the sequence, the mask could
        //   only ever be read as far as the note set is long, and most of a rhythm was unreachable.
        //
        // Derived from the wrap count rather than incremented per fire, so a frame that arrives
        // late leaves the rhythm where the clock says it should be instead of where the frames got
        // to. It does not fire the steps it slept through — only a synced Arp catches up, because
        // only a synced Arp has a bar to catch up to.
        if (phase < prev) arpCycles[id] = (arpCycles[id] ?? 0) + 1;
        const global = (arpCycles[id] ?? 0) * seq.length + idx;
        if (arpLastStep[id] !== global) {
          arpLastIdx[id] = idx;
          arpLastStep[id] = global;
          // A muted step is not a step that fired, so it raises nothing — the event follows the
          // notes, which is what a script lighting an LED off it wants.
          const cell = arpPlayCell(c, live, idx, seq.length);
          if (stepFires(live, cell, global)) {
            arpFireStep(c, seq[cell], idx);
            raiseComponent(c, 'onStep', { index: cell + 1, of: seq.length, notes: [...seq[cell]] });
          }
        }
      }
      orbitFrame(loop);
    };
    orbitFrame(loop);
  }
  // Inject the live phase + linked notes so the renderer draws the real walk.
  function applyArpValueSource(control, resolved) {
    if (!isArpControl(control)) return resolved;
    const base = resolved?.control ?? control;
    const arp = base?._children?.Arp;
    if (!arp) return resolved;
    if (arp.running !== false) ensureArpTicker();
    // Read stopped too, so a script's seek redraws the playhead where it will start.
    void shownSteps[getControlId(control)];
    const notes = arpSourceNotes(control);
    const next = { ...arp, __phase: arpPhaseFor(control) };
    if (notes) next.__sourceNotes = notes;
    // Its Demo walks only drawn, and never in an exported plug-in (`testSignals`).
    if (arpMoves(arpMotionOf(arp))) next.__testSignals = testSignals;
    const played = arpPlayedCell[getControlId(control)];
    if (played !== undefined) next.__head = played;
    return { ...resolved, control: { ...base, _children: { ...base._children, Arp: next } } };
  }
  function arpGeomFor(control) {
    const t = control?._children?.Transform ?? {};
    const headerH = arpConfig(control).showHeader !== false ? 22 : 0;
    const live = arpControlWith(control, null);
    const len = Math.max(1, arpSequence(live, arpBaseNotes(live)).length);
    return { geom: arpGeometry(numberOr(t.width, 0), numberOr(t.height, 0), len, ARP_PAD, headerH), len };
  }
  // Click a step cell to mute/unmute it by hand.
  function handleArpPointerDown(control, localPoint) {
    if (!isArpControl(control) || arpConfig(control).editable === false) return false;
    const { geom, len } = arpGeomFor(control);
    if (localPoint.y < geom.y0) return false;
    const i = arpCellAt(geom, localPoint.x, len);
    if (i < 0) return false;
    updateControlProperty(getControlId(control), 'Arp.mutes', toggleMute(control, i));
    return true;
  }


  // --- Step Sequencer: the thing that makes it a sequencer ---------------------
  //
  // The component had a grid, a playhead in the renderer and a "Running" toggle, and nothing ever
  // drove any of it: `__position` was documented as "injected by the preview surface" and the
  // preview surface had never heard of it. So the toggle set a flag, the playhead never appeared,
  // and no note was ever sent. Built here on the Arp's pattern, because they are the same problem
  // and two answers to it would drift.
  //
  // TWO CLOCKS, one loop. Free-running accumulates wall-clock milliseconds against `stepMs`, which
  // is what the inspector's drift warning is about. Synced asks the transport how far it has moved
  // and steps once per boundary crossed.
  //
  // Position ACCUMULATES in both, unlike the Arp's synced path which derives the index from the
  // beat. The Arp can do that because it only walks forward; a sequencer has reverse, ping-pong and
  // random, and ping-pong's next step is a function of which way it was already going rather than
  // of the position. So the transport says how many boundaries were crossed and `advanceStep`
  // decides where each lands — the direction modes keep working when synced instead of quietly
  // becoming forward.
  const seqTimers = {};         // id -> Map("channel:note", timeoutId) (note-offs)
  const seqSounding = {};       // id -> Set("ch:note") currently ringing
  const seqPosition = {};       // id -> step index
  const seqState = {};          // id -> { forward } for ping-pong
  const seqAccMs = {};          // id -> ms accumulated toward the next step (free-running)
  const seqBeats = {};          // id -> last transport reading (synced)
  const seqJump = {};           // id -> transport jump counter seen
  let seqTickerRunning = false;
  let seqLastMs = 0;

  function isStepSequencerControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'StepSequencer';
  }
  function stepSequencerControls() {
    return allControls.filter((c) => isStepSequencerControl(c));
  }
  function seqAllOff(control) {
    const id = getControlId(control);
    for (const t of seqTimers[id]?.values?.() ?? []) clearTimeout(t);
    seqTimers[id] = new Map();
    for (const key of seqSounding[id] ?? []) {
      const [ch, note] = String(key).split(':').map(Number);
      sendNoteBytes(noteOffBytes(ch, note), `seq_off_${note}`);
    }
    seqSounding[id] = new Set();
  }
  function seqFireStep(control, step, bpm) {
    const id = getControlId(control);
    const notes = stepNotes(control, step);
    if (!notes.length) return;
    const held = gateMs(control, bpm);
    for (const entry of notes) {
      const key = `${entry.channel}:${entry.note}`;
      const timers = (seqTimers[id] ??= new Map());
      const previousTimer = timers.get(key);
      if (previousTimer) {
        clearTimeout(previousTimer);
        sendNoteBytes(noteOffBytes(entry.channel, entry.note), `seq_off_${entry.note}`);
      }
      sendNoteBytes(noteOnBytes(entry.channel, entry.note, entry.velocity), `seq_on_${entry.note}`);
      (seqSounding[id] ??= new Set()).add(key);
      const timer = setTimeout(() => {
        if (timers.get(key) !== timer) return;
        timers.delete(key);
        sendNoteBytes(noteOffBytes(entry.channel, entry.note), `seq_off_${entry.note}`);
        seqSounding[id]?.delete(key);
      }, held);
      timers.set(key, timer);
    }
    raiseComponent(control, 'onStep', {
      index: step + 1,
      of: sequencerSteps(control),
      notes: notes.map((entry) => entry.note),
    });
  }
  function seqStepOnce(control, id, bpm) {
    const steps = sequencerSteps(control);
    const next = advanceStep(seqPosition[id] ?? -1, steps, sequencerDirection(control), seqState[id] ?? {});
    seqPosition[id] = next.position;
    seqState[id] = { forward: next.forward };
    if (next.wrapped) raiseComponentCycleNow(control);
    seqFireStep(control, next.position, bpm);
  }
  function ensureSeqTicker() {
    if (seqTickerRunning) return;
    seqTickerRunning = true;
    seqLastMs = Date.now();
    const loop = () => {
      if (surfaceDestroyed) { seqTickerRunning = false; return; }
      const running = stepSequencerControls().filter((c) => sequencerConfig(c).running === true);
      if (!running.length) { seqTickerRunning = false; return; }   // self-stop, like the Arp's
      const now = Date.now();
      // Capped, so a backgrounded tab that wakes after ten seconds resumes rather than firing ten
      // seconds of notes at once.
      const dt = Math.min(250, Math.max(0, now - seqLastMs));
      seqLastMs = now;

      for (const control of running) {
        const id = getControlId(control);
        if (sequencerSynced(control)) {
          const beats = transportBeatsNow();
          const prev = seqBeats[id];
          seqBeats[id] = beats;
          // A locate, a loop wrap or a rewind is a discontinuity rather than playing on. Catching up
          // through one fires every step the locator skipped, which is a burst nobody asked for.
          const jump = transportJumpSeq();
          if (seqJump[id] !== jump) { seqJump[id] = jump; continue; }
          if (!isTransportRunning() || prev === undefined || beats <= prev) continue;
          const bpm = transportBpmNow();
          const crossed = syncedStepsBetween(prev, beats, control);
          for (let i = 0; i < crossed; i += 1) seqStepOnce(control, id, bpm);
          continue;
        }

        // Free-running. Accumulated rather than derived from a phase, so changing the BPM mid-run
        // moves the NEXT boundary and does not retime the step already in progress.
        delete seqBeats[id];
        const per = stepMs(control);
        seqAccMs[id] = (seqAccMs[id] ?? per) + dt;
        let guard = 0;
        while (seqAccMs[id] >= per && guard < 16) {
          seqAccMs[id] -= per;
          seqStepOnce(control, id, null);
          guard += 1;
        }
        if (guard >= 16) seqAccMs[id] = 0;   // gave up catching up; resume from now
      }
      if (hostShown) seqClock = now;   // the playhead drawn; the steps above fire regardless
      requestAnimationFrame(loop);
    };
    requestAnimationFrame(loop);
  }
  // Inject the live playhead so the renderer draws the real walk. A stopped sequencer injects
  // nothing, and the renderer draws no playhead rather than one parked at step zero.
  function applyStepSequencerValueSource(control, resolved) {
    if (!isStepSequencerControl(control)) return resolved;
    const base = resolved?.control ?? control;
    const section = base?._children?.StepSequencer;
    if (!section) return resolved;
    const id = getControlId(control);
    if (section.running === true) { ensureSeqTicker(); void seqClock; }
    else if (seqSounding[id]?.size) { seqAllOff(control); seqPosition[id] = -1; seqAccMs[id] = undefined; }
    const next = { ...section };
    if (section.running === true && seqPosition[id] !== undefined && seqPosition[id] >= 0) {
      next.__position = seqPosition[id];
    }
    // A sequencer with motion (utils/stepSequencerMotion.js; the Components showcase's Step
    // Sequencer) is told whether its Demo may walk here (`testSignals`: never in an exported
    // plug-in). The Demo is drawn only: it fires no step, sends no note and raises no onStep.
    if (stepMotionMoves(stepMotionOf(section))) next.__testSignals = testSignals;
    return { ...resolved, control: { ...base, _children: { ...base._children, StepSequencer: next } } };
  }

  // --- Step Sequencer: steps switched by hand ------------------------------------------------------
  // A click toggles a step, a drag paints a run, as the Phrase's cells do (and for the same reason a
  // drag that began by turning steps on only turns them on). `editable: false` leaves the pattern to
  // the editor. Each toggle is the pattern written whole, read from the control as it is now, so a
  // run painted in one drag never undoes its own first step.
  let seqPaint = null;            // { id, on, seen } while painting steps
  function seqGeomFor(control) {
    const t = control?._children?.Transform ?? {};
    return sequencerGeometry(numberOr(t.width, 0), numberOr(t.height, 0), control);
  }
  function handleStepSequencerPointerDown(control, localPoint) {
    if (!isStepSequencerControl(control) || sequencerConfig(control).editable === false) return false;
    const hit = seqCellAt(seqGeomFor(control), localPoint.x, localPoint.y);
    const track = hit ? sequencerTracks(control)[hit.trackIndex] : null;
    if (!track) return false;
    seqPaint = { id: getControlId(control), on: !isSeqCellOn(control, track.id, hit.step), seen: new Set() };
    paintSeqStep(control, hit);
    return true;
  }
  function paintSeqStep(control, hit) {
    const current = controlById(getControlId(control)) ?? control;
    const track = sequencerTracks(current)[hit.trackIndex];
    if (!track) return;
    const key = `${track.id}:${hit.step}`;
    if (seqPaint.seen.has(key)) return;           // one toggle per step per drag
    seqPaint.seen.add(key);
    if (isSeqCellOn(current, track.id, hit.step) === seqPaint.on) return;
    updateControlProperty(getControlId(current), 'StepSequencer.pattern', toggleSeqCell(sequencerPattern(current), track.id, hit.step));
  }
  function moveSeqPaint(control, localPoint) {
    const hit = seqCellAt(seqGeomFor(control), localPoint.x, localPoint.y);
    if (hit) paintSeqStep(control, hit);
  }

  // --- Ribbon Keyboard: slide along the strip to play pitch --------------------
  // Third note-emitting control, on the same raw-MIDI path. Scale-snap and
  // chromatic play discrete zones (sliding retriggers legato); glide holds one
  // root and sends PITCH BEND for the fractional pitch, retriggering only when
  // the finger travels past the bend window. The cross axis can send a CC.
  const RIBBON_PAD = 8;
  const RIBBON_SEND_MS = 20;      // don't stream bend/CC faster than ~50 Hz
  const RIBBON_BEND_EPS = 24;     // …or for a move smaller than this (of 16383)
  let ribbonPress = null;         // { id, note, root, t, across, pitch }
  const ribbonLastSend = {};      // id -> { bend: {v, at}, cc: {v, at} }
  function isNoteRibbonControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'NoteRibbon';
  }
  function ribbonGeomFor(control) {
    const t = control?._children?.Transform ?? {};
    const headerH = nrConfig(control).showHeader !== false ? 22 : 0;
    return nrGeometry(numberOr(t.width, 0), numberOr(t.height, 0), RIBBON_PAD, headerH,
      nrHorizontal(control) ? 'horizontal' : 'vertical');
  }
  // Push the live touch into the session so the renderer can draw the rail.
  function syncRibbonSession(control, touch) {
    patchControlSession(getControlId(control), { noteRibbonTouch: touch ?? undefined });
  }
  function sendRibbonBend(control, value, force = false) {
    const id = getControlId(control);
    const now = Date.now();
    const last = (ribbonLastSend[id] ??= {}).bend;
    if (!force && last && Math.abs(last.v - value) < RIBBON_BEND_EPS && (now - last.at) < RIBBON_SEND_MS) return;
    ribbonLastSend[id].bend = { v: value, at: now };
    sendNoteBytes(nrBendBytes(nrChannel(control), value), 'pitch_bend');
  }
  function sendRibbonMod(control, across) {
    const v = nrModValue(control, across);
    if (v === null) return;
    const id = getControlId(control);
    const now = Date.now();
    const last = (ribbonLastSend[id] ??= {}).cc;
    if (last && last.v === v && (now - last.at) < RIBBON_SEND_MS) return;
    ribbonLastSend[id].cc = { v, at: now };
    sendNoteBytes(nrCcBytes(nrChannel(control), nrModCc(control), v), `cc_${nrModCc(control)}`);
  }
  function ribbonNoteOff(control) {
    if (!ribbonPress || ribbonPress.id !== getControlId(control)) return;
    sendNoteBytes(noteOffBytes(nrChannel(control), ribbonPress.note), `note_off_${ribbonPress.note}`);
    raiseComponent(control, 'onRelease', { id: '', note: ribbonPress.note, notes: [ribbonPress.note] });
  }
  // Play the pitch at a strip position, reusing the sounding note when it hasn't
  // changed so a slow slide doesn't machine-gun note-ons.
  function ribbonPlayAt(control, localPoint, isNew) {
    const geom = ribbonGeomFor(control);
    const t = nrAlong(geom, localPoint.x, localPoint.y);
    const across = nrAcross(geom, localPoint.x, localPoint.y);
    const ch = nrChannel(control);
    const mode = nrMode(control);
    let note;
    let pitch = null;
    if (mode === 'glide') {
      const step = nrGlideStep(control, t, isNew ? null : ribbonPress?.root);
      note = step.root;
      pitch = step.pitch;
      if (step.retrigger) {
        if (!isNew) ribbonNoteOff(control);
        sendRibbonBend(control, 8192, true);          // centre before the new note
        sendNoteBytes(noteOnBytes(ch, note, nrVelocity(control, across)), `note_on_${note}`);
        raiseComponent(control, 'onHit',
          { id: '', note, notes: [note], velocity: nrVelocity(control, across) });
      }
      sendRibbonBend(control, step.bend, step.retrigger);
    } else {
      const zone = nrSnapZone(nrZones(control), t);
      if (!zone) return false;
      note = zone.note;
      if (isNew || note !== ribbonPress?.note) {
        if (!isNew) ribbonNoteOff(control);
        sendNoteBytes(noteOnBytes(ch, note, nrVelocity(control, across)), `note_on_${note}`);
        raiseComponent(control, 'onHit',
          { id: '', note, notes: [note], velocity: nrVelocity(control, across) });
      }
    }
    sendRibbonMod(control, across);
    ribbonPress = { id: getControlId(control), note, root: note, t, across, pitch };
    syncRibbonSession(control, { note, t, across, pitch });
    return true;
  }
  function handleNoteRibbonPointerDown(control, localPoint) {
    if (!isNoteRibbonControl(control) || nrConfig(control).editable === false) return false;
    if (!nrInside(ribbonGeomFor(control), localPoint.x, localPoint.y)) return false;
    // Latch: a second touch on a latched, still-sounding ribbon silences it.
    if (nrConfig(control).latch === true && ribbonPress && ribbonPress.id === getControlId(control)) {
      ribbonNoteOff(control);
      sendRibbonBend(control, 8192, true);
      ribbonPress = null;
      syncRibbonSession(control, null);
      return true;
    }
    return ribbonPlayAt(control, localPoint, true);
  }
  function moveRibbonPress(control, localPoint) {
    ribbonPlayAt(control, localPoint, false);
  }
  function releaseRibbonPress(control) {
    if (nrConfig(control).latch === true) return;   // keep it ringing
    ribbonNoteOff(control);
    sendRibbonBend(control, 8192, true);                // leave the bend centred
    ribbonPress = null;
    syncRibbonSession(control, null);
  }
  // Inject the live touch so the renderer can draw the rail + note bubble.
  function applyNoteRibbonValueSource(control, resolved) {
    if (!isNoteRibbonControl(control)) return resolved;
    const base = resolved?.control ?? control;
    const r = base?._children?.NoteRibbon;
    if (!r) return resolved;
    const touch = sessionFor(control)?.noteRibbonTouch;
    const echo = echoNotesFor(r);
    // A strip with motion (utils/noteRibbonMotion.js; the Components showcase's Note Ribbon) is told
    // whether its Demo may play here (`testSignals`: never in an exported plug-in). Drawn only: the
    // Demo's finger is never sent.
    const moves = ribbonMoves(ribbonMotionOf(r));
    if (!touch && !echo.length && !moves) return resolved;
    const next = { ...r };
    if (touch) next.__touch = touch;
    if (moves) next.__testSignals = testSignals;
    if (echo.length) { next.__echo = echo; next.__echoLevels = echoLevelsFor(r); }
    return { ...resolved, control: { ...base, _children: { ...base._children, NoteRibbon: next } } };
  }

  // --- Piano keyboard: note-on/off, glissando and latched chords ---------------
  // Retain the actual note/channel sent for each physical key. A transpose or
  // channel edit while a key is held must not send its note-off to a different voice.
  const pianoHeld = {}; // control id -> Map(physical key, sent note/channel)
  let pianoPress = null;
  function isKeyboardControl(control) {
    return control?._children?.Core?.controlType === 'Keyboard';
  }
  function syncKeyboardSession(id) {
    patchControlSession(id, { keyboardHeld: [...(pianoHeld[id]?.keys() ?? [])] });
  }
  function releaseKeyboardKey(id, key) {
    const held = pianoHeld[id];
    const message = held?.get(key);
    if (!message) return;
    held.delete(key);
    // Two scale-quantized keys can sound the same voice; release it only once.
    if (![...held.values()].some(other => other.note === message.note && other.channel === message.channel)) {
      sendNoteBytes(noteOffBytes(message.channel, message.note), `note_off_${message.note}`, 'Keyboard', id);
    }
    const control = controlById(id);
    if (control) {
      raiseComponent(control, 'onRelease', { id: String(key), note: message.note, notes: [message.note] });
      const current = [...held.values()].at(-1) ?? { ...message, velocity: 0 };
      patchControlSession(id, { keyboardLast: current });
      emitControlPortFanout(keyboardControlWith(control, current), 'commit');
    }
    syncKeyboardSession(id);
  }
  function releaseKeyboardNotes(id) {
    for (const key of [...(pianoHeld[id]?.keys() ?? [])]) releaseKeyboardKey(id, key);
    delete pianoHeld[id];
    if (pianoPress?.id === id) pianoPress = null;
  }
  function keyboardKeyAt(control, point) {
    const t = control?._children?.Transform ?? {};
    return keyboardNoteAt(control, numberOr(t.width, 0), numberOr(t.height, 0), point.x, point.y);
  }
  function playKeyboardKey(control, key, latch) {
    if (key == null) return;
    const id = getControlId(control);
    const held = (pianoHeld[id] ??= new Map());
    if (latch && held.has(key)) { releaseKeyboardKey(id, key); return; }
    const message = keyboardPress(control, key, { context: keyboardContext(control) });
    if (!message) return;
    const alreadySounding = [...held.values()].some(other => other.note === message.note && other.channel === message.channel);
    held.set(key, message);
    patchControlSession(id, { keyboardLast: message });
    if (!alreadySounding) sendNoteBytes(noteOnBytes(message.channel, message.note, message.velocity), `note_on_${message.note}`, 'Keyboard', id);
    raiseComponent(control, 'onHit', { id: String(key), note: message.note, notes: [message.note], velocity: message.velocity });
    emitControlPortFanout(keyboardControlWith(control, message), 'commit');
    syncKeyboardSession(id);
  }
  function handleKeyboardPointerDown(control, point) {
    if (!isKeyboardControl(control)) return;
    const key = keyboardKeyAt(control, point);
    if (key == null) return;
    const id = getControlId(control);
    const latch = keyboardConfig(control).latch === true;
    pianoPress = { id, key, latch };
    playKeyboardKey(control, key, latch);
  }
  function moveKeyboardPress(control, point) {
    if (!pianoPress || pianoPress.id !== getControlId(control)) return;
    const key = keyboardKeyAt(control, point);
    if (key === pianoPress.key) return;
    if (!pianoPress.latch) releaseKeyboardKey(pianoPress.id, pianoPress.key);
    pianoPress.key = key;
    playKeyboardKey(control, key, pianoPress.latch);
  }
  function releaseKeyboardPress() {
    if (!pianoPress) return;
    if (!pianoPress.latch) releaseKeyboardKey(pianoPress.id, pianoPress.key);
    pianoPress = null;
  }
  function keyboardControlWith(control, message) {
    return { ...control, _children: { ...control._children,
      Keyboard: { ...control._children.Keyboard, __note: message?.note, __velocity: message?.velocity },
    } };
  }
  function applyKeyboardValueSource(control, resolved) {
    if (!isKeyboardControl(control)) return resolved;
    const session = sessionFor(control) ?? {};
    const base = keyboardControlWith(resolved?.control ?? control, session.keyboardLast);
    const cfg = base._children.Keyboard ?? {};
    // What its keys show: what is played on it, and, drawn only and never sent, what arrives on MIDI
    // in (Echo, off unless asked for) and what its Demo plays in Preview. Each with the velocity it
    // came at, for a light that follows velocity.
    const shown = new Set(session.keyboardHeld ?? []);
    const velocities = {};
    if (cfg.echo === true) {
      ensureNoteInput();
      for (const entry of inputHeldEntries($midiNoteState.notes, numberOr(cfg.echoChannel, 0))) {
        shown.add(entry.note);
        velocities[entry.note] = entry.velocity;
      }
    }
    if (keyboardDemoKind(control) !== 'off') {
      ensureKeyboardDemo();
      for (const entry of session.keyboardDemo ?? []) {
        shown.add(entry.note);
        velocities[entry.note] = entry.velocity;
      }
    }
    return { ...resolved, control: { ...base, _children: { ...base._children,
      Keyboard: { ...cfg, __held: [...shown], __velocities: velocities, __context: keyboardContext(control) },
    } } };
  }

  // A keyboard's Demo (utils/keyboardDemo.js): a phrase or chords on its own keys, so it moves in
  // Preview with nothing plugged in. In Preview only, as a meter's test signal (`testSignals`, false
  // in an exported plug-in). It lights keys through the session and nothing else: not
  // playKeyboardKey, which sends the note, raises onHit and fans the value out to bindings, and not
  // patchControlSession, which sends the control's device bindings. Its clock stops itself when no
  // keyboard plays one.
  const keyboardDemoStart = {};
  let keyboardDemoRunning = false;
  let keyboardDemoTimer = null;
  onDestroy(() => clearTimeout(keyboardDemoTimer));
  const keyboardDemoKind = (control) => (testSignals && isKeyboardControl(control) ? String(keyboardConfig(control).demo ?? 'off') : 'off');
  function ensureKeyboardDemo() {
    if (keyboardDemoRunning) return;
    keyboardDemoRunning = true;
    const tick = () => {
      const demos = surfaceDestroyed ? [] : allControls.filter((c) => keyboardDemoKind(c) !== 'off');
      if (!demos.length) { keyboardDemoRunning = false; return; }
      const now = Date.now();
      for (const c of demos) {
        const id = getControlId(c);
        const start = (keyboardDemoStart[id] ??= now);
        const notes = demoHeld(keyboardDemoKind(c), now - start, { ...keyboardRange(c), context: keyboardContext(c) });
        const before = sessionFor(c)?.keyboardDemo ?? [];
        if (JSON.stringify(before) !== JSON.stringify(notes)) updatePanelPreviewSession(id, { keyboardDemo: notes });
      }
      keyboardDemoTimer = setTimeout(tick, 30);
    };
    keyboardDemoTimer = setTimeout(tick, 0);
  }

  // --- Drum Pads: fixed-note trigger grid --------------------------------------
  // Fourth note-emitting control, on the shared raw-MIDI path. Three trigger
  // modes (hold / one-shot gate / toggle), velocity from the strike height, and
  // CHOKE GROUPS — hitting a pad silences any sounding pad in the same group,
  // which is how a closed hi-hat cuts an open one.
  const DRUM_PAD = 8;
  const drumHits = {};        // id -> { [padId]: { note, mode } }
  const drumTimers = {};      // id -> Map(padId, Set({ timer, channel, note })) (flam grace notes)
  const drumGateTimers = {};  // id -> Map(padId, timeoutId) (one-shot gates)
  let drumPress = null;       // { id, padId } while the pointer holds a pad
  // ROLL. A pad marked `roll` restrikes for as long as it is ON — held under 'momentary', latched
  // under 'toggle'. The clock is the same one a repeating button holds; what differs is only what
  // firing MEANS, which here is note-off then note-on at the roll velocity.
  const drumRolling = {};     // "id:padId" -> { control, pad }
  const drumRollKey = (id, padId) => `${id}:${padId}`;
  const drumRollClock = createRepeatClock({
    onFire: (key) => {
      const held = drumRolling[key];
      if (!held) return;
      restrikeDrumPad(held.control, held.pad);
    },
  });
  onDestroy(() => drumRollClock.destroy());
  function isDrumPadsControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'DrumPads';
  }
  function drumGeomFor(control) {
    const drawing = resolveControlFamily(control, panelControlSet, panelSetSources());
    const t = drawing?._children?.Transform ?? {};
    const headerH = drumConfig(drawing).showHeader !== false ? 22 : 0;
    return drumGeometry(numberOr(t.width, 0), numberOr(t.height, 0),
      drumRows(drawing), drumCols(drawing), DRUM_PAD, headerH, 5, drumConfig(drawing));
  }
  function syncDrumSession(control, last) {
    const id = getControlId(control);
    const patch = { drumHits: Object.keys(drumHits[id] ?? {}) };
    if (last !== undefined) patch.drumLast = last;
    if (drumStrikeLog[id]) patch.drumStrikes = drumStrikeLog[id];
    patchControlSession(id, patch);
  }
  // Every strike, numbered, for the renderer to draw (utils/drumPadMotion.js; the Components showcase's
  // Drum Pads): a hit, a roll's restrike, a flam's grace note, a pad cut by its choke group, with how
  // hard and where on the pad. The last few only; the renderer draws each once, by its number.
  const drumStrikeLog = {};   // id -> [{ seq, pad, velocity, kind, x, y }]
  let drumStrikeSeq = 0;
  function logDrumStrike(control, pad, kind, velocity = 0, x = 0.5, y = 0.5) {
    if (!drumMotionMoves(drumMotionOf(drumConfig(control)))) return false;
    const id = getControlId(control);
    drumStrikeSeq += 1;
    drumStrikeLog[id] = [...(drumStrikeLog[id] ?? []).slice(-15), { seq: drumStrikeSeq, pad: pad.id, velocity, kind, x, y }];
    return true;
  }
  function drumNoteOff(control, padId) {
    const id = getControlId(control);
    const pendingFlams = drumTimers[id]?.get(padId);
    for (const pending of pendingFlams ?? []) {
      clearTimeout(pending.timer);
      // The grace note has already sounded even though the delayed main strike has not. Releasing
      // inside flamMs must silence it and cancel the main strike rather than leaving either behind.
      sendNoteBytes(noteOffBytes(pending.channel, pending.note), `note_off_${pending.note}`);
    }
    drumTimers[id]?.delete(padId);
    const gate = drumGateTimers[id]?.get(padId);
    if (gate) clearTimeout(gate);
    drumGateTimers[id]?.delete(padId);
    // Stop the roll FIRST, and unconditionally. This is the one place every way a pad can stop
    // passes through — released, toggled off, choked by a group-mate, or cut by its one-shot gate —
    // so a roll that outlived any of them would be a roll with no pad under it.
    stopDrumRoll(id, padId);
    const held = (drumHits[id] ?? {})[padId];
    if (!held) return;
    sendNoteBytes(noteOffBytes(drumChannel(control), held.note), `note_off_${held.note}`);
    delete drumHits[id][padId];
    raiseComponent(control, 'onRelease', { id: padId, note: held.note, notes: [held.note] });
  }
  function drumHit(control, pad, strikeY, opts = null) {
    const id = getControlId(control);
    const ch = drumChannel(control);
    const mode = drumMode(control);
    const map = (drumHits[id] ??= {});
    // Toggle: a second hit on a sounding pad silences it instead of restriking.
    if (mode === 'toggle' && map[pad.id]) {
      drumNoteOff(control, pad.id);
      syncDrumSession(control, null);
      return;
    }
    // Choke: this pad's group-mates stop first.
    for (const other of chokedBy(drumPads(control), pad)) {
      if (map[other.id]) { drumNoteOff(control, other.id); logDrumStrike(control, other, 'choke'); }
    }
    if (map[pad.id]) drumNoteOff(control, pad.id);        // restrike cleanly
    // A corner action may have decided the velocity already (accent, ghost) or forced a roll on a
    // pad that does not carry the flag.
    const strikeVel = opts?.velocity != null
      ? Math.max(1, Math.min(127, Math.round(opts.velocity)))
      : strikeVelocity(control, strikeY);
    sendNoteBytes(noteOnBytes(ch, pad.note, strikeVel), `note_on_${pad.note}`);
    map[pad.id] = { note: pad.note, mode, velocity: strikeVel };
    logDrumStrike(control, pad, 'hit', strikeVel, opts?.strikeX ?? 0.5, strikeY ?? 0.5);
    raiseComponent(control, 'onHit', { id: pad.id, note: pad.note, notes: [pad.note], velocity: strikeVel });
    startDrumRoll(control, pad, mode, opts?.roll === true);
    if (mode === 'oneShot') {
      const gates = (drumGateTimers[id] ??= new Map());
      const timer = setTimeout(() => {
        if (gates.get(pad.id) !== timer) return;
        gates.delete(pad.id);
        drumNoteOff(control, pad.id);
        syncDrumSession(control);
      }, drumGateMs(control));
      gates.set(pad.id, timer);
    }
    syncDrumSession(control, { label: pad.label, note: pad.note });
  }
  /**
   * One strike of a roll: off, then on again, at the roll velocity.
   *
   * The note-off matters. A drum sound is usually one-shot on the synth side, but a pad in
   * 'momentary' holds its note until release, so a bare second note-on would leave the first
   * hanging — the same reason drumHit restrikes cleanly rather than stacking.
   *
   * The opening strike keeps its own velocity and the repeats sit under it, which is what makes a
   * roll read as an accent followed by a buzz rather than as a machine gun.
   */
  function restrikeDrumPad(control, pad) {
    const id = getControlId(control);
    const held = (drumHits[id] ?? {})[pad.id];
    if (!held) { stopDrumRoll(id, pad.id); return; }
    const cfg = drumConfig(control);
    const ch = drumChannel(control);
    const vel = rollVelocity(cfg, held.velocity ?? drumVelocity(control));
    sendNoteBytes(noteOffBytes(ch, held.note), `note_off_${held.note}`);
    sendNoteBytes(noteOnBytes(ch, held.note, vel), `note_on_${held.note}`);
    raiseComponent(control, 'onHit',
      { id: pad.id, note: held.note, notes: [held.note], velocity: vel, roll: true });
    if (logDrumStrike(control, pad, 'roll', vel)) syncDrumSession(control);
  }

  function startDrumRoll(control, pad, mode, forced = false) {
    const cfg = drumConfig(control);
    if (!forced && !padRolls(cfg, pad, mode)) return;
    // A corner-forced roll still obeys the mode rule: there is no "while held" on a one-shot.
    if (forced && !padRolls(cfg, { roll: true }, mode)) return;
    const key = drumRollKey(getControlId(control), pad.id);
    drumRolling[key] = { control, pad };
    // Synced to the panel transport when there is one to sync to, exactly as the Arpeggiator's
    // steps are — so a roll set to 1/32 is a 1/32 and stays one when the tempo moves.
    drumRollClock.start(key, {
      delay: rollDelayMs(cfg),
      interval: rollIntervalMs(cfg, cfg.rollSync !== false ? transportBpmNow() : null),
    });
  }

  function stopDrumRoll(id, padId) {
    const key = drumRollKey(id, padId);
    drumRollClock.stop(key);
    delete drumRolling[key];
  }

  /**
   * One strike, with the corner vocabulary applied.
   *
   * Returns whether the pad is now SOUNDING — false for a strike that consumed itself, which is
   * `choke`: grabbing a cymbal silences the group and makes no sound of its own, so there is no
   * press to hold and no note to release.
   *
   * Everything else ends in the ordinary drumHit, which is what keeps one path for choke groups,
   * toggling, restrikes, the one-shot gate and the roll clock. A corner that forked into its own
   * note-sending code would be a second implementation of all of that.
   */
  function drumStrike(control, hit) {
    const cfg = drumConfig(control);
    const { action } = strikeAction(cfg, hit.strikeX, hit.strikeY);
    const base = strikeVelocity(control, hit.strikeY, hit.strikeX);

    switch (action) {
      case 'choke': {
        // Silence this pad's group — including the pad itself if it is ringing — and sound nothing.
        const ringing = drumHits[getControlId(control)] ?? {};
        for (const other of [...chokedBy(drumPads(control), hit.pad), hit.pad]) {
          if (ringing[other.id]) logDrumStrike(control, other, 'choke');
        }
        for (const other of chokedBy(drumPads(control), hit.pad)) drumNoteOff(control, other.id);
        drumNoteOff(control, hit.pad.id);
        syncDrumSession(control, null);
        raiseComponent(control, 'onRelease',
          { id: hit.pad.id, note: hit.pad.note, notes: [hit.pad.note], choke: true });
        return false;
      }
      case 'accent':
        drumHit(control, hit.pad, hit.strikeY, { velocity: drumVelocity(control), roll: false, strikeX: hit.strikeX });
        return true;
      case 'ghost':
        drumHit(control, hit.pad, hit.strikeY, { velocity: ghostVelocity(cfg, base), roll: false, strikeX: hit.strikeX });
        return true;
      case 'flam': {
        // A grace note just before the main one. Quiet, and it does NOT choke — a flam is one
        // gesture, and letting the grace note cut its own main hit would silence the thing it is
        // decorating.
        const ch = drumChannel(control);
        const grace = ghostVelocity(cfg, base);
        sendNoteBytes(noteOnBytes(ch, hit.pad.note, grace), `note_on_${hit.pad.note}`);
        if (logDrumStrike(control, hit.pad, 'grace', grace, hit.strikeX, hit.strikeY)) syncDrumSession(control);
        const id = getControlId(control);
        const timers = (drumTimers[id] ??= new Map());
        const pending = timers.get(hit.pad.id) ?? new Set();
        timers.set(hit.pad.id, pending);
        const entry = { timer: null, channel: ch, note: hit.pad.note };
        const timer = setTimeout(() => {
          pending.delete(entry);
          if (pending.size === 0) timers.delete(hit.pad.id);
          sendNoteBytes(noteOffBytes(ch, hit.pad.note), `note_off_${hit.pad.note}`);
          drumHit(control, hit.pad, hit.strikeY, { velocity: base, roll: false, strikeX: hit.strikeX });
        }, flamMs(cfg));
        entry.timer = timer;
        pending.add(entry);
        return true;
      }
      case 'roll':
        // The corner rolls whether or not the pad's own flag does. Both are true unions of the
        // same thing: "this strike should repeat".
        drumHit(control, hit.pad, hit.strikeY, { velocity: base, roll: true, strikeX: hit.strikeX });
        return true;
      default:
        // `base` and not a recomputation. drumHit only receives strikeY, so when it works the
        // velocity out itself it calls strikeVelocity(control, strikeY) with no strikeX — which
        // defaults to 0.5, making dx always zero. Under velocityFrom 'centre' that collapsed the
        // documented Chebyshev falloff to the vertical axis alone: a strike on the left rim came
        // out as loud as one dead centre, which is the exact case the rule was written for. Every
        // corner branch above already passes `base`; only the plain hit threw it away.
        drumHit(control, hit.pad, hit.strikeY, { velocity: base, strikeX: hit.strikeX });
        return true;
    }
  }

  // The pad under a point, plus how high up it you struck.
  function drumPadAtPoint(control, localPoint) {
    const geom = drumGeomFor(control);
    const i = padHit(geom, localPoint.x, localPoint.y, drumOrigin(control));
    if (i < 0) return null;
    const pads = drumPads(control);
    if (!pads[i]) return null;
    const rect = padRect(geom, i, drumOrigin(control));
    return {
      pad: pads[i],
      strikeY: padStrikeY(rect, localPoint.y),
      strikeX: padStrikeX(rect, localPoint.x),
    };
  }
  function handleDrumPadsPointerDown(control, localPoint) {
    if (!isDrumPadsControl(control) || drumConfig(control).editable === false) return false;
    const hit = drumPadAtPoint(control, localPoint);
    if (!hit) return false;
    // A corner action may consume the strike entirely — `choke` silences the group and sounds
    // nothing, so there is no press to track afterwards.
    if (!drumStrike(control, hit)) return true;
    if (drumMode(control) === 'momentary') drumPress = { id: getControlId(control), padId: hit.pad.id };
    return true;
  }
  // Drag across the grid to strike each pad you cross — the finger-roll gesture.
  function moveDrumPress(control, localPoint) {
    const hit = drumPadAtPoint(control, localPoint);
    if (!hit || hit.pad.id === drumPress.padId) return;
    drumNoteOff(control, drumPress.padId);
    if (drumStrike(control, hit)) drumPress.padId = hit.pad.id;
  }
  function releaseDrumPress(control) {
    if (drumMode(control) !== 'momentary') return;   // one-shots and toggles ring on
    drumNoteOff(control, drumPress.padId);
    syncDrumSession(control);
  }
  // --- Setlist: an ordered list of panel states, advanced by a footswitch --------
  // Unglamorous, and the thing people actually need on stage. The one rule that
  // has to be right is the footswitch EDGE: a momentary pedal sends 127 on press
  // and 0 on release, and acting on both steps the list twice per press.
  const setlistFootDown = {};     // id -> is the pedal currently held
  const setlistCcSeen = {};       // id -> midiRouteEvents.seq consumed
  const setlistIndexSeen = {};    // id -> the index we last recalled for
  const setlistBackDown = {};     // id -> is the BACK pedal held
  const setlistFadeTimers = {};   // id -> [intervalId…] for a value crossfade
  // A fade in flight writes through updateControlProperty, which reaches the ValueTree and
  // the undo stack. Left running past teardown it would keep editing the document — and
  // stack undo entries — for a surface that no longer exists.
  onDestroy(() => {
    for (const timers of Object.values(setlistFadeTimers)) timers.forEach(clearInterval);
  });
  function isSetlistControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'Setlist';
  }
  function setlistGeomFor(control) {
    const t = control?._children?.Transform ?? {};
    const cfg = setlistConfig(control);
    return setlistGeometry(numberOr(t.width, 0), numberOr(t.height, 0), setlistCount(control), 8,
      cfg.showHeader === false ? 0 : 20, Math.max(12, Math.round(numberOr(cfg.rowHeight, 18))));
  }
  // Recall: MIDI first, then the panel values, then the tempo. A program change
  // swaps the patch on the synth, and the stored values belong to that patch —
  // sending them first would write them into the old one.
  function recallScene(control, index) {
    const plan = recallPlan(control, index);
    if (!plan.scene) return;
    for (const m of plan.messages) {
      triggerRawMidiAction({
        deviceRole: 'mainSynth',
        actionId: `setlist_${m.kind}`,
        message: bytesToHex(m.bytes),
        dryRun: false,
      });
    }
    const fadeMs = crossfadeMs(control);
    if (fadeMs <= 0) {
      writeSceneValues(plan.values);
    } else {
      // Read the current values FIRST — they are the start of the fade, and a
      // moment later they are already the fade's own output.
      const from = {};
      for (const path of Object.keys(plan.values)) {
        const v = readScenePath(path);
        if (v !== undefined) from[path] = v;
      }
      const id = getControlId(control);
      for (const t of setlistFadeTimers[id] ?? []) clearInterval(t);
      const startedAt = Date.now();
      const tick = setInterval(() => {
        const pos = Math.min(1, (Date.now() - startedAt) / fadeMs);
        writeSceneValues(blendValues(from, plan.values, pos));
        if (pos >= 1) {
          clearInterval(tick);
          setlistFadeTimers[id] = (setlistFadeTimers[id] ?? []).filter((x) => x !== tick);
        }
      }, 25);
      (setlistFadeTimers[id] ??= []).push(tick);
    }
    if (plan.bpm !== null && plan.bpm !== undefined) setTransportBpm(plan.bpm);
  }
  // Moving the index is ALL these do. The recall is driven by the index
  // changing (see pumpSetlistIndex), so the pedal, a click, a script and a hand
  // edit in the inspector all take the same path and cannot diverge.
  function sceneTargetFor(path) {
    const dot = String(path).indexOf('.');
    if (dot <= 0) return null;
    const name = String(path).slice(0, dot);
    const target = allControls.find((c) => String(c?._children?.Core?.name ?? '') === name);
    return target ? { target, rest: String(path).slice(dot + 1) } : null;
  }
  function writeSceneValues(values) {
    for (const [path, value] of Object.entries(values ?? {})) {
      const hit = sceneTargetFor(path);
      if (hit) updateControlProperty(getControlId(hit.target), hit.rest, value);
    }
  }
  function readScenePath(path) {
    const hit = sceneTargetFor(path);
    if (!hit) return undefined;
    let node = hit.target?._children;
    for (const seg of hit.rest.split('.')) {
      if (node == null) return undefined;
      node = node[seg] !== undefined ? node[seg] : node?._children?.[seg];
    }
    return node;
  }
  function setlistGo(control, index) {
    const next = gotoIndex(setlistScenes(control), index);
    if (next < 0) return;
    updateControlProperty(getControlId(control), 'Setlist.index', next);
  }
  function setlistStep(control, delta) {
    const next = stepIndex(setlistScenes(control), setlistIndex(control), delta, setlistWraps(control));
    if (next < 0 || next === setlistIndex(control)) return;
    updateControlProperty(getControlId(control), 'Setlist.index', next);
  }
  // Watch the index and recall when it moves. The first sighting only
  // BASELINES: recalling on panel load would fire a program change at the synth
  // every time you open the editor, which is not what opening a panel means.
  function pumpSetlistIndex(control) {
    const id = getControlId(control);
    const now = setlistIndex(control);
    const seen = setlistIndexSeen[id];
    setlistIndexSeen[id] = now;
    if (seen === undefined || seen === now || now < 0) return;
    recallScene(control, now);
    // On the recall, so a scripted jump, a click and a footswitch are one event downstream.
    const scene = setlistScenes(control)[now];
    raiseComponent(control, 'onScene', { index: now + 1, name: String(scene?.name ?? '') });
  }
  // The pedal. Read off the router's EVENT store, not the expression state
  // store: a stepper has to see each message once, when it arrives.
  function pumpSetlistFoot(control) {
    const cfg = setlistConfig(control);
    if (cfg.footEnabled === false) return;
    ensureNoteInput();
    const id = getControlId(control);
    const batch = $midiRouteEvents;
    if (setlistCcSeen[id] === batch.seq) return;
    setlistCcSeen[id] = batch.seq;
    if (!batch.seq) return;
    for (const ev of batch.events) {
      // Two pedals, two held-state booleans. Sharing one would have each
      // pedal's release cancel the other's press.
      const back = footswitchBackEdge(control, ev, setlistBackDown[id] === true);
      setlistBackDown[id] = back.down;
      if (back.step) { setlistStep(control, -1); continue; }
      const r = footswitchEdge(control, ev, setlistFootDown[id] === true);
      setlistFootDown[id] = r.down;
      if (!r.step) continue;
      const action = String(cfg.footAction ?? 'next');
      if (action === 'prev') setlistStep(control, -1);
      else if (action === 'goto') setlistGo(control, Math.round(numberOr(cfg.footGoto, 0)));
      else setlistStep(control, 1);
    }
  }
  /**
   * THE PEDAL AND THE RECALL RUN IN AN EFFECT, NOT IN THE RENDER.
   *
   * Both of these write Svelte state — `pumpSetlistFoot` moves `Setlist.index` through
   * `updateControlProperty`, and a recall writes every stored value the scene carries and the
   * transport tempo besides. They used to be called from `applySetlistValueSource`, which the
   * template calls while working out what to draw, and Svelte 5 forbids writing state from there.
   *
   * So recalling a scene that carried any stored values did not recall it: the canvas boundary
   * caught `state_unsafe_mutation` on the first `updateControlProperty`, every control vanished,
   * and the values never arrived. Recalling stored values is the whole of what a setlist is for,
   * and on stage the Player has no "Try again" button. Same shape as the Transport's clock
   * reconfiguration, same fix.
   */
  $effect(() => {
    // Flattened for the same reason the Transport's is: a setlist inside a container reached the
    // pumps through `childPreviewPropsFor`, and a top-level-only list would quietly stop pedalling.
    // The section-valued control is what the chain handed these, so that is what they get.
    for (const raw of allControls) {
      if (!isSetlistControl(raw)) continue;
      const session = sessionFor(raw);
      const overrides = session?.enabled === false ? {} : session;
      const control = applySectionValues(raw, overrides?.sectionValues);
      if (!control?._children?.Setlist) continue;
      pumpSetlistFoot(control);
      pumpSetlistIndex(control);
    }
  });
  // Read-only: the setlist draws itself from the document, so there is nothing to inject. Kept in
  // the chain so the shape of `resolvedPreviewFor` does not change for one component.
  function applySetlistValueSource(control, resolved) {
    // A setlist with motion (utils/setlistMotion.js; the Components showcase's Setlist) is told whether
    // its Demo may move it here (`testSignals`: never in an exported plug-in), and whether a hand is on a
    // row, which takes the Demo over. Drawn only: the scene recalled is the setlist's own.
    if (!isSetlistControl(control)) return resolved;
    const base = resolved?.control ?? control;
    const cfg = base?._children?.Setlist;
    if (!cfg || !setlistMoves(setlistMotionOf(cfg))) return resolved;
    const next = { ...cfg, __testSignals: testSignals };
    if (sessionFor(control)?.setlistHeld === true) next.__held = true;
    return { ...resolved, control: { ...base, _children: { ...base._children, Setlist: next } } };
  }
  let setlistHeldId = '';         // a setlist a hand is on, from the press to the release
  // Click a row to jump to it. On stage you use the pedal; in the editor you
  // click, and both go through the same recall.
  function handleSetlistPointerDown(control, localPoint) {
    if (!isSetlistControl(control) || setlistConfig(control).editable === false) return false;
    const row = rowAtPoint(setlistGeomFor(control), Math.max(0, setlistIndex(control)), localPoint.x, localPoint.y);
    if (row === null) return false;
    setlistHeldId = getControlId(control);
    patchControlSession(setlistHeldId, { setlistHeld: true });
    setlistGo(control, row);
    return true;
  }

  // --- Harmoniser: one finger in, a chord out ------------------------------------
  // Mostly assembly — the Chord Pad's scale engine, the note-input path, the
  // note-output path. The work is in the bookkeeping, and it is not the usual
  // bookkeeping: as well as "a note-off releases what its note-on sent", two
  // input notes a third apart produce OVERLAPPING chords, so sounding pitches
  // are reference counted. Releasing one finger must not stop notes the other
  // is still holding.
  const harmHeld = {};            // id -> pure held state (see harmoniserLayout)
  const harmSeen = {};            // id -> midiNoteState.seq consumed
  let harmKeyPress = null;        // { id, note } — a key auditioned with the mouse
  const harmTimers = {};          // id -> Map("channel:note", timeoutId) for strummed note-ons
  const harmXSeen = {};           // id -> midiRouteEvents.seq consumed
  function isHarmoniserControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'Harmoniser';
  }
  function harmInputChannel(control) {
    return Math.max(0, Math.round(numberOr(harmoniserConfig(control).inputChannel, 0)));
  }
  function runHarmSends(control, sends) {
    // Strum spreads the note-ons over a few milliseconds. Note-OFFs are never
    // strummed: a chord that lets go raggedly sounds like a fault, where one
    // that arrives raggedly sounds like a guitar.
    const ons = sends.filter((m) => m.kind === 'on');
    const delays = strumDelays(control, ons.length);
    let oi = 0;
    const id = getControlId(control);
    const timers = (harmTimers[id] ??= new Map());
    for (const m of sends) {
      const key = `${m.channel}:${m.note}`;
      if (m.kind !== 'on') {
        const pending = timers.get(key);
        if (pending) { clearTimeout(pending); timers.delete(key); }
        sendNoteBytes(noteOffBytes(m.channel, m.note), `harm_off_${m.note}`, 'Harmoniser');
        continue;
      }
      const d = delays[oi] ?? 0;
      oi += 1;
      const previous = timers.get(key);
      if (previous) { clearTimeout(previous); timers.delete(key); }
      if (d <= 0) { sendNoteBytes(noteOnBytes(m.channel, m.note, m.velocity), `harm_on_${m.note}`, 'Harmoniser'); continue; }
      const timer = setTimeout(() => {
        if (timers.get(key) !== timer) return;
        timers.delete(key);
        sendNoteBytes(noteOnBytes(m.channel, m.note, m.velocity), `harm_on_${m.note}`, 'Harmoniser');
      }, d);
      timers.set(key, timer);
    }
  }
  // Pitch bend and aftertouch arriving on the input, forwarded to the channel
  // the chord is on. The harmoniser has no note to attribute them to and needs
  // none: everything it plays is on one channel, so "all of it or none" is the
  // only rule there is — which is why this is a switch rather than the Zone
  // Splitter's four-way attribution.
  function pumpHarmExpression(control) {
    const cfg = harmoniserConfig(control);
    if (cfg.forwardBend !== true && cfg.forwardPressure !== true) return;
    const id = getControlId(control);
    const batch = $midiRouteEvents;
    if (harmXSeen[id] === batch.seq) return;
    harmXSeen[id] = batch.seq;
    if (!batch.seq) return;
    const inCh = harmInputChannel(control);
    const outCh = harmoniserChannel(control);
    for (const ev of batch.events) {
      if (inCh && ev.channel !== inCh) continue;
      if (ev.kind === 'bend' && cfg.forwardBend === true) {
        // All fourteen bits: re-sending seven would turn a glide into a
        // staircase, which is the thing a bend wheel exists to avoid.
        const v = Math.max(0, Math.min(16383, Math.round(numberOr(ev.value14 ?? ev.value, 8192))));
        sendNoteBytes([0xE0 | (outCh - 1), v & 0x7F, (v >> 7) & 0x7F], 'harm_bend', 'Harmoniser');
      } else if (ev.kind === 'aftertouch' && cfg.forwardPressure === true) {
        sendNoteBytes([0xD0 | (outCh - 1), Math.max(0, Math.min(127, Math.round(numberOr(ev.value, 0))))], 'harm_at', 'Harmoniser');
      }
    }
  }
  function harmAllOff(control) {
    const id = getControlId(control);
    for (const t of harmTimers[id]?.values?.() ?? []) clearTimeout(t);
    harmTimers[id] = new Map();
    const r = releaseAllHarmony(harmHeld[id] ?? EMPTY_HELD);
    harmHeld[id] = r.held;
    harmKeyPress = harmKeyPress?.id === id ? null : harmKeyPress;
    runHarmSends(control, r.sends);
  }
  /** The voices a reconcile produced for a played note, if any. Raised from the two places that
   *  run harmony sends, so a pressed key and a mouse-held one report alike — and after the drawing
   *  (afterDraw), because a key arriving on the input is reconciled while the Harmoniser is drawn.
   *  Raised there, the dispatch wrote the runtime's execution status inside the derivation, Svelte
   *  threw state_unsafe_mutation from inside the note-input listener, and the input stopped: the
   *  first key played its chord and no key after it played anything, the note-off included. */
  function raiseHarmVoiced(control, sends, played) {
    const ons = sends.filter((m) => m.kind === 'on');
    if (!ons.length || played === null || played === undefined) return;
    const payload = {
      note: played, velocity: ons[0].velocity, out: ons.map((m) => m.note),
      channel: ons[0].channel, zones: [],
    };
    afterDraw(() => raiseComponent(control, 'onVoiced', payload));
  }
  // Consume the live held-note state, the same reconcile the Zone Splitter does.
  function pumpHarmInput(control, force = false) {
    ensureNoteInput();
    const id = getControlId(control);
    const seq = $midiNoteState.seq;
    const keep = harmKeyPress && harmKeyPress.id === id ? harmKeyPress.note : null;
    // The mouse-held key has no sequence number of its own, so a press has to be reconciled even
    // when the input store hasn't moved — and so does the RELEASE, which is the half that was
    // missing. Letting go sets `keep` back to null while `seq` is unchanged, so the guard below
    // short-circuited and the reconcile that lets the chord go never ran: a key auditioned with the
    // mouse sounded a chord that never stopped, with the keys left lit and the synth still holding
    // it. `force` is how the release says "there is nothing new on the wire, and something still
    // changed".
    if (harmSeen[id] === seq && keep === null && !force) return;
    harmSeen[id] = seq;
    const entries = inputHeldEntries($midiNoteState.notes, harmInputChannel(control));
    const r = reconcileHarmony(harmHeld[id] ?? EMPTY_HELD, control, entries, keep);
    if (r.held !== (harmHeld[id] ?? EMPTY_HELD)) harmHeld[id] = r.held;
    runHarmSends(control, r.sends);
    // The note that caused it: the newly-held key, or the mouse-held one.
    const played = keep ?? entries.find((e) => !(harmHeld[id]?.[e.note]))?.note ?? entries[0]?.note;
    raiseHarmVoiced(control, r.sends, played ?? null);
  }
  function applyHarmoniserValueSource(control, resolved) {
    if (!isHarmoniserControl(control)) return resolved;
    const base = resolved?.control ?? control;
    const cfg = base?._children?.Harmoniser;
    if (!cfg) return resolved;
    pumpHarmInput(control);
    pumpHarmExpression(control);
    const id = getControlId(control);
    const held = harmHeld[id] ?? EMPTY_HELD;
    const next = {
      ...cfg,
      __sounding: soundingPitches(held),
      __played: heldInputNotes(held),
    };
    // A harmoniser with motion (utils/harmoniserMotion.js; the Components showcase's Harmoniser) is told
    // whether its Demo may play here (`testSignals`: never in an exported plug-in). Drawn only: a key down
    // takes it over, and what sounds is the harmoniser's own.
    if (harmoniserMoves(harmoniserMotionOf(cfg))) next.__testSignals = testSignals;
    return { ...resolved, control: { ...base, _children: { ...base._children, Harmoniser: next } } };
  }
  // Click a key to audition the harmony — most of the editor's life is spent
  // with no keyboard plugged in.
  function handleHarmoniserPointerDown(control, localPoint) {
    if (!isHarmoniserControl(control) || harmoniserConfig(control).editable === false) return false;
    const cfg = harmoniserConfig(control);
    const id = getControlId(control);
    const held = harmHeld[id] ?? EMPTY_HELD;
    const t = control?._children?.Transform ?? {};
    const range = harmoniserRange(held, control,
      Math.max(0, Math.round(numberOr(cfg.displayLow, 48))),
      Math.max(12, Math.round(numberOr(cfg.displaySpan, 24))));
    const keys = harmoniserKeys(range, numberOr(t.width, 0), numberOr(t.height, 0), 8,
      cfg.showHeader === false ? 0 : 22);
    // Back to front, so a black key wins over the white it overlaps — it is
    // drawn on top, so it has to be hit first.
    const hit = [...keys].reverse().find((k) => localPoint.x >= k.x && localPoint.x <= k.x + k.w
      && localPoint.y >= k.y && localPoint.y <= k.y + k.h);
    if (!hit) return false;
    harmKeyPress = { id, note: hit.note };
    pumpHarmInput(control);
    return true;
  }
  function releaseHarmoniserPress() {
    if (!harmKeyPress) return;
    const control = allControls.find((c) => getControlId(c) === harmKeyPress.id);
    harmKeyPress = null;
    if (control) pumpHarmInput(control, true);
  }

  // --- Phrase Recorder: capture what you played, loop it -------------------------
  // The note twin of the Gesture Looper. Two capture sources, deliberately
  // different in kind:
  //   · the MIDI INPUT, diffed off the shared held-note store the same way the
  //     Zone Splitter reconciles — one subscription feeds every recorder;
  //   · the PANEL's own output, off the noteOutput tap, which every note control
  //     already funnels through.
  // The live take lives in the session while recording and is committed to the
  // model when recording ends. Writing the model on every note would put a
  // hundred undo steps in the history for one four-bar phrase.
  const recorderTakeLive = {};    // id -> take being recorded (session truth)
  const recorderPhaseState = {};  // id -> phase 0..1
  const recorderPrevPhase = {};   // id -> previous frame's phase, for the play window
  const recorderSounding = {};    // id -> { "channel:note": true } currently played back
  const recorderTimers = {};      // id -> [timeoutId…] for playback note-offs
  const recorderHeldSeen = {};    // id -> midiNoteState.seq consumed
  const recorderHeldNotes = {};   // id -> Set of input notes seen held last time
  const recorderTapSeen = {};     // id -> noteOutputEvents.seq consumed
  const recorderArmedLaps = {};   // id -> laps spent armed, for the count-in
  const recorderChainLap = {};    // id -> the chain lap we last resolved
  const recorderJumpState = {};   // id -> transport jump counter seen
  const recorderBeatsState = {};
  let recorderTickerRunning = false;
  let recorderLastMs = 0;
  function isRecorderControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'Recorder';
  }
  function recorderControls() {
    return allControls.filter((c) => isRecorderControl(c));
  }
  function liveTakeFor(control) {
    const id = getControlId(control);
    return recorderTakeLive[id] ?? recorderTake(control);
  }
  function setLiveTake(control, take) {
    const id = getControlId(control);
    recorderTakeLive[id] = take;
    patchControlSession(id, { recorderTake: take });
  }
  // Commit to the model — one undo step for the whole take, at the moment it
  // stops being edited.
  function commitTake(control) {
    const id = getControlId(control);
    const take = recorderTakeLive[id];
    if (!take) return;
    updateControlProperty(id, 'Recorder.take', { events: take.events, pending: {} });
  }
  // Every path into a state change goes through here — a click, a script verb, the count-in
  // promotion, the once-through stop — so it is the one place onStage is raised from, and no
  // caller has to remember to.
  function setRecorderState(control, next) {
    // Reported here rather than through raiseComponentStage: this is an explicit TRANSITION with a
    // known previous state, so the first one has to fire. raiseComponentStage baselines its first
    // sighting, which is right for a stage that is polled and wrong for one that is set.
    const previous = String(recorderState(control) ?? '');
    const stage = String(next ?? '');
    if (stage !== previous) {
      componentLastStage[getControlId(control)] = stage;
      raiseComponent(control, 'onStage', { stage, previous });
    }
    updateControlProperty(getControlId(control), 'Recorder.state', next);
  }
  function recorderAllOff(control) {
    const id = getControlId(control);
    for (const t of recorderTimers[id] ?? []) clearTimeout(t);
    recorderTimers[id] = [];
    for (const key of Object.keys(recorderSounding[id] ?? {})) {
      const [ch, note] = key.split(':').map(Number);
      sendNoteBytes(noteOffBytes(ch, note), `rec_off_${note}`, 'Recorder', id);
    }
    recorderSounding[id] = {};
    // Anything still held when we stop gets closed, so the take has no event
    // without an end — that would play as a stuck note on every future lap.
    const live = recorderTakeLive[id];
    if (live && Object.keys(live.pending).length) {
      setLiveTake(control, closeOpenNotes(live, recorderPhaseState[id] ?? 0));
      commitTake(control);
    }
  }
  // Record one note into the live take. `t` is the phase it happened at.
  function captureNote(control, kind, channel, note, velocity, atMs = 0) {
    const state = recorderState(control);
    if (!isRecordingState(state)) return;
    const id = getControlId(control);
    // Wind the position back to when the note actually arrived, not when this
    // frame noticed it. Panel-played notes are captured in the same tick they
    // are sent, so they pass 0 and use the live phase.
    const live = recorderPhaseState[id] ?? 0;
    const t = atMs > 0
      ? phaseAtTime(live, Date.now(), atMs,
          recorderLoopSeconds(control, recorderSynced(control) ? transportBpmNow() : null, transportBeatsPerBar()))
      : live;
    const prior = liveTakeFor(control);
    const pass = nextPassFor(prior, state);
    const next = kind === 'on'
      ? recordNoteOn(prior, t, channel, note, velocity, pass)
      : recordNoteOff(prior, t, channel, note);
    if (next !== prior) setLiveTake(control, next);
  }
  // Capture from the hardware input. The store is STATE with a sequence number,
  // so arrival is derived by diffing what is held now against what was held
  // when we last looked — the same reconcile the splitter does.
  function pumpRecorderInput(control) {
    const src = String(recorderConfig(control).source ?? 'both');
    if (src !== 'input' && src !== 'both') return;
    ensureNoteInput();
    const id = getControlId(control);
    const seq = $midiNoteState.seq;
    if (recorderHeldSeen[id] === seq) return;
    recorderHeldSeen[id] = seq;
    const entries = inputHeldEntries($midiNoteState.notes, 0);
    const now = new Map(entries.map((e) => [`${e.channel ?? 1}:${e.note}`, e]));
    const before = recorderHeldNotes[id] ?? new Map();
    for (const [key, e] of now) {
      if (!before.has(key)) captureNote(control, 'on', e.channel ?? 1, e.note, e.velocity ?? 100, e.at ?? 0);
    }
    for (const [key, e] of before) {
      // A note-off has no entry left to carry a stamp, so the release is
      // frame-resolution. That moves a note's LENGTH by a frame at worst; a
      // missed onset would move the note itself, which is what mattered.
      if (!now.has(key)) captureNote(control, 'off', e.channel ?? 1, e.note, 0);
    }
    recorderHeldNotes[id] = now;
  }
  // Capture from the panel's own note controls, through the single funnel every
  // one of them sends on.
  function pumpRecorderTap(control) {
    const src = String(recorderConfig(control).source ?? 'both');
    if (src !== 'panel' && src !== 'both') return;
    const id = getControlId(control);
    const batch = $noteOutputEvents;
    if (recorderTapSeen[id] === batch.seq) return;
    recorderTapSeen[id] = batch.seq;
    if (!batch.seq) return;
    for (const ev of batch.events) {
      // A recorder never records a recorder. Two of them pointed at each other
      // would feed each other forever, doubling the take on every lap.
      if (ev.sourceType === 'Recorder') continue;
      captureNote(control, ev.kind, ev.channel, ev.note, ev.velocity);
    }
  }
  // Play everything that starts in (prev, now]. Note-offs are timers off the
  // event's own recorded length, so a legato take stays legato.
  function playRecorderWindow(control, prev, now, loopSecs) {
    if (!recorderPlaying(control)) return;
    const id = getControlId(control);
    const take = liveTakeFor(control);
    if (!take.events.length) return;
    const ch = recorderChannel(control);
    for (const ev of eventsInWindow(take.events, prev, now)) {
      const note = playedNote(control, ev);
      if (note === null) continue;              // transposed off the end: dropped, not clamped
      const key = `${ch}:${note}`;
      // The same pitch already sounding from an earlier overlapping event: stop
      // it first, or its note-off will cut the new one short.
      if (recorderSounding[id]?.[key]) sendNoteBytes(noteOffBytes(ch, note), `rec_off_${note}`, 'Recorder', id);
      sendNoteBytes(noteOnBytes(ch, note, playedVelocity(control, ev)), `rec_on_${note}`, 'Recorder', id);
      (recorderSounding[id] ??= {})[key] = true;
      const ms = eventSeconds(ev, loopSecs) * 1000;
      (recorderTimers[id] ??= []).push(setTimeout(() => {
        if (!recorderSounding[id]?.[key]) return;
        sendNoteBytes(noteOffBytes(ch, note), `rec_off_${note}`, 'Recorder', id);
        delete recorderSounding[id][key];
      }, ms));
    }
  }
  function ensureRecorderTicker() {
    if (recorderTickerRunning) return;
    recorderTickerRunning = true;
    recorderLastMs = Date.now();
    const loop = () => {
      if (surfaceDestroyed) { recorderTickerRunning = false; return; }
      const all = recorderControls();
      if (!all.length) { recorderTickerRunning = false; return; }
      const now = Date.now();
      const dt = Math.min(0.25, Math.max(0, (now - recorderLastMs) / 1000));
      recorderLastMs = now;
      for (const c of all) {
        const id = getControlId(c);
        const bpm = transportBpmNow();
        const loopSecs = recorderLoopSeconds(c, recorderSynced(c) ? bpm : null, transportBeatsPerBar());
        const prev = recorderPhaseState[id] ?? 0;
        let next = prev;
        if (recorderSynced(c)) {
          // Position in, phase out — the rule every follower here obeys. A
          // locate re-baselines rather than replaying the bars it skipped.
          const beats = transportBeatsNow();
          const jump = transportJumpSeq();
          const jumped = recorderJumpState[id] !== jump;
          recorderJumpState[id] = jump;
          const barBeats = recorderBars(c) * transportBeatsPerBar();
          next = ((Math.max(0, beats) / barBeats) % 1 + 1) % 1;
          const hadPrev = recorderBeatsState[id] !== undefined;
          recorderBeatsState[id] = beats;
          if (jumped || !hadPrev || !isTransportRunning()) {
            recorderPhaseState[id] = next;
            recorderPrevPhase[id] = next;
            continue;
          }
        } else {
          next = ((prev + dt / Math.max(0.05, loopSecs)) % 1 + 1) % 1;
        }
        recorderPhaseState[id] = next;
        if (next < prev) pumpRecorderChain(c, id);
        // The seam. Everything that has to happen exactly once per lap happens
        // here: the arm→record promotion, the once-through stop, and the commit.
        if (next < prev) {
          const state = recorderState(c);
          // Laps spent waiting, so a count-in can span more than one.
          const waited = state === 'armed' ? (recorderArmedLaps[id] ?? 0) : 0;
          const after = onLoopBoundary(state, {
            hadEvents: !takeIsEmpty(liveTakeFor(c)),
            once: recorderConfig(c).once === true,
            lapsWaited: waited,
            countInLaps: countInLaps(c),
          });
          recorderArmedLaps[id] = after === 'armed' ? waited + 1 : 0;
          if (after !== state) {
            setRecorderState(c, after);
            if (!isRecordingState(after)) { recorderAllOffPending(c); }
          }
        }
        playRecorderWindow(c, prev, next, loopSecs);
        recorderPrevPhase[id] = next;
      }
      orbitFrame(loop);
    };
    orbitFrame(loop);
  }
  // Song mode for the recorder: the same chain engine, pointed at take slots
  // instead of patterns. A chain never runs while recording — swapping the take
  // out from under a pass would lose it.
  function pumpRecorderChain(control, id) {
    if (recorderConfig(control).chainOn !== true) return;
    if (isRecordingState(recorderState(control))) return;
    const chain = recorderConfig(control).chain;
    if (!Array.isArray(chain) || !chain.length) return;
    const loop = recorderConfig(control).chainLoop !== false;
    const lap = (recorderChainLap[id] ?? -1) + 1;
    const seen = recorderChainLap[id];
    recorderChainLap[id] = lap;
    if (seen !== undefined && !chainSwitches(chain, seen, lap, loop)) return;
    const slot = slotForLap(chain, lap, loop);
    if (slot === null) return;
    const take = loadSlot(recorderConfig(control).slots, slot);
    recorderAllOff(control);
    setLiveTake(control, take);
  }
  // Recording just ended: close anything held and write the take to the model.
  function recorderAllOffPending(control) {
    const id = getControlId(control);
    const live = recorderTakeLive[id];
    if (!live) return;
    const closed = closeOpenNotes(live, recorderPhaseState[id] ?? 0);
    if (closed !== live) setLiveTake(control, closed);
    commitTake(control);
  }
  /**
   * CAPTURE RUNS IN AN EFFECT, NOT IN THE RENDER — and this one stopped the Recorder recording.
   *
   * Both pumps end in `captureNote` -> `setLiveTake` -> `patchControlSession`, which writes a Svelte
   * store. They used to be called from `applyRecorderValueSource`, which the template calls while
   * working out what to draw, and Svelte 5 forbids writing state from there. So arming a Recorder
   * and playing a note did not record it: the canvas boundary caught `state_unsafe_mutation` on the
   * first captured note, every control vanished, and the take stayed empty — nothing in the
   * document and nothing in the session. Recording is the whole of what this component does.
   *
   * Third site of the same fault, after the Transport's clock reconfiguration and the Setlist's
   * recall, and found by looking for the shape rather than by tripping over it.
   */
  $effect(() => {
    for (const raw of allControls) {
      if (!isRecorderControl(raw)) continue;
      const session = sessionFor(raw);
      const overrides = session?.enabled === false ? {} : session;
      const control = applySectionValues(raw, overrides?.sectionValues);
      if (!control?._children?.Recorder) continue;
      pumpRecorderInput(control);
      pumpRecorderTap(control);
    }
  });
  function applyRecorderValueSource(control, resolved) {
    if (!isRecorderControl(control)) return resolved;
    const base = resolved?.control ?? control;
    const cfg = base?._children?.Recorder;
    if (!cfg) return resolved;
    ensureRecorderTicker();
    void orbitClock;
    const id = getControlId(control);
    const next = { ...cfg, __phase: recorderPhaseState[id] ?? 0 };
    const sess = sessionFor(control);
    if (sess?.recorderTake) next.take = sess.recorderTake;
    // A recorder with motion (utils/recorderMotion.js; the Components showcase's Recorder) is told whether
    // its Demo may play here (`testSignals`: never in an exported plug-in). Drawn only: no note is sent.
    if (recorderMoves(recorderMotionOf(cfg))) next.__testSignals = testSignals;
    return { ...resolved, control: { ...base, _children: { ...base._children, Recorder: next } } };
  }
  // Click the roll to arm; click again to change your mind. Everything else is
  // in the inspector, because a transport you can mis-hit while playing is
  // worse than one you have to reach for.
  function handleRecorderPointerDown(control, localPoint) {
    if (!isRecorderControl(control) || recorderConfig(control).editable === false) return false;
    void localPoint;
    const state = recorderState(control);
    const next = toggleRecordState(state, !takeIsEmpty(liveTakeFor(control)));
    setRecorderState(control, next);
    if (!isRecordingState(next)) recorderAllOffPending(control);
    ensureRecorderTicker();
    return true;
  }

  // --- Phrase Sequencer: notes on a grid ----------------------------------------
  // The third note-emitting family member with a clock, after the Arp and the
  // Turing — and it shares their rule: the step index is derived from a rising
  // number (the transport position when synced, a free-running counter when
  // not), never stored, so a direction change or a stall can't corrupt a cursor.
  //
  // Note-off bookkeeping is the same trap as the Zone Splitter's, with a
  // different trigger: editing the key, scale, transpose or base octave while it
  // plays changes what a row MEANS, so a re-derived off would release a pitch
  // that was never started. playStep() therefore remembers what it sent.
  const PHRASE_PAD = 8;
  const phraseSounding = {};      // id -> pure sounding map (see phraseLayout)
  const phraseIndexState = {};    // id -> last fired sequence index
  const phraseLastIdx = {};       // id -> the index before it, so a wrap can raise onCycle
  const phraseBeatsState = {};    // id -> last transport reading, when synced
  const phraseJumpState = {};     // id -> transport jump counter seen
  const phraseFreeIndex = {};     // id -> free-running index accumulator
  const phraseTimers = {};        // id -> [timeoutId…] for gate note-offs
  const phraseChainLap = {};      // id -> the chain lap we last resolved
  let phraseTickerRunning = false;
  let phraseLastMs = 0;
  function isPhraseControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'Phrase';
  }
  function phraseControls() {
    return allControls.filter((c) => isPhraseControl(c));
  }
  function phraseGeomFor(control) {
    const t = control?._children?.Transform ?? {};
    const cfg = phraseConfig(control);
    return phraseGeometry(numberOr(t.width, 0), numberOr(t.height, 0),
      phraseSteps(control), phraseRows(control), PHRASE_PAD,
      cfg.showHeader !== false ? 20 : 0, cfg.showGutter !== false ? 26 : 0);
  }
  function runPhraseSends(control, index, sends, bpm) {
    const id = getControlId(control);
    const secs = phraseStepSeconds(control, bpm);
    const gateMs = phraseGateSeconds(control, secs) * 1000;
    const gates = gateMs < secs * 1000 - 2;      // a full gate is legato: no early off
    for (const m of sends) {
      if (m.kind === 'off') { sendNoteBytes(noteOffBytes(m.channel, m.note), `phrase_off_${m.note}`); continue; }
      sendNoteBytes(noteOnBytes(m.channel, m.note, m.velocity), `phrase_on_${m.note}`);
      // A note the next step is about to TIE must not be cut short — that is the
      // whole point of a tie — so it skips the gate and rides to the boundary.
      const tied = tiesForward(control, index, m.row);
      // A tied note is never ratcheted: holding it and retriggering it are
      // opposite instructions, and the tie is the one you asked for last.
      const offsets = tied ? [0] : ratchetOffsets(m, secs);
      // Extra hits inside the step. The first is the note-on already sent.
      for (let h = 1; h < offsets.length; h += 1) {
        (phraseTimers[id] ??= []).push(setTimeout(() => {
          sendNoteBytes(noteOffBytes(m.channel, m.note), `phrase_ratchet_off_${m.note}`);
          sendNoteBytes(noteOnBytes(m.channel, m.note, m.velocity), `phrase_ratchet_${m.note}`);
        }, offsets[h] * 1000));
      }
      if (tied) continue;
      // A cell's own length overrides the pattern gate and may deliberately
      // outlast its step, so the "a full gate is legato" shortcut only applies
      // to notes still using the pattern's.
      const ownGateMs = noteGateSeconds(control, m, secs) * 1000;
      const ratcheted = offsets.length > 1;
      if (!gates && m.length === null && !ratcheted) continue;
      const lastMs = ratcheted
        ? offsets[offsets.length - 1] * 1000 + Math.max(5, (secs * 1000 / offsets.length) * 0.8)
        : ownGateMs;
      (phraseTimers[id] ??= []).push(setTimeout(() => {
        const held = phraseSounding[id]?.[`${m.row}`];
        if (!held || held.note !== m.note) return;   // already released, or moved on
        sendNoteBytes(noteOffBytes(m.channel, m.note), `phrase_gate_${m.note}`);
        const next = { ...phraseSounding[id] };
        delete next[`${m.row}`];
        phraseSounding[id] = next;
      }, lastMs));
    }
  }
  /**
   * The control as the SONG CHAIN left it.
   *
   * `pumpPhraseChain` swaps the riff by writing the new cells into the preview session, which is
   * right — preview is a rehearsal and the saved panel keeps the pattern its author drew. But the
   * firing path below reads the pattern straight off the document, so the chain used to change what
   * was DRAWN and never what was PLAYED: `applyPhraseValueSource` overlays the session pattern for
   * the renderer, and nothing did the same for the notes. A song set up to change riff showed the
   * second riff on the grid while the sequencer went on playing the first one.
   *
   * Only the pattern is overlaid. Channel, velocity, swing, direction and the step count are the
   * author's and come from the document, as they always did.
   */
  function phrasePlayControl(control) {
    const cells = sessionFor(control)?.phrasePattern;
    if (!cells) return control;
    const cfg = control?._children?.Phrase;
    if (!cfg) return control;
    return { ...control, _children: { ...control._children, Phrase: { ...cfg, pattern: cells } } };
  }
  function phraseFireIndex(control, index, bpm) {
    const id = getControlId(control);
    // Swing delays the odd steps. The step is worked out at fire time rather
    // than captured now, so a pattern edited during the delay plays as edited —
    // and the pending timer lives in phraseTimers so Panic can cancel it.
    const fire = () => {
      const r = phrasePlayStep(phraseSounding[id] ?? PHRASE_EMPTY, phrasePlayControl(control), index);
      phraseSounding[id] = r.sounding;
      runPhraseSends(control, index, r.sends, bpm);
    };
    // The playing column lights on the beat even when the note is swung off it:
    // the grid shows where the sequence is, not where the shuffle put it.
    phraseIndexState[id] = index;
    const of = phraseSteps(control);
    if (phraseLastIdx[id] > index) raiseComponentCycle(control, 0, 1);
    phraseLastIdx[id] = index;
    raiseComponent(control, 'onStep', { index: index + 1, of, notes: [] });
    const delayMs = phraseSwingSeconds(control, index, phraseStepSeconds(control, bpm), transportSwingNow()) * 1000;
    if (delayMs > 0) (phraseTimers[id] ??= []).push(setTimeout(fire, delayMs));
    else fire();
  }
  function phraseAllOff(control) {
    const id = getControlId(control);
    for (const t of phraseTimers[id] ?? []) clearTimeout(t);
    phraseTimers[id] = [];
    const r = phraseReleaseAll(phraseSounding[id] ?? PHRASE_EMPTY);
    phraseSounding[id] = r.sounding;
    for (const m of r.sends) sendNoteBytes(noteOffBytes(m.channel, m.note), `phrase_off_${m.note}`);
  }
  function ensurePhraseTicker() {
    if (phraseTickerRunning) return;
    phraseTickerRunning = true;
    phraseLastMs = Date.now();
    const loop = () => {
      if (surfaceDestroyed) { phraseTickerRunning = false; return; }
      const all = phraseControls();
      const running = all.filter((c) => phraseConfig(c).running !== false);
      // Stopping must let go. Otherwise the ticker exits with the last step
      // still held and nothing left running to ever send the note-off — a
      // hanging note you can only clear with Panic.
      for (const c of all) {
        if (phraseConfig(c).running !== false) continue;
        const id = getControlId(c);
        if (Object.keys(phraseSounding[id] ?? PHRASE_EMPTY).length === 0 && !(phraseTimers[id] ?? []).length) continue;
        phraseAllOff(c);
        phraseIndexState[id] = undefined;   // and the playing column goes dark
      }
      if (!running.length) { phraseTickerRunning = false; return; }
      const now = Date.now();
      const dt = Math.min(0.1, Math.max(0, (now - phraseLastMs) / 1000));
      phraseLastMs = now;
      for (const c of running) {
        const id = getControlId(c);
        if (phraseSynced(c)) {
          // Position in, index out — the Arp's rule. A jump (a host locate, a
          // loop wrap) re-baselines instead of firing every step it skipped.
          const beats = transportBeatsNow();
          const jump = transportJumpSeq();
          const jumped = phraseJumpState[id] !== jump;
          phraseJumpState[id] = jump;
          const index = Math.floor(Math.max(0, beats) / phraseBeatsPerStep(c));
          const prev = phraseBeatsState[id];
          phraseBeatsState[id] = beats;
          if (jumped || prev === undefined || !isTransportRunning()) { phraseIndexState[id] = index; continue; }
          if (index !== phraseIndexState[id]) { pumpPhraseChain(c, id, index); phraseFireIndex(c, index, transportBpmNow()); }
          continue;
        }
        pumpPhraseChain(c, id);
        const next = (phraseFreeIndex[id] ?? 0) + phraseRate(c) * dt;
        phraseFreeIndex[id] = next;
        const index = Math.floor(next);
        if (index !== phraseIndexState[id]) phraseFireIndex(c, index, null);
      }
      orbitFrame(loop);
    };
    orbitFrame(loop);
  }
  // Song mode. A lap is one complete pass of the pattern, so the chain advances
  // on the pattern's own length rather than on a separate counter — a chain
  // link of "2" means two passes of whatever is in that slot, whatever length
  // that slot happens to be.
  function pumpPhraseChain(control, id, index = null) {
    if (!phraseChainOn(control)) return;
    const chain = phraseConfig(control).chain;
    if (!Array.isArray(chain) || !chain.length) return;
    const idx = index === null ? Math.floor(phraseFreeIndex[id] ?? 0) : index;
    const lap = Math.floor(idx / Math.max(1, phraseSteps(control)));
    const seen = phraseChainLap[id];
    phraseChainLap[id] = lap;
    if (seen === lap) return;
    // Only swap when the SLOT changes. Reloading the same pattern every lap
    // would throw away any edit made while it was playing.
    if (seen !== undefined && !chainSwitches(chain, seen, lap, phraseChainLoops(control))) return;
    const slot = slotForLap(chain, lap, phraseChainLoops(control));
    if (slot === null) return;
    const cells = loadPattern(phraseConfig(control).patterns, slot);
    patchControlSession(id, { phrasePattern: cells });
  }
  /** The column the renderer lights (`__step`), -1 for none. */
  function phraseShownStep(control, cfg) {
    const index = cfg.running === false ? undefined : phraseIndexState[getControlId(control)];
    return index === undefined ? -1 : phraseStepAt(index, phraseSteps(control), phraseDirection(control), cfg.seed ?? 0);
  }
  function applyPhraseValueSource(control, resolved) {
    if (!isPhraseControl(control)) return resolved;
    const base = resolved?.control ?? control;
    const cfg = base?._children?.Phrase;
    if (!cfg) return resolved;
    if (cfg.running !== false) { ensurePhraseTicker(); void shownSteps[getControlId(control)]; }
    // A STOPPED SEQUENCE DRAWS NO COLUMN, decided here rather than left to the ticker to clear.
    // The ticker does clear `phraseIndexState` when it notices the sequence has stopped — but it is
    // a plain module map, not reactive, and the render that follows `running: false` happens BEFORE
    // that frame. With the ticker then self-stopping there is no later render to pick the clear up,
    // so the playing column stayed lit on a stopped sequencer, parked on whatever step it had
    // reached, until something unrelated re-rendered the control. Reading `running` here makes the
    // document the authority, which is what the renderer's own "-1 means draw nothing" expects.
    const next = { ...cfg, __step: phraseShownStep(control, cfg) };
    const sess = sessionFor(control);
    if (sess?.phrasePattern) next.pattern = sess.phrasePattern;
    // A phrase with motion (utils/phraseMotion.js; the Components showcase's Phrase) is told whether its
    // Demo may draw here (`testSignals`: never in an exported plug-in), and whether a hand is painting
    // its grid, which takes the Demo over. Drawn only: the notes it plays are its own pattern's.
    if (phraseMoves(phraseMotionOf(cfg))) {
      next.__testSignals = testSignals;
      if (sess?.phraseHeld === true) next.__held = true;
    }
    return { ...resolved, control: { ...base, _children: { ...base._children, Phrase: next } } };
  }
  // Click a cell to toggle a note; drag across to paint a run of them.
  function handlePhrasePointerDown(control, localPoint) {
    if (!isPhraseControl(control) || phraseConfig(control).editable === false) return false;
    const hit = phraseCellAt(phraseGeomFor(control), localPoint.x, localPoint.y);
    if (!hit) return false;
    const pattern = phrasePattern(control);
    const turningOn = !pattern[`${hit.step}:${hit.row}`];
    phrasePaint = { id: getControlId(control), on: turningOn, seen: new Set() };
    patchControlSession(getControlId(control), { phraseHeld: true });
    paintPhraseCell(control, hit);
    return true;
  }
  function paintPhraseCell(control, hit) {
    const key = `${hit.step}:${hit.row}`;
    if (phrasePaint.seen.has(key)) return;      // one toggle per cell per drag
    phrasePaint.seen.add(key);
    const pattern = phrasePattern(control);
    const isOn = !!pattern[key];
    // A drag that started by turning cells ON only turns them on, and vice
    // versa — otherwise dragging back over your own trail erases it.
    if (isOn === phrasePaint.on) return;
    updateControlProperty(getControlId(control), 'Phrase.pattern', toggleCell(pattern, hit.step, hit.row));
  }
  function movePhrasePaint(control, localPoint) {
    const hit = phraseCellAt(phraseGeomFor(control), localPoint.x, localPoint.y);
    if (hit) paintPhraseCell(control, hit);
  }

  // --- Zone Splitter: one keyboard, several synths ------------------------------
  // The first control here that is purely a ROUTER: it plays nothing of its own,
  // it re-sends what arrives on the hardware input. Notes go out on the same raw
  // MIDI path the Chord Pad and Arp use.
  //
  // The trap this has to get right is note-OFF. A note-off must go to exactly
  // the destinations its note-on went to — if the user drags a split point, or
  // changes a transposition, while a key is down, re-deriving the routing at
  // release time sends the off to the wrong channel or the wrong pitch and
  // leaves the original note ringing forever. So every note-on's routing is
  // REMEMBERED and the off replays it.
  let phrasePaint = null;         // { id, on, seen } while painting cells
  const SPLIT_PAD = 8;
  const splitSounding = {};       // id -> pure sounding map (see splitZoneLayout)
  const splitSeen = {};           // id -> last note-input seq consumed
  const splitCcSeen = {};         // id -> last CC batch seq consumed
  const splitLatched = {};        // id -> latching CCs currently down, per channel
  const splitBend = {};           // id -> last bend sent, per channel
  const splitLastZones = {};      // id -> zones that claimed the most recent note-on
  let splitEdgeDrag = null;       // { id, index, edge, note } while dragging a split point
  let splitKeyPress = null;       // { id, note } while auditioning from the keyboard
  function isSplitZoneControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'SplitZone';
  }
  function splitControls() {
    return allControls.filter((c) => isSplitZoneControl(c));
  }
  function splitGeomFor(control) {
    const t = control?._children?.Transform ?? {};
    const cfg = splitConfig(control);
    const lanes = Math.max(1, splitZones(control).length);
    return splitGeometry(numberOr(t.width, 0), numberOr(t.height, 0), SPLIT_PAD,
      cfg.showHeader !== false ? 20 : 0, Math.min(26, Math.max(10, lanes * 8)));
  }
  // Everything below is a thin executor over the pure reducer in
  // splitZoneLayout.js: it decides what to send, this sends it.
  function runSplitSends(sends) {
    for (const m of sends) {
      if (m.kind === 'on') sendNoteBytes(noteOnBytes(m.channel, m.note, m.velocity), `split_on_${m.note}`);
      else sendNoteBytes(noteOffBytes(m.channel, m.note), `split_off_${m.note}`);
    }
  }
  function splitNoteOn(control, note, velocity) {
    const id = getControlId(control);
    const r = splitPress(splitSounding[id] ?? EMPTY_SOUNDING, control, note, velocity);
    splitSounding[id] = r.sounding;
    if (r.zoneIds.length) splitLastZones[id] = r.zoneIds;
    runSplitSends(r.sends);
    // Which zone took it, and what it turned into — a note transposed by a zone is not the note
    // that was played, and nothing said so.
    const out = r.sends.filter((m) => m.kind === 'on');
    if (out.length) {
      raiseComponent(control, 'onVoiced', {
        note, velocity, out: out.map((m) => m.note), channel: out[0].channel,
        zones: [...r.zoneIds],
      });
    }
  }
  function splitReleaseKey(control, note) {
    const id = getControlId(control);
    const r = splitRelease(splitSounding[id] ?? EMPTY_SOUNDING, note);
    splitSounding[id] = r.sounding;
    runSplitSends(r.sends);
  }
  function splitAllOff(control) {
    const id = getControlId(control);
    const r = splitReleaseAll(splitSounding[id] ?? EMPTY_SOUNDING);
    splitSounding[id] = r.sounding;
    runSplitSends(r.sends);
    splitReleaseLatched(control);
  }
  // Consume the live held-note state. Driven off the shared note-input store, so
  // one subscription feeds every splitter on the panel.
  function pumpSplitInput(control) {
    ensureNoteInput();
    const id = getControlId(control);
    const seq = $midiNoteState.seq;
    if (splitSeen[id] === seq) return;
    splitSeen[id] = seq;
    const entries = inputHeldEntries($midiNoteState.notes, splitInputChannel(control));
    const keep = splitKeyPress && splitKeyPress.id === id ? splitKeyPress.note : null;
    const r = splitReconcile(splitSounding[id] ?? EMPTY_SOUNDING, control, entries, keep);
    splitSounding[id] = r.sounding;
    if (r.zoneIds?.length) splitLastZones[id] = r.zoneIds;
    runSplitSends(r.sends);
  }
  // Controllers, on the same principle as the notes: each arriving message is
  // forwarded ONCE, to every channel a zone says should hear it. Latching ones
  // (sustain and friends) are remembered, because a pedal left down on a channel
  // is a synth full of notes nothing will ever stop.
  function pumpSplitCc(control) {
    const id = getControlId(control);
    const batch = $midiRouteEvents;
    if (splitCcSeen[id] === batch.seq) return;
    splitCcSeen[id] = batch.seq;
    if (!batch.seq) return;                    // nothing has arrived yet
    // Pitch bend and channel pressure carry no note, so they're attributed:
    // whoever claimed the most recent note-on, or whoever is sounding.
    const attribution = {
      lastZoneIds: splitLastZones[id] ?? [],
      soundingZoneIds: soundingZoneIds(splitSounding[id]),
    };
    for (const ev of batch.events) {
      if (splitInputChannel(control) && ev.channel !== splitInputChannel(control)) continue;
      if (ev.kind === 'bend') {
        const sends = splitRouteBend(control, ev.value14, attribution);
        splitBend[id] = trackBend(splitBend[id], sends);
        for (const m of sends) sendNoteBytes(bendBytes(m.channel, m.value14), 'split_bend');
        continue;
      }
      if (ev.kind === 'polyAftertouch') {
        // Named its note, so no rule needed — it follows that note's routing.
        for (const m of routePolyPressure(control, splitSounding[id], ev.note, ev.value)) {
          sendNoteBytes(polyPressureBytes(m.channel, m.note, m.value), 'split_pat');
        }
        continue;
      }
      if (ev.kind === 'aftertouch') {
        for (const m of splitRoutePressure(control, ev.value, attribution)) {
          sendNoteBytes(pressureBytes(m.channel, m.value), 'split_at');
        }
        continue;
      }
      const sends = splitRouteCc(control, ev.cc, ev.value);
      splitLatched[id] = splitTrackCc(splitLatched[id], sends);
      for (const m of sends) {
        sendNoteBytes([0xB0 | (m.channel - 1), m.cc, m.value], `split_cc${m.cc}`);
      }
    }
  }
  // Let go of every latching controller this splitter put down. Called by panic
  // and by an all-off: releasing the notes but leaving the pedal down is the
  // half-fix that looks like the panic button doesn't work.
  function splitReleaseLatched(control) {
    const id = getControlId(control);
    for (const m of heldLatchingCcs(control, splitLatched[id])) {
      sendNoteBytes([0xB0 | (m.channel - 1), m.cc, m.value], `split_cc${m.cc}_off`);
    }
    splitLatched[id] = {};
    // A bend left off-centre is a permanently detuned synth. Channels already
    // centred send nothing, so panic on an untouched rig stays quiet.
    for (const m of offCentreBends(splitBend[id])) {
      sendNoteBytes(bendBytes(m.channel, m.value14), 'split_bend_centre');
    }
    splitBend[id] = {};
  }
  function applySplitZoneValueSource(control, resolved) {
    if (!isSplitZoneControl(control)) return resolved;
    const base = resolved?.control ?? control;
    const cfg = base?._children?.SplitZone;
    if (!cfg) return resolved;
    pumpSplitInput(control);
    pumpSplitCc(control);
    const id = getControlId(control);
    const sess = sessionFor(control);
    const next = { ...cfg, __held: soundingNotes(splitSounding[id]) };
    // A drag is previewed from the session, so the keyboard follows the cursor
    // before anything is committed to the model.
    if (Array.isArray(sess?.splitZones)) next.zones = sess.splitZones;
    if (splitEdgeDrag && splitEdgeDrag.id === id) next.__dragEdge = { note: splitEdgeDrag.note };
    // A splitter with motion (utils/splitZoneMotion.js; the Components showcase's Split Zone) is told
    // whether its Demo may play here (`testSignals`: never in an exported plug-in). Drawn only: a key down
    // or a split point held takes it over, and what is routed is the splitter's own.
    if (splitMoves(splitMotionOf(cfg))) next.__testSignals = testSignals;
    return { ...resolved, control: { ...base, _children: { ...base._children, SplitZone: next } } };
  }
  // Pointer-down: grab a split point on the band strip, or audition a key.
  function handleSplitZonePointerDown(control, localPoint) {
    if (!isSplitZoneControl(control) || splitConfig(control).editable === false) return false;
    const geom = splitGeomFor(control);
    const range = splitRange(control);
    const id = getControlId(control);
    const edge = hitZoneEdge(control, geom, localPoint.x, localPoint.y, range.lowNote, range.highNote);
    if (edge) {
      const note = splitNoteAt(geom, localPoint.x, geom.keysY + 2, range.lowNote, range.highNote);
      splitEdgeDrag = { id, index: edge.index, edge: edge.edge, note: note >= 0 ? note : range.lowNote };
      return true;
    }
    // Clicking a key plays it through the zones — auditioning a split without
    // needing the hardware plugged in, which is most of the editor's life.
    const note = splitNoteAt(geom, localPoint.x, localPoint.y, range.lowNote, range.highNote);
    if (note < 0) return false;
    splitKeyPress = { id, note };
    splitNoteOn(control, note, 100);
    return true;
  }
  function moveSplitDrag(control, localPoint) {
    const geom = splitGeomFor(control);
    const range = splitRange(control);
    const note = splitNoteAt(geom, localPoint.x, geom.keysY + 2, range.lowNote, range.highNote);
    if (note < 0 || note === splitEdgeDrag.note) return;
    splitEdgeDrag.note = note;
    patchControlSession(splitEdgeDrag.id, {
      splitZones: dragSplitPoint(splitZones(control), splitEdgeDrag.index, splitEdgeDrag.edge, note),
    });
  }
  function releaseSplitDrag(control) {
    const zones = sessionFor(control)?.splitZones;
    if (Array.isArray(zones)) updateControlProperty(getControlId(control), 'SplitZone.zones', zones);
    patchControlSession(getControlId(control), { splitZones: undefined });
    splitEdgeDrag = null;
  }

  // --- Transport: the master clock --------------------------------------------
  // The component is a face on the shared clock in stores/transport.js, not a
  // clock of its own — two transports on a panel drive the same one, which is
  // the point.
  const tapTimes = [];
  const transportConfigured = new Map();
  let transportStartedBySurface = false;
  function isTransportControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'Transport';
  }
  function tpGeomFor(control) {
    const t = control?._children?.Transform ?? {};
    return tpGeometry(numberOr(t.width, 0), numberOr(t.height, 0), 8);
  }
  /**
   * Push the control's settings into the shared clock.
   *
   * FROM AN EFFECT, NOT FROM THE RENDER, and the distinction is not stylistic. This used to run
   * inside `applyTransportValueSource`, which the template calls while computing what to draw —
   * and `setTransportBpm` and the rest all end in `transport.set(...)`. Svelte 5 forbids writing
   * state from inside a derived or a template expression, so the second time any Transport setting
   * changed while the panel was in preview the canvas boundary caught `state_unsafe_mutation` and
   * the WHOLE CANVAS stopped rendering until somebody pressed "Try again" — the panel gone, the
   * Player with no way back at all. Tap tempo reached it on its own: it writes `Transport.bpm`,
   * which changes the signature, so tapping a tempo destroyed the surface you tapped it on.
   *
   * The effect runs whenever this surface is mounted, which is exactly when the old call could
   * happen (the editor swaps in PanelSurface outside preview; the Player always has this one), and
   * it still reconfigures once per CHANGE rather than per frame — the signature guard is the same
   * one, moved.
   */
  $effect(() => {
    const seenTransportIds = new Set();
    // FLATTENED, and resolved the way the render path resolved it. `orderedControls` is the
    // top-level canvas list; the value-source chain also ran through `childPreviewPropsFor`, so a
    // Transport inside a Group or a Tab container configured the clock and would silently stop
    // doing so here. And the chain handed `applyTransportValueSource` the RESOLVED control, which
    // carries a host-automated `Transport.bpm` (sectionValues) and anything a States rule wrote —
    // reading the raw document control would drop both. `resolveInteractiveControl` is pure, so
    // repeating the first two steps of `resolvedPreviewFor` here costs nothing and keeps the two
    // paths saying the same thing.
    for (const raw of allControls) {
      if (!isTransportControl(raw)) continue;
      const transportId = getControlId(raw);
      seenTransportIds.add(transportId);
      const session = sessionFor(raw);
      const overrides = session?.enabled === false ? {} : session;
      const valued = applySectionValues(raw, overrides?.sectionValues);
      const control = resolveInteractiveControl(valued, overrides)?.control ?? valued;
      const cfg = control?._children?.Transport;
      if (!cfg) continue;
      // Which device the clock goes to is part of the signature: renaming a device or opening a
      // panel that names a different one has to re-address the transport, not keep clocking the old
      // one.
      const clockTarget = resolveClockDevice(cfg.clockDevice, countRolesInPanels([panel]).keys());
      const signature = `${cfg.bpm}|${cfg.source}|${cfg.clockOut}|${cfg.beatsPerBar}`
        + `|${cfg.loopEnabled}|${cfg.loopStartBar}|${cfg.loopLengthBars}|${cfg.swing}|${clockTarget}`;
      if (transportConfigured.get(transportId) === signature) continue;
      transportConfigured.set(transportId, signature);
      setTransportSource(tpSource(control));
      if (!transportIsFollowing(tpSource(control))) setTransportBpm(numberOr(cfg.bpm, 120));
      setTransportClockOut(cfg.clockOut === true);
      setTransportClockDevice(clockTarget);
      // Swing lives on the clock so every synced follower shuffles together.
      setTransportSwing(numberOr(cfg.swing, 0));
      // The meter has to reach the store, not just the readout: the components
      // that loop in BARS ask the store how long a bar is.
      setTransportSignature(numberOr(cfg.beatsPerBar, 4));
      const region = loopRegion(control, numberOr(cfg.beatsPerBar, 4));
      setTransportLoop(region.enabled, region.startBeats, region.lengthBeats);
      // Run-on-load is a decision only a MASTER clock gets to make. Following a
      // DAW or an incoming clock, pressing play is the other end's job, and
      // starting ourselves would show a running transport parked at bar 1.
      if (cfg.runOnLoad === true && !isTransportRunning() && !transportIsFollowing(tpSource(control))) {
        transportStartedBySurface = true;
        startTransportWithCountIn(countInBars(control), 0);
      }
    }
    for (const id of transportConfigured.keys()) {
      if (!seenTransportIds.has(id)) transportConfigured.delete(id);
    }
  });
  // Read-only: the live clock state the renderer draws from. Nothing here writes.
  function applyTransportValueSource(control, resolved) {
    if (!isTransportControl(control)) return resolved;
    const base = resolved?.control ?? control;
    const cfg = base?._children?.Transport;
    if (!cfg) return resolved;
    void $transport.seq;                       // re-render on every publish
    return {
      ...resolved,
      control: {
        ...base,
        _children: {
          ...base._children,
          Transport: {
            ...cfg,
            __running: $transport.running,
            __beats: transportBeatsNow(),
            __bpm: $transport.externalBpm ?? $transport.bpm,
            __locked: $transport.externalLocked,
            __countingIn: $transport.countingIn,
            __countInLeft: $transport.countingIn ? countInBeatsLeft() : 0,
            __loop: $transport.loopEnabled,
            // A transport with motion (utils/transportMotion.js; the Components showcase's Transport) is
            // told whether its Demo clock may be drawn here (`testSignals`: never in an exported plug-in).
            // Drawn only: the Demo never runs the panel's real clock.
            ...(transportMoves(transportMotionOf(cfg)) ? { __testSignals: testSignals } : {}),
          },
        },
      },
    };
  }
  function handleTransportPointerDown(control, localPoint) {
    if (!isTransportControl(control) || transportConfig(control).editable === false) return false;
    const geom = tpGeomFor(control);
    if (hitTransportButton(geom, localPoint.x, localPoint.y)) {
      // Pressing play runs the count-in first; pressing it again during the
      // count-in aborts, which is what every DAW does and what you want when
      // you started it by mistake.
      if (isTransportRunning() || isCountingIn()) {
        stopTransport();
        transportStartedBySurface = false;
      } else {
        transportStartedBySurface = true;
        startTransportWithCountIn(countInBars(control));
      }
      return true;
    }
    // Anywhere else on the face is tap tempo — but only when we're the master;
    // tapping while following someone else's clock would do nothing and look
    // broken, so it's simply inactive.
    if (transportConfig(control).showTap === false || transportIsFollowing(tpSource(control))) return false;
    if (localPoint.x < geom.x || localPoint.x > geom.x + geom.w) return false;
    tapTimes.push(Date.now());
    if (tapTimes.length > 8) tapTimes.shift();
    const bpm = tapTempo(tapTimes);
    if (bpm !== null) {
      setTransportBpm(bpm);
      updateControlProperty(getControlId(control), 'Transport.bpm', Math.round(bpm * 10) / 10);
    }
    return true;
  }

  // --- Panic: silence everything ----------------------------------------------
  // Three jobs, and the third is the one that matters. It stops the panel's own
  // note controls, clears the echoed display, and sends the standard silence
  // set to the synth — because a note-off lost to a cable leaves a note ringing
  // that no amount of tidying our own bookkeeping will ever stop.
  function isPanicControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'Panic';
  }
  const panicFlashTimers = new Map();
  function flashPanicButton(controlId) {
    clearTimeout(panicFlashTimers.get(controlId));
    patchControlSession(controlId, { panicFlash: true });
    const timer = setTimeout(() => {
      panicFlashTimers.delete(controlId);
      if (!surfaceDestroyed) patchControlSession(controlId, { panicFlash: undefined });
    }, 180);
    panicFlashTimers.set(controlId, timer);
  }
  onDestroy(() => {
    for (const timer of panicFlashTimers.values()) clearTimeout(timer);
    panicFlashTimers.clear();
  });
  // Stop every note-playing control on this panel, whatever it happens to hold.
  function silenceLocalNoteControls() {
    for (const c of allControls) {
      if (isChordPadControl(c)) chordAllOff(c);
      else if (isKeyboardControl(c)) releaseKeyboardNotes(getControlId(c));
      else if (isSplitZoneControl(c)) { splitAllOff(c); splitSeen[getControlId(c)] = null; splitCcSeen[getControlId(c)] = null; }
      else if (isPhraseControl(c)) phraseAllOff(c);
      else if (isRecorderControl(c)) recorderAllOff(c);
      else if (isHarmoniserControl(c)) harmAllOff(c);
      else if (isArpControl(c)) { arpAllOff(c); arpLatched[getControlId(c)] = null; }
      else if (isNoteRibbonControl(c)) {
        if (ribbonPress && ribbonPress.id === getControlId(c)) {
          ribbonNoteOff(c);
          ribbonPress = null;
        }
        syncRibbonSession(c, null);
      } else if (isDrumPadsControl(c)) {
        const id = getControlId(c);
        for (const pending of drumTimers[id]?.values?.() ?? []) {
          for (const entry of pending) clearTimeout(entry.timer);
        }
        drumTimers[id] = new Map();
        for (const t of drumGateTimers[id]?.values?.() ?? []) clearTimeout(t);
        drumGateTimers[id] = new Map();
        // drumNoteOff stops each pad's roll on the way out; this catches a roll whose pad is no
        // longer in drumHits, which a torn-down surface can leave behind.
        for (const padId of Object.keys(drumHits[id] ?? {})) drumNoteOff(c, padId);
        for (const key of Object.keys(drumRolling)) {
          if (key.startsWith(`${id}:`)) { drumRollClock.stop(key); delete drumRolling[key]; }
        }
        drumPress = null;
        syncDrumSession(c, null);
      }
    }
  }
  function firePanic(control) {
    const id = getControlId(control);
    if (panicConfig(control).clearLocal !== false) silenceLocalNoteControls();
    for (const bytes of panicMessages(control)) sendNoteBytes(bytes, 'panic');
    clearNoteInput();
    // Flash, because the whole point is that the result is silence — without it
    // there is no way to tell a working button from a dead one.
    flashPanicButton(id);
  }
  function handlePanicPointerDown(control, localPoint) {
    if (!isPanicControl(control) || panicConfig(control).editable === false) return false;
    const t = control?._children?.Transform ?? {};
    const geom = panicGeometry(numberOr(t.width, 0), numberOr(t.height, 0), 6);
    if (!panicHit(geom, localPoint.x, localPoint.y)) return false;
    firePanic(control);
    return true;
  }
  function applyPanicValueSource(control, resolved) {
    if (!isPanicControl(control)) return resolved;
    const base = resolved?.control ?? control;
    const pn = base?._children?.Panic;
    if (!pn) return resolved;
    // A panic button with motion (utils/panicMotion.js; the Components showcase's Panic) is told whether its
    // Drill may press it here (`testSignals`: never in an exported plug-in). Drawn only: a real press takes
    // it over, and what is sent is the button's own.
    const moves = panicMoves(panicMotionOf(pn));
    const flash = sessionFor(control)?.panicFlash === true;
    if (!moves && !flash) return resolved;
    const next = { ...pn };
    if (flash) next.__flash = true;
    if (moves) next.__testSignals = testSignals;
    return { ...resolved, control: { ...base, _children: { ...base._children, Panic: next } } };
  }
  // The emergency path: Esc, and leaving the panel. Always the MAXIMAL silence
  // set, never a placed Panic button's config — someone may have set one up as
  // a narrow "drums off, ch 10", and an emergency that silences a third of the
  // rig is worse than useless.
  function firePanicEmergency({ flashButtons = true } = {}) {
    try { silenceLocalNoteControls(); } catch { /* mid-teardown: the blanket set still covers it */ }
    if (isLiveSurface(panel?.id)) pianoSilence();   // ce.keys' piano: its notes off, the piano stays on
    for (const bytes of panicMessages(EMERGENCY_PANIC)) sendNoteBytes(bytes, 'panic');
    clearNoteInput();
    sentAnyNote = false;
    if (!flashButtons) return;
    // Light any Panic buttons on the panel, so Esc visibly does the same thing.
    for (const c of allControls) {
      if (!isPanicControl(c)) continue;
      const id = getControlId(c);
      flashPanicButton(id);
    }
  }
  // The guard that stops Esc stealing the per-control Escape cancels lives in
  // panicLayout as a pure predicate, because getting it wrong means every
  // cancelled text edit also panics the rig.
  function handleGlobalKeyDown(event) {
    const shortcut = panel?.panicShortcut ?? DEFAULT_PANIC_SHORTCUT;
    // Escape dismisses menus and dialogs first. Several of those handlers live on window too, so
    // listener registration order cannot safely decide precedence; the visible semantic surface
    // can. A configured non-Escape panic shortcut remains available while an overlay is open.
    if (event.key === 'Escape' && typeof document !== 'undefined'
      && document.querySelector('dialog[open], [role="dialog"], [role="menu"]')) return;
    if (!isPanicShortcut(event, { shortcut, lcdEditing: lcdEdit.active === true })) {
      routeScriptKey(event);
      return;
    }
    event.preventDefault();
    firePanicEmergency();
  }

  // --- ce.keys: the computer keyboard for the panel's scripts --------------------------------
  // scriptKeys.js decides who gets a key; this feeds it. On the way IN (capture) shortcuts with a
  // modifier and the piano take their keys before any control; on the way OUT (handleGlobalKeyDown,
  // after the focused control had its chance) a shortcut without a modifier runs, or scripts hear
  // keyDown. Only the surface showing the panel the scripts run on takes part: a gallery draws
  // sample panels with this same component.
  const keysHeldForHost = new Map();   // code -> the key-down, held back for keyDown, then the DAW's

  function keyTargetControlName(event) {
    const node = event?.target?.closest?.('.canvas-control[data-control-id]');
    const id = node?.getAttribute?.('data-control-id');
    return id ? String(controlById(id)?._children?.Core?.name ?? '') : '';
  }
  function keysContext(event) {
    const target = event?.target;
    const typing = isTextEntryTarget(target) || lcdEdit.active === true || event?.isComposing === true
      || event?.keyCode === 229 || (typeof target?.closest === 'function' && target.closest('[data-editing]') !== null);
    const panic = isPanicShortcut(event, { shortcut: panel?.panicShortcut ?? DEFAULT_PANIC_SHORTCUT, lcdEditing: lcdEdit.active === true });
    return { typing, panic, control: keyTargetControlName(event) };
  }
  function onKeysCaptureDown(event) {
    if (!isLiveSurface(panel?.id)) return;
    if (keysCapture(event, keysContext(event))) { event.preventDefault(); event.stopPropagation(); }
  }
  function onKeysCaptureUp(event) {
    if (!isLiveSurface(panel?.id)) return;
    const { piano, fields } = keysUp(event, { control: keyTargetControlName(event) });
    if (piano) { event.preventDefault(); event.stopPropagation(); }
    if (fields && scriptsHear('onKeyUp')) dispatchKeyEvent('onKeyUp', fields);
    const heldBack = keysHeldForHost.get(event.code);
    if (heldBack) {
      keysHeldForHost.delete(event.code);
      event.preventDefault();
      sendKeyToHostLate(event, 'up');
    }
  }
  function routeScriptKey(event) {
    if (!isLiveSurface(panel?.id)) return;
    const ctx = keysContext(event);
    const route = keysBubble(event, ctx);
    if (route === 'shortcut') { event.preventDefault(); return; }
    if (route !== 'event') return;
    const fields = keyFields(event, ctx.control);
    keysNoteRaised(event, fields);
    if (!scriptsHear('onKeyDown')) return;
    // A handler keeps a key by returning true, and it can only say so after it has run. So while a
    // script listens, the key is held back from the DAW and handed over once no handler kept it.
    // The editor's own keys are never held back: they go on whatever a script answers.
    const holdBack = event.key !== 'Tab' && !keyIsTheEditors(event);
    if (holdBack) event.preventDefault();
    const down = { key: event.key, code: event.code, keyCode: event.keyCode, repeat: event.repeat,
      ctrlKey: event.ctrlKey, shiftKey: event.shiftKey, altKey: event.altKey, metaKey: event.metaKey,
      isComposing: event.isComposing, target: event.target };
    dispatchKeyEvent('onKeyDown', fields).then((kept) => {
      if (!holdBack || kept) return;
      if (sendKeyToHostLate(down, 'down')) keysHeldForHost.set(down.code, down);
    });
  }
  // The panel lost the keyboard: every held key gets its keyUp, every piano note its note-off.
  function keysLostKeyboard() {
    if (!isLiveSurface(panel?.id)) return;
    const ups = keysLetGo();
    if (scriptsHear('onKeyUp')) for (const up of ups) dispatchKeyEvent('onKeyUp', up);
    keysHeldForHost.clear();
  }
  function onKeysVisibility() {
    if (typeof document !== 'undefined' && document.visibilityState === 'hidden') keysLostKeyboard();
  }
  function controlByName(name) {
    const wanted = String(name ?? '');
    if (!wanted) return null;
    return allControls.find((c) => String(c?._children?.Core?.name ?? '') === wanted)
      ?? flatControls(panel?.controls ?? []).find((c) => String(c?._children?.Core?.name ?? '') === wanted) ?? null;
  }
  function controlElement(control) {
    const id = getControlId(control);
    return surfaceRef && [...surfaceRef.querySelectorAll('.canvas-control[data-control-id]')]
      .find((node) => node.getAttribute('data-control-id') === id) || null;
  }
  function sendPianoBytes(bytes, role) {
    if ((bytes?.[0] & 0xF0) === 0x90) sentAnyNote = true;
    const deviceRole = role || noteDeviceRole;
    if (deviceRole) triggerRawMidiAction({ deviceRole, actionId: 'keys_piano', message: bytesToHex(bytes), dryRun: false });
    const tapped = noteOutputFromBytes(bytes, 'Piano', 'ce.keys');
    if (tapped) publishNoteOutput(tapped);
  }
  const keysHost = {
    playNote(note, velocity, on, piano) {
      if (piano.target) {
        const control = controlByName(piano.target);
        if (!control || !isKeyboardControl(control)) return;
        if (on) playKeyboardKey(control, note, false);
        else releaseKeyboardKey(getControlId(control), note);
        return;
      }
      sendPianoBytes(on ? noteOnBytes(piano.channel, note, velocity) : noteOffBytes(piano.channel, note), piano.role);
    },
    isKeyboard: (name) => isKeyboardControl(controlByName(name)),
    canPlay: (piano) => (piano.target ? isKeyboardControl(controlByName(piano.target)) : !!(piano.role || noteDeviceRole)),
    focus(name) {
      if (typeof document === 'undefined') return false;
      if (!name) {
        const active = document.activeElement;
        if (active?.closest?.('.canvas-control')) active.blur?.();
        keyboardFocusControlId = '';
        return true;
      }
      const control = controlByName(name);
      if (!control || isDisabled(control) || control?._children?.Core?.visible === false) return false;
      if (getBehavior(control)?.keyboardEnabled === false || getBehavior(control)?.focusable === false
        || getMouse(control)?.focusable === false) return false;
      const element = controlElement(control);
      if (!element || element.getClientRects().length === 0) return false;
      lastInputMode = 'keyboard';
      element.focus?.();
      const has = document.activeElement === element || element.contains(document.activeElement);
      if (has) keyboardFocusControlId = getControlId(control);
      return has;
    },
    focused: () => (keyboardFocusControlId ? String(controlById(keyboardFocusControlId)?._children?.Core?.name ?? '') : ''),
    panicShortcut: () => panel?.panicShortcut ?? DEFAULT_PANIC_SHORTCUT,
    menuShortcuts: () => authoredMenuShortcuts(),
  };
  $effect(() => {
    if (typeof window === 'undefined') return undefined;
    const unregister = registerKeysSurface(panel?.id, keysHost);
    window.addEventListener('keydown', onKeysCaptureDown, true);
    window.addEventListener('keyup', onKeysCaptureUp, true);
    window.addEventListener('blur', keysLostKeyboard);
    document.addEventListener('visibilitychange', onKeysVisibility);
    return () => {
      window.removeEventListener('keydown', onKeysCaptureDown, true);
      window.removeEventListener('keyup', onKeysCaptureUp, true);
      window.removeEventListener('blur', keysLostKeyboard);
      document.removeEventListener('visibilitychange', onKeysVisibility);
      keysLostKeyboard();
      unregister();
    };
  });

  // Inject the sounding pads + last hit so the renderer can light up.
  function applyDrumPadsValueSource(control, resolved) {
    if (!isDrumPadsControl(control)) return resolved;
    const base = resolved?.control ?? control;
    const d = base?._children?.DrumPads;
    if (!d) return resolved;
    const sess = sessionFor(control);
    const echo = echoNotesFor(d);
    // Pads with motion (utils/drumPadMotion.js; the Components showcase's Drum Pads) are told whether
    // their Demo may play here (`testSignals`: never in an exported plug-in), and handed the strikes
    // to draw. Drawn only: the Demo's strikes are never sent.
    const moves = drumMotionMoves(drumMotionOf(d));
    if (!sess?.drumHits && !sess?.drumLast && !echo.length && !moves) return resolved;
    const next = { ...d, __hits: sess?.drumHits ?? [], __last: sess?.drumLast ?? null };
    if (echo.length) { next.__echo = echo; next.__echoLevels = echoLevelsFor(d); }
    if (moves) { next.__testSignals = testSignals; next.__strikes = sess?.drumStrikes ?? []; }
    return { ...resolved, control: { ...base, _children: { ...base._children, DrumPads: next } } };
  }

  // Drive a PixelDisplay from live control values: element sources (+ @active),
  // and the brightness/backlight drives. Mirrors applyLcdValueSource for the
  // pixel-surface component.
  // Every element sourceId across the flat list and all layouts, plus the page
  // selector and overlay triggers.
  function pixelSourceIds(pixel) {
    const ids = new Set();
    const collect = (list) => {
      for (const el of (Array.isArray(list) ? list : [])) {
        const id = String(el?.sourceId ?? '');
        if (id) ids.add(id);
      }
    };
    collect(pixel.elements);
    for (const layout of (Array.isArray(pixel.layouts) ? pixel.layouts : [])) collect(layout?.elements);
    const pages = pixel.pages ?? {};
    if (pages.selectorSourceId) ids.add(String(pages.selectorSourceId));
    for (const ov of (Array.isArray(pages.overlays) ? pages.overlays : [])) {
      if (ov?.sourceId) ids.add(String(ov.sourceId));
    }
    return [...ids];
  }

  // Active layout for a PixelDisplay in preview: design selection as the resting
  // default, overridden by a live selector value or an overlay.
  function resolvePixelActiveLayoutId(control) {
    const pixel = control?._children?.Pixel;
    const layouts = Array.isArray(pixel?.layouts) ? pixel.layouts : [];
    if (!layouts.length) return '';
    const pages = pixel.pages ?? {};
    const selSrc = pages.selectorSourceId ? controlById(pages.selectorSourceId) : null;
    const selInfo = selSrc ? lcdSourceInfo(selSrc) : null;
    const selectorValue = selInfo ? selInfo.selector : undefined;
    const activeOverlayLayoutId = resolveActiveOverlayLayout(pixel);
    const designId = String(get(lcdDesignLayoutIds)[getControlId(control)] ?? '');
    const hasDesign = designId && layouts.some((l) => String(l?.id ?? '') === designId);
    const effPages = hasDesign ? { ...pages, defaultLayoutId: designId } : pages;
    // A script's layout() beats the selector and the design default, as a soft key does on an LCD.
    const shown = String(lcdPressedLayout[getControlId(control)] ?? '');
    if (shown && layouts.some((l) => String(l?.id ?? '') === shown)) {
      return resolveActiveLayoutId({ ...effPages, defaultLayoutId: shown }, layouts, { activeOverlayLayoutId });
    }
    return resolveActiveLayoutId(effPages, layouts, { selectorValue, activeOverlayLayoutId });
  }

  function applyPixelValueSource(control, resolved) {
    if (String(control?._children?.Core?.controlType ?? '') !== 'PixelDisplay') return resolved;
    const pixel = control?._children?.Pixel;
    if (!pixel) return resolved;

    const live = {};
    for (const id of pixelSourceIds(pixel)) {
      const info = lcdLiveInfoFor(control, pixel, id);
      if (info) live[id] = info;
    }

    const brightRange = pixel.brightnessSourceId ? lcdRangeForSource(pixel.brightnessSourceId) : null;
    const backCtrl = pixel.backlightSourceId
      ? controlById(pixel.backlightSourceId) : null;
    const backInfo = backCtrl ? lcdSourceInfo(backCtrl) : null;
    const hasLayouts = Array.isArray(pixel.layouts) && pixel.layouts.length > 0;

    const ownSession = sessionFor(control) ?? {};
    const hasOwnOverride = ownSession.textOverride !== undefined
      || ownSession.brightnessOverride !== undefined
      || ownSession.backlightOverride !== undefined;
    const editingHere = lcdEdit.active && lcdEdit.id === getControlId(control);

    // A test signal stands in for what an element has nothing behind it to show, in Preview only
    // (`testSignals`, false in an exported plug-in), as a meter's does: the renderer keeps its clock.
    const testing = testSignals && !!String(pixel.testSignal ?? '');

    if (!Object.keys(live).length && !brightRange && !backInfo && !hasLayouts && !hasOwnOverride && !editingHere && !testing) return resolved;

    const base = resolved?.control ?? control;
    const basePixel = base?._children?.Pixel ?? {};
    const cp = { ...basePixel, __live: live };
    if (testing) cp.__testSignal = true;
    // The overlay up, if one is: a message's flash plays as it comes up.
    if (hasLayouts) cp.__page = { activeLayoutId: resolvePixelActiveLayoutId(control), overlayId: resolveActiveOverlayLayout(pixel) || '' };
    if (brightRange) {
      const span = brightRange.max - brightRange.min;
      const frac = span === 0 ? 0 : Math.max(0, Math.min(1, (brightRange.value - brightRange.min) / span));
      cp.brightness = Math.round(frac * 100);
    }
    if (backInfo) cp.backlightOn = backlightOnFrom(backInfo);
    // Direct device bindings win over source-control drives (more specific).
    if (ownSession.brightnessOverride !== undefined) cp.brightness = ownSession.brightnessOverride;
    if (ownSession.backlightOverride !== undefined) cp.backlightOn = ownSession.backlightOverride === true;
    if (ownSession.textOverride !== undefined) cp.editText = String(ownSession.textOverride);
    // Live edit caret: the renderer parks a blinking I-beam on the armed element.
    cp.__edit = editingHere
      ? { active: true, caret: lcdEdit.caret, elementId: lcdEdit.zoneId, kind: lcdEdit.kind }
      : null;
    const clone = { ...base, _children: { ...base._children, Pixel: cp } };
    return { ...(resolved ?? {}), control: clone };
  }

  function isDisabled(control) {
    const session = sessionFor(control);
    return session?.enabled === false
      || session?.disabled === true
      || control?._children?.Core?.enabled === false;
  }

  /**
   * A read-only control takes no input. Separate from `isDisabled` on purpose: a disabled control
   * is greyed out and its `disabled` state fires, while a display is fully live — it just does not
   * listen. Conflating them would make every meter look switched off.
   */
  function isReadOnly(control) {
    return isDisplayOnly(getBehavior(control));
  }

  function isRangeControl(control) {
    return isRangeBehavior(getBehavior(control));
  }

  function isCustomComponent(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'CustomComponent';
  }

  function isComboboxControl(control) {
    return String(getBehavior(control)?.buttonType ?? '').trim().toLowerCase() === 'combobox';
  }

  function isListboxControl(control) {
    return String(getBehavior(control)?.buttonType ?? '').trim().toLowerCase() === 'listbox';
  }

  // A listbox's keyboard focus lives on the option-owning list, not the control's wrapper, which
  // has no tabindex by design (85864af) — so focusing the wrapper on a press did nothing, and the
  // keys pressed after clicking a row went to whatever had focus before.
  function pointerFocus(control, wrapper) {
    const target = isListboxControl(control) ? (wrapper?.querySelector?.('[role="listbox"]') ?? wrapper) : wrapper;
    target?.focus?.({ preventScroll: true });
  }

  // --- TextInput: an editable text field committing to Behavior.defaultValue ---
  function isTextInputControl(control) {
    return String(control?._children?.Core?.controlType ?? '') === 'TextInput';
  }
  // The live text = Behavior.defaultValue (the input stays uncontrolled while
  // typing; this value only changes on commit or an inbound device update).
  function currentTextValue(control) {
    return String(sessionFor(control)?.textOverride ?? getBehavior(control)?.defaultValue ?? '');
  }
  function commitTextValue(control, value) {
    if (isReadOnly(control) || isDisabled(control) || getBehavior(control)?.keyboardEnabled === false) return;
    const id = getControlId(control);
    if (!id) return;
    const str = String(value ?? '');
    if (str === currentTextValue(control)) return;
    updateControlProperty(id, 'Behavior.defaultValue', str);
    // A local commit supersedes the last device reply, including an empty reply.
    patchControlSession(id, { textOverride: undefined });
    // Emit through the text port (SysEx patch-name value on the device side).
    emitDeviceBindingsForPatch(control, { textValue: str });
  }
  function handleTextFieldFocus(control) {
    const id = getControlId(control);
    inspectPreviewControl(id);
    patchControlSession(id, { focused: true, hover: true });
  }
  function handleTextFieldBlur(control, event) {
    commitTextValue(control, event?.target?.value);
    patchControlSession(getControlId(control), { focused: false });
  }
  function handleTextFieldKeyDown(control, event) {
    // The native input owns every key, including Space. Without stopping propagation the event
    // reaches the CanvasControl wrapper, whose generic button handler prevents Space and activates
    // the control instead of inserting a character.
    event.stopPropagation();
    if (event.key === 'Enter') {
      event.preventDefault();
      event.currentTarget?.blur?.();
    } else if (event.key === 'Escape') {
      // Cancel: restore the committed value and drop focus.
      event.preventDefault();
      const original = currentTextValue(control);
      if (event.target) event.target.value = original;
      event.currentTarget?.blur?.();
    }
  }

  // The Value row under a click on an always-open listbox (accounts for scroll).
  function resolveListboxPreviewValue(control, clientX, clientY) {
    if (!isListboxControl(control)) return undefined;
    control = lbControl(control);
    const rect = pointerActiveElement?.getBoundingClientRect?.();
    if (!rect) return undefined;
    const transformSection = control?._children?.Transform ?? null;
    const localY = ((clientY - rect.top) / Math.max(rect.height, 1)) * (transformSection?.height ?? rect.height);
    const scrollTop = numberOr(sessionFor(control)?.listboxScrollTop, 0);
    const filter = lbFilter(control);
    const idx = listboxRowIndexAtPoint(control, localY, scrollTop, filter);
    const rows = listboxRows(control, filter);
    const row = idx >= 0 ? rows[idx] : undefined;
    // Section headers / disabled rows aren't selectable.
    return isSelectableRow(row) ? row : undefined;
  }

  // The listbox viewport height (logical grid px).
  function listboxViewport(control) {
    return Math.max(1, numberOr(control?._children?.Transform?.height, 0));
  }
  // The live filter text for a listbox (filter-box search).
  function lbFilter(control) {
    return String(sessionFor(control)?.listboxFilter ?? '');
  }
  // The listbox with its rows reduced to the parent selector's value (cascading);
  // the id/name are preserved so session reads/writes still resolve. Every
  // listbox row/hit-test read should go through this so it matches the renderer.
  function lbControl(control) {
    // Match CanvasControl: control-set font/row styling changes list geometry.
    const drawn = resolveControlForSet(resolvedPreviewFor(control)?.control ?? control, panelControlSet, panelSetSources());
    return dependentControl(drawn, sessionFor(control)?.dependsParentValue);
  }
  function handleListboxFilterInput(control, event) {
    // Reset the scroll on a new query so the top match is visible.
    patchControlSession(getControlId(control), { listboxFilter: String(event?.target?.value ?? ''), listboxScrollTop: 0 });
  }
  // Keep the selected row in view (if configured) by nudging session scrollTop.
  function scrollListboxToIndex(control, index) {
    if (index < 0 || listboxConfig(control).scrollIntoView === false) return;
    control = lbControl(control);
    const cur = numberOr(sessionFor(control)?.listboxScrollTop, 0);
    const next = listboxScrollIntoView(control, index, listboxViewport(control), cur, lbFilter(control));
    if (next !== cur) patchControlSession(getControlId(control), { listboxScrollTop: next });
  }
  // Select the visible row at `index` (by value), scroll it into view.
  function selectListboxIndex(control, index) {
    const row = listboxRows(lbControl(control), lbFilter(control))[index];
    if (!isSelectableRow(row)) return;
    selectComboboxRow(control, row);
    scrollListboxToIndex(control, index);
  }
  // Arm the visible row at `index` as pending (double/enter/multi modes),
  // scrolling it into view. Distinct from committing the value.
  function armListboxIndex(control, index) {
    const row = listboxRows(control, lbFilter(control))[index];
    if (!isSelectableRow(row)) return;
    patchControlSession(getControlId(control), { listboxPending: String(rowValue(row)) });
    scrollListboxToIndex(control, index);
  }
  // The current keyboard anchor: the pending row if one is armed, else the
  // committed selection.
  function listboxAnchorIndex(control, filter) {
    const pending = String(sessionFor(control)?.listboxPending ?? '');
    if (pending) {
      const at = listboxRows(control, filter).findIndex((r) => String(rowValue(r)) === pending);
      if (at >= 0) return at;
    }
    return listboxIndexOfValue(control, currentComboboxValue(control), filter);
  }

  // Keyboard navigation for a focused listbox. Returns true if handled.
  function handleListboxKey(control, event) {
    if (listboxConfig(control).keyboardNav === false) return false;
    const cfg = listboxConfig(control);
    const deferred = cfg.multiSelect === true || String(cfg.confirmMode ?? 'single') !== 'single';
    control = lbControl(control); // cascading: navigate only the visible rows
    const filter = lbFilter(control);
    const rows = listboxRows(control, filter);
    if (!rows.length) return false;
    // Enter / Space commit (or toggle in multi-select) the armed row.
    if (event.key === 'Enter' || event.key === ' ' || event.key === 'Spacebar') {
      if (!deferred) return false;
      const idx = listboxAnchorIndex(control, filter);
      const row = idx >= 0 ? rows[idx] : undefined;
      if (isSelectableRow(row)) {
        event.preventDefault();
        if (cfg.multiSelect === true) toggleListboxSelection(control, row);
        else confirmListboxPending(control, row);
        return true;
      }
      return false;
    }
    const curIdx = deferred ? listboxAnchorIndex(control, filter) : listboxIndexOfValue(control, currentComboboxValue(control), filter);
    const perPage = Math.max(1, Math.floor(listboxViewport(control) / listboxRowStride(control)) - 1);
    let target = -1;
    switch (event.key) {
      case 'ArrowDown': target = listboxStep(control, curIdx, 1, filter); break;
      case 'ArrowUp': target = listboxStep(control, curIdx, -1, filter); break;
      case 'PageDown': target = listboxStep(control, curIdx, perPage, filter); break;
      case 'PageUp': target = listboxStep(control, curIdx, -perPage, filter); break;
      case 'Home': target = listboxStep(control, -1, 1, filter); break;
      case 'End': target = listboxStep(control, rows.length, -1, filter); break;
      default: return false;
    }
    event.preventDefault();
    if (target >= 0) {
      if (deferred) armListboxIndex(control, target);
      else selectListboxIndex(control, target);
    }
    return true;
  }

  // Type-ahead: accumulate typed chars (reset after a pause) and jump to the
  // first matching row (prefix or fuzzy). Returns true if handled.
  let listboxTypeBuffer = { id: '', text: '', at: 0 };
  function fuzzyMatch(q, s) {
    let i = 0;
    for (const ch of s) { if (ch === q[i]) i += 1; if (i >= q.length) return true; }
    return q.length === 0;
  }
  function handleListboxTypeAhead(control, event) {
    const mode = String(listboxConfig(control).typeAhead ?? 'off');
    if (mode === 'off') return false;
    const key = event.key;
    if (key.length !== 1 || event.ctrlKey || event.metaKey || event.altKey) return false;
    event.preventDefault();
    control = lbControl(control); // cascading: search only the visible rows
    const id = getControlId(control);
    const now = (typeof performance !== 'undefined' ? performance.now() : 0);
    if (listboxTypeBuffer.id !== id || now - listboxTypeBuffer.at > 900) listboxTypeBuffer = { id, text: '', at: now };
    listboxTypeBuffer = { id, text: listboxTypeBuffer.text + key, at: now };
    const q = listboxTypeBuffer.text.toLowerCase();
    const idx = listboxRows(control, lbFilter(control)).findIndex((r) => {
      if (!isSelectableRow(r)) return false;
      const label = String(r.displayText ?? '').toLowerCase();
      return mode === 'fuzzy' ? fuzzyMatch(q, label) : label.startsWith(q);
    });
    if (idx >= 0) {
      const cfg = listboxConfig(control);
      if (cfg.multiSelect === true || String(cfg.confirmMode ?? 'single') !== 'single') armListboxIndex(control, idx);
      else selectListboxIndex(control, idx);
    }
    return true;
  }

  // --- Confirm modes (D4) + multi-select (D5) ------------------------------
  function listboxMultiSelected(control) {
    const cur = sessionFor(control)?.listboxSelected;
    return Array.isArray(cur) ? cur : [];
  }
  // Toggle a row in the multi-select set; the anchor value follows the row.
  function toggleListboxSelection(control, row) {
    if (!isSelectableRow(row)) return;
    const controlId = getControlId(control);
    const val = String(rowValue(row));
    const cur = listboxMultiSelected(control).slice();
    const at = cur.indexOf(val);
    if (at >= 0) cur.splice(at, 1); else cur.push(val);
    inspectPreviewControl(controlId);
    patchControlSession(controlId, {
      listboxSelected: cur,
      valueOverrideEnabled: true, valueOverride: val,
      focused: true, hover: true, pressed: false,
    });
  }
  // Fire the "recall" side effect on commit when recallOnSelect is on: mark the row as now-playing
  // and, when the row carries a preset slot, send the profile's recall action (Program Change /
  // Bank+PC / SysEx per the DPD preset model — a no-op for authored non-preset rows).
  function recallListboxRow(control, row) {
    if (listboxConfig(control).recallOnSelect !== true || !isSelectableRow(row)) return;
    patchControlSession(getControlId(control), { listboxNowPlaying: String(rowValue(row)) });
    recallRowSlot(row, {});
  }
  // A click's effect on a listbox row, honoring multiSelect + confirmMode.
  function activateListboxRow(control, row) {
    if (!isSelectableRow(row)) return;
    const cfg = listboxConfig(control);
    if (cfg.multiSelect === true) { toggleListboxSelection(control, row); return; }
    const mode = String(cfg.confirmMode ?? 'single');
    if (mode === 'single') {
      selectComboboxRow(control, row);
      recallListboxRow(control, row);
      patchControlSession(getControlId(control), { listboxPending: '' });
    } else {
      // double / enter: a single click only arms the row; commit happens on the
      // double-click or Enter that confirms it.
      patchControlSession(getControlId(control), {
        listboxPending: String(rowValue(row)), focused: true, hover: true, pressed: false,
      });
      inspectPreviewControl(getControlId(control));
    }
  }
  // Commit the armed (pending) row in double/enter confirm modes.
  function confirmListboxPending(control, row) {
    const target = row ?? listboxRows(control, lbFilter(control))
      .find((r) => String(rowValue(r)) === String(sessionFor(control)?.listboxPending ?? ''));
    if (!isSelectableRow(target)) return false;
    selectComboboxRow(control, target);
    recallListboxRow(control, target);
    patchControlSession(getControlId(control), { listboxPending: '' });
    return true;
  }

  function getValueRows(control) {
    // Cascading selectors: reduce to the rows visible under the parent value.
    const rows = visibleChoiceRows(control?._children?.Value?.rows, sessionFor(control)?.dependsParentValue, dependsOnId(control));
    return rows.filter((row) => row?.enabled !== false && row?.isHeader !== true);
  }

  function rowValue(row) {
    return row?.internalValue ?? row?.id ?? '';
  }

  function handleComboboxKey(control, event, optionIndex = null) {
    if (!isComboboxControl(control)) return false;
    if (isDisabled(control) || isReadOnly(control) || getBehavior(control)?.keyboardEnabled === false || getBehavior(control)?.focusable === false) return false;
    const key = event.key;
    const id = getControlId(control);
    const open = openComboboxControlId === id;
    if (key === 'Tab') { openComboboxControlId = ''; return false; }
    if (key === 'Escape') {
      if (!open) return false;
      event.preventDefault(); event.stopPropagation();
      openComboboxControlId = ''; comboboxElement(control)?.focus();
      return true;
    }
    const rows = comboboxRows(control);
    const index = optionIndex ?? rows.findIndex(row => String(rowValue(row)) === String(currentComboboxValue(control)));
    const next = choiceKeyIndex(key, index, rows.length);
    if (next != null) {
      event.preventDefault(); event.stopPropagation();
      openComboboxControlId = id;
      tick().then(() => requestAnimationFrame(() => {
        if (openComboboxControlId !== id) return;
        const menu = Array.from(surfaceRef?.querySelectorAll?.('.panel-combobox-menu') ?? []).find(el => el.dataset.controlId === id);
        menu?.querySelectorAll('[role="option"]')[next]?.focus();
      }));
      return true;
    }
    if (key === 'Enter' || key === ' ') {
      event.preventDefault(); event.stopPropagation();
      if (event.repeat) return true;
      if (open && optionIndex != null && rows[optionIndex]) {
        selectComboboxRow(control, rows[optionIndex]);
        comboboxElement(control)?.focus();
      } else toggleCombobox(id);
      return true;
    }
    return false;
  }

  function toggleCombobox(controlId) {
    comboboxQuery = '';
    openComboboxControlId = openComboboxControlId === controlId ? '' : controlId;
  }

  function comboboxRows(control) {
    const query = String(getBehavior(control)?.subtype) === 'searchable' ? comboboxQuery.trim().toLowerCase() : '';
    return getValueRows(control).filter(row => !query || String(rowLabel(row)).toLowerCase().includes(query));
  }

  function rowLabel(row) {
    return row?.displayText ?? row?.label ?? row?.internalValue ?? row?.id ?? '';
  }

  function currentComboboxValue(control) {
    const session = sessionFor(control);
    const behavior = getBehavior(control);
    const rows = getValueRows(control);
    if (session?.valueOverrideEnabled === true) return session?.valueOverride;
    return behavior?.defaultValue
      ?? rows.find((row) => row?.selectedByDefault === true)?.internalValue
      ?? rows[0]?.internalValue
      ?? rows[0]?.id
      ?? '';
  }

  // The dropdown lives at panel level, including for controls inside tabs or scroll containers, and
  // hangs off the control's rendered element, so padding, anchors, scrolling and zoom are already
  // accounted for (local Transform.x/y cannot locate a child). Placement is utils/floatingUi.js's: below
  // the control, ABOVE it when the panel's bottom is nearer than the list is long — a combobox in the
  // bottom row used to open off the panel — and kept inside what is visible. It stays inside the scaled
  // surface, so it is drawn at the panel's zoom like everything else on it.
  function comboboxElement(control) {
    const id = getControlId(control);
    return surfaceRef && [...surfaceRef.querySelectorAll('.canvas-control[data-control-id]')]
      .find(node => node.getAttribute('data-control-id') === id) || null;
  }

  function comboboxMenuWidth(control) {
    const element = comboboxElement(control);
    const surfaceBox = surfaceRef?.getBoundingClientRect();
    const zoom = surfaceBox?.width > 0 && surfaceRef.offsetWidth > 0 ? surfaceBox.width / surfaceRef.offsetWidth : scale || 1;
    const box = element?.getBoundingClientRect();
    const rect = controlPanelRect(panel.controls, getControlId(control)) ?? { w: 160 };
    return Math.max(32, box ? box.width / zoom : rect.w);
  }

  function selectComboboxRow(control, row) {
    const controlId = getControlId(control);
    if (!controlId || !row) return;
    inspectPreviewControl(controlId);
    patchControlSession(controlId, {
      valueOverrideEnabled: true,
      valueOverride: rowValue(row),
      checked: false,
      mixed: false,
      hover: true,
      focused: true,
      pressed: false,
    });
    openComboboxControlId = '';
  }

  function currentRangeValue(control) {
    return getCurrentRangeValue(getBehavior(control), sessionFor(control));
  }

  // --- Two-value min/max spinner ([ low ] [ − + ] [ high ]) ---------------
  function isTwoValueSpinner(control) {
    const behavior = getBehavior(control);
    return isTwoValueRange(behavior)
      && String(behavior?.role ?? '').trim().toLowerCase() === 'spinbox';
  }

  // Which of the four spinner regions a pointer x falls in. Matches the part
  // layout: low 0–30%, decrement ~30–50%, increment ~50–70%, high 70–100%.
  function resolveSpinnerZone(rect, clientX) {
    if (!rect || rect.width <= 0) return 'low';
    const fraction = Math.max(0, Math.min(1, (clientX - rect.left) / rect.width));
    if (fraction < 0.30) return 'low';
    if (fraction < 0.50) return 'decrement';
    if (fraction < 0.70) return 'increment';
    return 'high';
  }

  function spinnerActiveHandle(control) {
    return getRangeActiveHandle(sessionFor(control));
  }

  function setSpinnerActiveHandle(control, handle) {
    const role = handle === 'end' ? 'end' : 'start';
    // Note: does NOT clear valueInputActive — a click that focuses a field to
    // type must not immediately cancel that edit.
    patchControlSession(getControlId(control), {
      activeHandle: role,
      valueInputRole: role,
      hover: true,
      focused: true,
    });
  }

  // --- Inline typing into the low/high fields -----------------------------
  function spinnerHandleForRole(role) {
    return role === 'highField' ? 'end' : 'start';
  }

  function spinnerFieldValue(control, role) {
    const behavior = getBehavior(control);
    const session = sessionFor(control);
    const handle = spinnerHandleForRole(role);
    if (session?.valueInputActive === true && getRangeActiveHandle(session) === handle) {
      return String(session?.valueInputBuffer ?? '');
    }
    const value = handle === 'end' ? getRangeEndValue(behavior, session) : getRangeStartValue(behavior, session);
    return formatRangeValue(behavior, value);
  }

  // Descriptor map consumed by CanvasControl to render lowField/highField as
  // editable inputs (so they can be focused and typed into).
  function spinnerEditableFields(control) {
    if (!isTwoValueSpinner(control)) return null;
    const behavior = getBehavior(control);
    const base = {
      disabled: isDisabled(control),
      readOnly: isReadOnly(control) || behavior?.keyboardEnabled === false,
      inputMode: String(behavior?.valueType ?? '') === 'int' ? 'numeric' : 'decimal',
      tabIndex: -1,
    };
    return {
      lowField: { ...base, value: spinnerFieldValue(control, 'lowField'), ariaLabel: 'Low value' },
      highField: { ...base, value: spinnerFieldValue(control, 'highField'), ariaLabel: 'High value' },
    };
  }

  let numericDrafts = $state({});
  const numericRole = role => ['customValueField', 'arpPitchField', 'arpStartField', 'arpLengthField', 'arpVelocityField'].includes(role);
  const numericKey = (control, role) => `${getControlId(control)}:${role}`;
  function numericEditableFields(control) {
    if (!control?._children?.Designer?.arpeggiator?.numericFields
      && !Object.values(control?._children?.Parts?._children ?? {}).some(p => p.role === 'customValueField')) return {};
    const fields = customNumericFields(control, customSessionValues(control));
    return Object.fromEntries(Object.entries(fields).map(([role, field]) => [role, {
      ...field, value: numericDrafts[numericKey(control, role)]?.blockId === field.blockId
        ? numericDrafts[numericKey(control, role)]?.text ?? field.value : field.value,
      disabled: field.disabled || isDisabled(control), readOnly: isReadOnly(control),
      inputMode: field.inputMode ?? 'decimal', tabIndex: 0,
    }]));
  }
  function numericFieldEvent(control, role, event, kind) {
    event.stopPropagation();
    if (isReadOnly(control) || isDisabled(control)) return;
    const key = numericKey(control, role);
    const field = customNumericFields(control, customSessionValues(control))[role];
    if (!field || field.disabled) return;
    if (kind === 'focus') {
      numericDrafts[key] = { text: field.value, blockId: field.blockId };
      event.currentTarget?.select?.();
    } else if (kind === 'input') {
      numericDrafts[key] = { ...numericDrafts[key], text: event.currentTarget.value };
    } else if (kind === 'blur' || (kind === 'keydown' && event.key === 'Enter')) {
      if (kind === 'keydown') event.preventDefault();
      const draft = numericDrafts[key];
      delete numericDrafts[key];
      if (draft) {
        const patch = customNumericPatch(control, customSessionValues(control), role, draft.text, draft.blockId);
        if (patch) patchControlSession(getControlId(control), patch);
      }
      if (kind === 'keydown') {
        event.currentTarget?.blur?.();
        if (role.startsWith('arp')) event.currentTarget?.closest?.('[data-control-id]')?.focus?.({ preventScroll: true });
      }
    } else if (kind === 'keydown' && event.key === 'Escape') {
      event.preventDefault();
      delete numericDrafts[key];
      event.currentTarget?.blur?.();
      if (role.startsWith('arp')) event.currentTarget?.closest?.('[data-control-id]')?.focus?.({ preventScroll: true });
    }
  }

  function beginSpinnerFieldEdit(control, role) {
    if (getBehavior(control)?.keyboardEnabled === false || getBehavior(control)?.focusable === false || getMouse(control)?.focusable === false) return;
    const handle = spinnerHandleForRole(role);
    const behavior = getBehavior(control);
    const session = sessionFor(control);
    const current = handle === 'end' ? getRangeEndValue(behavior, session) : getRangeStartValue(behavior, session);
    patchControlSession(getControlId(control), {
      activeHandle: handle,
      valueInputRole: handle,
      valueInputActive: true,
      valueInputBuffer: formatRangeValue(behavior, current),
      focused: true,
      hover: true,
    });
  }

  function commitSpinnerField(control, role) {
    if (isReadOnly(control) || getBehavior(control)?.keyboardEnabled === false || getBehavior(control)?.focusable === false || getMouse(control)?.focusable === false) return;
    const handle = spinnerHandleForRole(role);
    const session = sessionFor(control);
    if (session?.valueInputActive !== true) return;
    const buffer = String(session?.valueInputBuffer ?? '');
    const parsed = parseRangeInputValue(getBehavior(control), buffer);
    patchControlSession(getControlId(control), {
      valueInputActive: false,
      valueInputBuffer: '',
      ...(parsed === null ? {} : {
        activeHandle: handle,
        valueInputRole: handle,
        [`${handle}ValueOverrideEnabled`]: true,
        [`${handle}ValueOverride`]: clampRangeHandleValue(getBehavior(control), session, handle, parsed),
      }),
    });
  }

  function handleSpinnerFieldFocus(control, role, event) {
    event.stopPropagation();
    beginSpinnerFieldEdit(control, role);
    // Select the field contents so typing replaces the value.
    event.currentTarget?.select?.();
  }

  function handleSpinnerFieldInput(control, role, event) {
    event.stopPropagation();
    if (isReadOnly(control) || getBehavior(control)?.keyboardEnabled === false || getBehavior(control)?.focusable === false || getMouse(control)?.focusable === false) return;
    const handle = spinnerHandleForRole(role);
    const rawValue = String(event?.currentTarget?.value ?? '');
    patchControlSession(getControlId(control), {
      activeHandle: handle,
      valueInputRole: handle,
      valueInputActive: true,
      valueInputBuffer: rawValue,
    });
  }

  function handleSpinnerFieldKeyDown(control, role, event) {
    event.stopPropagation();
    if (getBehavior(control)?.keyboardEnabled === false || getBehavior(control)?.focusable === false || getMouse(control)?.focusable === false) return;
    const handle = spinnerHandleForRole(role);

    if (['ArrowUp', 'ArrowDown', 'PageUp', 'PageDown', 'Home', 'End'].includes(event.key)) {
      event.preventDefault();
      // Ensure the edited field is the active handle, then reuse the key logic.
      if (getRangeActiveHandle(sessionFor(control)) !== handle) {
        patchControlSession(getControlId(control), { activeHandle: handle, valueInputRole: handle });
      }
      adjustRangeFromKey(control, event.key);
      return;
    }

    if (event.key === 'Enter') {
      event.preventDefault();
      commitSpinnerField(control, role);
      return;
    }

      if (event.key === 'Escape') {
      event.preventDefault();
      patchControlSession(getControlId(control), { valueInputActive: false, valueInputBuffer: '' });
    }
  }

  function handleSpinnerFieldBlur(control, role, event) {
    event.stopPropagation();
    commitSpinnerField(control, role);
    patchControlSession(getControlId(control), { focused: false, pressed: false, dragging: false });
  }

  // Write a handle's value into the session (enables its override, keeps the
  // pair ordered) and marks it active.
  function setSpinnerHandleValue(control, handle, nextValue, extraPatch = {}) {
    const role = handle === 'end' ? 'end' : 'start';
    const clamped = clampRangeHandleValue(getBehavior(control), sessionFor(control), role, nextValue);
    patchControlSession(getControlId(control), {
      activeHandle: role,
      valueInputRole: role,
      [`${role}ValueOverrideEnabled`]: true,
      [`${role}ValueOverride`]: clamped,
      valueInputActive: false,
      valueInputBuffer: '',
      ...extraPatch,
    });
  }

  function adjustSpinnerActiveHandle(control, direction, multiplier = 1) {
    const behavior = getBehavior(control);
    const session = sessionFor(control);
    const handle = getRangeActiveHandle(session);
    const nextValue = adjustRangeHandleValue(behavior, session, handle, direction, multiplier);
    setSpinnerHandleValue(control, handle, nextValue, { hover: true, focused: true });
  }

  function isSliderControl(control) {
    return isSliderBehavior(getBehavior(control));
  }

  function currentSliderValues(control) {
    return getSliderResolvedValues(getBehavior(control), sessionFor(control));
  }

  function currentSliderActiveHandle(control) {
    return getSliderActiveHandle(getBehavior(control), sessionFor(control));
  }

  function currentSliderRoleValue(control, role = 'current') {
    const values = currentSliderValues(control);
    return values?.[role] ?? values?.current ?? currentRangeValue(control);
  }

  function sliderHandleRoles(control) {
    const behavior = getBehavior(control);
    return getSliderValueMode(behavior) === 'range'
      ? ['start', 'end']
      : (getSliderValueMode(behavior) === 'band' ? ['start', 'current', 'end'] : ['current']);
  }

  // A knob or slider as it is drawn: the control with its set applied (resolvedPreviewFor), the box
  // the renderer draws it in (its own size; the preview scales that to the screen), and the sizes
  // and circle it is drawn with (utils/knobTrack.js, which SliderFamilyRenderer asks too).
  function sliderDrawnGeometry(control, rect) {
    const drawn = resolvedPreviewFor(control)?.control ?? control;
    const transform = drawn?._children?.Transform ?? control?._children?.Transform ?? null;
    const width = Math.max(1, numberOr(transform?.width, rect.width));
    const height = Math.max(1, numberOr(transform?.height, rect.height));
    return { drawn, width, height, sx: rect.width / width, sy: rect.height / height, track: knobTrackOf(drawn, width, height) };
  }

  // Where a handle is drawn, on the screen relative to the control's box.
  function sliderHandlePoint(control, role = 'current', rect = null, drawnGeometry = null) {
    if (!rect) return null;
    const { drawn, width, height, sx, sy, track } = drawnGeometry ?? sliderDrawnGeometry(control, rect);
    const behavior = drawn?._children?.Behavior ?? getBehavior(control);
    const value = currentSliderRoleValue(control, role);
    let point;
    if (getSliderGeometry(behavior) === 'circular') {
      point = resolveCircularPoint(width, height, sliderValueToAngle(behavior, value), track.radius, { x: track.centerX, y: track.centerY });
    } else {
      const min = getRangeMin(behavior);
      const span = getRangeMax(behavior) - min;
      const normalized = span > 0 ? Math.max(0, Math.min(1, (value - min) / span)) : 0;
      point = resolveLinearPointerPoint(behavior, width, height, normalized, track.trackThickness, knobHandleSize(track, role));
    }
    return { x: point.x * sx, y: point.y * sy };
  }

  function sliderValueForPoint(control, event) {
    const rect = pointerActiveElement?.getBoundingClientRect?.();
    if (!rect) return currentSliderRoleValue(control, currentSliderActiveHandle(control));
    const behavior = getBehavior(control);
    const min = getRangeMin(behavior);
    const max = getRangeMax(behavior);
    // A live scrub means a linear drag is in progress; circular tracks (and
    // one-shot hit tests like handle picking) use the pure geometry mapping.
    const normalized = sliderScrub
      ? (sliderScrub.move(scrubSample(event)) ?? sliderScrub.value)
      : resolveSliderNormalizedFromPoint(behavior, rect, event.clientX, event.clientY);
    return snapSliderValue(behavior, min + ((max - min) * normalized));
  }

  function pickNearestSliderHandle(control, event) {
    const values = currentSliderValues(control);
    const targetValue = sliderValueForPoint(control, event);
    let nearestRole = currentSliderActiveHandle(control);
    let nearestDistance = Number.POSITIVE_INFINITY;

    for (const role of sliderHandleRoles(control)) {
      const distance = Math.abs((values?.[role] ?? 0) - targetValue);
      if (distance < nearestDistance) {
        nearestDistance = distance;
        nearestRole = role;
      }
    }

    return nearestRole;
  }

  function pickDirectSliderHandle(control, event) {
    const rect = pointerActiveElement?.getBoundingClientRect?.();
    if (!rect) return '';

    const drawnGeometry = sliderDrawnGeometry(control, rect);
    const scaleFactor = Math.min(drawnGeometry.sx, drawnGeometry.sy);
    const localX = event.clientX - rect.left;
    const localY = event.clientY - rect.top;
    let nearestRole = '';
    let nearestDistance = Number.POSITIVE_INFINITY;

    for (const role of sliderHandleRoles(control)) {
      const point = sliderHandlePoint(control, role, rect, drawnGeometry);
      if (!point) continue;

      const hitRadius = Math.max((knobHandleSize(drawnGeometry.track, role) * scaleFactor) / 2, 12);
      const distance = Math.hypot(localX - point.x, localY - point.y);
      if (distance > hitRadius || distance >= nearestDistance) continue;
      nearestDistance = distance;
      nearestRole = role;
    }

    return nearestRole;
  }

  // A choice group's option under a point: the drawn option there (ChoiceGroup.svelte), so the
  // click lands on what is seen. '' between options, or off them.
  function resolveRadioGroupPreviewValue(control, clientX, clientY) {
    if (!isChoiceGroupBehavior(getBehavior(control))) return '';
    const rect = pointerActiveElement?.getBoundingClientRect?.();
    if (!rect) return '';
    const s = scale || 1;
    return choiceKeyAtPoint(pointerActiveElement, (clientX - rect.left) / s, (clientY - rect.top) / s);
  }

  /** The option a choice group's keyboard acts on: the focused one, else the one chosen last. */
  function currentChoiceKey(control) {
    const session = sessionFor(control);
    if (session?.choiceFocus) return String(session.choiceFocus);
    const values = session?.valueOverrideEnabled === true
      ? (Array.isArray(session.valueOverride) ? session.valueOverride : [session.valueOverride])
      : [...selectedChoiceKeys(getValueRows(control), getBehavior(control))];
    return String([...values].reverse().find((value) => value !== '' && value != null) ?? '');
  }

  /**
   * A choice group's keys, as a radio group's are: the arrows and Home/End move the choice (in a
   * multi-select group, the focus), and Space or Enter, acted on at the key-up, chooses or toggles
   * the focused option. True when the key was the group's.
   */
  function handleChoiceKey(control, event) {
    const behavior = getBehavior(control);
    if (!isChoiceGroupBehavior(behavior)) return false;
    const controlId = getControlId(control);
    if (event.key === ' ' || event.key === 'Enter') {
      event.preventDefault();
      const focus = currentChoiceKey(control);
      patchControlSession(controlId, { focused: true, pressed: true, choicePressed: focus, choiceFocus: focus, choiceHover: '', inputModality: 'keyboard' });
      return true;
    }
    const current = currentChoiceKey(control);
    const next = stepChoice(getValueRows(control), current, event.key);
    if (next == null) return false;
    event.preventDefault();
    event.stopPropagation();
    if (choiceSelectionMode(behavior) !== 'multi' && next !== current) {
      commitSelectActionAndEmit(control, { value: next });
    }
    patchControlSession(controlId, { focused: true, choiceFocus: next, choiceHover: '', inputModality: 'keyboard' });
    return true;
  }

  function activeDeviceBindings(control) {
    const deviceBindings = control?._children?.DeviceBindings;
    if (deviceBindings?.enabled === false) return [];
    const bindings = deviceBindings?.bindings;
    return Array.isArray(bindings)
      ? bindings.filter((binding) => binding?.kind === 'deviceParameter' && binding?.parameterId)
      : [];
  }

  function bindingValueForPatch(binding, patch = {}, control = null) {
    if (isTimedButtonBehavior(getBehavior(control))) {
      return patch.executed === true ? true : undefined;
    }

    const port = String(binding?.port ?? 'value');
    // A custom channel named "value" is still a channel. Its native range
    // override may be stale (selectors don't use it), so read the channel first.
    if (control?._children?.ValueChannels?._children?.[port]) return patch.customValues?.[port];
    if (['pageIndex', 'scrollX', 'scrollY'].includes(port)) return patch[port];
    if (port === 'trigger') {
      if (String(binding?.parameterType ?? '') === 'momentary') {
        return Object.prototype.hasOwnProperty.call(patch, 'pressed') ? patch.pressed === true : undefined;
      }
      if (patch.cancelled === true) return undefined;
      const behavior = getBehavior(control);
      if (behavior?.buttonType === 'one_shot') return patch.executed === true ? true : undefined;
      if (isRepeatingBehavior(behavior)) return patch.executed === true ? true : undefined;
      if (behavior?.buttonType === 'momentary' && behavior.fireOn === 'onPressStart') {
        return patch.pressed === true ? true : undefined;
      }
      if (patch.executed === true || patch.pressed === false) return true;
      return undefined;
    }
    if (port === 'state') {
      return Object.prototype.hasOwnProperty.call(patch, 'checked') ? patch.checked : undefined;
    }
    if (port === 'selectedChoice') {
      return Object.prototype.hasOwnProperty.call(patch, 'valueOverride') ? patch.valueOverride : undefined;
    }
    if (port === 'text') {
      return Object.prototype.hasOwnProperty.call(patch, 'textValue') ? patch.textValue : undefined;
    }
    if (port === 'value') {
      if (Object.prototype.hasOwnProperty.call(patch, 'valueOverride')) return patch.valueOverride;
      if (Object.prototype.hasOwnProperty.call(patch, 'currentValueOverride')) return patch.currentValueOverride;
      if (Object.prototype.hasOwnProperty.call(patch, 'activeHandle')) {
        const activeHandle = String(patch.activeHandle ?? 'current');
        const handleKey = `${activeHandle}ValueOverride`;
        if (Object.prototype.hasOwnProperty.call(patch, handleKey)) return patch[handleKey];
      }
    }
    return undefined;
  }

  function emitDeviceBindingsForPatch(control, patch = {}, previous = null) {
    const controlId = getControlId(control);
    const interactionPhase = patch.dragging === true ? 'continuous' : 'commit';
    // A component's patch carries every channel's value, so a channel that did not change is not
    // sent — except the one this patch is driving (the zone being dragged, the knob wheeled or keyed),
    // which sends on every patch as a panel knob does: a press sends the value it is already at, so
    // touching a knob puts the synth where the screen is.
    const driven = patch.drivenCustomChannel
      ?? (patch.activeCustomHitZone ? getCustomHitZones(control)?.[patch.activeCustomHitZone]?.targetValueChannel : '')
      ?? '';
    const unchangedChannel = (binding, value) => binding.port !== 'value' && binding.port !== driven
      && !!control?._children?.ValueChannels?._children?.[binding.port]
      && value === previous?.customValues?.[binding.port];
    for (const binding of activeDeviceBindings(control)) {
      const value = bindingValueForPatch(binding, patch, control);
      if (value === undefined) continue;
      if (unchangedChannel(binding, value)) continue;
      commitDeviceParameter({
        requestId: `panel_preview_${controlId || 'control'}_${interactionPhase}_${Date.now()}`,
        deviceRole: binding.deviceRole || DEFAULT_DEVICE_ROLE,
        parameterId: binding.parameterId,
        value,
        interactionPhase,
        dryRun: binding.dryRun !== false,
      });
    }
    // Raw CC bindings go out as bytes rather than through the profile engine, because there is no
    // parameter for it to compile. Same door as everything else outbound, so a script's
    // ce.midi.interceptOut still sees them.
    for (const binding of activeMidiControlBindings(control)) {
      const value = bindingValueForPatch(binding, patch, control);
      if (value === undefined) continue;
      // Without this, each move of one knob re-sent every other knob's CC.
      if (unchangedChannel(binding, value)) continue;
      const message = midiControlMessage(binding, value);
      if (!message) continue;
      triggerRawMidiAction({
        deviceRole: binding.deviceRole || DEFAULT_DEVICE_ROLE,
        actionId: `panel_preview_cc_${controlId || 'control'}_${binding.controller}`,
        message,
        dryRun: binding.dryRun !== false,
      });
    }
  }

  // Hardware -> control. The counterpart of the block above, and the reason the binding kind exists:
  // a controller the profile does not describe can now drive something on screen.
  //
  // Read off latestMidiInputMessage rather than midiRouteEvents, for two reasons. That stream
  // deliberately excludes note velocity — "a run of notes never wakes a controller consumer" — and
  // velocity is one of the things bindable here. And a store subscription fires per message where an
  // $effect flushes once per microtask, so two controllers moved in the same tick would collapse
  // into one and the other would never reach its control.
  let lastInboundPayload = null;
  let nrpnState = EMPTY_NRPN_STATE;
  $effect(() => {
    // Svelte stores synchronously replay their current value to a new subscriber. Seed that value
    // first so opening preview does not re-apply an old hardware gesture to a fresh session.
    lastInboundPayload = untrack(() => get(latestMidiInputMessage));
    const stop = untrack(() => latestMidiInputMessage.subscribe((payload) => {
      if (!payload?.hex || payload === lastInboundPayload) return;
      lastInboundPayload = payload;
      // A scene that starts on MIDI in (utils/sceneMidi.js) hears it too.
      sceneRun?.midi(payload.hex);
      // The assembler runs even with nothing bound, so its channel selections stay in step with the
      // stream; an NRPN begun before a binding existed still resolves once one does.
      const assembly = applyNrpnEvents(nrpnState, expressionEventsFromHex(payload.hex));
      nrpnState = assembly.state;
      menuLearnHear(payload.hex);
      const bound = midiControlBoundControls;
      if (!bound.length) return;
      for (const event of [...assembly.passthrough, ...assembly.assembled]) {
        for (const [controlId, bindings] of bound) {
          for (const binding of bindings) {
            if (binding?.feedback?.receiveUpdates === false) continue;
            if (matchesMidiControl(binding, event)) {
              applyMidiControlValue(controlId, binding, midiControlValue(binding, event));
            }
          }
        }
      }
    }));
    return stop;
  });

  // Only the controls that actually have one, recomputed when the panel changes rather than per
  // message: a CC stream is hundreds a second and this panel can hold hundreds of controls.
  let midiControlBoundControls = $derived.by(() => {
    const out = [];
    for (const [controlId, control] of controlsById) {
      const bindings = activeMidiControlBindings(control);
      if (bindings.length && controlId) out.push([controlId, bindings]);
    }
    return out;
  });

  function applyMidiControlValue(controlId, binding, value) {
    const port = String(binding?.port ?? 'value');
    // Written straight into the preview session, like an inbound device parameter — not through the
    // interaction path, so the panel following the hardware cannot echo back out and fight it.
    if (port === 'state') updatePanelPreviewSession(controlId, { checked: value >= 64, mixed: false, valueOverrideEnabled: false });
    else if (port === 'brightness') updatePanelPreviewSession(controlId, { brightnessOverride: Math.round((value / 127) * 100) });
    else if (port === 'backlight') updatePanelPreviewSession(controlId, { backlightOverride: value >= 64 });
    else if (port === 'text') updatePanelPreviewSession(controlId, { textOverride: String(value) });
    else updatePanelPreviewSession(controlId, { valueOverrideEnabled: true, valueOverride: value });
  }

  // A user changing a bank can also reset a dependent program selector. The
  // store updates both displays; send that secondary value after the parent.
  // Keep this on user action paths so inbound device updates do not echo back.
  function emitDependentChoiceChanges(previousSessions) {
    const nextSessions = get(panelPreviewSessions);
    if (previousSessions === nextSessions) return;
    const changed = [];
    for (const child of controlsById.values()) {
      if (!dependsOnId(child)) continue;
      const id = getControlId(child);
      const previous = previousSessions?.[id];
      const next = nextSessions?.[id];
      if (!previous || !next || previous.dependsParentValue === next.dependsParentValue) continue;
      if (next.valueOverrideEnabled !== true || String(previous.valueOverride) === String(next.valueOverride)) continue;
      changed.push(child);
    }
    for (const child of sortDependentControls(changed)) {
      emitDeviceBindingsForPatch(child, { valueOverride: nextSessions[getControlId(child)].valueOverride });
    }
  }

  function commitSelectActionAndEmit(control, options = {}) {
    const previousSessions = get(panelPreviewSessions);
    try {
      const controlId = getControlId(control);
      if (!controlId) return;

      const requestedValue = Object.prototype.hasOwnProperty.call(options, 'value')
        ? options.value
        : undefined;

      const appliedPatch = commitPanelPreviewSelectAction(controlId, options);

      if (appliedPatch?.valueOverrideEnabled === true) {
        emitDeviceBindingsForPatch(control, {
          valueOverride: appliedPatch.valueOverride,
        });
        return;
      }

      if (Object.prototype.hasOwnProperty.call(appliedPatch ?? {}, 'checked')) {
        emitDeviceBindingsForPatch(control, {
          checked: appliedPatch.checked === true,
        });
        return;
      }

      if (requestedValue !== undefined && requestedValue !== '') {
        // Player fallback: commitPanelPreviewSelectAction resolves the control via the editor's
        // active-panel store, which is empty in the standalone/plugin player — so it returns null
        // and the session is never updated (the send still fires below, which is why SysEx worked
        // but the on-screen selection didn't move). Update the session directly here (we have the
        // control), so radio/combobox selection reflects the click — matching the slider's behaviour.
        updatePanelPreviewSession(controlId, { valueOverrideEnabled: true, valueOverride: requestedValue });
        emitDeviceBindingsForPatch(control, {
          valueOverride: requestedValue,
        });
        return;
      }

      const currentSession = sessionFor(control);
      if (currentSession?.valueOverrideEnabled === true) {
        emitDeviceBindingsForPatch(control, {
          valueOverride: currentSession.valueOverride,
        });
      }
    } finally {
      emitDependentChoiceChanges(previousSessions);
    }
  }

  const patternHistories = new Map();
  const patternTransfers = new Map();
  onDestroy(() => { for (const transfer of patternTransfers.values()) transfer.cancel(); });
  function patternHistory(control) {
    const id = getControlId(control);
    if (!patternHistories.has(id)) patternHistories.set(id, new GaiaPatternHistory());
    return patternHistories.get(id);
  }
  function patternEditStatus(control, message, busy = false, error = false) {
    const current = customSessionValues(control);
    updatePanelPreviewSession(getControlId(control), { customValues: { __arpEditState: {
      ...current.__arpEditState, ...patternHistory(control).flags(), message, busy, error,
    } } });
  }
  function handlePatternCommand(control, command) {
    if (!hasPatternEditing(control)) return;
    if (command === 'help') {
      openDialog({ title: 'Arpeggio pattern — help', buttons: ['Close'], message:
        'Ruler: click or drag to set END STEP.\n\n' +
        'Notes: drag the left third to move, the middle third vertically for velocity, or the right third to change length. Hold Shift for fine changes. Click an empty cell to add a note.\n\n' +
        'Select notes with [ / ]. Arrow keys move the selected note or change its pitch. The Pitch, Start, Length and Velocity fields allow exact edits.\n\n' +
        'Ctrl+Z / Ctrl+Y: undo / redo. Ctrl+D: duplicate. Delete: remove the selected note.\n\n' +
        'Notes and END STEP are local edits until SEND PATTERN. READ PATTERN retrieves the current hardware pattern. Arpeggio performance controls send live.' });
      return;
    }
    const values = customSessionValues(control), history = patternHistory(control), id = getControlId(control);
    if (['undo', 'redo'].includes(command)) {
      const restored = history.restore(command, control, values);
      if (restored) patchControlSession(id, { customValues: restored }, false);
      patternEditStatus(control, restored ? `${command.toUpperCase()} · local edit, not sent` : `Nothing to ${command}`);
    } else if (['duplicate', 'delete'].includes(command)) {
      const result = editSelectedPatternNote(control, values, command);
      if (result.values) patchControlSession(id, { customValues: result.values });
      patternEditStatus(control, result.error || `${command === 'delete' ? 'NOTE DELETED' : 'NOTE DUPLICATED'} · local edit, not sent`, false, !!result.error);
    } else if (['read', 'send'].includes(command)) {
      let transfer = patternTransfers.get(id);
      if (transfer?.busy) { if (command === 'read') transfer.cancel(); return; }
      const role = control._children.DeviceBindings?.bindings?.find(b => b.parameterId === layoutFor(control).endStep)?.deviceRole;
      const mapping = () => get(deviceRoleMappings)?.[role];
      transfer = createGaiaPatternTransfer({ control, values: () => customSessionValues(control), revision: () => history.revision,
        feedback: () => get(deviceSyncFeedback)?.[role] ?? {},
        route: () => {
          const m = mapping(), cap = get(deviceTransportCapabilities);
          // The simulated device answers on the role itself, so it needs no input of its own.
          return { key: JSON.stringify(m), ready: !!m?.profileId && cap?.canSendSysex === true && cap?.canReceiveSysex === true
            && feedbackEndpointAvailable(m.midiDestination, get(midiDestinations))
            && (m.midiDestination?.type === SIMULATED_DEVICE || feedbackEndpointAvailable(m.midiInput, get(midiInputs))) };
        },
        read: args => startDeviceSync({ ...args, deviceRole: role, profileId: mapping()?.profileId, syncDirection: 'pull', dryRun: false }),
        finishRead: (correlationId, error) => noteDeviceFeedbackRead({ correlationId, deviceRole: role, ok: !error, error }, 'resolved'),
        write: args => commitDeviceParameter({ ...args, deviceRole: role, profileId: mapping()?.profileId, dryRun: false }),
        status: (message, busy, error) => patternEditStatus(control, message, busy, error),
        apply: decoded => {
          const current = customSessionValues(control), arp = getCustomArpeggiator(control, current);
          const next = { ...arp, blocks: decoded.blocks, selectedBlock: decoded.blocks[0]?.id ?? '' };
          patchControlSession(id, { customValues: syncCustomArpeggiatorValues(control, { ...current,
            __arpeggiator: decoded.blocks.length ? revealArpeggiatorNote(next, decoded.blocks[0].note) : next,
            arpEndStep: decoded.endStep, __arpPatternSource: decoded.source,
          }) });
        },
      });
      patternTransfers.set(id, transfer);
      void transfer.run(command);
    }
  }

  function patchControlSession(controlId, patch = {}, recordPatternHistory = true) {
    const previousSessions = get(panelPreviewSessions);
    const control = controlById(controlId);
    const previous = control ? sessionFor(control) : null;
    const behavior = getBehavior(control);
    if (hasPatternEditing(control)) {
      const values = customSessionValues(control), history = patternHistory(control);
      if (recordPatternHistory) history.record(control, values, { ...values, ...patch.customValues }, patch.dragging ?? previous?.dragging ?? false);
      patch = { ...patch, customValues: { ...patch.customValues, __arpEditState: {
        ...values.__arpEditState, ...patch.customValues?.__arpEditState, ...history.flags(),
      } } };
    }
    if (behavior?.buttonType === 'one_shot' && patch.pressed === true && !isDisabled(control)) {
      patch = { ...patch, executed: false };
    }
    if (behavior?.buttonType === 'one_shot' && previous?.pressed === true
        && patch.pressed === false && patch.hover === true && !isDisabled(control)) {
      patch = { ...patch, executed: true, disabled: behavior.disableAfterUse !== false };
      const lockout = Math.max(0, numberOr(behavior.lockoutDuration, 0));
      if (patch.disabled && lockout > 0) {
        clearTimeout(oneShotTimers.get(controlId));
        oneShotTimers.set(controlId, setTimeout(() => {
          oneShotTimers.delete(controlId);
          updatePanelPreviewSession(controlId, { disabled: false, executed: false });
        }, lockout));
      }
    }
    updatePanelPreviewSession(controlId, patch);
    if (control) {
      // Blurring an idle control and cancelling outside its bounds are not trigger releases.
      const output = { ...patch };
      if (hasPatternEditing(control) && output.customValues) {
        output.customValues = { ...output.customValues };
        delete output.customValues.arpEndStep; // Staged with the notes; only Send Pattern writes it.
      }
      if (output.pressed === false && previous?.pressed !== true) delete output.pressed;
      if (output.hover === false) output.cancelled = true;
      emitDeviceBindingsForPatch(control, output, previous);
    }
    emitDependentChoiceChanges(previousSessions);
  }

  function customSessionValues(control) {
    return {
      ...seedCustomValues(control),
      ...(sessionFor(control)?.customValues ?? {}),
    };
  }

  function customMainChannelName(control) {
    const channels = getCustomValueChannels(control);
    return channels?.mainValue ? 'mainValue' : (Object.keys(channels ?? {})[0] ?? '');
  }

  function customMainBehaviorModule(control) {
    const channelName = customMainChannelName(control);
    return Object.values(getCustomBehaviors(control) ?? {}).find((entry) => entry?.valueChannel === channelName) ?? null;
  }

  function customHitZoneEntry(control, hitZoneName = '') {
    const name = String(hitZoneName ?? '').trim();
    if (!name) return null;
    const zone = getCustomHitZones(control)?.[name] ?? null;
    return zone ? { name, zone } : null;
  }

  function customHitZoneFromEventTarget(control, event) {
    const hitZoneElement = event?.target?.closest?.('.custom-hit-zone');
    if (!hitZoneElement) return null;
    const label = hitZoneElement.querySelector?.('span')?.textContent ?? '';
    return customHitZoneEntry(control, label);
  }

  function defaultCustomActivationHitZone(control) {
    const entries = Object.entries(getCustomHitZones(control) ?? {})
      .filter(([, zone]) => zone?.enabled !== false)
      .sort((left, right) => numberOr(right?.[1]?.priority, 0) - numberOr(left?.[1]?.priority, 0));
    const actionPriority = ['cyclevalue', 'togglevalue', 'setvalue', 'selectvalue', 'cellvalue', 'notevalue'];
    for (const wantedAction of actionPriority) {
      const match = entries.find(([, zone]) => String(zone?.action ?? '').trim().toLowerCase() === wantedAction);
      if (match) return { name: match[0], zone: match[1] };
    }
    const first = entries[0];
    return first ? { name: first[0], zone: first[1] } : null;
  }

  function patchCustomInteraction(control, hitZoneEntry, event, extraPatch = {}) {
    const controlId = getControlId(control);
    if (hitZoneEntry?.zone?.action === 'arpeggiatorCommand') {
      handlePatternCommand(control, hitZoneEntry.zone.payload?.command);
      patchControlSession(controlId, extraPatch);
      return;
    }
    const rect = pointerActiveElement?.getBoundingClientRect?.()
      ?? event?.currentTarget?.getBoundingClientRect?.();
    const patch = resolveCustomInteractionPatch(control, sessionFor(control), hitZoneEntry, {
      rect,
      clientX: event?.clientX ?? rect?.left ?? 0,
      clientY: event?.clientY ?? rect?.top ?? 0,
      startClientX: pointerDownPoint?.x,
      startClientY: pointerDownPoint?.y,
      startValues: pointerCustomStartValues,
      dragState: pointerCustomDragState,
      fine: event?.shiftKey === true,
      coarse: event?.ctrlKey === true || event?.metaKey === true,
      release: event?.release === true,
    });
    if (!controlId || !Object.keys(patch).length) return;
    patchControlSession(controlId, {
      ...patch,
      ...extraPatch,
    });
  }

  function updateCustomDragFromPointer(control, event) {
    if (!pointerCustomHitZone) return;
    // Drawing is a single click on release, never a repeated toggle during a drag.
    if (['arpeggiatordraw', 'arpeggiatorselect', 'arpeggiatorcommand'].includes(String(pointerCustomHitZone.zone?.action).toLowerCase())) return;
    const rect = pointerActiveElement?.getBoundingClientRect?.();
    if (!rect) return;
    const patch = resolveCustomInteractionPatch(control, sessionFor(control), pointerCustomHitZone, {
      rect,
      clientX: event.clientX,
      clientY: event.clientY,
      startClientX: pointerDownPoint?.x,
      startClientY: pointerDownPoint?.y,
      startValues: pointerCustomStartValues,
      dragState: pointerCustomDragState,
      fine: event?.shiftKey === true,
      coarse: event?.ctrlKey === true || event?.metaKey === true,
    });
    if (!Object.keys(patch).length) return;
    patchControlSession(getControlId(control), {
      ...patch,
      activeCustomBehavior: pointerCustomHitZone?.zone?.targetBehavior ?? '',
      activeCustomHitZone: pointerCustomHitZone?.name ?? '',
      dragging: true,
    });
  }

  function adjustCustomMainValue(control, direction = 1) {
    const channelName = customMainChannelName(control);
    const channel = channelForBehaviorInput(getCustomValueChannels(control)?.[channelName] ?? null, customMainBehaviorModule(control));
    if (!channel) return;
    const currentValues = customSessionValues(control);
    const currentValue = currentValues?.[channelName] ?? channel?.defaultValue ?? 0;
    const nextValue = stepCustomChannelValue(channel, numberOr(currentValue, 0), direction);
    patchControlSession(getControlId(control), {
      customValues: {
        ...currentValues,
        [channelName]: nextValue,
      },
      customNormalizedValue: normalizeCustomChannelValue(channel, nextValue),
      // Whatever the main channel is CALLED. customMainChannelName, three lines up, resolves it —
      // `mainValue` when the component has one, otherwise its first channel — and this used to
      // throw that answer away to compare against the literal string instead. A component whose
      // channel is named `value`, which is what createValueChannel('value') and every generated
      // GAIA/AN1x knob, fader and LED column produce, then published no value into the patch at
      // all, so emitDeviceBindingsForPatch found undefined and sent nothing. Both panels' native
      // controls sent and every drawn one was silent, which reads as "the panel isn't wired" and
      // was one magic string.
      valueOverrideEnabled: !!channelName,
      valueOverride: channelName ? nextValue : sessionFor(control)?.valueOverride,
      focused: true,
      hover: true,
    });
  }

  function setCustomMainValue(control, value) {
    const channelName = customMainChannelName(control);
    const channel = channelForBehaviorInput(getCustomValueChannels(control)?.[channelName] ?? null, customMainBehaviorModule(control));
    if (!channel) return;
    const nextValue = snapCustomChannelValue(channel, value);
    patchControlSession(getControlId(control), {
      customValues: {
        ...customSessionValues(control),
        [channelName]: nextValue,
      },
      customNormalizedValue: normalizeCustomChannelValue(channel, nextValue),
      valueOverrideEnabled: !!channelName,
      valueOverride: channelName ? nextValue : sessionFor(control)?.valueOverride,
      focused: true,
      hover: true,
    });
  }

  // Enter and Space act at the key-up, as a button does; a momentary zone is on from the key-down
  // and off again at the key-up.
  function patchCustomKeyboardActivation(control, event, phase = 'up') {
    const resolvedPreview = resolvedPreviewFor(control);
    const hitZoneEntry = defaultCustomActivationHitZone(resolvedPreview?.control ?? control)
      ?? defaultCustomActivationHitZone(control);
    const momentary = String(hitZoneEntry?.zone?.action ?? '').trim().toLowerCase() === 'momentaryvalue';
    // Keyboard off on the behaviour Enter and Space would press.
    const behavior = getCustomBehaviors(control)?.[hitZoneEntry?.zone?.targetBehavior] ?? customMainBehaviorModule(control);
    if (!behaviorTakesInput(behavior, 'keyboard')) return;
    // A button that fires after a hold, on clicks, again and again or once only: the key down is
    // its press and the key up its release, as a pointer's are (a key held repeats no press).
    const firing = customFiringFor(control, hitZoneEntry);
    if (firing) {
      if (phase === 'down' && event?.repeat === true) return;
      patchControlSession(getControlId(control), { focused: true, hover: true, pressed: phase === 'down', dragging: false, inputModality: 'keyboard' });
      if (phase === 'down') customButtonFiring.press(firing.key, firing.config, firing.context);
      else customButtonFiring.release(firing.key, firing.config, { inside: true });
      return;
    }
    if (phase === 'down' && !momentary) return;
    const rect = event?.currentTarget?.getBoundingClientRect?.();
    patchCustomInteraction(control, hitZoneEntry, {
      ...event,
      currentTarget: event?.currentTarget,
      clientX: rect ? rect.left + rect.width / 2 : undefined,
      clientY: rect ? rect.top + rect.height / 2 : undefined,
      release: momentary && phase === 'up',
    }, {
      focused: true,
      hover: true,
      pressed: false,
      dragging: false,
      inputModality: 'keyboard',
    });
  }

  function isPointInsideActiveHitbox(clientX, clientY) {
    const rect = pointerActiveElement?.getBoundingClientRect?.();
    if (!rect) return false;
    return clientX >= rect.left && clientX <= rect.right && clientY >= rect.top && clientY <= rect.bottom;
  }

  function clearRangeInput(controlId) {
    patchControlSession(controlId, {
      valueInputActive: false,
      valueInputBuffer: '',
    });
  }

  function beginRangeFieldEdit(control) {
    if (getBehavior(control)?.keyboardEnabled === false || getBehavior(control)?.focusable === false || getMouse(control)?.focusable === false) return;
    const controlId = getControlId(control);
    patchControlSession(controlId, {
      focused: true,
      hover: true,
      valueInputActive: true,
      valueInputBuffer: resolveRangeDisplayValue(getBehavior(control), sessionFor(control)),
    });
  }

  function commitRangeFieldInput(control) {
    if (isReadOnly(control) || getBehavior(control)?.keyboardEnabled === false || getBehavior(control)?.focusable === false || getMouse(control)?.focusable === false) return;
    const controlId = getControlId(control);
    const session = sessionFor(control);
    if (session?.valueInputActive !== true) return;
    const rawValue = session?.valueInputActive === true
      ? String(session?.valueInputBuffer ?? '')
      : resolveRangeDisplayValue(getBehavior(control), session);
    const parsed = parseRangeInputValue(getBehavior(control), rawValue);

    patchControlSession(controlId, {
      valueInputActive: false,
      valueInputBuffer: '',
      ...(parsed === null ? {} : {
        valueOverrideEnabled: true,
        valueOverride: parsed,
      }),
    });
  }

  function handleRangeFieldInput(control, event) {
    event.stopPropagation();
    if (isReadOnly(control) || getBehavior(control)?.keyboardEnabled === false || getBehavior(control)?.focusable === false || getMouse(control)?.focusable === false) return;
    const rawValue = String(event?.currentTarget?.value ?? '');
    patchControlSession(getControlId(control), {
      valueInputActive: true,
      valueInputBuffer: rawValue,
    });
  }

  function handleRangeFieldKeyDown(control, event) {
    event.stopPropagation();
    if (getBehavior(control)?.keyboardEnabled === false || getBehavior(control)?.focusable === false || getMouse(control)?.focusable === false) return;

    if (['ArrowLeft', 'ArrowRight', 'ArrowUp', 'ArrowDown', 'PageUp', 'PageDown', 'Home', 'End'].includes(event.key)) {
      event.preventDefault();
      adjustRangeFromKey(control, event.key);
      return;
    }

    if (event.key === 'Enter') {
      event.preventDefault();
      commitRangeFieldInput(control);
      return;
    }

    if (event.key === 'Escape') {
      event.preventDefault();
      clearRangeInput(getControlId(control));
    }
  }

  function handleRangeFieldFocus(control, event) {
    event.stopPropagation();
    rememberParameter(getControlId(control));
    beginRangeFieldEdit(control);
  }

  function handleRangeFieldBlur(control, event) {
    event.stopPropagation();
    commitRangeFieldInput(control);
    patchControlSession(getControlId(control), {
      focused: false,
      pressed: false,
      dragging: false,
    });
  }

  // --- Return to rest (the generic one) ------------------------------------
  //
  // A pitch or mod wheel springing back to centre, a spring-loaded fader, a ribbon returning. Three
  // components already have their OWN spring — the joystick, the crossfader and the ribbon — and
  // they keep it: each has extras this cannot know about (the joystick's trail, the ribbon's touch
  // gate, per-axis return). This is the one for everything else, driven by the `returnMode` fields
  // on Behavior, so a plain slider can spring without a fourth private implementation.
  //
  // THE GLIDE EMITS. A spring-back that moves the on-screen control to centre and tells the device
  // nothing leaves the synth bent — which is the whole reason `returnToRest.js` produces a series of
  // values rather than one. Each frame writes the session AND fans out; only the last one commits.
  const activeReturns = new Map();   // controlId -> cancel token

  function cancelReturn(controlId) {
    const token = activeReturns.get(controlId);
    if (token) { token.cancelled = true; activeReturns.delete(controlId); }
  }

  function startValueReturn(control) {
    const behavior = getBehavior(control);
    const rest = restValueFor(behavior);
    // `null` is "this control does not return" and is not a rest value of zero — for a fader whose
    // minimum is zero those are opposite behaviours.
    if (rest === null || !isRangeControl(control)) return false;

    const id = getControlId(control);
    cancelReturn(id);                      // a new release restarts the glide rather than racing it

    const sliderRole = isSliderControl(control) ? currentSliderActiveHandle(control) : null;
    const spinnerRole = isTwoValueSpinner(control) ? spinnerActiveHandle(control) : null;
    const readValue = () => sliderRole ? currentSliderRoleValue(control, sliderRole)
      : spinnerRole === 'end' ? getRangeEndValue(behavior, sessionFor(control))
      : spinnerRole === 'start' ? getRangeStartValue(behavior, sessionFor(control))
      : currentRangeValue(control);
    const from = readValue();
    const token = { cancelled: false };
    activeReturns.set(id, token);

    const startedAt = (typeof performance !== 'undefined' ? performance.now() : Date.now());
    const tick = () => {
      if (token.cancelled) return;
      // A new grab cancels the return — the hand on the control wins over the spring.
      if (pointerActiveControlId === id) { activeReturns.delete(id); return; }

      const now = (typeof performance !== 'undefined' ? performance.now() : Date.now());
      const step = returnStep(from, rest, now - startedAt, behavior);
      // These setters update the visible handle and emit its matching binding value.
      if (sliderRole) setSliderRoleValue(control, sliderRole, step.value);
      else if (spinnerRole) setSpinnerHandleValue(control, spinnerRole,
        clampRangeHandleValue(behavior, sessionFor(control), spinnerRole, step.value));
      else setRangeValue(control, step.value);
      if (step.done) {
        activeReturns.delete(id);
        raiseComponent(control, 'onSettled', { value: readValue() });
        return;
      }
      requestAnimationFrame(tick);
    };
    // A zero return time snaps: run the first frame now rather than waiting one, so a control
    // configured to snap does not visibly lag by 16ms.
    tick();
    return true;
  }

  function setRangeValue(control, nextValue, extraPatch = {}) {
    if (!isRangeControl(control)) return;
    patchControlSession(getControlId(control), {
      valueOverrideEnabled: true,
      valueOverride: snapRangeValue(getBehavior(control), nextValue),
      valueInputActive: false,
      valueInputBuffer: '',
      ...extraPatch,
    });
  }

  function setSliderRoleValue(control, role = 'current', nextValue = 0, extraPatch = {}) {
    if (!isSliderControl(control)) return;

    const behavior = getBehavior(control);
    const session = sessionFor(control);
    const legal = getSliderLegalRangeForHandle(behavior, session, role);
    const clamped = Math.max(legal.min, Math.min(legal.max, snapSliderValue(behavior, nextValue)));
    const currentRolePatch = role === 'current'
      ? {
          valueOverrideEnabled: true,
          valueOverride: clamped,
        }
      : {
          valueOverrideEnabled: false,
        };
    patchControlSession(getControlId(control), {
      activeHandle: role,
      valueInputRole: role,
      [`${role}ValueOverrideEnabled`]: true,
      [`${role}ValueOverride`]: clamped,
      ...currentRolePatch,
      valueInputActive: false,
      valueInputBuffer: '',
      ...extraPatch,
    });
  }

  function adjustRangeFromKey(control, key) {
    // A display's value field is readonly to the browser, which stops typing and not this: ArrowUp
    // in a Number display's field walked its value up, and a Range display's handles with it.
    if (!isRangeControl(control) || isReadOnly(control)) return;

    const behavior = getBehavior(control);
    if (behavior.keyboardEnabled === false) return;
    if (key.startsWith('Arrow') && behavior.arrowKeyAdjust === false) return;
    if ((key === 'Home' || key === 'End') && behavior.homeEndAdjust === false) return;
    if ((key === 'PageUp' || key === 'PageDown') && behavior.pageKeyAdjust === false) return;
    if (isTwoValueSpinner(control)) {
      const session = sessionFor(control);
      const handle = getRangeActiveHandle(session);
      switch (key) {
        case 'Home':
          setSpinnerHandleValue(control, handle, getRangeMin(behavior), { hover: true, focused: true });
          break;
        case 'End':
          setSpinnerHandleValue(control, handle, getRangeMax(behavior), { hover: true, focused: true });
          break;
        case 'ArrowLeft':
        case 'ArrowDown':
          adjustSpinnerActiveHandle(control, -1);
          break;
        case 'ArrowRight':
        case 'ArrowUp':
          adjustSpinnerActiveHandle(control, 1);
          break;
        case 'PageDown':
          adjustSpinnerActiveHandle(control, -1, 10);
          break;
        case 'PageUp':
          adjustSpinnerActiveHandle(control, 1, 10);
          break;
        default:
          break;
      }
      return;
    }
    if (isSliderControl(control)) {
      const role = currentSliderActiveHandle(control);
      const legal = getSliderLegalRangeForHandle(behavior, sessionFor(control), role);
      let nextValue = currentSliderRoleValue(control, role);

      switch (key) {
        case 'Home':
          nextValue = legal.min;
          break;
        case 'End':
          nextValue = legal.max;
          break;
        case 'ArrowLeft':
        case 'ArrowDown':
          nextValue = snapSliderValue(behavior, nextValue - getSliderStep(behavior));
          break;
        case 'ArrowRight':
        case 'ArrowUp':
          nextValue = snapSliderValue(behavior, nextValue + getSliderStep(behavior));
          break;
        case 'PageDown':
          nextValue = snapSliderValue(behavior, nextValue - getSliderStep(behavior) * 10);
          break;
        case 'PageUp':
          nextValue = snapSliderValue(behavior, nextValue + getSliderStep(behavior) * 10);
          break;
        default:
          return;
      }

      setSliderRoleValue(control, role, nextValue);
      return;
    }

    let nextValue = currentRangeValue(control);

    switch (key) {
      case 'Home':
        nextValue = getRangeMin(behavior);
        break;
      case 'End':
        nextValue = getRangeMax(behavior);
        break;
      case 'ArrowLeft':
      case 'ArrowDown':
        nextValue = adjustRangeValue(behavior, nextValue, -1);
        break;
      case 'ArrowRight':
      case 'ArrowUp':
        nextValue = adjustRangeValue(behavior, nextValue, 1);
        break;
      case 'PageDown':
        nextValue = adjustRangeValue(behavior, nextValue, -1, 10);
        break;
      case 'PageUp':
        nextValue = adjustRangeValue(behavior, nextValue, 1, 10);
        break;
      default:
        return;
    }

    setRangeValue(control, nextValue);
  }

  function handleRangeTextInput(control, key) {
    // The two-value spinner does not yet support inline digit typing (per-handle
    // editing is a follow-up); let those keys fall through for now.
    if (isTwoValueSpinner(control)) return false;

    const controlId = getControlId(control);
    const session = sessionFor(control);
    const currentBuffer = session?.valueInputActive === true ? String(session?.valueInputBuffer ?? '') : '';

    if (key === 'Escape') {
      clearRangeInput(controlId);
      return true;
    }

    if (key === 'Enter') {
      const parsed = isSliderControl(control)
        ? parseSliderInputValue(getBehavior(control), currentBuffer)
        : parseRangeInputValue(getBehavior(control), currentBuffer);
      if (parsed !== null && isSliderControl(control)) {
        setSliderRoleValue(control, currentSliderActiveHandle(control), parsed);
        return true;
      }
      patchControlSession(controlId, {
        valueInputActive: false,
        valueInputBuffer: '',
        ...(parsed === null ? {} : {
          valueOverrideEnabled: true,
          valueOverride: parsed,
        }),
      });
      return true;
    }

    let nextBuffer = currentBuffer;
    if (key === 'Backspace') {
      nextBuffer = currentBuffer.slice(0, -1);
    } else if (key === 'Delete') {
      nextBuffer = '';
    } else if (isRangeTextInputKey(key)) {
      nextBuffer = `${currentBuffer}${key}`;
    } else {
      return false;
    }

    patchControlSession(controlId, {
      valueInputActive: true,
      valueInputBuffer: nextBuffer,
    });
    return true;
  }

  function updateSliderRangeFromPointer(control, event, roleOverride = '') {
    if (!isRangeControl(control)) return;
    if (isSliderControl(control)) {
      const role = String(roleOverride || pointerSliderHandle || currentSliderActiveHandle(control)).trim().toLowerCase();
      setSliderRoleValue(control, role, sliderValueForPoint(control, event), { dragging: true });
      return;
    }

    const rect = pointerActiveElement?.getBoundingClientRect?.();
    if (!rect) return;

    const behavior = getBehavior(control);
    const min = getRangeMin(behavior);
    const max = getRangeMax(behavior);
    const normalized = sliderScrub
      ? (sliderScrub.move(scrubSample(event)) ?? sliderScrub.value)
      : normalizedRangePointerValue(behavior, rect, event.clientX, event.clientY);
    setRangeValue(control, min + ((max - min) * normalized));
  }

  function updateScrubRangeFromPointer(control, event) {
    if (!isRangeControl(control) || !rangeScrub) return;
    const next = rangeScrub.move(scrubSample(event));
    if (next === null) return;
    setRangeValue(control, next, { dragging: true });
  }

  function maybeStartRangeDrag(control, event) {
    if (!isRangeControl(control) || draggingRange) return false;

    const behavior = getBehavior(control);
    // The two-value spinner uses click-to-select + steppers, not single-value
    // scrub, so a drag must not corrupt one shared value.
    if (isTwoValueSpinner(control)) return false;
    if (behavior?.dragEnabled !== true || isSliderRangeBehavior(behavior)) return false;

    const dx = Math.abs(event.clientX - pointerDownPoint.x);
    const dy = Math.abs(event.clientY - pointerDownPoint.y);
    if (Math.max(dx, dy) < 5) return false;

    draggingRange = true;
    // Anchor at the pointer-down point, not the threshold crossing, so the
    // first fed move spans the whole distance travelled — same feel as before.
    rangeScrub = createRangeScrub(behavior, pointerStartValue, getMouse(control));
    rangeScrub.begin({ x: pointerDownPoint.x, y: pointerDownPoint.y });
    patchControlSession(getControlId(control), { dragging: true });
    return true;
  }

  // --- Gestures with no duration (utils/gestureEvents.js) ---------------------------------------
  // A click, a long press and a flick on a control play its Events-row animations (the States tab's,
  // docs/design/animation-designer.md), and a long press and a flick raise 'onLongPress' and
  // 'onFlick' for scripts, beside onClick and onDoubleClick. A gesture the control already uses is
  // shared, never taken: a knob dragged and let go fast still turned, and was also flicked.
  let stopGesture = () => {};
  onDestroy(() => stopGesture());

  function beginGesture(control, event) {
    stopGesture();
    const id = getControlId(control);
    stopGesture = watchGesture(control, event, {
      scale: scale || 1,
      onLongPress: (payload) => dispatchInteraction(id, 'onLongPress', payload),
      onFlick: (payload) => dispatchInteraction(id, 'onFlick', payload),
      onGesture: (eventId) => sceneGesture(control, eventId),
      onDrag: sceneRun?.listens('drag', id) ? dragForScenes(control, id) : null,
    });
  }

  // Control-local coordinates (logical px) for a pointer/wheel event — the payload for interaction scripts.
  function controlLocalPoint(event) {
    const rect = event?.currentTarget?.getBoundingClientRect?.() ?? pointerActiveElement?.getBoundingClientRect?.();
    if (!rect) return { x: 0, y: 0 };
    const s = scale || 1;
    return { x: Math.round((event.clientX - rect.left) / s), y: Math.round((event.clientY - rect.top) / s) };
  }

  /**
   * The wheel on one control. Returns whether the control used it: took it as a value, a scroll or an
   * edit, or has a script, an animation or a scene that hears it. One that did not used nothing, and
   * `wheelThrough` hands the wheel on to the control under it.
   */
  function handleRangeWheel(control, event) {
    // A display does not scroll to a new value. The script dispatch below is skipped with it: a
    // read-only control that still fired onWheel would let a script do what the wheel may not.
    if (isReadOnly(control)) return false;
    if (isDisabled(control)) return false;
    if (control?._children?.Core?.controlType === 'ScrollArea') {
      event.preventDefault(); event.stopPropagation();
      const t = control._children.Transform;
      const cfg = control._children.ScrollArea;
      const offset = sessionFor(control)?.scrollOffset ?? { x: cfg.scrollX ?? 0, y: cfg.scrollY ?? 0 };
      const horizontal = cfg.direction === 'horizontal';
      const next = scrollByWheel(offset, {
        x: horizontal ? (event.deltaX || event.deltaY) : event.deltaX,
        y: horizontal ? 0 : event.deltaY,
      }, t.width, t.height, control);
      patchControlSession(getControlId(control), { scrollOffset: next });
      emitDeviceBindingsForPatch(control, { scrollX: next.x, scrollY: next.y });
      return true;
    }
    // Fire onWheel for ANY control (before the range-only built-in below returns), so a script can
    // react to the wheel even on non-range controls. delta = +1 up / -1 down; raw deltas included.
    const wheelId = getControlId(control);
    const wheelGesture = event.deltaY < 0 ? 'wheelUp' : 'wheelDown';
    const heard = scriptsHearOn('onWheel', wheelId);
    dispatchInteraction(wheelId, 'onWheel', {
      ...controlLocalPoint(event),
      delta: event.deltaY < 0 ? 1 : -1,
      deltaX: event.deltaX,
      deltaY: event.deltaY,
    });
    const played = playGesture(control, wheelGesture).length > 0;
    const awaited = !!sceneRun?.waits({ type: 'event', controlId: wheelId, event: wheelGesture });
    sceneGesture(control, wheelGesture);
    // A scene the wheel drives on this control takes the wheel there, so the page does not scroll
    // under it; the value still turns only where the control's own Wheel switch says.
    const driven = sceneInput(control, 'wheel', { notches: event.deltaY < 0 ? 1 : -1 }, controlLocalPoint(event));
    if (driven) event.preventDefault();
    const used = heard || played || awaited || driven;
    // Hardware style: while an LCD edit zone is active, the wheel acts as a data
    // knob — cycling the char under the caret (text) or the option (choice).
    if (lcdEdit.active && lcdEdit.id === getControlId(control)) {
      event.preventDefault();
      const dir = event.deltaY < 0 ? 1 : -1;
      if (lcdEdit.kind === 'choice') lcdCycleChoice(control, lcdEdit.sourceId, dir);
      else lcdApplyEdit(control, 'cycle', dir);
      return true;
    }
    // Listbox: wheel scrolls the row viewport (one row per notch).
    if (isListboxControl(control)) {
      control = lbControl(control); // cascading: scroll only the visible rows
      stopListboxMomentum();
      const rect = event.currentTarget?.getBoundingClientRect?.();
      const viewH = numberOr(control?._children?.Transform?.height, rect ? rect.height / (scale || 1) : 0);
      const max = listboxMaxScroll(control, viewH, lbFilter(control));
      if (max <= 0) return used;
      event.preventDefault();
      event.stopPropagation();
      const cur = numberOr(sessionFor(control)?.listboxScrollTop, 0);
      // Smooth = pixel scroll (raw wheel delta); line = one row-stride per notch.
      const smooth = String(listboxConfig(control).scrollMode) === 'smooth';
      const step = smooth
        ? Math.max(-80, Math.min(80, event.deltaY))
        : listboxRowStride(control) * (event.deltaY > 0 ? 1 : -1);
      const next = Math.max(0, Math.min(max, cur + step));
      if (next !== cur) patchControlSession(getControlId(control), { listboxScrollTop: next });
      return true;
    }
    if (isCustomComponent(control)) {
      if (isDisabled(control)) return used;
      // A component carrying panel knobs (Create Component from Selection) wheels the way those
      // knobs did on the panel: only the knob under the pointer, only if it took the wheel, one step
      // a notch. Over its artwork, nothing — the panel's plate never moved a knob.
      if (hasSliderControlParts(control)) {
        const rect = event?.currentTarget?.getBoundingClientRect?.();
        const resolvedPreview = resolvedPreviewFor(control);
        const hit = resolveCustomHitZoneAtPoint(resolvedPreview?.control ?? control, rect, event.clientX, event.clientY, sessionFor(control)?.customValues ?? {});
        const knob = hit ? sliderControlForZone(control, hit.zone) : null;
        const channel = knob ? getCustomValueChannels(control)?.[knob.channelName] : null;
        if (!knob || !channel) return used;
        const values = customSessionValues(control);
        const next = sliderControlWheelValue(knob.snapshot, values?.[knob.channelName] ?? channel.defaultValue, event.deltaY < 0 ? 1 : -1);
        if (next == null) return used;
        event.preventDefault();
        event.stopPropagation();
        patchControlSession(getControlId(control), {
          customValues: { ...values, [knob.channelName]: next },
          drivenCustomChannel: knob.channelName,
          ...sliderControlFocusZonePatch(sessionFor(control), hit.name),
          focused: true,
          hover: true,
        });
        return true;
      }
      // Wheel off (the default): the wheel is the page's, and scrolls it.
      if (!behaviorTakesInput(customMainBehaviorModule(control), 'wheel')) return used;
      event.preventDefault();
      event.stopPropagation();
      const baseDirection = event.deltaY < 0 ? 1 : -1;
      adjustCustomMainValue(control, baseDirection * (isCustomMouseDirectionReversed(customMainBehaviorModule(control)) ? -1 : 1));
      return true;
    }

    const behavior = getBehavior(control);
    if (!isRangeControl(control) || behavior?.wheelEnabled !== true) return used;

    event.preventDefault();
    event.stopPropagation();
    const direction = resolveMouseDirection(behavior, event.deltaY < 0 ? 1 : -1);
    if (isTwoValueSpinner(control)) {
      adjustSpinnerActiveHandle(control, direction);
      return true;
    }
    if (isSliderControl(control)) {
      const role = currentSliderActiveHandle(control);
      setSliderRoleValue(control, role, currentSliderRoleValue(control, role) + (direction * getSliderStep(behavior)), {
        hover: true,
        focused: true,
      });
      return true;
    }

    setRangeValue(control, adjustRangeValue(behavior, currentRangeValue(control), direction), {
      hover: true,
      focused: true,
    });
    return true;
  }

  /**
   * The wheel as it lands on a control's element: that control first, then, where it used nothing of
   * it, each control under the pointer in turn, down to the first that does. A control that does not
   * use the wheel no longer hides what is under it from it: the Deep Zoom's knob over the space it
   * dives through, with its own Wheel off, lets the wheel through to the dive.
   *
   * Only the control the wheel landed on walks the stack: the same event reaches the controls it sits
   * in as it bubbles, and they are in the stack already, in their place. One taken from the stack and
   * used stops the event there, so a container it sits in does not take it again.
   */
  function wheelThrough(control, event) {
    if (handleRangeWheel(control, event)) return;
    const landed = event.currentTarget;
    if (!landed || landed.closest?.('[data-control-id]') !== landed) return;
    if (event.target?.closest?.('[data-control-id]') !== landed) return;
    if (typeof document === 'undefined' || !surfaceRef) return;
    const stack = document.elementsFromPoint?.(event.clientX, event.clientY) ?? [];
    let below = false;
    for (const element of stack) {
      if (element === landed) { below = true; continue; }
      if (!below || !surfaceRef.contains(element)) continue;
      const id = element.getAttribute?.('data-control-id');
      if (!id || landed.contains(element)) continue;
      const under = controlById(id);
      if (!under) continue;
      const handed = {
        clientX: event.clientX,
        clientY: event.clientY,
        deltaX: event.deltaX,
        deltaY: event.deltaY,
        deltaMode: event.deltaMode,
        currentTarget: element,
        target: element,
        preventDefault: () => event.preventDefault(),
        stopPropagation: () => event.stopPropagation(),
      };
      if (handleRangeWheel(under, handed)) {
        event.stopPropagation();
        return;
      }
    }
  }

  function handleRangePointerClick(control, event) {
    const rect = pointerActiveElement?.getBoundingClientRect?.();
    if (!rect) return;

    if (isTwoValueSpinner(control)) {
      const zone = resolveSpinnerZone(rect, event.clientX);
      if (zone !== pointerDownZone) return;
      if (zone === 'low') {
        setSpinnerActiveHandle(control, 'start');
      } else if (zone === 'high') {
        setSpinnerActiveHandle(control, 'end');
      } else if (zone === 'decrement') {
        adjustSpinnerActiveHandle(control, -1);
      } else if (zone === 'increment') {
        adjustSpinnerActiveHandle(control, 1);
      }
      return;
    }

    const zone = resolveRangeZone(getBehavior(control), rect, event.clientX, event.clientY, resolvedPreviewFor(control)?.control);
    if (zone !== pointerDownZone) return;
    if (zone === 'decrement') {
      setRangeValue(control, adjustRangeValue(getBehavior(control), currentRangeValue(control), -1));
    } else if (zone === 'increment') {
      setRangeValue(control, adjustRangeValue(getBehavior(control), currentRangeValue(control), 1));
    }
  }

  function removeWindowListeners() {
    scrollDrag = null;
    // Server-rendered, onDestroy still runs when the render closes and there is no window to detach
    // from — which made this component impossible to render in a test at all.
    if (typeof window === 'undefined') return;
    window.removeEventListener('pointermove', handleWindowPointerMove);
    window.removeEventListener('pointerup', handleWindowPointerUp);
    window.removeEventListener('pointercancel', handleKeyboardCancel);
    window.removeEventListener('blur', handlePressLost);
    document.removeEventListener('visibilitychange', handlePressLost);
    rangeScrub?.end();
    rangeScrub = null;
    sliderScrub?.end();
    sliderScrub = null;
  }

  onDestroy(() => {
    removeWindowListeners();
    for (const id of activeReturns.keys()) cancelReturn(id);
    stopListboxMomentum();
    timedButtonPreview.destroy();
    momentaryButtonPreview.destroy();
    customButtonFiring.destroy();
    for (const timer of oneShotTimers.values()) clearTimeout(timer);
    oneShotTimers.clear();
  });

  $effect(() => {
    // The WHOLE tree, not orderedControls: this asks "does the control I am tracking still exist?",
    // and a control inside a Group is never in the top-level list. So the answer was always no for
    // a nested control, and the moment this effect re-ran mid-press it concluded the pressed pad
    // had gone, dropped the pointer state and removed the window listeners — after which the
    // release was never handled at all. It survived because the effect only re-runs when something
    // changes: a plain nested button held for a second was fine, while one whose own handler kept
    // writing (a roll firing notes on a timer) tore its own listeners off mid-gesture.
    const activeControlIds = [...controlsById.keys()];
    for (const id of activeReturns.keys()) {
      if (!controlsById.has(id)) cancelReturn(id);
    }
    for (const id of Object.keys(pianoHeld)) {
      if (!controlsById.has(id)) releaseKeyboardNotes(id);
    }
    timedButtonPreview.syncKeys(activeControlIds);
    momentaryButtonPreview.syncKeys(activeControlIds);
    customButtonFiring.syncKeys((key) => controlsById.has(key.split('::')[0]));
    for (const [id, timer] of oneShotTimers) {
      if (!controlsById.has(id)) { clearTimeout(timer); oneShotTimers.delete(id); }
    }
    for (const [id, timer] of panicFlashTimers) {
      if (!controlsById.has(id)) { clearTimeout(timer); panicFlashTimers.delete(id); }
    }

    if (pointerActiveControlId && !controlsById.has(pointerActiveControlId)) {
      momentaryButtonPreview.cancel(pointerActiveControlId);
      pointerActiveControlId = '';
      pointerActiveElement = null;
      draggingRange = false;
      pointerDownZone = '';
      pointerSliderHandle = '';
      pointerCustomHitZone = null;
      pointerCustomStartValues = {};
      pointerCustomDragState = null;
      removeWindowListeners();
    }

    for (const control of orderedControls) {
      const controlId = getControlId(control);
      if (!controlId) continue;
      timedButtonPreview.syncSession(controlId, sessionFor(control));
    }
  });

  function handlePointerEnter(control) {
    if (isDisabled(control)) return;
    const controlId = getControlId(control);
    inspectPreviewControl(controlId);
    patchControlSession(controlId, { hover: true });
  }

  function handlePointerMove(control, event) {
    sceneInput(control, 'pointer', pointerFraction(event), controlLocalPoint(event));
    if (isChoiceGroupBehavior(getBehavior(control)) && !isDisabled(control)) {
      const at = controlLocalPoint(event);
      const key = choiceKeyAtPoint(event.currentTarget, at.x, at.y);
      if (key !== String(sessionFor(control)?.choiceHover ?? '')) patchControlSession(getControlId(control), { choiceHover: key, inputModality: 'pointer' });
    }
    // onPointerMove: throttled (~30fps) hover-move over a control, control-local coords. Fires for any
    // control; the built-in custom-hit-zone hover tracking below still only runs for custom components.
    const moveAt = (typeof performance !== 'undefined' ? performance.now() : Date.now());
    if (moveAt - lastPointerMoveDispatchAt > 33) {
      lastPointerMoveDispatchAt = moveAt;
      dispatchInteraction(getControlId(control), 'onPointerMove', controlLocalPoint(event));
    }
    // Listbox drag-scroll while the pointer is held down on it.
    if (listboxDrag && listboxDrag.id === getControlId(control)) {
      const dy = (event.clientY - listboxDrag.startY) / (scale || 1);
      if (Math.abs(dy) > 4) listboxDrag.moved = true;
      const max = listboxMaxScroll(lbControl(control), listboxViewport(control), lbFilter(control));
      const next = Math.max(0, Math.min(max, listboxDrag.startScroll - dy));
      const now = performance.now();
      listboxDrag.velocity = (next - listboxDrag.lastScroll) / Math.max(8, now - listboxDrag.lastAt);
      listboxDrag.lastAt = now;
      listboxDrag.lastScroll = next;
      patchControlSession(getControlId(control), { listboxScrollTop: next });
      return;
    }
    // Phrase Sequencer: paint cells as the pointer crosses them.
    if (phrasePaint && phrasePaint.id === getControlId(control)) {
      movePhrasePaint(control, controlLocalPoint(event));
      return;
    }
    // Step Sequencer: paint steps as the pointer crosses them.
    if (seqPaint && seqPaint.id === getControlId(control)) {
      moveSeqPaint(control, controlLocalPoint(event));
      return;
    }
    // Zone Splitter: drag a split point along the keyboard.
    if (splitEdgeDrag && splitEdgeDrag.id === getControlId(control)) {
      moveSplitDrag(control, controlLocalPoint(event));
      return;
    }
    // XY pad: the pointer over its pad, for Grow under hand (drawn only; never sent).
    if (isJoystickControl(control) && !joyDrag && joystickConfig(control).growHand === true) {
      const geom = joyGeomFor(control);
      const at = controlLocalPoint(event);
      const over = at.x >= geom.x0 && at.x <= geom.x0 + geom.w && at.y >= geom.y0 && at.y <= geom.y0 + geom.h;
      if (over !== (sessionFor(control)?.joyHover === true)) updatePanelPreviewSession(getControlId(control), { joyHover: over });
    }
    // Curve display: the dot under the pointer, for Grow under hand (drawn only; never sent).
    if (isCurveControl(control) && !curveDragState && curveConfig(control).growHand === true && curveConfig(control).editable !== false) {
      const over = curveDotAt(control, controlLocalPoint(event));
      if (over !== (sessionFor(control)?.curveHover ?? -1)) updatePanelPreviewSession(getControlId(control), { curveHover: over });
    }
    // Envelope: the point under the pointer, for Grow under hand (drawn only; never sent).
    if (isEnvelopeControl(control) && !envDrag && envelopeConfig(control).growHand === true) {
      const geom = envGeomFor(control);
      const at = controlLocalPoint(event);
      const hit = envHitNode(envWorkingPoints(control), geom, at.x, at.y, Math.max(8, numberOr(envelopeConfig(control).nodeRadius, 4) + 6));
      if (hit !== Number(sessionFor(control)?.envHover ?? -1)) updatePanelPreviewSession(getControlId(control), { envHover: hit });
    }
    // Envelope: drag the grabbed node (constrained + snapped), live into session.
    if (envDrag && envDrag.id === getControlId(control)) {
      const geom = envGeomFor(control);
      const local = controlLocalPoint(event);
      if (envDrag.stage) {
        const dx = local.x - envDrag.startPoint.x, dy = local.y - envDrag.startPoint.y;
        if (envDrag.stage === 'sustain') {
          patchControlSession(getControlId(control), { envHold: linkedEnvelopeHold(envDrag.startHold + dx / geom.w * (event.shiftKey ? .1 : 1)) });
          return;
        }
        const stages = envDrag.levelSourceId ? ['decay','sustain'] : [envDrag.stage];
        for (const stage of stages) {
          const next = linkedEnvelopeDragValue(control, stage, envDrag.startValues[stage], dx, dy, geom, event.shiftKey);
          if (next !== linkedEnvValues(control)[stage] && setLinkedEnvStage(control, stage, next, true)) {
            envDrag.changed = true; envDrag.changedStages.add(stage);
          }
        }
        return;
      }
      const points = envWorkingPoints(control);
      const norm = envSnap(control, envFromPx(local.x, local.y, geom));
      const next = envDragNode(points, envDrag.index, norm.x, norm.y, { lockEndsX: true, lockYIndices: envLockY(control, points) });
      patchControlSession(getControlId(control), { envPoints: next, envActiveIndex: envDrag.index });
      emitControlPortFanout(envControlWith(control, next), 'continuous'); // fan-out live
      return;
    }
    // Mod Matrix: knob-drag the grabbed cell (up = more), live into session.
    if (matrixDrag && matrixDrag.id === getControlId(control)) {
      const geom = matrixGeomFor(control);
      const local = controlLocalPoint(event);
      const amount = matrixAmountFromDrag(matrixDrag.startAmount, local.y - matrixDrag.startY, geom.cellH, control);
      const next = matrixSetAmount(matrixControlWith(control, matrixWorkingAmounts(control)), matrixDrag.r, matrixDrag.c, amount);
      patchControlSession(getControlId(control), { matrixAmounts: next, matrixActiveCell: { r: matrixDrag.r, c: matrixDrag.c } });
      emitControlPortFanout(matrixControlWith(control, next), 'continuous'); // fan-out live
      return;
    }
    // Curve Display: the dot follows the pointer from where it was taken hold of.
    if (curveDragState && curveDragState.id === getControlId(control)) {
      moveCurveDrag(control, controlLocalPoint(event), event.shiftKey);
      return;
    }
    // Vector Joystick: move the puck to the pointer (absolute), live into session.
    if (joyDrag && joyDrag.id === getControlId(control)) {
      const local = controlLocalPoint(event);
      const pos = joyFromPx(local.x, local.y, joyGeomFor(control));
      patchControlSession(getControlId(control), { joyPos: pos, joyTrail: joyTrailNext(control, pos) });
      emitControlPortFanout(joyControlWith(control, pos), 'continuous');
      return;
    }
    // Crossfader: move the handle to the pointer (absolute + detent), live.
    if (xfadeDrag && xfadeDrag.id === getControlId(control)) {
      const local = controlLocalPoint(event);
      const mix = crossfaderDetent(crossfaderMixFromPx(local.x, local.y, xfadeGeomFor(control)), crossfaderConfig(control).detent);
      patchControlSession(getControlId(control), { xfadeMix: mix });
      emitControlPortFanout(xfadeControlWith(control, mix), 'continuous');
      return;
    }
    // Ribbon: track the finger along the strip (absolute), live.
    if (ribbonDrag && ribbonDrag.id === getControlId(control)) {
      const local = controlLocalPoint(event);
      const value = ribbonSnap(ribbonValueFromPx(local.x, local.y, ribGeomFor(control), ribbonVertical(control)), control);
      patchControlSession(getControlId(control), { ribbonValue: value, ribbonTouch: true });
      emitControlPortFanout(ribControlWith(control, value, true), 'continuous');
      return;
    }
    // Macro: vertical knob drag (up = more) → fan out all assignments live.
    if (macroDrag && macroDrag.id === getControlId(control)) {
      const local = controlLocalPoint(event);
      const value = Math.max(0, Math.min(1, macroDrag.startValue - (local.y - macroDrag.startY) / 150));
      patchControlSession(getControlId(control), { macroValue: value, dragging: true });
      emitControlPortFanout(macroControlWith(control, value), 'continuous');
      return;
    }
    // Orbit: drag a satellite to a new radius/angle → fan out all nodes live.
    if (orbitDrag && orbitDrag.id === getControlId(control)) {
      moveOrbitDrag(control, controlLocalPoint(event));
      return;
    }
    // Looper: paint the gesture into the recording lane.
    if (looperRec && looperRec.id === getControlId(control)) {
      moveLooperRec(control, controlLocalPoint(event));
      return;
    }
    // Router: reshape the transfer curve by dragging a node.
    if (routerDrag && routerDrag.id === getControlId(control)) {
      moveRouterDrag(control, controlLocalPoint(event));
      return;
    }
    // Timbre Space: move the blend puck or reposition an anchor.
    if (timbreDrag && timbreDrag.id === getControlId(control)) {
      moveTimbreDrag(control, controlLocalPoint(event));
      return;
    }
    // Turing: paint step bars as you drag across them.
    if (turingDrag && turingDrag.id === getControlId(control)) {
      paintTuringStep(control, controlLocalPoint(event));
      return;
    }
    // Kinetic: drag the ball (deriving a throw velocity).
    if (kineticDrag && kineticDrag.id === getControlId(control)) {
      moveKineticDrag(control, controlLocalPoint(event));
      return;
    }
    // Constellation: move the probe or reposition a preset star.
    if (constDrag && constDrag.id === getControlId(control)) {
      moveConstDrag(control, controlLocalPoint(event));
      return;
    }
    // Constraint: drag a member bar, re-running the solver.
    if (constraintDrag && constraintDrag.id === getControlId(control)) {
      solveConstraintFrom(control, controlLocalPoint(event));
      return;
    }
    // Chord Pad: slide across pads to play them legato.
    if (chordPress && chordPress.id === getControlId(control)) {
      moveChordPress(control, controlLocalPoint(event));
      return;
    }
    // Ribbon Keyboard: slide along the strip to change pitch.
    if (ribbonPress && ribbonPress.id === getControlId(control)) {
      moveRibbonPress(control, controlLocalPoint(event));
      return;
    }
    // Drum Pads: roll across the grid to strike each pad you cross.
    if (drumPress && drumPress.id === getControlId(control)) {
      moveDrumPress(control, controlLocalPoint(event));
      return;
    }
    // Listbox per-row hover: track the row under the pointer so the renderer can
    // highlight / animate it. Runs whether or not the pointer is held.
    if (isListboxControl(control) && !isDisabled(control)) {
      if (listboxConfig(control).hoverHighlight !== false) {
        const rect = event?.currentTarget?.getBoundingClientRect?.();
        if (rect) {
          control = lbControl(control); // cascading: hit-test only the visible rows
          const transformSection = control?._children?.Transform ?? null;
          const localY = ((event.clientY - rect.top) / Math.max(rect.height, 1)) * (transformSection?.height ?? rect.height);
          const scrollTop = numberOr(sessionFor(control)?.listboxScrollTop, 0);
          const filter = lbFilter(control);
          const idx = listboxRowIndexAtPoint(control, localY, scrollTop, filter);
          const row = idx >= 0 ? listboxRows(control, filter)[idx] : undefined;
          const hoverIdx = isSelectableRow(row) ? idx : -1;
          if ((sessionFor(control)?.listboxHoverIndex ?? -1) !== hoverIdx) {
            patchControlSession(getControlId(control), { listboxHoverIndex: hoverIdx });
          }
        }
      }
      return;
    }
    if (isDisabled(control) || pointerActiveControlId) return;
    if (!isCustomComponent(control)) return;
    const controlId = getControlId(control);
    const rect = event?.currentTarget?.getBoundingClientRect?.();
    const resolvedPreview = resolvedPreviewFor(control);
    const hoveredHitZone = resolveCustomHitZoneAtPoint(resolvedPreview?.control ?? control, rect, event.clientX, event.clientY, sessionFor(control)?.customValues ?? {})
      ?? customHitZoneFromEventTarget(resolvedPreview?.control ?? control, event)
      ?? customHitZoneFromEventTarget(control, event);
    const hoveredName = hoveredHitZone?.name ?? '';
    if ((sessionFor(control)?.hoveredCustomHitZone ?? '') === hoveredName) return;
    patchControlSession(controlId, {
      hover: true,
      hoveredCustomBehavior: hoveredHitZone?.zone?.targetBehavior ?? '',
      hoveredCustomHitZone: hoveredName,
    });
  }

  function handlePointerLeave(control) {
    sceneInput(control, 'pointer', { x: 0, y: 0, inside: false });
    if (isDisabled(control)) return;
    const controlId = getControlId(control);
    // An envelope's point under the pointer (Grow under hand) is no longer under it.
    if (isEnvelopeControl(control) && Number(sessionFor(control)?.envHover ?? -1) >= 0) updatePanelPreviewSession(controlId, { envHover: -1 });
    // A curve display's dot is no longer under the pointer.
    if (isCurveControl(control) && Number(sessionFor(control)?.curveHover ?? -1) >= 0) updatePanelPreviewSession(controlId, { curveHover: -1 });
    // An XY pad's pointer is no longer over it.
    if (isJoystickControl(control) && sessionFor(control)?.joyHover === true) updatePanelPreviewSession(controlId, { joyHover: false });
    // Drop any listbox hover-row highlight when the pointer leaves.
    if (isListboxControl(control) && (sessionFor(control)?.listboxHoverIndex ?? -1) !== -1) {
      patchControlSession(controlId, { listboxHoverIndex: -1 });
    }
    if (isChoiceGroupBehavior(getBehavior(control)) && sessionFor(control)?.choiceHover) {
      patchControlSession(controlId, { choiceHover: '' });
    }
    if (pointerActiveControlId === controlId) {
      patchControlSession(controlId, {
        hover: false,
        hoveredCustomBehavior: '',
        hoveredCustomHitZone: '',
      });
      return;
    }

    patchControlSession(controlId, {
      hover: false,
      pressed: false,
      dragging: false,
      hoveredCustomBehavior: '',
      hoveredCustomHitZone: '',
    });
  }

  function resetRangeOnDoubleClick(control, event) {
    const id = getControlId(control);
    if (isCustomComponent(control)) {
      const rect = event.currentTarget?.getBoundingClientRect?.();
      const hit = resolveCustomHitZoneAtPoint(resolvedPreviewFor(control)?.control ?? control,
        rect, event.clientX, event.clientY, customSessionValues(control));
      const knob = hit ? sliderControlForZone(control, hit.zone) : null;
      if (knob) {
        // A panel knob carried by the component resets as it did on the panel.
        const value = sliderControlResetValue(knob.snapshot);
        if (value == null || !getCustomValueChannels(control)?.[knob.channelName]) return false;
        patchControlSession(id, { customValues: { [knob.channelName]: value }, drivenCustomChannel: knob.channelName, dragging: false, pressed: false });
        lcdActiveAt[id] = Date.now(); lcdActiveId = id; rememberParameter(id);
        inspectPreviewControl(id);
        return true;
      }
      const behavior = getCustomBehaviors(control)[hit?.zone?.targetBehavior];
      if (!['slider', 'knob', 'dial', 'ring'].includes(String(behavior?.role ?? behavior?.type).toLowerCase())) return false;
      const channelName = hit?.zone?.targetValueChannel ?? behavior.valueChannel;
      const channel = getCustomValueChannels(control)[channelName];
      if (!channel || !['float', 'int'].includes(channel.type)) return false;
      const meta = control._children.Designer?.lcdReadout ?? {};
      const value = snapCustomChannelValue(channel, rangeResetValue(channel,
        !meta.channel || meta.channel === channelName ? meta : {}));
      patchControlSession(id, { customValues: { [channelName]: value },
        valueOverrideEnabled: true, valueOverride: value, dragging: false, pressed: false });
    } else if (isRangeControl(control) && !isTwoValueSpinner(control)) {
      const behavior = getBehavior(control);
      // A control that springs back on release has nowhere to be reset TO: release already takes
      // it to rest. So a quick second press is what it looks like — the hand grabbing it again,
      // mid-glide — and falls through to an ordinary grab, which stops the spring (startValueReturn).
      // Resetting here instead left the spring running, which overwrote the reset and slid on.
      if (restValueFor(behavior) !== null) return false;
      const role = isSliderControl(control) ? currentSliderActiveHandle(control) : 'current';
      const defaultValue = role === 'start' ? behavior.defaultStartValue
        : role === 'end' ? behavior.defaultEndValue : behavior.defaultCurrentValue ?? behavior.defaultValue;
      const value = rangeResetValue({ ...behavior, defaultValue }, control._children.Designer?.lcdReadout);
      if (isSliderControl(control)) setSliderRoleValue(control, role, value, { dragging: false, pressed: false });
      else patchControlSession(id, { valueOverrideEnabled: true,
        valueOverride: snapRangeValue(behavior, value), dragging: false, pressed: false });
    } else return false;
    lcdActiveAt[id] = Date.now(); lcdActiveId = id; rememberParameter(id);
    inspectPreviewControl(id);
    return true;
  }

  function handlePointerDown(control, event) {
    if (event.button !== 0) return;
    if (isDisabled(control)) return;
    // Before the double-tap bookkeeping, or a display would still register clicks it never acts on.
    if (isReadOnly(control)) return;

    // Double-click: two presses on the same control within 350ms (CanvasControl has no native dblclick).
    // Timed by when each press HAPPENED (the event's own timestamp), not when it was handled: with a
    // panel's scripts busy on the main thread, two quick presses on a stepper were handled more than
    // 350ms apart and counted as two steps instead of a reset.
    const downId = getControlId(control);
    const downAt = Number.isFinite(event?.timeStamp) && event.timeStamp > 0 ? event.timeStamp
      : (typeof performance !== 'undefined' ? performance.now() : Date.now());
    const isDoubleTap = downId === lastPointerDownId && (downAt - lastPointerDownAt) < 350;
    beginGesture(control, event);
    if (isDoubleTap) {
      dispatchInteraction(downId, 'onDoubleClick', controlLocalPoint(event));
      playGesture(control, 'doubleClick');
      sceneGesture(control, 'doubleClick');
      if (!lastPointerMoved && Math.hypot(event.clientX - lastPointerDownPosition.x,
        event.clientY - lastPointerDownPosition.y) <= 5 && resetRangeOnDoubleClick(control, event)) {
        event.preventDefault(); event.stopPropagation();
        event.currentTarget?.focus?.({ preventScroll: true });
        lastPointerDownId = ''; lastPointerDownAt = 0;
        // A reset is the hand's decision; no spring still gliding from an earlier release may undo it.
        cancelReturn(downId);
        // Do not start another drag: its release would overwrite the reset.
        return;
      }
    }
    listboxDoubleTap = isDoubleTap && isListboxControl(control);
    lastPointerDownId = downId;
    lastPointerDownAt = downAt;
    lastPointerDownPosition = { x: event.clientX, y: event.clientY };
    lastPointerMoved = false;
    const pointerDownLocal = controlLocalPoint(event);

    if (control?._children?.Core?.controlType === 'TabContainer') {
      const t = control._children.Transform;
      const sections = sessionFor(control)?.sectionValues ?? {};
      const liveControl = applySectionValues(control, sections);
      const index = tabAtPoint(tabGeometry(t.width, t.height, liveControl), pointerDownLocal.x, pointerDownLocal.y, tabPages(liveControl).length);
      if (index !== null) {
        event.preventDefault(); event.stopPropagation();
        patchControlSession(downId, { sectionValues: { ...sections, TabContainer: { ...sections.TabContainer, pageIndex: index } } });
        emitDeviceBindingsForPatch(control, { pageIndex: index });
        return;
      }
    }

    event.preventDefault();
    event.stopPropagation();
    event.currentTarget?.setPointerCapture?.(event.pointerId);
    // preventScroll, and it is not cosmetic. Focusing an element the browser considers less than
    // fully visible makes it scroll that element into view — here, on pointer-DOWN, which moves the
    // control out from under the finger in the middle of the gesture that just started. Everything
    // that positions absolutely from the pointer then lands short by however far it scrolled: an
    // Orbit satellite dropped due east of its hub committed an angle thirteen degrees below east,
    // because the surface had scrolled 22px between the press and the release. Measured; with the
    // scroll suppressed the same drag commits 0.00°, and the error tracks the scroll exactly.
    //
    // Only the POINTER path takes this. The keyboard handlers below focus deliberately, and
    // scrolling a control into view is the right thing when you arrived by Tab rather than by
    // pointing at something already on screen.
    pointerFocus(control, event.currentTarget);
    lastInputMode = 'pointer';
    keyboardFocusControlId = '';
    pointerActiveControlId = getControlId(control);
    // Arm listbox drag-scroll (a moved drag suppresses the row select on release).
    stopListboxMomentum();
    listboxDrag = (isListboxControl(control) && listboxConfig(control).dragScroll === true)
      ? { id: getControlId(control), startY: event.clientY, startScroll: numberOr(sessionFor(control)?.listboxScrollTop, 0), moved: false,
          lastScroll: numberOr(sessionFor(control)?.listboxScrollTop, 0), lastAt: performance.now(), velocity: 0 }
      : null;
    // Envelope: grab the node under the cursor (or add/remove on double-click).
    handleEnvelopePointerDown(control, pointerDownLocal, isDoubleTap);
    // Mod Matrix: grab the cell under the cursor for a knob drag.
    handleMatrixPointerDown(control, pointerDownLocal);
    // Vector Joystick: jump the puck to the click point + start dragging.
    handleJoystickPointerDown(control, pointerDownLocal);
    // Curve Display: take hold of the dot.
    handleCurvePointerDown(control, pointerDownLocal);
    // Crossfader: jump the handle to the click point + start dragging.
    handleCrossfaderPointerDown(control, pointerDownLocal);
    // Numpad: press a key. Digits build a pending entry; only Enter commits a value.
    handleNumpadPointerDown(control, pointerDownLocal);
    // Ribbon: absolute touch — jump the value to the finger + start tracking.
    handleRibbonPointerDown(control, pointerDownLocal);
    // Macro: grab the knob for a vertical drag.
    handleMacroPointerDown(control, pointerDownLocal);
    // Orbit: grab the satellite under the cursor for a radius/angle drag.
    handleOrbitPointerDown(control, pointerDownLocal);
    // Looper: press inside a lane to record a gesture.
    handleLooperPointerDown(control, pointerDownLocal);
    // Router: grab a transfer-curve node to reshape the response.
    handleRouterPointerDown(control, pointerDownLocal);
    // Timbre Space: grab an anchor, or jump + drag the blend puck.
    handleTimbrePointerDown(control, pointerDownLocal);
    // Turing: paint a step bar's value.
    handleTuringPointerDown(control, pointerDownLocal);
    // Kinetic: grab the ball to fling it.
    handleKineticPointerDown(control, pointerDownLocal);
    // Constellation: grab a preset star, or jump + drag the probe.
    handleConstellationPointerDown(control, pointerDownLocal);
    // Constraint: grab a member bar; the rule moves the others.
    handleConstraintPointerDown(control, pointerDownLocal);
    // Chord Pad: press a pad to sound its notes.
    handleChordPadPointerDown(control, pointerDownLocal);
    // Arp: click a step cell to mute/unmute it.
    handleArpPointerDown(control, pointerDownLocal);
    // Ribbon Keyboard: press the strip to sound the pitch there.
    handleNoteRibbonPointerDown(control, pointerDownLocal);
    handleKeyboardPointerDown(control, pointerDownLocal);
    // Drum Pads: strike the pad under the pointer.
    handleDrumPadsPointerDown(control, pointerDownLocal);
    // Panic: silence everything.
    handlePanicPointerDown(control, pointerDownLocal);
    // Transport: play/stop, or tap tempo.
    handleTransportPointerDown(control, pointerDownLocal);
    // Zone Splitter: grab a split point, or audition a key.
    handleSplitZonePointerDown(control, pointerDownLocal);
    // Phrase Sequencer: toggle a cell, or paint a run of them.
    handlePhrasePointerDown(control, pointerDownLocal);
    // Step Sequencer: toggle a step, or paint a run of them.
    handleStepSequencerPointerDown(control, pointerDownLocal);
    // Phrase Recorder: arm it (or change your mind).
    handleRecorderPointerDown(control, pointerDownLocal);
    // Harmoniser: audition a key.
    handleHarmoniserPointerDown(control, pointerDownLocal);
    // Setlist: jump to the scene under the pointer.
    handleSetlistPointerDown(control, pointerDownLocal);
    // "@active" zone source — but a display itself never counts as the active
    // control (clicking a screen shouldn't make its own zones show the screen).
    if (pointerActiveControlId && !['LcdDisplay', 'PixelDisplay'].includes(String(control?._children?.Core?.controlType ?? ''))) {
      lcdActiveAt[pointerActiveControlId] = Date.now(); lcdActiveId = pointerActiveControlId;
      rememberParameter(pointerActiveControlId);
    }
    // A SOFT KEY IS RESOLVED FIRST, and the order is the decision. A press and an edit are both
    // clicks on the same screen, and a zone that declares an action is the more specific intent:
    // an edit field is armed by clicking "somewhere on the display", while a soft key is a click on
    // one named region. Resolving edits first would make a soft key beside an edit field
    // unreachable, because the edit path falls back to its FIRST target when the click misses.
    //
    // It sets a flag rather than returning: the bookkeeping below (closing an open combobox,
    // pointing the inspector at this control) is owed for every pointer-down on a control,
    // including one that a soft key consumed.
    const pressedZone = lcdPressTargetFor(control, pointerDownLocal);
    const consumedByPress = pressedZone ? lcdPerformPress(control, pressedZone) : false;
    // A press ends any edit in progress, the way a hardware soft key leaves the field.
    if (consumedByPress && lcdEdit.active) lcdEdit = { ...LCD_EDIT_IDLE };

    // Clicking an LCD with an editable zone focuses it; clicking anything else
    // ends any active edit. Text targets place the caret at the end; a choice
    // target just arms the cycler (wheel/arrows change the option).
    const editTargets = consumedByPress ? [] : screenEditTargets(control);
    if (editTargets.length) {
      // Pick the edit field under the click (falling back to the first one);
      // clicking inside a text field places the caret at the clicked character.
      const dtype = String(control?._children?.Core?.controlType ?? '');
      let target;
      let caret;
      if (dtype === 'PixelDisplay') {
        target = editTargets.find((t) => pixelElementContainsPoint(control, t.element, pointerDownLocal)) ?? editTargets[0];
        caret = target.kind === 'text' ? pixelCaretFromPoint(control, target.element, pointerDownLocal) : 0;
      } else {
        const displayCols = Math.max(1, Math.round(numberOr(lcdDisplayOf(control)?.cols, 16)));
        const cell = lcdCellFromPoint(control, pointerDownLocal);
        target = editTargets.find((t) => lcdZoneContainsCell(t.zone, cell, displayCols)) ?? editTargets[0];
        caret = target.kind === 'text'
          ? lcdCaretFromCell(target.zone, cell, displayCols, lcdEditText(control, target.sourceId).length)
          : 0;
      }
      lcdArmEdit(control, target, caret);
    } else if (!consumedByPress && lcdEdit.active) {
      lcdEdit = { ...LCD_EDIT_IDLE };
    }
    if (openComboboxControlId && openComboboxControlId !== pointerActiveControlId) {
      openComboboxControlId = '';
    }
    pointerActiveElement = event.currentTarget;
    beginScrollDrag(control, pointerDownLocal);
    pointerDownPoint = { x: event.clientX, y: event.clientY };
    pointerDownZone = '';
    pointerSliderHandle = '';
    sliderScrub = null;
    pointerCustomHitZone = null;
    pointerCustomStartValues = {};
    pointerCustomDragState = null;
    pointerStartValue = isSliderControl(control)
      ? currentSliderRoleValue(control, currentSliderActiveHandle(control))
      : currentRangeValue(control);
    draggingRange = isRangeControl(control) && isSliderRangeBehavior(getBehavior(control));
    inspectPreviewControl(pointerActiveControlId);

    if (isCustomComponent(control)) {
      const rect = pointerActiveElement?.getBoundingClientRect?.();
      const resolvedPreview = resolvedPreviewFor(control);
      pointerCustomHitZone = resolveCustomHitZoneAtPoint(resolvedPreview?.control ?? control, rect, event.clientX, event.clientY, sessionFor(control)?.customValues ?? {})
        ?? customHitZoneFromEventTarget(resolvedPreview?.control ?? control, event)
        ?? customHitZoneFromEventTarget(control, event);
      pointerCustomStartValues = { ...(sessionFor(control)?.customValues ?? {}) };
      pointerCustomDragState = {};
      // Pointer off on the behaviour pressed (Component Designer › Behaviors): the press is the
      // control's, and drives nothing. The release still ends it.
      const pressedBehavior = getCustomBehaviors(control)?.[pointerCustomHitZone?.zone?.targetBehavior] ?? customMainBehaviorModule(control);
      if (!behaviorTakesInput(pressedBehavior, 'pointer')) {
        pointerCustomHitZone = null;
        addPressListeners();
        return;
      }
      // Panel knobs inside: a press moves "DOM focus" to the knob pressed and clears its focus flag.
      const knobFocus = hasSliderControlParts(control)
        ? sliderControlPressFocusPatch(sessionFor(control), sliderControlForZone(control, pointerCustomHitZone?.zone) ? pointerCustomHitZone.name : '')
        : {};
      const action = String(pointerCustomHitZone?.zone?.action ?? '').trim().toLowerCase();
      const isDragAction = action === 'dragvalue' || action === 'scrubvalue' || ['arpeggiatormove', 'arpeggiatorvelocity', 'arpeggiatorresize', 'arpeggiatorendstep'].includes(action) || action === '';
      const firing = isDragAction ? null : customFiringFor(control, pointerCustomHitZone);
      if (firing) {
        // A button that fires after a hold, on clicks, again and again or once only: the press is
        // the firing's to time (customButtonFiring.js), and the release below ends it.
        patchControlSession(pointerActiveControlId, {
          hover: true,
          pressed: true,
          focused: false,
          dragging: false,
          activeCustomBehavior: pointerCustomHitZone?.zone?.targetBehavior ?? '',
          activeCustomHitZone: pointerCustomHitZone?.name ?? '',
          ...knobFocus,
        });
        customButtonFiring.press(firing.key, firing.config, firing.context);
      } else if (isDragAction) {
        patchCustomInteraction(control, pointerCustomHitZone, event, {
          hover: true,
          pressed: false,
          focused: false,
          dragging: true,
          ...knobFocus,
        });
        // A panel knob's press is one patch, value included (setSliderRoleValue); the press above
        // already is that for a knob part, and a second at the same point would send it twice.
        if (!sliderControlForZone(control, pointerCustomHitZone?.zone)) updateCustomDragFromPointer(control, event);
      } else if (action === 'momentaryvalue') {
        // A momentary button: on at the press, off at the release (below).
        patchCustomInteraction(control, pointerCustomHitZone, event, {
          hover: true,
          pressed: false,
          focused: false,
          dragging: false,
          activeCustomBehavior: pointerCustomHitZone?.zone?.targetBehavior ?? '',
          activeCustomHitZone: pointerCustomHitZone?.name ?? '',
          ...knobFocus,
        });
      } else {
        patchControlSession(pointerActiveControlId, {
          hover: true,
          pressed: false,
          focused: false,
          dragging: false,
          activeCustomBehavior: pointerCustomHitZone?.zone?.targetBehavior ?? '',
          activeCustomHitZone: pointerCustomHitZone?.name ?? '',
          ...knobFocus,
        });
      }
      addPressListeners();
      return;
    }

    if (isRangeControl(control)) {
      const rect = pointerActiveElement?.getBoundingClientRect?.();
      pointerDownZone = isTwoValueSpinner(control)
        ? resolveSpinnerZone(rect, event.clientX)
        : resolveRangeZone(getBehavior(control), rect, event.clientX, event.clientY, resolvedPreviewFor(control)?.control);
    }

    let nextSliderHandle = '';
    if (isSliderControl(control)) {
      const directHandle = pickDirectSliderHandle(control, event);
      const clickMode = String(getBehavior(control)?.trackClickMode ?? 'moveNearestHandle').trim().toLowerCase();
      nextSliderHandle = directHandle || (
        clickMode === 'moveactivehandle'
          ? currentSliderActiveHandle(control)
          : pickNearestSliderHandle(control, event)
      );
      pointerSliderHandle = nextSliderHandle;
      patchControlSession(pointerActiveControlId, {
        activeHandle: nextSliderHandle,
        valueInputRole: nextSliderHandle,
      });
    }

    // Folded into the SAME patch, not sent after it: a second patch in this tick arrives while the
    // script runtime is still dispatching the first and is dropped, which is how press-to-talk came
    // to report its release and never its press.
    const momentaryPress = momentaryButtonPreview.beginPress(pointerActiveControlId, getBehavior(control));
    const choicePressed = isChoiceGroupBehavior(getBehavior(control))
      ? choiceKeyAtPoint(event.currentTarget, pointerDownLocal.x, pointerDownLocal.y)
      : null;
    patchControlSession(pointerActiveControlId, {
      ...(choicePressed != null ? { choicePressed, choiceHover: choicePressed, inputModality: 'pointer' } : {}),
      hover: true,
      pressed: true,
      focused: false,
      dragging: draggingRange,
      pointerX: pointerDownLocal.x,
      pointerY: pointerDownLocal.y,
      pointerButton: event.button,
      pointerModifiers: (event.shiftKey ? 1 : 0) | (event.ctrlKey ? 2 : 0) | (event.altKey ? 4 : 0) | (event.metaKey ? 8 : 0),
      ...(momentaryPress ?? {}),
    });
    if (isTimedButtonBehavior(getBehavior(control))) {
      timedButtonPreview.beginPress(pointerActiveControlId, getBehavior(control));
    }

    if (draggingRange) {
      const rect = pointerActiveElement?.getBoundingClientRect?.();
      const dragBehavior = getBehavior(control);
      const dragMouse = getMouse(control);
      // Where the handle under the pointer stands right now, 0..1. A dial that drags relatively has
      // always needed it; a linear track needs it too the moment the Mouse section switches its
      // tracking to relative, because from then on the seed IS the value and a scrub seeded at zero
      // snaps the control to its minimum on press.
      const dragMin = getRangeMin(dragBehavior);
      const dragSpan = getRangeMax(dragBehavior) - dragMin;
      const dragRole = nextSliderHandle || currentSliderActiveHandle(control);
      const dragStart = dragSpan > 0
        ? (currentSliderRoleValue(control, dragRole) - dragMin) / dragSpan
        : 0;
      if (rect && (!isSliderControl(control) || isLinearSliderGeometry(dragBehavior))) {
        sliderScrub = isSliderControl(control)
          ? createSliderTrackScrub(dragBehavior, dragMouse, dragStart)
          : createRangeTrackScrub(dragBehavior, dragMouse, dragStart);
        sliderScrub.begin(scrubSample(event), { bounds: rect, jumpToPointer: true });
      } else if (rect && getCircularSliderDragMode(dragBehavior, dragMouse) !== 'absolute') {
        // Relative dial drag: start from the picked handle's value, no jump.
        sliderScrub = createCircularSliderScrub(dragBehavior, dragStart, dragMouse);
        sliderScrub.begin(scrubSample(event), { bounds: rect });
      }
      updateSliderRangeFromPointer(control, event, nextSliderHandle);
    }

    addPressListeners();
  }

  // While a press is held, the page must hear its end however it comes. A pointerup that lands in
  // another window never arrives: switching to the DAW or alt-tabbing with a key, pad or ribbon held
  // left its note sounding until the panel closed. Losing focus and being hidden end the press the
  // way a cancelled pointer does — Hostage's keyboard does the same on blur and on a hidden page.
  function addPressListeners() {
    window.addEventListener('pointermove', handleWindowPointerMove);
    window.addEventListener('pointerup', handleWindowPointerUp);
    window.addEventListener('pointercancel', handleKeyboardCancel);
    window.addEventListener('blur', handlePressLost);
    document.addEventListener('visibilitychange', handlePressLost);
  }

  function handlePressLost() {
    if (typeof document !== 'undefined' && document.visibilityState === 'visible' && document.hasFocus?.()) return;
    handleKeyboardCancel({ clientX: Number.NaN, clientY: Number.NaN });
  }

  function handleWindowPointerMove(event) {
    if (pointerActiveControlId && Math.hypot(event.clientX - lastPointerDownPosition.x,
      event.clientY - lastPointerDownPosition.y) > 5) lastPointerMoved = true;
    if (!pointerActiveControlId) return;
    event.preventDefault?.();
    event.stopPropagation?.();
    const activeControl = controlById(pointerActiveControlId);
    if (!activeControl || isDisabled(activeControl)) return;
    if (scrollDrag?.id === getControlId(activeControl)) {
      const point = controlLocalPoint(event);
      setScrollOffset(activeControl, { ...scrollDrag.offset,
        [scrollDrag.axis]: scrollDrag.offset[scrollDrag.axis] + (point[scrollDrag.axis] - scrollDrag.pointer) * scrollDrag.ratio });
      return;
    }

    if (pianoPress?.id === getControlId(activeControl)) {
      moveKeyboardPress(activeControl, controlLocalPoint(event));
      return;
    }

    if (isCustomComponent(activeControl)) {
      updateCustomDragFromPointer(activeControl, event);
      return;
    }

    if (!isRangeControl(activeControl)) return;
    if (isSliderRangeBehavior(getBehavior(activeControl))) {
      if (!draggingRange) return;
      updateSliderRangeFromPointer(activeControl, event, pointerSliderHandle);
      return;
    }

    if (maybeStartRangeDrag(activeControl, event)) {
      updateScrubRangeFromPointer(activeControl, event);
      return;
    }

    if (draggingRange) {
      updateScrubRangeFromPointer(activeControl, event);
    }
  }

  function handleKeyboardCancel(event) {
    if (pianoPress) releaseKeyboardNotes(pianoPress.id);
    if (!pointerActiveControlId) return;
    timedButtonPreview.cancel(pointerActiveControlId);
    momentaryButtonPreview.cancel(pointerActiveControlId);
    stopListboxMomentum();
    handleWindowPointerUp(event, { cancelled: true });
  }

  function handleWindowPointerUp(event, { cancelled = false } = {}) {
    if (!pointerActiveControlId) return;
    event.preventDefault?.();
    event.stopPropagation?.();

    const activeId = pointerActiveControlId;
    const activeControl = controlById(activeId);
    const inside = !cancelled && isPointInsideActiveHitbox(event.clientX, event.clientY);
    const activeBehavior = getBehavior(activeControl);

    if (phrasePaint) patchControlSession(phrasePaint.id, { phraseHeld: undefined });
    if (setlistHeldId) { patchControlSession(setlistHeldId, { setlistHeld: undefined }); setlistHeldId = ''; }
    phrasePaint = null;
    seqPaint = null;
    // Commit a split-point drag; release an auditioned key.
    if (splitEdgeDrag && activeControl) releaseSplitDrag(activeControl);
    if (splitKeyPress && activeControl) {
      splitReleaseKey(activeControl, splitKeyPress.note);
      splitKeyPress = null;
    }
    // Release a key auditioned on the Harmoniser.
    releaseHarmoniserPress();

    // Commit an envelope node drag: persist the working points to the model,
    // then drop the live session override so the model is the source of truth.
    if (envDrag && activeControl) {
      if (envDrag.stage) finishLinkedEnvDrag(activeControl, cancelled);
      else {
      const finalPoints = sessionFor(activeControl)?.envPoints;
      if (Array.isArray(finalPoints)) {
        commitEnvPoints(activeControl, finalPoints);
        emitControlPortFanout(envControlWith(activeControl, finalPoints), 'commit'); // fan-out on release
      }
      patchControlSession(activeId, { envPoints: undefined });
      envDrag = null;
      }
    }

    // Commit a matrix cell drag: persist the amounts, drop the session override.
    if (matrixDrag && activeControl) {
      const finalAmounts = sessionFor(activeControl)?.matrixAmounts;
      if (Array.isArray(finalAmounts)) {
        commitMatrixAmounts(activeControl, finalAmounts);
        emitControlPortFanout(matrixControlWith(activeControl, finalAmounts), 'commit');
      }
      patchControlSession(activeId, { matrixAmounts: undefined });
      matrixDrag = null;
    }

    // Release a curve display's dot: the linked controls commit, its own values are stored.
    if (curveDragState && activeControl) finishCurveDrag(activeControl, cancelled);

    // Release a joystick puck: commit its position, then spring-return to centre
    // (if enabled) which glides + commits the rest position itself.
    if (joyDrag && activeControl) {
      const pos = joyWorkingPos(activeControl);
      joyDrag = null;
      updatePanelPreviewSession(activeId, { joyHeld: false });
      if (!startJoystickReturn(activeControl)) {
        commitJoyPos(activeControl, pos);
        patchControlSession(activeId, { joyPos: undefined, joyTrail: undefined });
      }
    }

    // Release a crossfader handle: commit its mix, then spring-return if enabled.
    if (xfadeDrag && activeControl) {
      const mix = xfadeWorkingMix(activeControl);
      xfadeDrag = null;
      patchControlSession(activeId, { xfadeHeld: false });
      if (!startCrossfaderReturn(activeControl)) {
        commitXfadeMix(activeControl, mix);
        patchControlSession(activeId, { xfadeMix: undefined });
      }
    }

    // Release a numpad key: only the pressed-key highlight, since the value (if any) was already
    // committed on the press. A keypad answers on the way down.
    if (activeControl) endNumpadPress(activeControl);

    // Release a ribbon: touch-off gate + latch / snap / glide to rest.
    if (ribbonDrag && activeControl) {
      ribbonDrag = null;
      releaseRibbon(activeControl);
    }

    // Release a macro knob: commit the position, drop the session override.
    if (macroDrag && activeControl) {
      const value = macroWorkingValue(activeControl);
      macroDrag = null;
      commitMacroValue(activeControl, value);
      emitControlPortFanout(macroControlWith(activeControl, value), 'commit');
      patchControlSession(activeId, { macroValue: undefined, dragging: false });
    }

    // Release an orbit satellite: commit the node array, drop the override.
    if (orbitDrag && activeControl) {
      orbitDrag = null;
      releaseOrbitDrag(activeControl);
    }

    // Release a looper recording: commit the lane's gesture.
    if (looperRec && activeControl) {
      looperRec = null;
      releaseLooperRec(activeControl);
    }

    // Release a router curve node: commit the reshaped curve.
    if (routerDrag && activeControl) {
      routerDrag = null;
      releaseRouterDrag(activeControl);
    }

    // Release a timbre puck / anchor: commit its position.
    if (timbreDrag && activeControl) {
      const drag = timbreDrag;
      timbreDrag = null;
      releaseTimbreDrag(activeControl, drag);
    }

    // Release a turing edit: commit the seeded sequence.
    if (turingDrag && activeControl) {
      turingDrag = null;
      releaseTuringDrag(activeControl);
    }

    // Release the kinetic ball: it flies off with the fling velocity.
    if (kineticDrag && activeControl) {
      const kc = activeControl;
      kineticDrag = null;
      releaseKineticDrag(kc);
    }

    // Release a constellation probe / star: commit its position.
    if (constDrag && activeControl) {
      const drag = constDrag;
      constDrag = null;
      releaseConstDrag(activeControl, drag);
    }

    // Release a constraint member: commit the solved values.
    if (constraintDrag && activeControl) {
      constraintDrag = null;
      releaseConstraintDrag(activeControl);
    }

    // Release a chord pad: note-off (unless latched).
    if (chordPress && activeControl) {
      const cpc = activeControl;
      chordPress = null;
      releaseChordPress(cpc);
    }

    // Release the ribbon: note-off + recentre the bend (unless latched).
    releaseKeyboardPress();
    if (ribbonPress && activeControl && ribbonPress.id === getControlId(activeControl)) {
      releaseRibbonPress(activeControl);
    }

    // Release a drum pad: note-off for held (momentary) strikes.
    if (drumPress && activeControl && drumPress.id === getControlId(activeControl)) {
      const dpc = activeControl;
      releaseDrumPress(dpc);
      drumPress = null;
    }

    if (isCustomComponent(activeControl)) {
      const action = String(pointerCustomHitZone?.zone?.action ?? '').trim().toLowerCase();
      const firing = activeControl && action !== 'dragvalue' && action !== 'scrubvalue' ? customFiringFor(activeControl, pointerCustomHitZone) : null;
      if (firing) {
        // Let go, inside or out: the firing decides what that does.
        patchControlSession(activeId, {
          hover: inside,
          pressed: false,
          dragging: false,
          inputModality: 'pointer',
        });
        customButtonFiring.release(firing.key, firing.config, { inside: inside && !isDisabled(activeControl) });
      } else if (action === 'momentaryvalue' && activeControl) {
        // Let go, inside or out: a momentary button is off again.
        patchCustomInteraction(activeControl, pointerCustomHitZone, { clientX: event?.clientX, clientY: event?.clientY, release: true }, {
          hover: inside,
          pressed: false,
          dragging: false,
          inputModality: 'pointer',
        });
      } else if (inside && activeControl && !isDisabled(activeControl) && action && action !== 'dragvalue' && action !== 'scrubvalue' && !['arpeggiatormove', 'arpeggiatorvelocity', 'arpeggiatorresize', 'arpeggiatorendstep'].includes(action)) {
        patchCustomInteraction(activeControl, pointerCustomHitZone, event, {
          hover: inside,
          pressed: false,
          dragging: false,
          inputModality: 'pointer',
        });
      } else {
        patchControlSession(activeId, {
          hover: inside,
          pressed: false,
          dragging: false,
          inputModality: 'pointer',
        });
      }

      pointerActiveControlId = '';
      pointerActiveElement = null;
      draggingRange = false;
      pointerDownZone = '';
      pointerSliderHandle = '';
      pointerCustomHitZone = null;
      pointerCustomStartValues = {};
      pointerCustomDragState = null;
      const abandoned = momentaryButtonPreview.releasePress(activeId, activeBehavior);
      if (abandoned) patchControlSession(activeId, abandoned);
      removeWindowListeners();
      return;
    }

    if (!draggingRange && inside && activeControl && !isDisabled(activeControl)) {
      if (isRangeControl(activeControl) && !isSliderRangeBehavior(getBehavior(activeControl))) {
        handleRangePointerClick(activeControl, event);
      } else if (isTimedButtonBehavior(activeBehavior)) {
        timedButtonPreview.releasePress(activeId, activeBehavior, { inside });
      } else if (String(getBehavior(activeControl)?.family ?? 'trigger') === 'select') {
        if (isListboxControl(activeControl)) {
          // A moved drag-scroll suppresses the row select on release.
          if (!(listboxDrag && listboxDrag.moved)) {
            const row = resolveListboxPreviewValue(activeControl, event.clientX, event.clientY);
            if (row) {
              const mode = String(listboxConfig(activeControl).confirmMode ?? 'single');
              if (mode === 'double' && listboxDoubleTap) confirmListboxPending(activeControl, row);
              else activateListboxRow(activeControl, row);
            }
          }
          patchControlSession(activeId, { focused: true, hover: true });
        } else if (isComboboxControl(activeControl)) {
          toggleCombobox(activeId);
          patchControlSession(activeId, {
            focused: true,
            hover: true,
          });
        } else if (isChoiceGroupBehavior(getBehavior(activeControl))) {
          // The option let go on; between options nothing is chosen (it used to choose the default).
          const value = resolveRadioGroupPreviewValue(activeControl, event.clientX, event.clientY);
          if (value) {
            commitSelectActionAndEmit(activeControl, { value });
            patchControlSession(activeId, { choiceFocus: value });
          }
        } else {
          commitSelectActionAndEmit(activeControl, {
            value: resolveRadioGroupPreviewValue(activeControl, event.clientX, event.clientY),
          });
        }
      }
    } else if (isTimedButtonBehavior(activeBehavior)) {
      timedButtonPreview.releasePress(activeId, activeBehavior, { inside });
    }
    const momentaryRelease = momentaryButtonPreview.releasePress(activeId, activeBehavior);

    patchControlSession(activeId, {
      hover: inside,
      pressed: false,
      dragging: false,
      ...(momentaryRelease ?? {}),
    });

    pointerActiveControlId = '';
    pointerActiveElement = null;
    draggingRange = false;
    pointerDownZone = '';
    pointerSliderHandle = '';
    pointerCustomHitZone = null;
    pointerCustomStartValues = {};
    pointerCustomDragState = null;
    if (!cancelled && listboxDrag?.id === activeId) startListboxMomentum(activeControl, listboxDrag);
    listboxDrag = null;
    removeWindowListeners();
    // Clear the released pointer first: the return cancels itself while a hand is on the control.
    if (activeControl) startValueReturn(activeControl);
  }

  function handleFocus(control) {
    rememberParameter(getControlId(control));
    if (isDisabled(control)) return;
    if (lastInputMode !== 'keyboard' || getBehavior(control)?.focusable === false || getMouse(control)?.focusable === false) return;

    const controlId = getControlId(control);
    keyboardFocusControlId = controlId;
    inspectPreviewControl(controlId);
    // Tab into a component carrying panel knobs focuses a knob, as Tab focused one on the panel.
    const knobZone = isCustomComponent(control) && hasSliderControlParts(control)
      ? (sessionFor(control)?.domFocusCustomHitZone || firstSliderControlZone(control))
      : '';
    patchControlSession(controlId, knobZone
      ? { focused: true, activeCustomHitZone: knobZone, domFocusCustomHitZone: knobZone, ...sliderControlFocusZonePatch(sessionFor(control), knobZone) }
      : isChoiceGroupBehavior(getBehavior(control))
        ? { focused: true, choiceFocus: currentChoiceKey(control), inputModality: 'keyboard' }
        : { focused: true });
  }

  function handleBlur(control, event) {
    const controlId = getControlId(control);
    if (envDrag?.id === controlId && envDrag.stage) finishLinkedEnvDrag(control, false);
    // The band the keys had chosen stops being the one in hand; it is still the one they move.
    if (isCurveControl(control) && curveDragState?.id !== controlId && Number.isInteger(sessionFor(control)?.curveActiveBand)) {
      patchControlSession(controlId, { curveActiveBand: undefined });
    }
    if (event?.relatedTarget?.closest?.('.panel-combobox-menu')?.dataset.controlId === controlId) return;
    const momentaryRelease = momentaryButtonPreview.releasePress(controlId, getBehavior(control));
    if (lcdEdit.active && lcdEdit.id === controlId) {
      lcdEdit = { ...LCD_EDIT_IDLE };
    }
    if (isTimedButtonBehavior(getBehavior(control))) {
      timedButtonPreview.cancel(controlId);
    }

    if (keyboardFocusControlId === controlId) {
      keyboardFocusControlId = '';
    }

    if (openComboboxControlId === controlId) {
      openComboboxControlId = '';
    }

    patchControlSession(controlId, {
      focused: false,
      pressed: false,
      dragging: false,
      valueInputActive: false,
      ...(momentaryRelease ?? {}),
      ...(isCustomComponent(control) && hasSliderControlParts(control) ? sliderControlBlurPatch(sessionFor(control)) : {}),
    });

    if (pointerActiveControlId === controlId) {
      pointerActiveControlId = '';
      pointerActiveElement = null;
      draggingRange = false;
      pointerSliderHandle = '';
      removeWindowListeners();
    }
  }

  function handleKeyDown(control, event) {
    rememberParameter(getControlId(control));
    // A nested selector owns its keys. Letting them reach the container can
    // focus/activate the parent and close the child's dropdown immediately.
    const keyOwner = event.target?.closest?.('.canvas-control');
    if (keyOwner && keyOwner !== event.currentTarget) return;
    if (isDisabled(control)) return;
    if (isReadOnly(control)) return;
    if (getBehavior(control)?.keyboardEnabled === false || getBehavior(control)?.focusable === false || getMouse(control)?.focusable === false) return;

    const controlId = getControlId(control);
    lastInputMode = 'keyboard';
    keyboardFocusControlId = controlId;
    inspectPreviewControl(controlId);

    if (handleComboboxKey(control, event)) return;
    if (handleChoiceKey(control, event)) return;

    if (linkedEnvKey(control, event)) {
      event.preventDefault(); event.stopPropagation();
      return;
    }
    if (curveKey(control, event)) {
      event.preventDefault(); event.stopPropagation();
      return;
    }
    const patternCommand = hasPatternEditing(control) ? patternEditingShortcut(event) : '';
    if (patternCommand) {
      event.preventDefault(); event.stopPropagation();
      handlePatternCommand(control, patternCommand);
      return;
    }
    const arpKeyPatch = isCustomComponent(control) ? customArpeggiatorKeyPatch(control, customSessionValues(control), event) : null;
    if (arpKeyPatch) {
      event.preventDefault();
      event.stopPropagation();
      patchControlSession(controlId, arpKeyPatch);
      return;
    }

    // Listbox keyboard navigation (arrows / page / home / end) + type-ahead.
    if (isListboxControl(control)) {
      if (handleListboxKey(control, event)) return;
      if (handleListboxTypeAhead(control, event)) return;
      if (event.key === ' ' || event.key === 'Enter') return;
    }

    // On-screen editing takes over the keyboard while an LCD zone is active.
    if (lcdEdit.active && lcdEdit.id === controlId) {
      const key = event.key;
      if (key === 'Enter') { event.preventDefault(); lcdEdit = { ...LCD_EDIT_IDLE }; event.currentTarget?.blur?.(); return; }
      if (key === 'Escape') {
        // Cancel: restore the text as it was when editing started.
        event.preventDefault();
        if (lcdEdit.kind === 'text') lcdWriteEditText(control, lcdEdit.sourceId, lcdEdit.original);
        lcdEdit = { ...LCD_EDIT_IDLE };
        event.currentTarget?.blur?.();
        return;
      }
      if (key === 'Tab') {
        // Cycle between the layout's edit fields (Shift+Tab goes back).
        event.preventDefault();
        const targets = screenEditTargets(control);
        if (targets.length > 1) {
          const idx = targets.findIndex((t) => String(t.id ?? t.zone?.id ?? '') === lcdEdit.zoneId);
          const next = targets[(((idx < 0 ? 0 : idx) + (event.shiftKey ? -1 : 1)) % targets.length + targets.length) % targets.length];
          lcdArmEdit(control, next, next.kind === 'text' ? lcdEditText(control, next.sourceId).length : 0);
        }
        return;
      }
      if (lcdEdit.kind === 'choice') {
        // Choice cycler: arrows move through the bound control's options.
        if (key === 'ArrowUp' || key === 'ArrowRight') { event.preventDefault(); lcdCycleChoice(control, lcdEdit.sourceId, 1); return; }
        if (key === 'ArrowDown' || key === 'ArrowLeft') { event.preventDefault(); lcdCycleChoice(control, lcdEdit.sourceId, -1); return; }
        return;
      }
      // Free-text editing (Label / @edit).
      if (key === 'ArrowLeft') { event.preventDefault(); lcdApplyEdit(control, 'left'); return; }
      if (key === 'ArrowRight') { event.preventDefault(); lcdApplyEdit(control, 'right'); return; }
      if (key === 'Home') { event.preventDefault(); lcdApplyEdit(control, 'home'); return; }
      if (key === 'End') { event.preventDefault(); lcdApplyEdit(control, 'end'); return; }
      if (key === 'Backspace') { event.preventDefault(); lcdApplyEdit(control, 'backspace'); return; }
      if (key === 'Delete') { event.preventDefault(); lcdApplyEdit(control, 'delete'); return; }
      // Hardware style: Up/Down cycles the char under the caret through the charset.
      if (key === 'ArrowUp') { event.preventDefault(); lcdApplyEdit(control, 'cycle', 1); return; }
      if (key === 'ArrowDown') { event.preventDefault(); lcdApplyEdit(control, 'cycle', -1); return; }
      // Printable single characters insert (PC style).
      if (key.length === 1 && !event.ctrlKey && !event.metaKey && !event.altKey) {
        event.preventDefault();
        lcdApplyEdit(control, 'insert', key);
        return;
      }
      return;
    }

    if (isRangeControl(control) && !event.ctrlKey && !event.metaKey && !event.altKey) {
      if (handleRangeTextInput(control, event.key)) {
        event.preventDefault();
        event.currentTarget?.focus?.();
        patchControlSession(controlId, {
          focused: true,
          hover: true,
        });
        return;
      }
    }

    if (event.key === ' ' || event.key === 'Enter') {
      event.preventDefault();
      if (event.repeat) return;
      event.currentTarget?.focus?.();
      patchControlSession(controlId, {
        focused: true,
        hover: true,
        pressed: isCustomComponent(control) ? false : true,
        ...(momentaryButtonPreview.beginPress(controlId, getBehavior(control)) ?? {}),
      });
      if (isCustomComponent(control)) patchCustomKeyboardActivation(control, event, 'down');
      if (isTimedButtonBehavior(getBehavior(control))) {
        timedButtonPreview.beginPress(controlId, getBehavior(control));
      }
      return;
    }

    // A component carrying panel knobs: keys move the knob last pressed, by the panel knob's own key
    // rules. It is one focus stop where the panel had one per knob, so "focused" is the last touched.
    if (isCustomComponent(control) && hasSliderControlParts(control)
      && ['ArrowLeft', 'ArrowRight', 'ArrowUp', 'ArrowDown', 'Home', 'End', 'PageUp', 'PageDown'].includes(event.key)) {
      const zoneName = sessionFor(control)?.activeCustomHitZone ?? '';
      const zone = getCustomHitZones(control)?.[zoneName];
      const knob = zone ? sliderControlForZone(control, zone) : null;
      const channel = knob ? getCustomValueChannels(control)?.[knob.channelName] : null;
      if (!knob || !channel) return;
      const values = customSessionValues(control);
      const next = sliderControlKeyValue(knob.snapshot, values?.[knob.channelName] ?? channel.defaultValue, event.key);
      if (next == null) return;
      event.preventDefault();
      event.currentTarget?.focus?.();
      patchControlSession(controlId, {
        customValues: { ...values, [knob.channelName]: next },
        drivenCustomChannel: knob.channelName,
        ...sliderControlFocusZonePatch(sessionFor(control), zoneName),
        focused: true,
        hover: true,
      });
      return;
    }

    if (['ArrowLeft', 'ArrowRight', 'ArrowUp', 'ArrowDown', 'Home', 'End'].includes(event.key)) {
      if (isCustomComponent(control)) {
        if (!behaviorTakesInput(customMainBehaviorModule(control), 'keyboard')) return;
        event.preventDefault();
        event.currentTarget?.focus?.();
        patchControlSession(controlId, {
          focused: true,
          hover: true,
        });
        const channel = getCustomValueChannels(control)?.[customMainChannelName(control)] ?? null;
        if (event.key === 'Home' && channel) {
          setCustomMainValue(control, channel?.min ?? 0);
        } else if (event.key === 'End' && channel) {
          setCustomMainValue(control, channel?.max ?? 1);
        } else {
          adjustCustomMainValue(control, (event.key === 'ArrowLeft' || event.key === 'ArrowDown') ? -1 : 1);
        }
        return;
      }
      if (!isRangeControl(control)) return;
      event.preventDefault();
      event.currentTarget?.focus?.();
      patchControlSession(controlId, {
        focused: true,
        hover: true,
      });
      adjustRangeFromKey(control, event.key);
    }

    if ((event.key === 'PageUp' || event.key === 'PageDown') && isRangeControl(control) && !isCustomComponent(control)) {
      event.preventDefault();
      event.currentTarget?.focus?.();
      patchControlSession(controlId, { focused: true, hover: true });
      adjustRangeFromKey(control, event.key);
    }
  }

  function handleKeyUp(control, event) {
    const keyOwner = event.target?.closest?.('.canvas-control');
    if (keyOwner && keyOwner !== event.currentTarget) return;
    if (isDisabled(control)) return;
    if (isReadOnly(control)) return;
    if (getBehavior(control)?.keyboardEnabled === false || getBehavior(control)?.focusable === false || getMouse(control)?.focusable === false) return;
    if (isListboxControl(control) || isComboboxControl(control)) return; // navigation/confirmation is completed on keydown
    // Inspector Enter returns focus here before key-up. Never reinterpret that release
    // as a pointer edit at the grid centre (or repeat the last navigation button).
    if (control?._children?.Designer?.arpeggiator?.numericFields) return;
    if (event.key !== ' ' && event.key !== 'Enter') return;

    event.preventDefault();
    const controlId = getControlId(control);
    if (isTimedButtonBehavior(getBehavior(control))) {
      timedButtonPreview.releasePress(controlId, getBehavior(control), { inside: true });
    } else if (isCustomComponent(control)) {
      patchCustomKeyboardActivation(control, event);
    } else if (isChoiceGroupBehavior(getBehavior(control))) {
      const focus = currentChoiceKey(control);
      if (focus) commitSelectActionAndEmit(control, { value: focus });
      patchControlSession(controlId, { focused: true, pressed: false, choicePressed: '', choiceFocus: focus, inputModality: 'keyboard' });
      return;
    } else if (String(getBehavior(control)?.family ?? 'trigger') === 'select') {
      if (isComboboxControl(control)) {
        toggleCombobox(controlId);
      } else {
        commitSelectActionAndEmit(control);
      }
    }
    patchControlSession(controlId, {
      focused: true,
      hover: true,
      pressed: false,
      ...(momentaryButtonPreview.releasePress(controlId, getBehavior(control)) ?? {}),
    });
  }

  function previewRoleFor(control) {
    if (isCustomComponent(control)) return previewRoleForCustomComponent(control);
    // TextInput renders a native input inside CanvasControl. The inner textbox owns semantics and
    // focus; a button role on the wrapper creates nested interactive controls and a duplicate stop.
    if (isTextInputControl(control)) return '';
    if (isMenuBar(control)) return 'menubar';
    // A curve display the keys can move is a slider; one that only shows is no control at all.
    if (isCurveControl(control)) return curveConfig(control).editable === false ? '' : 'slider';
    // A Label, a Meter, a Group: no Behavior, and nothing to press. Read as a trigger below, each was
    // a button with a Tab stop (utils/coreAccessibility.js says which types, and which are left out).
    const quiet = roleWithNothingToOperate(control);
    if (quiet !== undefined) return quiet;
    // A Keyboard, an XY pad, Drum Pads: a group a reader names by its kind, not a button.
    if (performanceKindOf(control)) return 'group';

    const behavior = getBehavior(control);
    const family = String(behavior?.family ?? 'trigger');
    const role = String(behavior?.role ?? '').trim().toLowerCase();
    const buttonType = String(behavior?.buttonType ?? '').trim().toLowerCase();

    if (family === 'range') return isSliderRangeBehavior(behavior) ? 'slider' : 'spinbutton';
    // The listbox renderer owns the role because its option descendants and
    // aria-activedescendant live inside that element. Giving the CanvasControl
    // wrapper a button role creates an invalid interactive listbox-in-button.
    if (buttonType === 'listbox') return '';
    if (buttonType === 'combobox') return 'combobox';
    // A choice group is one tab stop holding its options, each a radio (a checkbox when several
    // can be chosen), named by aria-activedescendant (ChoiceGroup.svelte).
    if (buttonType === 'radio') return choiceSelectionMode(behavior) === 'multi' ? 'group' : 'radiogroup';
    if (role === 'radio' || role === 'segmented') return 'radio';
    if (role === 'toggle' || role === 'checkbox') return 'checkbox';
    return 'button';
  }

  function previewRoleForCustomComponent(control) {
    const hitZones = Object.values(getCustomHitZones(control) ?? {}).filter((zone) => zone?.enabled !== false);
    const behaviors = getCustomBehaviors(control);
    const behaviorNames = new Set(hitZones.map((zone) => String(zone?.targetBehavior ?? '').trim()).filter(Boolean));
    const behaviorList = [...behaviorNames].map((name) => behaviors?.[name]).filter(Boolean);
    if (!behaviorList.length) {
      behaviorList.push(...Object.values(behaviors ?? {}).filter(Boolean));
    }

    const hasMultipleTargets = hitZones.length > 1 || behaviorList.length > 1;
    if (hasMultipleTargets) return 'group';

    const behavior = behaviorList[0] ?? null;
    const role = String(behavior?.role ?? '').trim().toLowerCase();
    const type = String(behavior?.type ?? '').trim().toLowerCase();
    const geometry = String(behavior?.geometry ?? '').trim().toLowerCase();
    const action = String(hitZones[0]?.action ?? type ?? '').trim().toLowerCase();

    if (role.includes('button') || ['button', 'cycle', 'toggle'].includes(type) || ['cyclevalue', 'togglevalue', 'press'].includes(action)) {
      return 'button';
    }

    if (
      role.includes('slider')
      || role.includes('dial')
      || ['slider', 'dial', 'ring'].includes(type)
      || ['linear', 'horizontal', 'vertical', 'linear-vertical', 'circular', 'ring', 'dial', 'arc'].includes(geometry)
      || ['dragvalue', 'setvalue', 'scrubvalue'].includes(action)
    ) {
      return 'slider';
    }

    if (role.includes('meter') || type === 'meter') return 'meter';
    return 'group';
  }

  function previewAriaCheckedFor(control) {
    const role = previewRoleFor(control);
    if (role !== 'radio' && role !== 'checkbox') return undefined;
    const behavior = getBehavior(control);
    if (role === 'checkbox' && behavior?.allowMixed === true && sessionFor(control)?.mixed === true) {
      return 'mixed';
    }
    return sessionFor(control)?.checked === true;
  }

  function previewTabIndexFor(control) {
    if (isDisabled(control)) return undefined;
    if (isTextInputControl(control)) return undefined;
    if (String(getBehavior(control)?.buttonType ?? '').trim().toLowerCase() === 'listbox') return 0;
    if (isChoiceGroupBehavior(getBehavior(control))) return 0;
    // A performance control is a group that keeps the stop it had as a button: it takes the keys a
    // press does, and some take more (utils/coreAccessibility.js performanceKindOf).
    if (performanceKindOf(control)) return 0;
    const role = previewRoleFor(control);
    return ['button', 'checkbox', 'radio', 'combobox', 'slider', 'spinbutton', 'menubar'].includes(role) ? 0 : undefined;
  }

  // All per-control preview props as one object, so the same set can be spread
  // onto top-level controls AND threaded to nested children (childPreviewPropsFor).
  // Called inside the template, so it stays reactive to the stores/state it reads.
  //
  // It runs again for every control whenever anything it reads changes, the panel among them,
  // which a write to any one control replaces. A control whose props come out as they were is
  // handed the very object it already has (utils/keptIfSame.js), so it does not work itself out
  // again: without that, a meter written four times a second re-resolved and re-laid-out each of
  // Storm's 380 controls on every write. Kept by the control object, so a control that changed
  // never meets props made for what it was.
  const lastPreviewProps = new WeakMap();
  function previewPropsFor(control) {
    const next = previewPropsWorkedOut(control);
    if (!control || typeof control !== 'object') return next;
    const kept = keptIfSame(lastPreviewProps.get(control), next);
    if (kept === next) lastPreviewProps.set(control, next);
    return kept;
  }

  function previewPropsWorkedOut(control) {
    const resolvedPreview = resolvedPreviewFor(control);
    const behavior = getBehavior(control);
    const session = sessionFor(control);
    // What a screen reader calls it when the author wrote nothing: the caption attached to it, a
    // button's own text, or its name made readable (utils/accessibilityCheck.js — the dock's Access
    // tool reports the same names). It used to be "<name> preview": in the exported plug-in, "Knob_3
    // preview".
    const spoken = spokenName(control, spokenCaptions).name;
    return {
      resolvedControlOverride: resolvedPreview?.control ?? control,
      interactionRuntimeOverride: resolvedPreview?.runtime ?? null,
      previewSessionOverride: session,
      previewParameterEditor: parameterEditorModel(control),
      renderIdNamespace: previewRenderIdNamespace,
      previewRole: previewRoleFor(control),
      previewRoleDescription: performanceKindOf(control) || undefined,
      previewTabIndex: previewTabIndexFor(control),
      previewTooltip: resolveTooltip(resolvedPreview?.control ?? control),
      previewImageRole: needsImageRole(control, previewRoleFor(control)),
      // The author's screen-reader text wins over the generated "<name> preview". That generated
      // string was being written over the top of whatever they had typed, which is the same defect
      // as a field nothing reads and takes longer to find.
      previewAriaLabel: resolveAriaLabel(control, spoken),
      previewAriaDisabled: isDisabled(control),
      previewAriaChecked: previewAriaCheckedFor(control),
      previewAriaExpanded: isComboboxControl(control) ? openComboboxControlId === getControlId(control)
        : isMenuButton(control) ? $scriptMenu?.owner === getControlId(control) : undefined,
      previewAriaHasPopup: isMenuButton(control) ? 'menu' : undefined,
      previewMenuBar: isMenuBar(control) ? {
        open: $scriptMenu?.owner === getControlId(control) ? ($scriptMenu.ownerPart ?? '') : '',
        lit: barLit.id === getControlId(control) ? barLit.part : barHover.id === getControlId(control) ? barHover.part : '',
        states: menuRowStateOf($menuRowStates, componentTargetName(control)),
      } : undefined,
      previewAriaValueNow: isCurveControl(control) ? (previewRoleFor(control) ? curveSpoken(control).now : undefined) : isSliderControl(control) ? currentSliderRoleValue(control, currentSliderActiveHandle(control))
        : isTwoValueSpinner(control) ? (spinnerActiveHandle(control) === 'end' ? getRangeEndValue(behavior, session) : getRangeStartValue(behavior, session))
        : isRangeControl(control) ? currentRangeValue(control) : undefined,
      previewAriaValueMin: isRangeControl(control) ? getRangeMin(behavior) : isCurveControl(control) && previewRoleFor(control) ? 0 : undefined,
      previewAriaValueMax: isRangeControl(control) ? getRangeMax(behavior) : isCurveControl(control) && previewRoleFor(control) ? 100 : undefined,
      previewAriaValueText: isCurveControl(control) ? (previewRoleFor(control) ? curveSpoken(control).text : undefined) : isSliderControl(control) ? formatSliderReadout(behavior, session)
        : isTwoValueSpinner(control) ? `${spinnerFieldValue(control, 'lowField')} – ${spinnerFieldValue(control, 'highField')}`
        : isRangeControl(control) ? resolveRangeDisplayValue(behavior, session) : undefined,
      previewValueField: previewRoleFor(control) === 'spinbutton' && !isTwoValueSpinner(control) ? {
        value: resolveRangeDisplayValue(behavior, session),
        disabled: isDisabled(control),
        readOnly: isReadOnly(control) || behavior?.keyboardEnabled === false,
        inputMode: String(behavior?.valueType ?? '') === 'int' ? 'numeric' : 'decimal',
        ariaLabel: resolveAriaLabel(control, `${spoken} value`),
        tabIndex: -1,
      } : null,
      previewEditableFields: { ...spinnerEditableFields(control), ...numericEditableFields(control) },
      previewKeyboardFocus: keyboardFocusControlId === getControlId(control),
      previewEditing: lcdEdit.active && lcdEdit.id === getControlId(control),
      previewHighlighted: $showPreviewSelectionRing && $previewInspectedControlId === getControlId(control),
      onpreviewpointerenter: () => handlePointerEnter(control),
      onpreviewpointerleave: () => handlePointerLeave(control),
      onpreviewpointermove: (event) => handlePointerMove(control, event),
      onpreviewpointerdown: (event) => handlePointerDown(control, event),
      onpreviewwheel: (event) => wheelThrough(control, event),
      onpreviewfocus: () => handleFocus(control),
      onpreviewblur: (event) => handleBlur(control, event),
      onpreviewkeydown: (event) => handleKeyDown(control, event),
      onpreviewkeyup: (event) => handleKeyUp(control, event),
      onpreviewvaluefieldinput: (event) => handleRangeFieldInput(control, event),
      onpreviewvaluefieldkeydown: (event) => handleRangeFieldKeyDown(control, event),
      onpreviewvaluefieldfocus: (event) => handleRangeFieldFocus(control, event),
      onpreviewvaluefieldblur: (event) => handleRangeFieldBlur(control, event),
      onpreviewfieldinput: (role, event) => numericRole(role) ? numericFieldEvent(control, role, event, 'input') : handleSpinnerFieldInput(control, role, event),
      onpreviewfieldkeydown: (role, event) => numericRole(role) ? numericFieldEvent(control, role, event, 'keydown') : handleSpinnerFieldKeyDown(control, role, event),
      onpreviewfieldfocus: (role, event) => numericRole(role) ? numericFieldEvent(control, role, event, 'focus') : handleSpinnerFieldFocus(control, role, event),
      onpreviewfieldblur: (role, event) => numericRole(role) ? numericFieldEvent(control, role, event, 'blur') : handleSpinnerFieldBlur(control, role, event),
      previewTextField: isTextInputControl(control) ? {
        value: currentTextValue(control),
        placeholder: String(control?._children?.Text?.content ?? ''),
        disabled: isDisabled(control),
        readOnly: isReadOnly(control) || behavior?.keyboardEnabled === false,
        tabIndex: isReadOnly(control) || behavior?.focusable === false ? -1 : 0,
      } : null,
      onpreviewtextkeydown: (event) => handleTextFieldKeyDown(control, event),
      onpreviewtextfocus: () => handleTextFieldFocus(control),
      onpreviewtextblur: (event) => handleTextFieldBlur(control, event),
      previewListboxFilter: isListboxControl(control) && listboxConfig(control).filterBox === true ? {
        visible: true,
        value: lbFilter(control),
        height: listboxFilterHeight(control),
      } : null,
      onpreviewlistboxfilter: (event) => handleListboxFilterInput(control, event),
    };
  }
</script>

<!-- Esc is the emergency stop. Window-level so it works wherever focus is,
     but it defers to any control that already claimed the key. -->
<svelte:window onkeydown={handleGlobalKeyDown} />

<!-- svelte-ignore a11y_no_static_element_interactions -->
<div
  class="panel-surface preview-surface"
  style="width: {panel.width}px; height: {panel.height}px; transform: scale({scale}); transform-origin: 0 0;"
  data-mount-pending={mountedCount < allRenderItems.length ? '' : undefined}
  use:bindSurface
  onpointerdowncapture={noteSurfacePointer}
  oncontextmenu={handleSurfaceContextMenu}
  onclickcapture={handleSurfaceClick}
  onkeydowncapture={handleSurfaceMenuKey}
  onfocusout={handleSurfaceFocusOut}
  onpointerover={handleSurfacePointerOver}
  onpointermove={handleSurfacePointerMove}
  onpointerleave={(event) => { barHover = { id: '', part: '' }; watchHoverMenu(event, true); }}
>
  {#each panel.bgLayerOrder ?? DEFAULT_LAYER_ORDER as layerId}
    {#if bgLayers[layerId]}
      {#if layerId === 'solid'}
        <PanelSolidLayer
          layerStyle={bgLayers.solid}
          material={panelMaterial}
          lamp={panelControlSet?.lamp ?? null}
          width={panel.width}
          height={panel.height}
          {scale}
        />
      {:else}
        <div class="bg-layer" style={bgLayers[layerId]}></div>
      {/if}
    {/if}
  {/each}

  {#if $showGuides}
    <GuideLines {scale} panelWidth={panel.width} panelHeight={panel.height} />
  {/if}

  {#each renderItems as item (item.type === 'scenery' ? `scenery:${item.layer}` : item.type === 'ground' ? `ground:${item.layer}` : item.control._children?.Core?.id)}
    {#if item.type === 'scenery'}
      <img class="scenery-layer" src={item.url} width={panel.width} height={panel.height} alt="" />
    {:else if item.type === 'ground'}
      <SceneryGround
        annotate
        controls={item.controls}
        allControls={orderedControls}
        panelControls={panel.controls}
        panelWidth={panel.width}
        panelHeight={panel.height}
        {scale}
        hiddenIds={groundHolds.get(item.layer)?.heldIds ?? new Set()}
      />
    {:else}
    {@const control = item.control}
    <CanvasControl
      {control}
      {scale}
      panelLocked={false}
      allControls={orderedControls}
      panelControls={panel.controls}
      panelWidth={panel.width}
      panelHeight={panel.height}
      editorInteractionEnabled={false}
      childPreviewPropsFor={previewPropsFor}
      {...previewPropsFor(control)}
    />

    {/if}
  {/each}
  {#if openComboboxControlId}
    {@const control = controlById(openComboboxControlId)}
    {#if control && isComboboxControl(control) && getValueRows(control).length}
      {@const cbMotion = comboboxMotionOf(control?._children?.Combobox)}
      {@const cbDrop = cbMotion.listDrop && !$systemReducedMotion}
      {@const cbGlide = cbMotion.highlightGlide}
      <!-- The Combobox's Drop and Glide (utils/comboboxMotion.js): the list unfolds from the box, its rows one
           after another; the highlight is one block that slides to the row under the pointer or the keys. -->
      <div class="panel-combobox-menu" class:cb-drop={cbDrop} class:cb-glide={cbGlide} class:cb-glide-moves={cbGlide && !$systemReducedMotion} data-control-id={getControlId(control)} style={`width:${comboboxMenuWidth(control)}px;`} role="listbox" tabindex="-1"
        onpointerover={cbGlide ? (event) => { const row = event.target?.closest?.('[role="option"]'); if (row) comboboxGlide = { top: row.offsetTop, height: row.offsetHeight }; } : undefined}
        onfocusin={cbGlide ? (event) => { const row = event.target?.closest?.('[role="option"]'); if (row) comboboxGlide = { top: row.offsetTop, height: row.offsetHeight }; } : undefined}
        use:floating={{ anchor: comboboxElement(control), placement: 'bottom-start', offset: 4, padding: 4, fallbackPlacements: ['top-start'], fit: false }}
        onfocusout={(event) => { if (!event.currentTarget.contains(event.relatedTarget)) openComboboxControlId = ''; }}>
        {#if String(getBehavior(control)?.subtype) === 'searchable'}
          <input class="combobox-search" aria-label="Search choices" placeholder="Search choices…" value={comboboxQuery}
            oninput={(event) => { comboboxQuery = event.target.value; }}
            onpointerdown={(event) => event.stopPropagation()}
            onkeydown={(event) => {
              event.stopPropagation();
              if (event.key === 'Escape') { event.preventDefault(); openComboboxControlId = ''; }
              else if (event.key === 'Enter') { event.preventDefault(); const first = comboboxRows(control)[0]; if (first) selectComboboxRow(control, first); }
              else if (event.key === 'ArrowDown') { event.preventDefault(); event.currentTarget.parentElement?.querySelector('[role="option"]')?.focus(); }
            }} />
        {/if}
        {#if cbGlide && comboboxGlide}<div class="cb-glide-block" style={`top:${comboboxGlide.top}px;height:${comboboxGlide.height}px;`} aria-hidden="true"></div>{/if}
        <!-- Row IDs/values are authored data and need not be unique (or nonempty). -->
        {#each comboboxRows(control) as row, optionIndex}
          {@const selected = String(rowValue(row)) === String(currentComboboxValue(control))}
          <button
            type="button"
            class:selected
            role="option"
            aria-selected={selected}
            style={cbDrop ? `animation-delay:${rowDelay(optionIndex)}ms` : undefined}
            onkeydown={(event) => handleComboboxKey(control, event, optionIndex)}
            onpointerdown={(event) => {
              event.preventDefault();
              event.stopPropagation();
            }}
            onclick={(event) => {
              event.preventDefault();
              event.stopPropagation();
              selectComboboxRow(control, row);
            }}
          >
            {rowLabel(row)}
          </button>
        {/each}
        {#if comboboxRows(control).length === 0}<div class="combobox-empty">No matching choices</div>{/if}
      </div>
    {/if}
  {/if}
  {#if barTip}
    <div class="bar-tip" role="tooltip" data-themed={menuTheme ? (menuTheme.light ? 'light' : 'dark') : null}
      style:left={`${barTip.left}px`} style:top={`${barTip.top}px`}
      style:--tip-bg={menuTheme?.bg} style:--tip-text={menuTheme?.text} style:--tip-dim={menuTheme?.dim} style:--tip-border={menuTheme?.border}
      style:font-family={menuTheme?.font || null}>
      <span>{barTip.label}</span><kbd>{barTip.keys}</kbd>
    </div>
  {/if}
  <ScriptMenu surface={surfaceRef} {scale} panelWidth={panel.width} panelHeight={panel.height} onstep={stepMenuBar} onkeyboardback={menuKeyboardBack} theme={menuTheme} />
</div>

<style>
  .bar-tip {
    position: absolute; z-index: 60; display: flex; align-items: center; gap: 8px; height: 22px; padding: 0 7px;
    box-sizing: border-box; white-space: nowrap; pointer-events: none;
    background: var(--tip-bg, #202020); color: var(--tip-text, #E6E6E6); border: 1px solid var(--tip-border, #3A3A3A); border-radius: 4px;
    font: 11px 'IBM Plex Sans', system-ui, sans-serif; box-shadow: 0 3px 10px rgba(0, 0, 0, 0.35);
  }
  .bar-tip kbd { font: inherit; color: var(--tip-dim, #9A9A9A); }
  .combobox-search { box-sizing: border-box; width: 100%; min-width: 0; padding: 6px; background: #1a1a1a; color: #ddd; border: 1px solid #444; font: inherit; }
  .combobox-empty { padding: 8px; color: #aaa; }
  .panel-surface {
    position: relative;
    border: 1px solid #444;
    border-radius: 2px;
    box-shadow: 0 4px 24px rgba(0,0,0,0.4);
    flex-shrink: 0;
    overflow: hidden;
  }

  .preview-surface {
    cursor: default;
  }

  .bg-layer {
    position: absolute;
    inset: 0;
    pointer-events: none;
    z-index: 0;
  }

  /* Compiled scenery. No z-index on purpose: it stacks by document order, at the depth the render
     plan gave its layer. A number here would flatten every scenery layer into one band. */
  .scenery-layer {
    position: absolute;
    left: 0;
    top: 0;
    display: block;
    pointer-events: none;
  }

  .panel-combobox-menu {
    position: absolute;
    z-index: 10000;
    max-height: 184px;
    overflow: auto;
    padding: 4px;
    border: 1px solid #4A4A4A;
    border-radius: 6px;
    background: #202020;
    box-shadow: 0 10px 24px rgba(0, 0, 0, 0.42);
  }

  .panel-combobox-menu button {
    display: block;
    width: 100%;
    min-height: 26px;
    padding: 4px 8px;
    border: 0;
    border-radius: 4px;
    background: transparent;
    color: #E5E5E5;
    font: inherit;
    font-size: 12px;
    text-align: left;
    cursor: pointer;
  }

  .panel-combobox-menu button:hover,
  .panel-combobox-menu button.selected {
    background: rgba(91, 155, 213, 0.24);
  }

  /* The Combobox's Drop: the list unfolds from the box, each row arriving after the last. */
  .panel-combobox-menu.cb-drop { transform-origin: top center; animation: cb-drop 220ms cubic-bezier(0.2, 0.8, 0.3, 1) both; }
  .panel-combobox-menu.cb-drop button { animation: cb-row 200ms ease-out both; }
  @keyframes cb-drop { from { transform: scaleY(0.4); opacity: 0; } to { transform: none; opacity: 1; } }
  @keyframes cb-row { from { transform: translateY(-6px); opacity: 0; } to { transform: none; opacity: 1; } }
  /* The Combobox's Glide: one block for the highlight, sliding; the rows' own hover off under it. */
  .panel-combobox-menu.cb-glide { position: absolute; }
  .panel-combobox-menu.cb-glide button { position: relative; }
  .panel-combobox-menu.cb-glide button:hover { background: transparent; }
  .panel-combobox-menu.cb-glide button.selected:hover { background: rgba(91, 155, 213, 0.24); }
  .cb-glide-block { position: absolute; left: 4px; right: 4px; border-radius: 4px; background: rgba(91, 155, 213, 0.34); pointer-events: none; }
  .panel-combobox-menu.cb-glide-moves .cb-glide-block { transition: top 140ms cubic-bezier(0.2, 0.8, 0.3, 1), height 140ms; }
</style>
